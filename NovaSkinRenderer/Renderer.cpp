// Optional image decoding and painting. All static geometry comes from nova-ui.
#include <nova_skin.h>
#include <NovaPlugins.h>
#include "Api.h"
#include "Bitmap.h"

#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace nova_skin {
namespace {
namespace np = nova_plugins;
namespace fs = std::filesystem;
using nova_bitmap::Decode;
using nova_bitmap::Image;
using nova_bitmap::ReadFileBytes;
using Microsoft::WRL::ComPtr;

class Skin {
 public:
  bool Read(const fs::path& dir);
  bool Arrange(const NovaUIRegions& regions,
               const NovaUIChipRegion* chips,
               int chip_count,
               Layout& result);
  bool Paint(ID2D1RenderTarget* target, int z_layer);
  bool Prepare(ID2D1RenderTarget* target);
  void Trim() {
    bitmaps_.clear();
    target_.Reset();
  }
  void Invalidate() { plan_.reset(); }
  nova_assets::Block* Lookup(const char* digest) const {
    const auto it = decoded_.find(digest);
    return it == decoded_.end() ? nullptr : it->second;
  }
  bool HasSize(UINT width, UINT height) const {
    for (const auto& im : images_)
      if (im.width == width && im.height == height)
        return true;
    return false;
  }

 private:
  std::unique_ptr<NovaSkinSpec, decltype(&nova_skin_spec_free)> spec_{
      nullptr, nova_skin_spec_free};
  std::unique_ptr<NovaSkinPlanHandle, decltype(&nova_skin_plan_free)> plan_{
      nullptr, nova_skin_plan_free};
  std::vector<Image> images_;
  std::map<std::string, nova_assets::Block*, std::less<>> decoded_;
  std::vector<NovaSkinImageSize> sizes_;
  ComPtr<ID2D1RenderTarget> target_;
  std::vector<ComPtr<ID2D1Bitmap>> bitmaps_;
};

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
  if (bytes.find('\0') != std::string::npos)
    return false;
  spec_.reset(nova_skin_spec_parse(bytes.c_str(), nullptr, 0));
  if (!spec_)
    return false;
  ComPtr<IWICImagingFactory> factory;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                              CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))))
    return false;
  size_t budget = 8 * 1024 * 1024, remaining = NOVA_SKIN_MAX_TOTAL_PIXELS;
  const int count = nova_skin_spec_image_count(spec_.get());
  for (int i = 0; i < count; ++i) {
    const std::string name = nova_skin_spec_image_name(spec_.get(), i);
    if (!np::valid_file_name(name) || np::is_win_reserved_name(name) ||
        np::lower(np::path_extension(name)) != "png" || !hashes.count(name))
      return false;
    Image image{};
    if (!ReadFileBytes(dir / name, budget, bytes))
      return false;
    const auto digest = np::sha256(bytes);
    if (digest.size() != 64 || np::lower(hashes[name]) != digest ||
        !Decode(factory.Get(), bytes, image, NOVA_SKIN_MAX_EDGE, remaining,
                Lookup(digest.c_str())))
      return false;
    budget -= bytes.size();
    decoded_.emplace(digest, image.pixels.get());
    sizes_.push_back({int(image.width), int(image.height)});
    images_.push_back(std::move(image));
  }
  return !images_.empty();
}

D2D1_RECT_F Rect(const NovaUIRect& r) {
  return D2D1::RectF(float(r.x), float(r.y), float(r.x + r.width),
                     float(r.y + r.height));
}

bool Skin::Arrange(const NovaUIRegions& regions,
                   const NovaUIChipRegion* chips,
                   int chip_count,
                   Layout& result) {
  plan_.reset(nova_skin_arrange_v2(spec_.get(), sizes_.data(),
                                   static_cast<int>(sizes_.size()), &regions,
                                   chips, chip_count));
  const auto* plan = nova_skin_plan_view(plan_.get());
  if (!plan)
    return false;
  const auto& e = plan->extra;
  result.extra = {float(e.left), float(e.top), float(e.right), float(e.bottom)};
  result.frame = Rect(plan->frame_rect);
  result.replaces = plan->replaces;
  return true;
}

