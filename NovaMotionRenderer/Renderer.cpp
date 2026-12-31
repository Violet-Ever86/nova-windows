#include "Api.h"
#include "Stage.h"
#include "../NovaSkinRenderer/Bitmap.h"
#include <NovaPlugins.h>
#include <nova_fx.h>

#include <memory>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace nova_motion {
namespace {
namespace np = nova_plugins;
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;
using nova_bitmap::ReadFileBytes;

D2D1_RECT_F Rect(const NovaUIRect& r) {
  return D2D1::RectF(float(r.x), float(r.y), float(r.x + r.width),
                     float(r.y + r.height));
}

struct Track {
  std::unique_ptr<NovaFx, decltype(&nova_fx_free)> spec{nullptr, nova_fx_free};
  nova_bitmap::Image image{};
  ComPtr<ID2D1RenderTarget> target;
  ComPtr<ID2D1Bitmap> bitmap;
  ComPtr<ID2D1BitmapBrush> brush;
  bool background = false;

  bool Read(IWICImagingFactory* factory,
            const fs::path& path,
            const std::string& digest,
            bool focus = false) {
    std::string bytes;
    if (digest.empty() || !ReadFileBytes(path, NOVA_FX_MAX_BYTES, bytes) ||
        np::sha256(bytes) != np::lower(digest))
      return false;
    NovaFxInfo info{};
    std::unique_ptr<NovaFx, decltype(&nova_fx_free)> parsed(
        nova_fx_open(reinterpret_cast<const uint8_t*>(bytes.data()),
                     bytes.size(), &info),
        nova_fx_free);
    if (!parsed || (info.anchor >= NOVA_FX_STAMP) != focus)
      return false;
    bytes.erase(0, info.png_offset);
    size_t budget = NOVA_FX_MAX_PIXELS;
    if (!nova_bitmap::Decode(factory, bytes, image, NOVA_FX_MAX_EDGE, budget) ||
        image.width != UINT(info.png_width) ||
        image.height != UINT(info.png_height))
      return false;
    background = info.anchor == NOVA_FX_BACKGROUND;
    spec = std::move(parsed);
    return true;
  }

  bool Draw(ID2D1RenderTarget* rt, const NovaFxFrame& frame, float radius,
            const NovaUIRect* panel = nullptr) {
    if (rt != target.Get()) {
      brush.Reset();
      bitmap.Reset();
      target.Reset();
      const auto props = D2D1::BitmapProperties(
          D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                            D2D1_ALPHA_MODE_PREMULTIPLIED),
          96, 96);
      if (FAILED(rt->CreateBitmap(D2D1::SizeU(image.width, image.height),
                                  image.pixels.data(), image.width * 4, props,
                                  &bitmap)))
        return false;
      target = rt;
    }
    if (background && radius > 0 && panel) {
      if (!brush && FAILED(rt->CreateBitmapBrush(bitmap.Get(), &brush)))
        return false;
      const auto& src = frame.src;
      const auto& dst = frame.dst;
      const float sx = float(dst.width / src.width),
                  sy = float(dst.height / src.height);
      brush->SetTransform(D2D1::Matrix3x2F(
          sx, 0, 0, sy, float(dst.x - src.x * sx), float(dst.y - src.y * sy)));
      // Clip the artwork without adding rounded cutouts at the internal
      // edge where a fixed banner meets the extended candidate area.
      rt->PushAxisAlignedClip(Rect(dst), D2D1_ANTIALIAS_MODE_ALIASED);
      rt->FillRoundedRectangle(D2D1::RoundedRect(Rect(*panel), radius, radius),
                               brush.Get());
      rt->PopAxisAlignedClip();
      return true;
    }
    rt->DrawBitmap(bitmap.Get(), Rect(frame.dst), 1.f,
                   D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, Rect(frame.src));
    return true;
  }
};

struct Player {
  std::unique_ptr<stage::Scene> stage;
  Track motion, focus;
  NovaFxScene scene{};
  NovaUIRect motion_area{}, current{};
  bool upward = false;
  NovaFxFocus state{};
};

