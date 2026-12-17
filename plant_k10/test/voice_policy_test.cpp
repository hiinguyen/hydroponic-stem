// Host-side tests for voice_policy.h.
// Run from this folder:
//   g++ -std=c++17 -Wall -Wextra -I.. -I../../libraries/PlantProtocol/src -I../../libraries/ArduinoJson/src voice_policy_test.cpp -o /tmp/voice_policy_test && /tmp/voice_policy_test
#include <cstdio>
#include "voice_policy.h"

static int failures = 0;

#define EXPECT_EQ(actual, expected)                                         \
  do {                                                                      \
    if ((actual) != (expected)) {                                           \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #actual);         \
      failures++;                                                           \
    }                                                                       \
  } while (0)

const unsigned long SEC = 1000;
const unsigned long MIN = 60 * SEC;

// Feeds the same situation every second from `from` to `to` (inclusive) and
// returns the first spoken situation, or SIT_COUNT if silent throughout.
static Situation feed(VoicePolicy &p, Situation s, unsigned long from, unsigned long to) {
  Situation said = SIT_COUNT;
  for (unsigned long t = from; t <= to; t += SEC) {
    Situation r = voiceDecide(p, s, t);
    if (said == SIT_COUNT) said = r;
  }
  return said;
}

static void test_silent_during_warmup_then_reports_state() {
  VoicePolicy p;
  EXPECT_EQ(feed(p, SIT_HAPPY, 0, VOICE_WARMUP_MS - SEC), SIT_COUNT);
  EXPECT_EQ(voiceDecide(p, SIT_HAPPY, VOICE_WARMUP_MS), SIT_HAPPY);
}

static void test_flapping_reading_is_not_spoken() {
  VoicePolicy p;
  feed(p, SIT_HAPPY, 0, 15 * SEC);
  unsigned long t = 60 * SEC;
  for (int i = 0; i < 10; i++, t += 2 * SEC) {  // hot/happy alternating every 2 s
    EXPECT_EQ(voiceDecide(p, i % 2 ? SIT_HOT : SIT_HAPPY, t), SIT_COUNT);
  }
}

static void test_steady_new_problem_is_spoken_once() {
  VoicePolicy p;
  feed(p, SIT_HAPPY, 0, 15 * SEC);
  EXPECT_EQ(feed(p, SIT_HOT, 60 * SEC, 66 * SEC), SIT_HOT);
  EXPECT_EQ(feed(p, SIT_HOT, 67 * SEC, 20 * MIN), SIT_COUNT);
}

static void test_unresolved_problem_is_reminded() {
  VoicePolicy p;
  feed(p, SIT_HAPPY, 0, 15 * SEC);
  feed(p, SIT_TANK_EMPTY, 60 * SEC, 70 * SEC);
  unsigned long spokeAt = p.lastSpokeAt;
  EXPECT_EQ(voiceDecide(p, SIT_TANK_EMPTY, spokeAt + VOICE_REMIND_MS - SEC), SIT_COUNT);
  EXPECT_EQ(voiceDecide(p, SIT_TANK_EMPTY, spokeAt + VOICE_REMIND_MS), SIT_TANK_EMPTY);
}

static void test_happy_is_never_reminded() {
  VoicePolicy p;
  feed(p, SIT_HAPPY, 0, 15 * SEC);
  EXPECT_EQ(feed(p, SIT_HAPPY, 16 * SEC, 3 * VOICE_REMIND_MS), SIT_COUNT);
}

static void test_recovery_thanks_the_user() {
  VoicePolicy p;
  feed(p, SIT_HOT, 0, 15 * SEC);  // spoke HOT at warm-up end
  EXPECT_EQ(feed(p, SIT_HAPPY, 11 * MIN, 12 * MIN), SIT_HAPPY);
}

static void test_watering_is_spoken_immediately() {
  VoicePolicy p;
  feed(p, SIT_HAPPY, 0, 15 * SEC);
  EXPECT_EQ(voiceDecide(p, SIT_WATERING, 60 * SEC), SIT_WATERING);
}

static void test_auto_water_cycle_does_not_loop_the_voice() {
  VoicePolicy p;
  feed(p, SIT_HAPPY, 0, 15 * SEC);
  int spoken = 0;
  unsigned long t = 60 * SEC;
  // Six cycles of: 60 s thirsty (soaking), then 5 s watering.
  for (int cycle = 0; cycle < 6; cycle++) {
    for (int i = 0; i < 60; i++, t += SEC) spoken += voiceDecide(p, SIT_THIRSTY, t) != SIT_COUNT;
    for (int i = 0; i < 5; i++, t += SEC) spoken += voiceDecide(p, SIT_WATERING, t) != SIT_COUNT;
  }
  EXPECT_EQ(spoken, 2);  // "thirsty" once, "watering" once in ~6.5 minutes
}

static void test_minimum_gap_between_lines() {
  VoicePolicy p;
  feed(p, SIT_HAPPY, 0, 15 * SEC);
  EXPECT_EQ(voiceDecide(p, SIT_WATERING, 16 * SEC), SIT_COUNT);  // only 6 s after "happy"
}

static void test_out_of_range_situation_is_ignored() {
  VoicePolicy p;
  EXPECT_EQ(voiceDecide(p, SIT_COUNT, 60 * SEC), SIT_COUNT);
}

int main() {
  test_silent_during_warmup_then_reports_state();
  test_flapping_reading_is_not_spoken();
  test_steady_new_problem_is_spoken_once();
  test_unresolved_problem_is_reminded();
  test_happy_is_never_reminded();
  test_recovery_thanks_the_user();
  test_watering_is_spoken_immediately();
  test_auto_water_cycle_does_not_loop_the_voice();
  test_minimum_gap_between_lines();
  test_out_of_range_situation_is_ignored();
  std::printf(failures ? "%d test(s) FAILED\n" : "All tests passed\n", failures);
  return failures ? 1 : 0;
}
