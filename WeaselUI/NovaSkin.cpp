#include <NovaPlugins.h>
#include "NovaSkin.h"

#include <wincodec.h>
#include <charconv>
#include <cmath>
#include <sstream>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace weasel::skin {
namespace {
namespace np = nova_plugins;
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;
using Fields = std::map<std::string, std::string>;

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
}  // namespace

std::unique_ptr<Skin> Skin::Load(const fs::path& theme_path) {
  try {
    if (theme_path.filename() != L"theme.yaml")
      return {};
    auto result = std::make_unique<Skin>();
    if (result->Read(theme_path.parent_path()))
      return result;
  } catch (const std::exception&) {
    // Skin failures must never abort composition.
  }
  return {};
}

bool Skin::Read(const fs::path& dir) {
  std::string bytes;
  std::vector<std::string> errors;
  if (dir.empty() || !ReadFileBytes(dir / L"skin.yaml", 16384, bytes) ||
      !np::valid_utf8(bytes))
    return false;
  std::string manifest;
  if (!ReadFileBytes(dir / L"manifest.yaml", 65536, manifest))
    return false;
  auto package = np::parse_manifest(manifest, &errors);
  auto& hashes = package.maps["files"];
  if (!errors.empty() || package.str("type") != "theme" ||
      np::lower(hashes["skin.yaml"]) != np::sha256(bytes))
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

  std::map<std::string, size_t> loaded;
  size_t budget = 8 * 1024 * 1024;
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
        !Decode(bytes, image, 2048, poster_pixels_))
      return false;
    budget -= bytes.size();
    // Damaged optional animation must not take down the static skin.
    if (!ReadMotion(dir, name, hashes, image))
      motion_valid_ = false;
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
    if (!map)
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
    float count;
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

bool Skin::ReadMotion(const fs::path& dir,
                      const std::string& name,
                      const Fields& hashes,
                      Image& image) {
  const auto track = name + ".motion.txt", sheet = name + ".atlas.png";
  if (!hashes.count(track) && !hashes.count(sheet))
    return true;
  std::string data;
  auto read = [&](const std::string& file, size_t limit) {
    return hashes.count(file) && np::valid_file_name(file) &&
           ReadFileBytes(dir / file, limit, data) &&
           np::lower(hashes.at(file)) == np::sha256(data);
  };
  if (!read(track, 16640))
    return false;
  std::istringstream input(data);
  input.imbue(std::locale::classic());
  std::string magic;
  UINT plays, count;
  if (!(input >> magic >> plays >> count) || magic != "NOVA1" ||
      plays > 65536 || count < 2 || count > 2048)
    return false;
  std::vector<UINT> ends(count);
  UINT prev = 0;
  for (UINT i = 0; i < count; ++i) {
    if (!(input >> ends[i]) || ends[i] > 3600000 || ends[i] < prev + 33 ||
        ends[i] * 30 < (i + 1) * 1000)
      return false;
    prev = ends[i];
  }
  if (input >> magic ||
      !read(sheet, (std::min<size_t>)(8388608, motion_bytes_)))
    return false;
  motion_bytes_ -= data.size();
  Bitmap atlas{};
  if (!Decode(data, atlas, 8192, atlas_pixels_) || atlas.width % image.width ||
      atlas.height % image.height)
    return false;
  const UINT cols = atlas.width / image.width;
  if (cols > count || atlas.height / image.height != (count + cols - 1) / cols)
    return false;
  image.atlas = std::move(atlas);
  image.ends = std::move(ends);
  image.plays = plays;
  return true;
}

size_t Skin::Image::Frame(ULONGLONG ms, UINT& delay) const {
  delay = 0;
  if (ends.empty())
    return 0;
  const UINT duration = ends.back();
  if (plays && ms / duration >= plays)
    return ends.size() - 1;
  const UINT t = static_cast<UINT>(ms % duration);
  auto next = std::upper_bound(ends.begin(), ends.end(), t);
  if (!plays || ms / duration + 1 < plays || next + 1 != ends.end())
    delay = *next - t;
  return next - ends.begin();
}

UINT Skin::NextFrame(ULONGLONG ms) const {
  UINT earliest = 0;
  for (const auto& image : images_) {
    UINT delay;
    image.Frame(ms, delay);
    if (delay && (!earliest || delay < earliest))
      earliest = delay;
  }
  return earliest;
}

