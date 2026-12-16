#pragma once

// Brightness animation for lights (blinking, flickering, pulsing), and the
// shared clock lights animate against.
//
// A pattern maps time to a brightness level in [minLevel, 1]; the light
// multiplies its colours by it. Patterns are deterministic functions of
// (time, seed), so every object lit by a light in one frame sees the same
// level, and two lights with different seeds don't blink in step.

#include <cstdint>
#include <optional>
#include <string>

#include <system/Global.h>

namespace omega {
namespace render {

struct OMEGA_EXPORT LightAnimation {
  enum class Pattern {
    Steady,   // always 1
    Flicker,  // a failing tube: mostly on, with bursts of rapid drop-outs
    Strobe,   // on for a short flash every cycle
    Pulse,    // smooth rise and fall (alarm beacon)
    Dying,    // mostly dark, with bursts of sputtering light
  };

  Pattern pattern{Pattern::Steady};
  float rate{1.0f};      // cycles (or bursts) per second
  float minLevel{0.0f};  // brightness floor, 0..1
  std::uint32_t seed{0};

  // Brightness in [minLevel, 1] at `seconds`.
  float level(double seconds) const;

  static std::optional<Pattern> patternFromString(const std::string& name);
};

// The time lights animate against: advanced once per frame (Scene::process)
// rather than read from a wall clock, so every object drawn in one frame
// sees the same light levels.
OMEGA_EXPORT double lightClockSeconds();
OMEGA_EXPORT void advanceLightClock(double dt);

}  // namespace render
}  // namespace omega
