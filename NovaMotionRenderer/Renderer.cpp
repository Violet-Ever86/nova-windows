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
  unsigned lifetimes = 0;

  bool Read(IWICImagingFactory* factory,
            const fs::path& path,
            const std::string& digest,
            nova_assets::Source source,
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
    if (!parsed)
      return false;
    lifetimes = RegisterAtlas(info.anchor, std::string_view(bytes.data(), info.png_offset));
    if (!lifetimes || (info.anchor >= NOVA_FX_STAMP) != focus)
      return false;
    bytes.erase(0, info.png_offset);
    size_t budget = NOVA_FX_MAX_PIXELS;
    // The manifest authenticates the whole .novafx. Match only the embedded
    // PNG against the verified static content.
    auto* shared = source.HasSize(info.png_width, info.png_height)
                       ? source.Find(np::sha256(bytes).c_str()) : nullptr;
    if (!nova_bitmap::Decode(factory, bytes, image, NOVA_FX_MAX_EDGE, budget, shared) ||
        image.width != UINT(info.png_width) ||
        image.height != UINT(info.png_height))
      return false;
    background = info.anchor == NOVA_FX_BACKGROUND;
    spec = std::move(parsed);
    return true;
  }

  void Trim() {
    brush.Reset();
    bitmap.Reset();
    target.Reset();
  }
  bool Prepare(ID2D1RenderTarget* rt) {
    if (!spec) return true;
    if (rt != target.Get()) {
      Trim();
      const auto props = D2D1::BitmapProperties(
          D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                            D2D1_ALPHA_MODE_PREMULTIPLIED),
          96, 96);
      if (FAILED(rt->CreateBitmap(D2D1::SizeU(image.width, image.height),
                                  image.data(), image.width * 4, props,
                                  &bitmap)))
        return false;
      target = rt;
    }
    return true;
  }
  bool Draw(ID2D1RenderTarget* rt, const NovaFxFrame& frame, float radius,
            const NovaUIRect* panel = nullptr) {
    if (!Prepare(rt)) return false;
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
  bool managed = false, suspended = false, first_frame = false;
  ULONGLONG session_start = 0;
};

void* WINAPI OpenShared(const wchar_t* path, void* skin,
                        const nova_assets::SkinApi* assets) noexcept {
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
    const nova_assets::Source source{skin, assets};
    player->motion.Read(factory.Get(), dir / L"motion.novafx",
                        hashes["motion.novafx"], source);
    player->focus.Read(factory.Get(), dir / L"focus.novafx",
                       hashes["focus.novafx"], source, true);
    player->stage = stage::Scene::Open(factory.Get(), dir, hashes, source);
    if (player->motion.spec || player->focus.spec || player->stage)
      return player.release();
  } catch (...) {
    // Never throw across the host boundary.
  }
  return nullptr;
}

void* WINAPI Open(const wchar_t* path) noexcept {
  return OpenShared(path, nullptr, nullptr);
}

void WINAPI Close(void* handle) noexcept {
  delete static_cast<Player*>(handle);
}

