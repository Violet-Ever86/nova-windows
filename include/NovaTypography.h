#pragma once

#include <windows.h>
#include <array>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace nova_type {
// Optional, numeric-only plugin metadata. No layout extension means the
// original nova-ui geometry, including the automatic near-caret order.
struct Rows {
  int points = 0, gap = 6;
  bool fixed = false;
  int x = 0, y = 0, dx = 0;

  bool automatic() const { return !fixed && !points && gap == 6; }
};

inline Rows load(const std::filesystem::path& theme) {
  if (!theme.is_absolute() || theme.filename() != L"theme.yaml")
    return {};
  const auto file = theme.parent_path() / L"typography.yaml";
  const DWORD attr = GetFileAttributesW(file.c_str());
  if (attr == INVALID_FILE_ATTRIBUTES ||
      (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)))
    return {};
  std::array<char, 1025> buf{};
  std::ifstream in(file, std::ios::binary);
  in.read(buf.data(), buf.size());
  if (!in.eof() || in.bad() || in.gcount() > 1024)
    return {};
  std::string_view rest(buf.data(), size_t(in.gcount()));
  Rows rows;
  int version = 0, fixed = 0;
  struct Field {
    std::string_view key;
    int* value;
    int low, high;
    bool seen = false;
  } fields[] = {{"version", &version, 1, 1},
                {"pinyin_size", &rows.points, 0, 40},
                {"gap", &rows.gap, 0, 64},
                {"fixed", &fixed, 0, 1},
                {"x", &rows.x, 0, 512},
                {"y", &rows.y, 0, 512},
                {"candidate_dx", &rows.dx, -256, 256}};
  while (!rest.empty()) {
    auto line = rest.substr(0, rest.find('\n'));
    rest.remove_prefix(line.size());
    if (!rest.empty()) rest.remove_prefix(1);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.empty()) continue;
    auto colon = line.find(':');
    if (colon == line.npos) return {};
    auto key = line.substr(0, colon);
    auto value = line.substr(colon + 1);
    while (!value.empty() && value.front() == ' ') value.remove_prefix(1);
    bool known = false;
    for (auto& f : fields) {
      if (f.key != key) continue;
      const char* end = value.data() + value.size();
      auto parsed = std::from_chars(value.data(), end, *f.value);
      if (f.seen || parsed.ec != std::errc{} || parsed.ptr != end ||
          *f.value < f.low || *f.value > f.high)
        return {};
      f.seen = known = true;
      break;
    }
    if (!known) return {};
  }
  if (!version || (rows.points && rows.points < 8) || rows.x + rows.dx < 0)
    return {};
  rows.fixed = fixed != 0;
  return rows;
}
}  // namespace nova_type