void* WINAPI Open(const wchar_t* path) noexcept {
  try {
    if (!path)
      return nullptr;
    const fs::path theme(path);
    const auto dir = theme.parent_path();
    const auto attrs = GetFileAttributesW(dir.c_str());
    std::string bytes, manifest;
    if (!theme.is_absolute() || theme.filename() != L"theme.yaml" ||
        attrs == INVALID_FILE_ATTRIBUTES ||
        (attrs & FILE_ATTRIBUTE_REPARSE_POINT) ||
        !ReadFileBytes(dir / L"manifest.yaml", 65536, manifest) ||
        !np::valid_utf8(manifest) || !ReadFileBytes(theme, 65536, bytes) ||
        !np::valid_utf8(bytes))
      return nullptr;
    std::vector<std::string> errors;
    auto package = np::parse_manifest(manifest, &errors);
    auto& hashes = package.maps["files"];
    if (!errors.empty() || package.str("type") != "theme" ||
        np::lower(hashes["theme.yaml"]) != np::sha256(bytes))
      return nullptr;
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))))
      return nullptr;
    auto player = std::make_unique<Player>();
    player->motion.Read(factory.Get(), dir / L"motion.novafx",
                        hashes["motion.novafx"]);
    player->focus.Read(factory.Get(), dir / L"focus.novafx",
                       hashes["focus.novafx"], true);
    player->stage = stage::Scene::Open(factory.Get(), dir, hashes);
    if (player->motion.spec || player->focus.spec || player->stage)
      return player.release();
  } catch (...) {
    // Never throw across the host boundary.
  }
  return nullptr;
}

void WINAPI Close(void* handle) noexcept {
  delete static_cast<Player*>(handle);
}

BOOL WINAPI Arrange(void* handle,
                    const NovaUIRegions* regions,
                    nova_skin::Insets* extra) noexcept {
  if (!handle || !regions || !extra)
    return FALSE;
  *extra = {};
  auto& player = *static_cast<Player*>(handle);
  const auto& p = regions->panel_rect;
  player.scene.panel = p;
  player.upward = regions->upward != 0;
  player.motion_area = {};
  player.current = {};
  if (player.stage)
    player.stage->Arrange(*regions);
  if (!player.motion.spec)
    return player.focus.spec || player.stage;
  // New targets never add margins. They remain hidden on a v1 host that
  // cannot supply the additional geometry via the optional TargetApi.
  if (nova_fx_target(player.motion.spec.get()) != NOVA_FX_TARGET_DEFAULT)
    return TRUE;
  player.motion_area = p;
  NovaFxFrame frame{};
  if (!nova_fx_sample_layout(player.motion.spec.get(), &player.scene,
                             player.upward, &frame))
    return FALSE;
  extra->left = float((std::max)(0., p.x - frame.dst.x));
  extra->right =
      float((std::max)(0., frame.dst.x + frame.dst.width - p.x - p.width));
  return TRUE;
}

BOOL WINAPI SelectTargets(void* handle,
                          const NovaUIRegions* regions,
                          const NovaUIRect* current) noexcept {
  if (!handle || !regions)
    return FALSE;
  auto& player = *static_cast<Player*>(handle);
  if (nova_fx_target(player.focus.spec.get()) == NOVA_FX_TARGET_CURRENT) {
    if (current)
      player.current = *current;
    else
      player.state = {};
  }
  const auto target = nova_fx_target(player.motion.spec.get());
  if (target == NOVA_FX_TARGET_MAIN_ROW)
    player.motion_area = regions->main_row_rect;
  if (target == NOVA_FX_TARGET_CANDIDATE_LIST && regions->has_candidate_list) {
    player.motion_area = regions->candidate_list_rect;
    return TRUE;
  }
  return FALSE;
}

BOOL WINAPI Paint(void* handle,
                  ID2D1RenderTarget* target,
                  const Clock* clock,
                  UINT* next_ms) noexcept {
  if (!handle || !target || !clock || !next_ms)
    return FALSE;
  auto& player = *static_cast<Player*>(handle);
  player.scene.elapsed_ms = clock->elapsed_ms;
  player.scene.quiet_ms = clock->quiet_ms;
  *next_ms = 0;
  if (!player.motion.spec || player.motion_area.width <= 0 ||
      player.motion_area.height <= 0)
    return TRUE;
  // Only the background is cropped. Focus travel still uses the full panel.
  auto scene = player.scene;
  scene.panel = player.motion_area;
  NovaFxFrame frame{};
  if (!nova_fx_sample_layout(player.motion.spec.get(), &scene,
                             player.upward, &frame) ||
      !player.motion.Draw(target, frame, clock->card_radius, &scene.panel))
    return FALSE;
  *next_ms = frame.next_ms;
  return TRUE;
}