bool Skin::Prepare(ID2D1RenderTarget* target) {
  if (!target)
    return false;
  if (target_.Get() != target) {
    Trim();
    std::vector<ComPtr<ID2D1Bitmap>> fresh;
    fresh.reserve(images_.size());
    const auto props =
        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                                                 D2D1_ALPHA_MODE_PREMULTIPLIED),
                               96, 96);
    for (const auto& im : images_) {
      ComPtr<ID2D1Bitmap> bmp;
      if (FAILED(target->CreateBitmap(D2D1::SizeU(im.width, im.height),
                                      im.data(), im.width * 4, props,
                                      &bmp)))
        return false;
      fresh.push_back(std::move(bmp));
    }
    bitmaps_.swap(fresh);
    target_ = target;
  }
  return true;
}

bool Skin::Paint(ID2D1RenderTarget* target, int z_layer) {
  const auto* plan = nova_skin_plan_view(plan_.get());
  if (!plan || !Prepare(target))
    return false;
  // Snap shared patch edges to the same physical pixel. Independent
  // antialiasing of two fractional rectangles otherwise leaves a hairline.
  D2D1_MATRIX_3X2_F matrix;
  target->GetTransform(&matrix);
  for (int i = 0; i < plan->cmd_count; ++i) {
    const auto& cmd = plan->cmds[i];
    if (cmd.z_layer != z_layer)
      continue;
    auto dest = Rect(cmd.dst_rect);
    if (cmd.is_frame_patch && matrix._11 > 0 && matrix._22 > 0 &&
        matrix._12 == 0 && matrix._21 == 0) {
      auto snap = [](float x, float scale, float offset) {
        return (std::round(x * scale + offset) - offset) / scale;
      };
      dest.left = snap(dest.left, matrix._11, matrix._31);
      dest.right = snap(dest.right, matrix._11, matrix._31);
      dest.top = snap(dest.top, matrix._22, matrix._32);
      dest.bottom = snap(dest.bottom, matrix._22, matrix._32);
    }
    target->DrawBitmap(
        bitmaps_[cmd.image_index].Get(), dest, float(cmd.opacity),
        D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, Rect(cmd.src_rect));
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

BOOL WINAPI PrepareDevice(void* handle, ID2D1RenderTarget* target) noexcept {
  try {
    return handle && static_cast<Skin*>(handle)->Prepare(target);
  } catch (...) {
    return FALSE;
  }
}

void WINAPI TrimDevice(void* handle) noexcept {
  if (handle)
    static_cast<Skin*>(handle)->Trim();
}

nova_assets::Block* WINAPI Lookup(void* handle, const char* digest) noexcept {
  return handle && digest ? static_cast<Skin*>(handle)->Lookup(digest) : nullptr;
}

BOOL WINAPI HasSize(void* handle, UINT width, UINT height) noexcept {
  return handle && static_cast<Skin*>(handle)->HasSize(width, height);
}

void WINAPI Close(void* handle) noexcept {
  delete static_cast<Skin*>(handle);
}

BOOL WINAPI Arrange(void* handle,
                    const NovaUIRegions* view,
                    const NovaUIChipRegion* chips,
                    int chip_count,
                    Layout* result) noexcept {
  if (result)
    *result = {};
  auto* skin = static_cast<Skin*>(handle);
  if (!skin)
    return FALSE;
  skin->Invalidate();
  if (!view || !result || chip_count < 0 || (chip_count > 0 && !chips))
    return FALSE;
  try {
    return skin->Arrange(*view, chips, chip_count, *result);
  } catch (...) {
    skin->Invalidate();
    return FALSE;
  }
}

BOOL WINAPI Paint(void* handle,
                  ID2D1RenderTarget* target,
                  int z_layer) noexcept {
  try {
    return handle && static_cast<Skin*>(handle)->Paint(target, z_layer);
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

extern "C" __declspec(dllexport) const nova_skin::DeviceApi* WINAPI
NovaSkinGetDeviceApi(UINT version) noexcept {
  static constexpr nova_skin::DeviceApi api{nova_skin::PrepareDevice,
                                            nova_skin::TrimDevice};
  return version == nova_skin::kDeviceVersion ? &api : nullptr;
}

extern "C" __declspec(dllexport) const nova_assets::SkinApi* WINAPI
NovaSkinGetAssetsApi(UINT version) noexcept {
  static constexpr nova_assets::SkinApi api{nova_skin::Lookup, nova_skin::HasSize};
  return version == nova_assets::kVersion ? &api : nullptr;
}
