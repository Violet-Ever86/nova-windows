#pragma once
#include <cstdint>

namespace weasel {
// Policy only. No timer is needed while painting, and no repeating frame
// callbacks while hidden. Focus transitions never extend a pending expiry.
class SkinRetention {
 public:
  using Tick = std::uint64_t;
  static constexpr Tick kDeviceGrace = 30000;
  static constexpr Tick kIdleGrace = 300000;
  enum class Step { Wait, TrimDevice, Hibernate };

  void End() { idle_ = trim_ = 0; trimmed_ = false; }
  void Start(Tick now, bool focused) {
    if (!idle_)
      idle_ = now + kIdleGrace;
    if (focused) {
      trim_ = 0;
      trimmed_ = false;
    } else if (!trim_ && !trimmed_) {
      trim_ = now + kDeviceGrace;
    }
  }
  Step Poll(Tick now, bool low_memory) {
    if (low_memory || (idle_ && now >= idle_))
      return Step::Hibernate;
    if (trim_ && now >= trim_) {
      trim_ = 0;
      trimmed_ = true;
      return Step::TrimDevice;
    }
    return Step::Wait;
  }
  Tick Next() const { return trim_ && trim_ < idle_ ? trim_ : idle_; }
  bool Trimmed() const { return trimmed_; }

 private:
  Tick idle_ = 0, trim_ = 0;
  bool trimmed_ = false;
};
}  // namespace weasel
