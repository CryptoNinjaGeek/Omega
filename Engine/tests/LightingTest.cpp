// LightingTest — blinking-light patterns and choosing which point lights
// light an object. Both are pure functions; no GL context needed.

#include <gtest/gtest.h>

#include <render/LightAnimation.h>
#include <render/LightSelection.h>

#include <algorithm>
#include <vector>

using omega::render::LightAnimation;
using omega::render::LightCandidate;
using omega::render::selectNearestLights;

namespace {

// Sample a pattern over `seconds` at 240 Hz.
std::vector<float> sample(const LightAnimation& a, double seconds) {
  std::vector<float> out;
  for (int i = 0; i < static_cast<int>(seconds * 240); ++i) {
    out.push_back(a.level(i / 240.0));
  }
  return out;
}

}  // namespace

TEST(LightAnimationTest, SteadyIsAlwaysFull) {
  LightAnimation a;
  for (float v : sample(a, 5.0)) EXPECT_FLOAT_EQ(v, 1.0f);
}

TEST(LightAnimationTest, EveryPatternStaysBetweenFloorAndFull) {
  for (auto p : {LightAnimation::Pattern::Flicker, LightAnimation::Pattern::Strobe,
                 LightAnimation::Pattern::Pulse, LightAnimation::Pattern::Dying}) {
    LightAnimation a{p, 1.5f, 0.2f, 7};
    for (float v : sample(a, 20.0)) {
      EXPECT_GE(v, 0.2f - 1e-5f);
      EXPECT_LE(v, 1.0f + 1e-5f);
    }
  }
}

TEST(LightAnimationTest, BlinkingPatternsActuallyBlink) {
  // Over 20 s each animated pattern reaches (near) both its floor and full.
  for (auto p : {LightAnimation::Pattern::Flicker, LightAnimation::Pattern::Strobe,
                 LightAnimation::Pattern::Pulse, LightAnimation::Pattern::Dying}) {
    LightAnimation a{p, 1.0f, 0.0f, 3};
    const auto s = sample(a, 20.0);
    EXPECT_LT(*std::min_element(s.begin(), s.end()), 0.05f)
        << "pattern " << static_cast<int>(p);
    EXPECT_GT(*std::max_element(s.begin(), s.end()), 0.9f)
        << "pattern " << static_cast<int>(p);
  }
}

TEST(LightAnimationTest, SameSeedSameSequenceDifferentSeedDiffers) {
  LightAnimation a{LightAnimation::Pattern::Flicker, 1.0f, 0.0f, 11};
  LightAnimation b = a;
  LightAnimation c = a;
  c.seed = 12;
  EXPECT_EQ(sample(a, 10.0), sample(b, 10.0));
  EXPECT_NE(sample(a, 10.0), sample(c, 10.0));
}

TEST(LightAnimationTest, ParsesPatternNames) {
  EXPECT_EQ(LightAnimation::patternFromString("dying"),
            LightAnimation::Pattern::Dying);
  EXPECT_EQ(LightAnimation::patternFromString("pulse"),
            LightAnimation::Pattern::Pulse);
  EXPECT_FALSE(LightAnimation::patternFromString("disco").has_value());
}

TEST(LightSelectionTest, PicksNearestFirstUpToTheLimit) {
  const std::vector<LightCandidate> lights = {
      {{10, 0, 0}, 0.0f}, {{1, 0, 0}, 0.0f}, {{5, 0, 0}, 0.0f},
      {{3, 0, 0}, 0.0f}};
  const auto chosen = selectNearestLights(lights, {0, 0, 0}, 0.0f, 3);
  ASSERT_EQ(chosen.size(), 3u);
  EXPECT_EQ(chosen[0], 1u);
  EXPECT_EQ(chosen[1], 3u);
  EXPECT_EQ(chosen[2], 2u);
}

TEST(LightSelectionTest, SkipsLightsOutOfRangeOfTheWholeObject) {
  const std::vector<LightCandidate> lights = {
      {{6, 0, 0}, 4.0f},   // 6 away, reaches 4: misses a point object ...
      {{20, 0, 0}, 0.0f},  // unlimited range: always eligible
  };
  auto chosen = selectNearestLights(lights, {0, 0, 0}, 0.0f, 8);
  ASSERT_EQ(chosen.size(), 1u);
  EXPECT_EQ(chosen[0], 1u);
  // ... but reaches an object whose bounding sphere comes within 4.
  chosen = selectNearestLights(lights, {0, 0, 0}, 2.5f, 8);
  ASSERT_EQ(chosen.size(), 2u);
  EXPECT_EQ(chosen[0], 0u);
}
