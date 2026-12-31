#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace nova_motion::stage {

inline float Rand(unsigned n) {
  n ^= n >> 16;
  n *= 0x7feb352du;
  n ^= n >> 15;
  n *= 0x846ca68bu;
  n ^= n >> 16;
  return (n & 65535u) / 65536.f;
}

// A group is worth one or two progress units. The entire plan, including
// the glyphs for unplayed groups, is fixed before the first frame.
struct NotePlan {
  enum Form : std::uint8_t { Quarter, Eighth, Sixteenth, OpenPair, SingleBeam, DoubleBeam, Count };
  struct Group {
    Form form;
    std::uint8_t start;
    bool pair() const { return form >= OpenPair; }
  };
  std::array<Group, 128> groups{};
  unsigned count = 0;

  void Build(unsigned units, float span, float height, unsigned seed) {
    count = 0;
    if (!units || units > groups.size()) return;
    // Draw the number of pairs, then sample their positions without
    // replacement. A tighter initial span favors more pairs.
    const float fraction = span < 1.5f * units * height ? .24f : .16f;
    unsigned pairs = (std::min)(units / 2, unsigned(units * (fraction + .14f * Rand(seed)) + .5f));
    count = units - pairs;
    unsigned from = 0;
    for (unsigned i = 0; i < count; ++i) {
      const bool pair = Rand(seed + 1 + i) * (count - i) < pairs;
      // Separate draws for grouping and appearance, independent of clock
      // ticks and of the actual text being entered.
      const unsigned kind = unsigned(Rand(seed + 257 + i) * 3);
      groups[i] = {Form((pair ? OpenPair : Quarter) + kind), std::uint8_t(from)};
      from += pair ? 2 : 1;
      if (pair) --pairs;
    }
  }
};

}  // namespace nova_motion::stage