bool Skin::Decode(std::string& bytes,
                  Bitmap& image,
                  UINT edge,
                  size_t& remaining) {
  if (!np::starts_with(bytes, "\x89PNG\r\n\x1a\n"))
    return false;
  ComPtr<IWICImagingFactory> factory;
  ComPtr<IWICStream> stream;
  ComPtr<IWICBitmapDecoder> decoder;
  ComPtr<IWICBitmapFrameDecode> frame;
  ComPtr<IWICFormatConverter> converter;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                              CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
      FAILED(factory->CreateStream(&stream)) ||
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

Layout Skin::Arrange(const NovaUILayoutView& v,
                     float edge,
                     float letter_pad,
                     bool upward) const {
  Layout plan;
  float w = static_cast<float>(v.width), h = static_cast<float>(v.height);
  float top = 0, bottom = h, right = w;
  // Only the main row owns the decorations. Do not resize it for a longer
  // alternative, nor for extra rows that open on the far side of the caret.
  float first = h, last = 0, main_right = 0;
  bool has_blocks = false;
  for (int i = 0; i < v.hit_count; ++i) {
    const auto& hit = v.hits[i];
    const auto& r = hit.rect;
    if (hit.action == NOVA_ACTION_PIN)
      continue;
    const bool letter =
        hit.action == NOVA_ACTION_CURSOR || hit.action == NOVA_ACTION_LETTER;
    main_right = (std::max)(main_right,
                            float(r.x + r.width) + (letter ? letter_pad : 0.f));
    if (hit.action == NOVA_ACTION_FOCUS || hit.action == NOVA_ACTION_SELECT) {
      first = (std::min)(first, float(r.y));
      last = (std::max)(last, float(r.y + r.height));
      has_blocks |= hit.action == NOVA_ACTION_FOCUS;
    }
  }
  if (layered_ && has_blocks) {
    if (upward)
      top = (std::max)(0.f, first - edge);
    else
      bottom = (std::min)(h, last + edge);
    right = (std::min)(w, main_right + edge);
  }
  // Grow only the painted frame, including its padding. Keep text and hits
  // anchored.
  right = (std::max)(right, min_width_ - padding_.left - padding_.right);
  plan.divider_end = right - edge;
  if (divider && last > 0) {
    if (has_blocks && upward && h - last > edge + 4)
      plan.divider_y = last + 3;
    else if ((!has_blocks || !upward) && first > edge + 4)
      plan.divider_y = first - 3;
  }

  float above = padding_.top, below = padding_.bottom;
  if (frame_height_ > 0) {
    // Resize around the original centre, keeping both edges outside the text.
    const float spare = (std::max)(0.f, frame_height_ - (bottom - top));
    above = (std::clamp)(std::floor((spare + above - below) * .5f), 0.f, spare);
    below = spare - above;
  }
  auto& frame = plan.frame;
  frame = D2D1::RectF(-padding_.left, top - above, right + padding_.right,
                      bottom + below);
  const float fw = frame.right - frame.left, fh = frame.bottom - frame.top;
  auto add = [&](size_t index, D2D1_RECT_F dest, D2D1_RECT_F src, float opacity,
                 int decoration = -1) {
    if (dest.right <= dest.left || dest.bottom <= dest.top ||
        src.right <= src.left || src.bottom <= src.top || opacity <= 0)
      return;
    auto& e = plan.extra;
    e.left = (std::max)(e.left, -dest.left);
    e.top = (std::max)(e.top, -dest.top);
    e.right = (std::max)(e.right, dest.right - w);
    e.bottom = (std::max)(e.bottom, dest.bottom - h);
    plan.layers.push_back({index, dest, src, opacity, decoration});
  };
  auto decorate = [&](bool behind) {
    for (size_t slot = 0; slot < decorations_.size(); ++slot) {
      const auto& d = decorations_[slot];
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
            D2D1::RectF(0, 0, float(im.width), float(im.height)), d.opacity,
            static_cast<int>(slot));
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

bool Skin::Paint(ID2D1RenderTarget* target,
                 const Layout& plan,
                 ULONGLONG ms) const {
  if (target_.Get() != target) {
    target_.Reset();
    bitmaps_.clear();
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
      bitmaps_.push_back(std::move(bmp));
      im.uploaded = 0;
    }
    target_ = target;
  }
  // Only upload changed tiles; all nine slices and repeated copies share them.
  for (size_t i = 0; i < images_.size(); ++i) {
    const auto& im = images_[i];
    UINT delay;
    const auto frame = im.Frame(ms, delay);
    if (frame == im.uploaded)
      continue;
    const auto& atlas = im.atlas;
    const UINT cols = atlas.width / im.width;
    const auto offset =
        (frame / cols * im.height * atlas.width + frame % cols * im.width) * 4;
    const auto src = frame ? atlas.pixels.data() + offset : im.pixels.data();
    if (SUCCEEDED(bitmaps_[i]->CopyFromMemory(
            nullptr, src, (frame ? atlas.width : im.width) * 4)))
      im.uploaded = frame;
  }
  // Snap shared patch edges to the same physical pixel. Independent
  // antialiasing of two fractional rectangles otherwise leaves a hairline.
  D2D1_MATRIX_3X2_F matrix;
  target->GetTransform(&matrix);
  for (const auto& layer : plan.layers) {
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

}  // namespace weasel::skin
