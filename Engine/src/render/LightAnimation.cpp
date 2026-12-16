#include <render/LightAnimation.h>

#include <algorithm>
#include <cmath>

namespace omega {
namespace render {

namespace {

constexpr double kTwoPi = 6.283185307179586;

// Integer hash to [0, 1): stable across platforms, so a seed gives the same
// blink sequence everywhere.
float hash01(std::int64_t slot, std::uint32_t seed) {
  std::uint64_t x = static_cast<std::uint64_t>(slot) * 0x9E3779B97F4A7C15ull;
  x ^= static_cast<std::uint64_t>(seed) * 0xBF58476D1CE4E5B9ull;
  x ^= x >> 31;
  x *= 0x94D049BB133111EBull;
  x ^= x >> 29;
  return static_cast<float>((x >> 40) & 0xFFFFFF) / 16777216.0f;
}

double lightClock = 0.0;

}  // namespace

float LightAnimation::level(double seconds) const {
  const float lo = std::clamp(minLevel, 0.0f, 1.0f);
  const double r = std::max(0.01f, rate);
  // Offset each light by its seed so lights sharing a pattern don't sync.
  const double t = seconds + static_cast<double>(hash01(-1, seed)) * 17.0;
  auto mix = [lo](float on) { return lo + (1.0f - lo) * on; };

  switch (pattern) {
    case Pattern::Steady:
      return 1.0f;

    case Pattern::Pulse: {
      const double s = 0.5 + 0.5 * std::sin(kTwoPi * r * t);
      return mix(static_cast<float>(s * s));
    }

    case Pattern::Strobe: {
      const double phase = r * t - std::floor(r * t);
      return phase < 0.18 ? 1.0f : lo;
    }

    case Pattern::Flicker: {
      // Trouble comes in bursts of 1 / rate seconds; inside one, the tube
      // drops out on random 1/16 s slots. Outside, a faint hum.
      const auto burst = static_cast<std::int64_t>(std::floor(r * t));
      const bool trouble = hash01(burst, seed) < 0.4f;
      const auto slot = static_cast<std::int64_t>(std::floor(t * 16.0));
      if (trouble) return hash01(slot, seed + 1) < 0.45f ? lo : 1.0f;
      return 0.93f + 0.07f * hash01(slot, seed + 2);
    }

    case Pattern::Dying: {
      const auto burst = static_cast<std::int64_t>(std::floor(r * t));
      const bool sputter = hash01(burst, seed) < 0.55f;
      const auto slot = static_cast<std::int64_t>(std::floor(t * 14.0));
      const float roll = hash01(slot, seed + 3);
      if ((sputter && roll < 0.55f) || roll < 0.04f) {  // bursts, or a spark
        return mix(0.6f + 0.4f * hash01(slot, seed + 4));
      }
      return lo;
    }
  }
  return 1.0f;
}

std::optional<LightAnimation::Pattern> LightAnimation::patternFromString(
    const std::string& name) {
  if (name == "steady") return Pattern::Steady;
  if (name == "flicker") return Pattern::Flicker;
  if (name == "strobe") return Pattern::Strobe;
  if (name == "pulse") return Pattern::Pulse;
  if (name == "dying") return Pattern::Dying;
  return std::nullopt;
}

double lightClockSeconds() { return lightClock; }

void advanceLightClock(double dt) {
  if (dt > 0.0) lightClock += dt;
}

}  // namespace render
}  // namespace omega
