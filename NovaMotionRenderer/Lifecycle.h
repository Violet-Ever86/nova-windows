#pragma once
#include <nova_fx.h>
#include <nova_stage.h>
#include <string_view>

namespace nova_motion {

// An effect can own several kinds of state. The cacheable recipe (Asset)
// and draw-call scratch (Frame) never contain per-composition progress.
// Session data is cleared at hide. Only Environment playback can resume.
enum Lifetime : unsigned { Asset = 1, Environment = 2, Session = 4, Frame = 8 };
enum class Effect {
  Unknown, Image, Blink, Gather, Wave, Pulse, Halo, Meter, Emit, Sparkle, Ripple, Wake
};
struct Registration {
  Effect effect{};
  unsigned lifetimes = 0;
  bool Uses(Lifetime kind) const { return (lifetimes & kind) != 0; }
};

// Resolve once after validation. No extra skin fields, executable hooks, or
// assumptions about image names. Future, unregistered effects fail closed.
inline Registration RegisterStage(const nova_stage::Op& op) {
  static constexpr struct {
    std::string_view name;
    Effect effect;
    unsigned lifetimes;
  } rules[] = {
      {"image",   Effect::Image,   Asset | Frame},
      {"blink",   Effect::Blink,   Asset | Environment | Frame},
      {"gather",  Effect::Gather,  Asset | Session | Frame},
      {"wave",    Effect::Wave,    Asset | Environment | Session | Frame},
      {"pulse",   Effect::Pulse,   Asset | Session | Frame},
      {"halo",    Effect::Halo,    Asset | Environment | Session | Frame},
      {"meter",   Effect::Meter,   Asset | Session | Frame},
      {"emit",    Effect::Emit,    Asset | Environment | Session | Frame},
      {"sparkle", Effect::Sparkle, Asset | Environment | Frame},
      {"ripple",  Effect::Ripple,  Asset | Environment | Frame},
      {"wake",    Effect::Wake,    Asset | Session | Frame},
  };
  for (const auto& r : rules) {
    if (r.name != op.name) continue;
    unsigned flags = r.lifetimes;
    if ((r.effect == Effect::Wave && op.args.size() == 5) ||
        (r.effect == Effect::Emit && op.args.size() == 7 && !op.args[4]))
      flags &= ~Session;
    return {r.effect, flags};
  }
  return {};
}

inline unsigned RegisterAtlas(int anchor, std::string_view header) {
  // NovaFxInfo v1 does not expose repeat count. Inspect the already parsed,
  // authenticated numeric field, excluding the binary payload.
  constexpr std::string_view key = "\nplays=";
  const auto i = header.find(key);
  bool finite = false;
  if (i != header.npos) {
    header.remove_prefix(i + key.size());
    finite = header.substr(0, header.find('\n')).find_first_not_of('0') != header.npos;
  }
  switch (anchor) {
    case NOVA_FX_BACKGROUND:
    case NOVA_FX_LEFT:
    case NOVA_FX_RIGHT:
      return Asset | (finite ? Session : Environment) | Frame;
    case NOVA_FX_STAMP:
    case NOVA_FX_GLIDE:
    case NOVA_FX_FLIGHT:
      return Asset | Session | Frame;
    default:
      return 0;
  }
}
}  // namespace nova_motion