void WINAPI Suspend(void* handle, ULONGLONG) noexcept {
  auto* player = static_cast<Player*>(handle);
  if (!player || player->suspended) return;
  player->suspended = true;
  player->state = {};
  player->current = player->motion_area = {};
  player->scene = {};
  player->session_start = 0;
  if (player->stage) player->stage->Suspend();
}
void WINAPI Resume(void* handle, ULONGLONG now) noexcept {
  auto* player = static_cast<Player*>(handle);
  if (!player) return;
  if (!player->managed || player->suspended) player->first_frame = true;
  player->managed = true;
  player->suspended = false;
  if (player->stage) player->stage->Resume(now);
}
void WINAPI Trim(void* handle) noexcept {
  auto* player = static_cast<Player*>(handle);
  if (!player) return;
  player->motion.Trim();
  player->focus.Trim();
  if (player->stage) player->stage->Trim();
}
BOOL WINAPI PrepareDevice(void* handle, ID2D1RenderTarget* target) noexcept {
  auto* p = static_cast<Player*>(handle);
  return p && target && p->motion.Prepare(target) && p->focus.Prepare(target) &&
         (!p->stage || p->stage->Prepare(target));
}
BOOL WINAPI Save(void* handle, Checkpoint* out) noexcept {
  auto* p = static_cast<Player*>(handle);
  return p && p->suspended && p->stage && out && p->stage->Save(*out);
}
BOOL WINAPI Restore(void* handle, const Checkpoint* in) noexcept {
  auto* p = static_cast<Player*>(handle);
  if (!p || !p->stage || !in || !p->stage->Restore(*in)) return FALSE;
  Suspend(handle, 0);
  return TRUE;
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
  *next_ms = 0;
  // Reduced-motion hosts can still request the resting atlas pose after a
  // hidden interval. Never advance a suspended player's clock or schedule it.
  if (player.suspended && (clock->elapsed_ms || clock->quiet_ms)) return TRUE;
  if (!player.suspended && (player.first_frame || player.session_start > clock->elapsed_ms)) {
    player.session_start = clock->elapsed_ms;
    player.first_frame = false;
  }
  // Focus travel and finite tracks restart each session. Looping tracks
  // sample the host's accumulated visible time, including prior sessions.
  player.scene.elapsed_ms = player.suspended ? 0 : clock->elapsed_ms - player.session_start;
  player.scene.quiet_ms = clock->quiet_ms;
  if (!player.motion.spec || player.motion_area.width <= 0 ||
      player.motion_area.height <= 0)
    return TRUE;
  // Only the background is cropped. Focus travel still uses the full panel.
  auto scene = player.scene;
  if (player.motion.lifetimes & Environment) scene.elapsed_ms = clock->elapsed_ms;
  scene.panel = player.motion_area;
  NovaFxFrame frame{};
  if (!nova_fx_sample_layout(player.motion.spec.get(), &scene,
                             player.upward, &frame) ||
      !player.motion.Draw(target, frame, clock->card_radius, &scene.panel))
    return FALSE;
  if (!player.suspended) *next_ms = frame.next_ms;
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
  if (static_cast<Player*>(handle)->suspended) return TRUE;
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
  if (static_cast<Player*>(handle)->suspended) return TRUE;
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
  if (player.suspended && !reduced) return TRUE;
  NovaFxFrame frame{};
  if (nova_fx_target(player.focus.spec.get()) == NOVA_FX_TARGET_CURRENT)
    focus = player.current.width > 0 ? &player.current : nullptr;
  NovaFxFocus resting{};
  if (!player.focus.spec ||
      !nova_fx_focus_sample(player.focus.spec.get(), reduced ? &resting : &player.state,
                            &player.scene, focus, reduced, &frame))
    return TRUE;
  if (!player.focus.Draw(target, frame, 0))
    return FALSE;
  if (!reduced) *next_ms = frame.next_ms;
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

extern "C" __declspec(dllexport) const nova_motion::LifecycleApi* WINAPI
NovaMotionGetLifecycleApi(UINT version) noexcept {
  static constexpr nova_motion::LifecycleApi api{
      nova_motion::Suspend, nova_motion::Resume, nova_motion::Trim, nova_motion::PrepareDevice};
  return version == nova_motion::kLifecycleVersion ? &api : nullptr;
}

extern "C" __declspec(dllexport) const nova_motion::CheckpointApi* WINAPI
NovaMotionGetCheckpointApi(UINT version) noexcept {
  static constexpr nova_motion::CheckpointApi api{nova_motion::Save, nova_motion::Restore};
  return version == nova_motion::kCheckpointVersion ? &api : nullptr;
}

extern "C" __declspec(dllexport) const nova_assets::MotionApi* WINAPI
NovaMotionGetAssetsApi(UINT version) noexcept {
  static constexpr nova_assets::MotionApi api{nova_motion::OpenShared};
  return version == nova_assets::kVersion ? &api : nullptr;
}
