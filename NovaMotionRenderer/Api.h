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
}  // namespace nova_motion
