#define NETHOST_USE_AS_STATIC
#include <windows.h>
#include <filesystem>
#include <nethost.h>
#include <hostfxr.h>
#include <coreclr_delegates.h>

namespace {
// Only called on the plugin centre's STA thread. Paths refer to the shipped
// host component; market packages can supply neither filenames nor code.
component_entry_point_fn LoadEditor(const std::filesystem::path& dir) {
  wchar_t path[32768];
  size_t length = std::size(path);
  if (get_hostfxr_path(path, &length, nullptr) != 0)
    return nullptr;
  static HMODULE fx = nullptr;
  if (!fx)
    fx = LoadLibraryExW(path, nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!fx)
    return nullptr;
  auto init = reinterpret_cast<hostfxr_initialize_for_runtime_config_fn>(
      GetProcAddress(fx, "hostfxr_initialize_for_runtime_config"));
  auto get = reinterpret_cast<hostfxr_get_runtime_delegate_fn>(
      GetProcAddress(fx, "hostfxr_get_runtime_delegate"));
  auto close = reinterpret_cast<hostfxr_close_fn>(GetProcAddress(fx, "hostfxr_close"));
  if (!init || !get || !close)
    return nullptr;
  hostfxr_handle context = nullptr;
  if (init((dir / L"NovaSkinStudio.runtimeconfig.json").c_str(), nullptr,
           &context) < 0 || !context)
    return nullptr;
  void* delegate = nullptr;
  const int rc = get(context, hdt_load_assembly_and_get_function_pointer, &delegate);
  close(context);
  if (rc != 0 || !delegate)
    return nullptr;
  const auto load = reinterpret_cast<load_assembly_and_get_function_pointer_fn>(delegate);
  void* show = nullptr;
  if (load((dir / L"NovaSkinStudio.dll").c_str(), L"NovaSkinStudio.PluginHost, NovaSkinStudio",
           L"Show", nullptr, nullptr, &show) != 0)
    return nullptr;
  return reinterpret_cast<component_entry_point_fn>(show);
}
}  // namespace

extern "C" __declspec(dllexport) int WINAPI ShowStudio(
    HWND owner, const wchar_t* dir, const wchar_t* selected, const wchar_t* profiles) noexcept {
  try {
    static component_entry_point_fn show = nullptr;
    if (!show) show = LoadEditor(dir);
    if (!show)
      return -1;
    void* args[] = {owner, const_cast<wchar_t*>(selected), const_cast<wchar_t*>(profiles)};
    return show(args, sizeof(args));
  } catch (...) {
    return -1;
  }
}
