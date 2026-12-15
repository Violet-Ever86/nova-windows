// Static renderer adapted from WeaselUI/NovaSkin.cpp in the custom skin branch.
// The component borrows the host layout and never opens settings or runs a
// timer.
#include <NovaPlugins.h>
#include "Api.h"

#include <wincodec.h>
#include <wrl/client.h>
#include <charconv>
#include <cmath>
#include <memory>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace nova_skin {
namespace {
namespace np = nova_plugins;
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;
using Fields = std::map<std::string, std::string>;

class Skin {
 public:
  bool Read(const fs::path& dir);
  Layout Arrange(const Geometry& geometry);
  bool Paint(ID2D1RenderTarget* target);
  void Invalidate() { layers_.clear(); }

 private:
  enum class Mode { Start, Center, End, Repeat, Distribute, Stretch };
  enum class Side { Left, Right, Top, Bottom };
  struct Decoration {
    size_t image;
    Side side;
    Mode mode;
    float width, height, x, y, spacing, opacity;
    int count;
    bool behind;
  };
  struct Image {
    UINT width, height;
    std::vector<BYTE> pixels;
  };
  struct Layer {
    size_t image;
    D2D1_RECT_F dest, source;
    float opacity;
  };
  static bool Decode(IWICImagingFactory* factory,
                     std::string& bytes,
                     Image& image,
                     UINT edge,
                     size_t& remaining);
  bool layered_ = false;
  float min_width_ = 0, frame_height_ = 0;
  Insets slice_{}, padding_{};
  std::optional<D2D1_COLOR_F> pinyin, divider;
  std::vector<Image> images_;
  std::vector<Decoration> decorations_;
  std::vector<Layer> layers_;
  ComPtr<ID2D1RenderTarget> target_;
  std::vector<ComPtr<ID2D1Bitmap>> bitmaps_;
};

// The plugin centre already checks the archive. Bound reads and verify the
// actual bytes again here: installed data may have changed since import.
bool ReadFileBytes(const fs::path& path, size_t limit, std::string& out) {
  const DWORD attrs = GetFileAttributesW(path.c_str());
  if (attrs == INVALID_FILE_ATTRIBUTES ||
      (attrs & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)))
    return false;
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  const auto size = file.tellg();
  if (size <= 0 || static_cast<size_t>(size) > limit)
    return false;
  out.resize(static_cast<size_t>(size));
  return file.seekg(0) && file.read(out.data(), out.size());
}

bool Number(const std::string& s, int low, int high, float& out) {
  int v = 0;
  const auto end = s.data() + s.size();
  auto r = std::from_chars(s.data(), end, v);
  if (r.ec != std::errc() || r.ptr != end || v < low || v > high)
    return false;
  out = static_cast<float>(v);
  return true;
}

bool ReadInsets(const std::vector<std::string>& v, int limit, Insets& out) {
  return v.size() == 4 && Number(v[0], 0, limit, out.left) &&
         Number(v[1], 0, limit, out.top) && Number(v[2], 0, limit, out.right) &&
         Number(v[3], 0, limit, out.bottom);
}

bool ReadColor(const std::string& s, std::optional<D2D1_COLOR_F>& out) {
  if (s.size() != 7 || s[0] != '#')
    return false;
  unsigned v = 0;
  auto r = std::from_chars(s.data() + 1, s.data() + 7, v, 16);
  if (r.ec != std::errc() || r.ptr != s.data() + 7)
    return false;
  out = D2D1::ColorF(v);
  return true;
}

