#pragma once
// Test-only replacement for the machine installation lookup. This directory
// is on the compiler search path only for SkinHostTest.exe.
#include <filesystem>
namespace nova_theme {
inline std::filesystem::path component;
inline unsigned lookups = 0;
inline std::filesystem::path renderer_path() {
  ++lookups;
  return component;
}
}  // namespace nova_theme
