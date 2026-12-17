// Host-side tests for water_outcome.h.
// Run from this folder:
//   g++ -std=c++17 -Wall -Wextra -I.. water_outcome_test.cpp -o /tmp/water_outcome_test && /tmp/water_outcome_test
#include <cstdio>
#include <cstring>
#include "water_outcome.h"

static int failures = 0;

#define EXPECT_EQ(actual, expected)                                         \
  do {                                                                      \
    if ((actual) != (expected)) {                                           \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #actual);         \
      failures++;                                                           \
    }                                                                       \
  } while (0)

//                         acked  online pumpOn tank   elapsed
static void test_pump_running_means_started() {
  EXPECT_EQ(waterOutcome(true, true, true, true, 900), WATER_STARTED);
}

static void test_waits_for_the_node_to_react() {
  EXPECT_EQ(waterOutcome(true, true, false, true, 0), WATER_PENDING);
  EXPECT_EQ(waterOutcome(true, true, false, true, WATER_CONFIRM_TIMEOUT_MS - 1), WATER_PENDING);
}

static void test_pump_never_started_is_refused() {
  EXPECT_EQ(waterOutcome(true, true, false, true, WATER_CONFIRM_TIMEOUT_MS), WATER_REFUSED);
}

static void test_empty_tank_answers_immediately() {
  EXPECT_EQ(waterOutcome(true, true, false, false, 0), WATER_TANK_EMPTY);
}

static void test_offline_and_unacked() {
  EXPECT_EQ(waterOutcome(true, false, false, true, 0), WATER_NODE_OFFLINE);
  EXPECT_EQ(waterOutcome(false, true, false, true, 0), WATER_NOT_ACKED);
}

static void test_every_final_outcome_has_text() {
  const WaterOutcome finals[] = {WATER_STARTED, WATER_NODE_OFFLINE, WATER_NOT_ACKED,
                                 WATER_TANK_EMPTY, WATER_REFUSED};
  for (WaterOutcome o : finals) {
    EXPECT_EQ(std::strlen(waterOutcomeScreenText(o)) > 0, true);
    EXPECT_EQ(std::strlen(waterOutcomeScreenText(o)) <= 26, true);  // fits the screen line
    EXPECT_EQ(std::strlen(waterOutcomeTelegramText(o)) > 0, true);
  }
}

int main() {
  test_pump_running_means_started();
  test_waits_for_the_node_to_react();
  test_pump_never_started_is_refused();
  test_empty_tank_answers_immediately();
  test_offline_and_unacked();
  test_every_final_outcome_has_text();
  std::printf(failures ? "%d test(s) FAILED\n" : "All tests passed\n", failures);
  return failures ? 1 : 0;
}