bool Skin::Read(const fs::path& dir) {
  std::string bytes;
  std::vector<std::string> errors;
  const auto attrs = GetFileAttributesW(dir.c_str());
  if (dir.empty() || attrs == INVALID_FILE_ATTRIBUTES ||
      (attrs & FILE_ATTRIBUTE_REPARSE_POINT) ||
      !ReadFileBytes(dir / L"skin.yaml", 16384, bytes) ||
      !np::valid_utf8(bytes))
    return false;
  std::string manifest;
  if (!ReadFileBytes(dir / L"manifest.yaml", 65536, manifest) ||
      !np::valid_utf8(manifest))
    return false;
  auto package = np::parse_manifest(manifest, &errors);
  auto& hashes = package.maps["files"];
  if (!errors.empty() || package.str("type") != "theme" ||
      np::lower(hashes["skin.yaml"]) != np::sha256(bytes))
    return false;
  std::string theme;
  if (!ReadFileBytes(dir / L"theme.yaml", 65536, theme) ||
      !np::valid_utf8(theme) ||
      np::lower(hashes["theme.yaml"]) != np::sha256(theme))
    return false;
  auto spec = np::parse_manifest(bytes, &errors);
  if (!errors.empty() || !spec.maps.empty() || spec.str("version") != "1")
    return false;
  for (const auto& kv : spec.scalars)
    if (kv.first != "version" && kv.first != "layout" && kv.first != "frame" &&
        kv.first != "pinyin" && kv.first != "divider" &&
        kv.first != "min_width" && kv.first != "frame_height")
      return false;
  for (const auto& kv : spec.lists)
    if (kv.first != "slice" && kv.first != "padding" &&
        kv.first != "decorations")
      return false;
  const auto layout = spec.str("layout", "classic");
  layered_ = layout == "layered";
  if ((!layered_ && layout != "classic") ||
      (spec.has("min_width") &&
       !Number(spec.str("min_width"), 0, 2048, min_width_)) ||
      (spec.has("frame_height") &&
       !Number(spec.str("frame_height"), 0, 2048, frame_height_)) ||
      !ReadInsets(spec.lists["slice"], 2048, slice_) ||
      (spec.has("padding") &&
       !ReadInsets(spec.lists["padding"], 256, padding_)) ||
      (spec.has("pinyin") && !ReadColor(spec.str("pinyin"), pinyin)) ||
      (spec.has("divider") && !ReadColor(spec.str("divider"), divider)))
    return false;

  ComPtr<IWICImagingFactory> factory;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                              CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))))
    return false;
  std::map<std::string, size_t> loaded;
  size_t budget = 8 * 1024 * 1024, remaining = 4 * 1024 * 1024;
  auto load = [&](const std::string& name, size_t& index) {
    if (!np::valid_file_name(name) || np::is_win_reserved_name(name) ||
        np::lower(np::path_extension(name)) != "png" || !hashes.count(name))
      return false;
    auto it = loaded.find(name);
    if (it != loaded.end()) {
      index = it->second;
      return true;
    }
    index = images_.size();
    Image image{};
    if (!ReadFileBytes(dir / name, budget, bytes) ||
        np::lower(hashes[name]) != np::sha256(bytes) ||
        !Decode(factory.Get(), bytes, image, 2048, remaining))
      return false;
    budget -= bytes.size();
    images_.push_back(std::move(image));
    loaded.emplace(name, index);
    return true;
  };
  size_t frame;
  if (!load(spec.str("frame"), frame) ||
      slice_.left + slice_.right >= images_[frame].width ||
      slice_.top + slice_.bottom >= images_[frame].height)
    return false;
  const auto& items = spec.lists["decorations"];
  if (items.size() > 16)
    return false;
  for (const auto& item : items) {
    auto map = np::detail::inline_map(item);
    if (!map || item.size() < 2 ||
        np::detail::split_flow_items(item.substr(1, item.size() - 2)).size() !=
            map->size())
      return false;
    Fields& f = *map;
    for (const auto& kv : f) {
      static const std::set<std::string> keys = {
          "image", "side",    "mode",  "width",   "x",
          "y",     "spacing", "count", "opacity", "layer"};
      if (!keys.count(kv.first))
        return false;
    }
    const auto value = [&](const char* key, const char* fallback) {
      return f.count(key) ? f.at(key) : std::string(fallback);
    };
    const std::map<std::string, Side> sides = {{"left", Side::Left},
                                               {"right", Side::Right},
                                               {"top", Side::Top},
                                               {"bottom", Side::Bottom}};
    const std::map<std::string, Mode> modes = {
        {"start", Mode::Start},
        {"center", Mode::Center},
        {"end", Mode::End},
        {"repeat", Mode::Repeat},
        {"space-between", Mode::Distribute},
        {"stretch", Mode::Stretch}};
    auto side = sides.find(f["side"]);
    auto mode = modes.find(value("mode", "center"));
    Decoration d{};
    float count = 0;
    const auto layer = value("layer", "foreground");
    if (side == sides.end() || mode == modes.end() ||
        (layer != "foreground" && layer != "background") ||
        !Number(value("x", "0"), -512, 512, d.x) ||
        !Number(value("y", "0"), -512, 512, d.y) ||
        !Number(value("opacity", "100"), 0, 100, d.opacity) ||
        !Number(value("spacing", "64"), 4, 2048, d.spacing) ||
        !Number(value("count", "3"), 2, 64, count) ||
        !load(f["image"], d.image))
      return false;
    d.side = side->second;
    d.mode = mode->second;
    if ((d.side == Side::Left || d.side == Side::Right) &&
        d.mode != Mode::Start && d.mode != Mode::Center && d.mode != Mode::End)
      return false;
    d.behind = layer == "background";
    d.opacity /= 100;
    d.count = static_cast<int>(count);
    const auto& image = images_[d.image];
    d.width = static_cast<float>(image.width);
    if (f.count("width") && !Number(f.at("width"), 1, 512, d.width))
      return false;
    d.height = d.width * image.height / image.width;
    if (d.width > 512 || d.height > 512)
      return false;
    decorations_.push_back(d);
  }
  return true;
}