void WINAPI ResetFocus(void* handle) noexcept {
  if (handle)
    static_cast<Player*>(handle)->state = {};
}

UINT WINAPI StageHeight(void* handle) noexcept {
  auto* player = static_cast<Player*>(handle);
  return player && player->stage ? player->stage->Height() : 0;
}

void WINAPI ResetStage(void* handle) noexcept {
  auto* player = static_cast<Player*>(handle);
  if (player && player->stage)
    player->stage->Reset();
}

BOOL WINAPI PaintStage(void* handle, ID2D1RenderTarget* target,
                       const D2D1_RECT_F* frame, const Input* input,
                       ULONGLONG now, UINT* delay) noexcept {
  if (!handle || !target || !frame || !input || !delay)
    return FALSE;
  *delay = 0;
  auto& scene = static_cast<Player*>(handle)->stage;
  try {
    return scene && scene->Paint(target, *frame, *input, now, *delay);
  } catch (...) {
    return FALSE;
  }
}

BOOL WINAPI PaintTyping(void* handle, ID2D1RenderTarget* target,
                        const D2D1_RECT_F* frame, const NovaUIRect* chip,
                        const Input* input, ULONGLONG now, UINT* delay) noexcept {
  if (!handle || !target || !frame || !input || !delay)
    return FALSE;
  *delay = 0;
  auto& scene = static_cast<Player*>(handle)->stage;
  try {
    return !scene || scene->PaintTyping(target, *frame, chip, *input, now, *delay);
  } catch (...) {
    return FALSE;
  }
}

BOOL WINAPI PaintFocus(void* handle,
                       ID2D1RenderTarget* target,
                       const NovaUIRect* focus,
                       BOOL reduced,
                       UINT* next_ms) noexcept {
  if (!handle || !target || !next_ms)
    return FALSE;
  *next_ms = 0;
  auto& player = *static_cast<Player*>(handle);
  NovaFxFrame frame{};
  if (nova_fx_target(player.focus.spec.get()) == NOVA_FX_TARGET_CURRENT)
    focus = player.current.width > 0 ? &player.current : nullptr;
  if (!player.focus.spec ||
      !nova_fx_focus_sample(player.focus.spec.get(), &player.state,
                            &player.scene, focus, reduced, &frame))
    return TRUE;
  if (!player.focus.Draw(target, frame, 0))
    return FALSE;
  *next_ms = frame.next_ms;
  return TRUE;
}
}  // namespace
}  // namespace nova_motion

extern "C" __declspec(dllexport) const nova_motion::Api* WINAPI
NovaMotionGetApi(UINT version) noexcept {
  static constexpr nova_motion::Api api{nova_motion::Open, nova_motion::Close,
                                        nova_motion::Arrange,
                                        nova_motion::Paint};
  return version == nova_motion::kVersion ? &api : nullptr;
}

extern "C" __declspec(dllexport) const nova_motion::FocusApi* WINAPI
NovaMotionGetFocusApi(UINT version) noexcept {
  static constexpr nova_motion::FocusApi api{nova_motion::ResetFocus,
                                             nova_motion::PaintFocus};
  return version == nova_motion::kFocusVersion ? &api : nullptr;
}

extern "C" __declspec(dllexport) const nova_motion::TargetApi* WINAPI
NovaMotionGetTargetApi(UINT version) noexcept {
  static constexpr nova_motion::TargetApi api{nova_motion::SelectTargets};
  return version == nova_motion::kTargetVersion ? &api : nullptr;
}

extern "C" __declspec(dllexport) const nova_motion::StageApi* WINAPI
NovaMotionGetStageApi(UINT version) noexcept {
  static constexpr nova_motion::StageApi api{
      nova_motion::StageHeight, nova_motion::PaintStage, nova_motion::ResetStage};
  return version == nova_motion::kStageVersion ? &api : nullptr;
}

extern "C" __declspec(dllexport) const nova_motion::TypingApi* WINAPI
NovaMotionGetTypingApi(UINT version) noexcept {
  static constexpr nova_motion::TypingApi api{nova_motion::PaintTyping};
  return version == nova_motion::kTypingVersion ? &api : nullptr;
}
