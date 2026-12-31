#pragma once
#include "../NovaSkinRenderer/Api.h"

// Resolve NovaSkinGetAssetsApi and NovaMotionGetAssetsApi with kVersion.
// Fall back to the original motion open when either extension is absent.
// No callback, DLL or skin handle is retained by the motion player.
namespace nova_assets {
struct MotionApi {
  void*(WINAPI* open)(const wchar_t* theme_path, void* skin, const SkinApi* assets);
};
using GetMotionApi = const MotionApi*(WINAPI*)(UINT);

struct Source {
  void* skin = nullptr;
  const SkinApi* assets = nullptr;
  Block* Find(const char* digest) const {
    return skin && assets && assets->lookup ? assets->lookup(skin, digest) : nullptr;
  }
  bool HasSize(UINT width, UINT height) const {
    return skin && assets && assets->has_size && assets->has_size(skin, width, height);
  }
};
}  // namespace nova_assets