bool Skin::Decode(IWICImagingFactory* factory,
                  std::string& bytes,
                  Image& image,
                  UINT edge,
                  size_t& remaining) {
  if (!np::starts_with(bytes, "\x89PNG\r\n\x1a\n"))
    return false;
  ComPtr<IWICStream> stream;
  ComPtr<IWICBitmapDecoder> decoder;
  ComPtr<IWICBitmapFrameDecode> frame;
  ComPtr<IWICFormatConverter> converter;
  if (FAILED(factory->CreateStream(&stream)) ||
      FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(bytes.data()),
                                          static_cast<DWORD>(bytes.size()))) ||
      FAILED(CoCreateInstance(CLSID_WICPngDecoder, nullptr,
                              CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&decoder))) ||
      FAILED(
          decoder->Initialize(stream.Get(), WICDecodeMetadataCacheOnDemand)) ||
      FAILED(decoder->GetFrame(0, &frame)) ||
      FAILED(frame->GetSize(&image.width, &image.height)) || !image.width ||
      !image.height || image.width > edge || image.height > edge)
    return false;
  const size_t pixels = image.width * image.height;
  if (pixels > remaining ||
      FAILED(factory->CreateFormatConverter(&converter)) ||
      FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA,
                                   WICBitmapDitherTypeNone, nullptr, 0,
                                   WICBitmapPaletteTypeCustom)))
    return false;
  image.pixels.resize(image.width * image.height * 4);
  if (FAILED(converter->CopyPixels(nullptr, image.width * 4,
                                   static_cast<UINT>(image.pixels.size()),
                                   image.pixels.data())))
    return false;
  remaining -= pixels;
  return true;
}

