#pragma once

#include "../NovaSkinRenderer/Api.h"

// A separate optional component, independently versioned from the static
// renderer. Only the installed module is executable. No plugin code, input
// strings, hit data or window handles are passed through this interface.
namespace nova_motion {
inline constexpr UINT kVersion = 1;
struct Clock {
  ULONGLONG elapsed_ms;
  ULONGLONG quiet_ms;
  float card_radius;
};
struct Api {
  void*(WINAPI* open)(const wchar_t* theme_path);
  void(WINAPI* close)(void* handle);
  BOOL(WINAPI* arrange)
  (void* handle, const NovaUIRegions* regions, nova_skin::Insets* extra);
  // The caller owns BeginDraw/EndDraw. Zero next_ms stops the one-shot timer.
  BOOL(WINAPI* paint)
  (void* handle, ID2D1RenderTarget* target, const Clock* clock, UINT* next_ms);
};
using GetApi = const Api*(WINAPI*)(UINT version);

// Optional extension, queried separately. Older modules keep playing the
// background. The only new layout input is the selected box, never its text.
inline constexpr UINT kFocusVersion = 1;
struct FocusApi {
  void(WINAPI* reset)(void* handle);
  BOOL(WINAPI* paint)
  (void* handle,
   ID2D1RenderTarget* target,
   const NovaUIRect* focus,
   BOOL reduced,
   UINT* next_ms);
};
using GetFocusApi = const FocusApi*(WINAPI*)(UINT version);

// Called after arrange. The DLL copies geometry only. TRUE asks the host
// to paint motion over the candidate backgrounds and before highlights,
// with the candidate radius in Clock. Older hosts skip targeted tracks.
inline constexpr UINT kTargetVersion = 1;
struct TargetApi {
  BOOL(WINAPI* select)
  (void* handle, const NovaUIRegions* regions, const NovaUIRect* current);
};
using GetTargetApi = const TargetApi*(WINAPI*)(UINT version);

// v2-pre. Optional extension, leaves every existing v1 entry point intact.
// The host can coalesce snapshots. An unchanged sequence is a repaint, not
// another input. Timestamps use the same monotonic clock as the paint pass.
inline constexpr UINT kStageVersion = 1;
struct Input {
  ULONGLONG session;
  ULONGLONG first_ms;
  ULONGLONG last_ms;
  UINT sequence;
};
struct StageApi {
  // Zero means the package has no usable stage. Only the top inset is owned
  // by this overlay. Returning FALSE paints the entire static foreground.
  UINT(WINAPI* height)(void* handle);
  BOOL(WINAPI* paint)(void* handle, ID2D1RenderTarget* target,
                     const D2D1_RECT_F* frame, const Input* input,
                     ULONGLONG now, UINT* next_ms);
  void(WINAPI* reset)(void* handle);
};
using GetStageApi = const StageApi*(WINAPI*)(UINT version);

// Optional typing attachment. Coordinates share the layout's logical space.
// Only geometry and the existing session clock cross this boundary. A null
// chip consumes the event without attaching it to a later selection.
inline constexpr UINT kTypingVersion = 1;
struct TypingApi {
  BOOL(WINAPI* paint)(void* handle, ID2D1RenderTarget* target,
                      const D2D1_RECT_F* frame, const NovaUIRect* chip,
                      const Input* input, ULONGLONG now, UINT* next_ms);
};
using GetTypingApi = const TypingApi*(WINAPI*)(UINT version);

// Optional, independently versioned. All callbacks run on the rendering
// thread. open() still prepares CPU assets on a worker. Suspend before
// clearing input, resume before the first visible paint. The host excludes
// time spent hidden from Clock::elapsed_ms, and resets quiet_ms on input.
// trim() only evicts device resources. prepare_device() is optional warm-up;
// paint also binds lazily. Neither operation advances playback.
inline constexpr UINT kLifecycleVersion = 1;
struct LifecycleApi {
  void(WINAPI* suspend)(void* handle, ULONGLONG now);
  void(WINAPI* resume)(void* handle, ULONGLONG now);
  void(WINAPI* trim)(void* handle);
  BOOL(WINAPI* prepare_device)(void* handle, ID2D1RenderTarget* target);
};
using GetLifecycleApi = const LifecycleApi*(WINAPI*)(UINT version);

// Opaque in-memory snapshot for one revision of the same skin. Save while
// suspended. Restore before resume. Never serialize or reuse across themes.
inline constexpr UINT kCheckpointVersion = 1;
struct alignas(8) Checkpoint { BYTE bytes[4096]; };
struct CheckpointApi {
  BOOL(WINAPI* save)(void* handle, Checkpoint* snapshot);
  BOOL(WINAPI* restore)(void* handle, const Checkpoint* snapshot);
};
using GetCheckpointApi = const CheckpointApi*(WINAPI*)(UINT version);
}  // namespace nova_motion
