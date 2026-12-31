#pragma once
#include <atomic>
#include <filesystem>
namespace nova_theme {
inline std::atomic<unsigned> loads{0};
inline std::filesystem::path component;
inline std::filesystem::path renderer_path() {
  ++loads;
  return component;
}
}