Layout Skin::Arrange(const Geometry& v) {
  Layout plan{};
  if (pinyin) {
    plan.has_pinyin = TRUE;
    plan.pinyin = *pinyin;
  }
  const auto& [w, h, edge, first, last, main_right, has_blocks, upward,
               fixed, gap] = v;
  float top = 0, bottom = h, right = w;
  // Only the main row owns the decorations. Do not resize it for a longer
  // alternative, nor for extra rows that open on the far side of the caret.
  if (layered_ && has_blocks) {
    if (upward)
      top = (std::max)(0.f, first - edge);
    else
      bottom = (std::min)(h, last + edge);
    right = (std::min)(w, main_right + edge);
  }
  // Grow only the painted frame, including its padding. Keep text and hits
  // anchored.
  // Fixed rows already include the requested distance from the frame origin.
  const float left = fixed ? 0.f : padding_.left;
  right = (std::max)(right, min_width_ - left - padding_.right);
  plan.divider_end = right - edge;
  if (divider && last > 0) {
    if (has_blocks && upward && h - last > edge + 4)
      plan.divider_y = last + gap / 2;
    else if ((!has_blocks || !upward) && first > edge + 4)
      plan.divider_y = first - gap / 2;
  }

  if (divider && plan.divider_y > 0) {
    plan.has_divider = TRUE;
    plan.divider = *divider;
  }
  float above = fixed ? 0.f : padding_.top, below = padding_.bottom;
  if (frame_height_ > 0) {
    // Resize around the original centre, keeping both edges outside the text.
    const float spare = (std::max)(0.f, frame_height_ - (bottom - top));
    if (!fixed)
      above = (std::clamp)(std::floor((spare + above - below) * .5f), 0.f, spare);
    below = spare - above;
  }
  auto& frame = plan.frame;
  frame = D2D1::RectF(-left, top - above, right + padding_.right,
                      bottom + below);
  const float fw = frame.right - frame.left, fh = frame.bottom - frame.top;
  auto add = [&](size_t index, D2D1_RECT_F dest, D2D1_RECT_F src,
                 float opacity) {
    if (dest.right <= dest.left || dest.bottom <= dest.top ||
        src.right <= src.left || src.bottom <= src.top || opacity <= 0)
      return;
    auto& e = plan.extra;
    e.left = (std::max)(e.left, -dest.left);
    e.top = (std::max)(e.top, -dest.top);
    e.right = (std::max)(e.right, dest.right - w);
    e.bottom = (std::max)(e.bottom, dest.bottom - h);
    layers_.push_back({index, dest, src, opacity});
  };
  auto decorate = [&](bool behind) {
    for (const auto& d : decorations_) {
      if (d.behind != behind)
        continue;
      const bool side = d.side == Side::Left || d.side == Side::Right;
      float width = d.mode == Mode::Stretch ? fw : d.width;
      float x = frame.left + d.x, y = frame.top + d.y;
      if (d.side == Side::Right)
        x += fw - width;
      if (d.side == Side::Bottom)
        y += fh - d.height;
      float align = d.mode == Mode::Center ? 0.5f
                    : d.mode == Mode::End  ? 1.f
                                           : 0.f;
      if (side)
        y += (fh - d.height) * align;
      else
        x += (fw - width) * align;
      int count = 1;
      float step = 0;
      if (d.mode == Mode::Repeat) {
        count =
            (std::clamp)(1 + int(std::floor((fw - width) / d.spacing)), 0, 128);
        step = d.spacing;
      } else if (d.mode == Mode::Distribute) {
        count = (std::min)(d.count, (std::max)(1, int(fw / width)));
        if (count > 1)
          step = (fw - width) / (count - 1);
        else
          x += (fw - width) / 2;
      }
      const auto& im = images_[d.image];
      for (int i = 0; i < count; ++i, x += step)
        add(d.image, D2D1::RectF(x, y, x + width, y + d.height),
            D2D1::RectF(0, 0, float(im.width), float(im.height)), d.opacity);
    }
  };
  decorate(true);
  const auto& s = slice_;
  const float iw = float(images_[0].width), ih = float(images_[0].height);
  const float sx[] = {0, s.left, iw - s.right, iw};
  const float sy[] = {0, s.top, ih - s.bottom, ih};
  const float kx = fw < s.left + s.right ? fw / (s.left + s.right) : 1;
  const float ky = fh < s.top + s.bottom ? fh / (s.top + s.bottom) : 1;
  const float dx[] = {frame.left, frame.left + s.left * kx,
                      frame.right - s.right * kx, frame.right};
  const float dy[] = {frame.top, frame.top + s.top * ky,
                      frame.bottom - s.bottom * ky, frame.bottom};
  for (int j = 0; j < 3; ++j)
    for (int i = 0; i < 3; ++i)
      add(0, D2D1::RectF(dx[i], dy[j], dx[i + 1], dy[j + 1]),
          D2D1::RectF(sx[i], sy[j], sx[i + 1], sy[j + 1]), 1);
  decorate(false);
  return plan;
}

bool Skin::Paint(ID2D1RenderTarget* target) {
  if (layers_.empty() || !target)
    return false;
  if (target_.Get() != target) {
    bitmaps_.clear();
    target_.Reset();
    std::vector<ComPtr<ID2D1Bitmap>> fresh;
    fresh.reserve(images_.size());
    const auto props =
        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                                                 D2D1_ALPHA_MODE_PREMULTIPLIED),
                               96, 96);
    for (const auto& im : images_) {
      ComPtr<ID2D1Bitmap> bmp;
      if (FAILED(target->CreateBitmap(D2D1::SizeU(im.width, im.height),
                                      im.pixels.data(), im.width * 4, props,
                                      &bmp)))
        return false;
      fresh.push_back(std::move(bmp));
    }
    bitmaps_.swap(fresh);
    target_ = target;
  }
  // Snap shared patch edges to the same physical pixel. Independent
  // antialiasing of two fractional rectangles otherwise leaves a hairline.
  D2D1_MATRIX_3X2_F matrix;
  target->GetTransform(&matrix);
  for (const auto& layer : layers_) {
    auto dest = layer.dest;
    if (layer.image == 0 && matrix._11 > 0 && matrix._22 > 0 &&
        matrix._12 == 0 && matrix._21 == 0) {
      auto snap = [](float x, float scale, float offset) {
        return (std::round(x * scale + offset) - offset) / scale;
      };
      dest.left = snap(dest.left, matrix._11, matrix._31);
      dest.right = snap(dest.right, matrix._11, matrix._31);
      dest.top = snap(dest.top, matrix._22, matrix._32);
      dest.bottom = snap(dest.bottom, matrix._22, matrix._32);
    }
    target->DrawBitmap(bitmaps_[layer.image].Get(), dest, layer.opacity,
                       D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, layer.source);
  }
  return true;
}

void* WINAPI Open(const wchar_t* theme_path) noexcept {
  try {
    if (!theme_path)
      return nullptr;
    const fs::path file(theme_path);
    if (file.filename() != L"theme.yaml")
      return nullptr;
    auto skin = std::make_unique<Skin>();
    if (skin->Read(file.parent_path()))
      return skin.release();
  } catch (...) {
    // An unavailable or invalid visual component must never break composition.
  }
  return nullptr;
}

void WINAPI Close(void* handle) noexcept {
  delete static_cast<Skin*>(handle);
}

BOOL WINAPI Arrange(void* handle,
                    const Geometry* view,
                    Layout* result) noexcept {
  if (result)
    *result = {};
  auto* skin = static_cast<Skin*>(handle);
  if (!skin)
    return FALSE;
  skin->Invalidate();
  if (!view || !result || !(view->width > 0 && view->width <= 65536) ||
      !(view->height > 0 && view->height <= 65536) ||
      !(view->edge >= 0 && view->edge <= 65536) ||
      !(view->row_gap >= 0 && view->row_gap <= 64) ||
      !(view->main_right >= 0 && view->main_right <= 131072) ||
      !(view->first >= 0 && view->first <= view->height) ||
      !(view->last >= 0 && view->last <= view->height) ||
      (view->has_blocks && view->last <= view->first))
    return FALSE;
  try {
    *result = skin->Arrange(*view);
    return TRUE;
  } catch (...) {
    skin->Invalidate();
    return FALSE;
  }
}

BOOL WINAPI Paint(void* handle, ID2D1RenderTarget* target) noexcept {
  try {
    return handle && static_cast<Skin*>(handle)->Paint(target);
  } catch (...) {
    return FALSE;
  }
}

}  // namespace
}  // namespace nova_skin

extern "C" __declspec(dllexport) const nova_skin::Api* WINAPI
NovaSkinGetApi(UINT version) noexcept {
  static constexpr nova_skin::Api api{nova_skin::Open, nova_skin::Close,
                                      nova_skin::Arrange, nova_skin::Paint};
  return version == nova_skin::kVersion ? &api : nullptr;
}
