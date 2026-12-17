// Host-side tests for water_quality.h.
// Run from this folder:
//   g++ -std=c++17 -Wall -Wextra -I.. -I../../libraries/PlantProtocol/src -I../../libraries/ArduinoJson/src water_quality_test.cpp -o /tmp/water_quality_test && /tmp/water_quality_test
#include <cstdio>
#include <cstring>
#include "water_quality.h"

static int failures = 0;

#define EXPECT_TRUE(cond)                                                \
  do {                                                                   \
    if (!(cond)) {                                                       \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
      failures++;                                                        \
    }                                                                    \
  } while (0)

static const PlantProfile P = defaultProfile();  // pH 5.5-7.5
const unsigned long SEC = 1000, MIN = 60 * SEC, HOUR = 60 * MIN;

static PlantReadings water(float ph, uint16_t turbidityMv) {
  PlantReadings r = {};
  r.nodeOnline = true;
  r.ph = ph;
  r.turbidityMv = turbidityMv;
  return r;
}

static void test_assessment() {
  EXPECT_TRUE(assessWater(water(6.5f, 2500), P) == 0);
  EXPECT_TRUE(assessWater(water(5.0f, 2500), P) == WATER_ISSUE_PH_LOW);
  EXPECT_TRUE(assessWater(water(8.0f, 2500), P) == WATER_ISSUE_PH_HIGH);
  EXPECT_TRUE(assessWater(water(6.5f, 1500), P) == WATER_ISSUE_CLOUDY);
  EXPECT_TRUE(assessWater(water(6.5f, 800), P) == WATER_ISSUE_DIRTY);
  EXPECT_TRUE(assessWater(water(4.0f, 800), P) == (WATER_ISSUE_PH_LOW | WATER_ISSUE_DIRTY));
  EXPECT_TRUE(assessWater(water(6.5f, 0), P) == WATER_ISSUE_TURBIDITY_SENSOR);   // no signal != dirty
  EXPECT_TRUE(assessWater(water(6.5f, 99), P) == WATER_ISSUE_TURBIDITY_SENSOR);
  EXPECT_TRUE(assessWater(water(6.5f, 100), P) == WATER_ISSUE_DIRTY);
}

static void test_ph_range_follows_the_plant() {
  PlantProfile blueberry = defaultProfile();
  blueberry.phMin = 4.5f;
  blueberry.phMax = 5.5f;
  EXPECT_TRUE(assessWater(water(5.0f, 2500), blueberry) == 0);
  EXPECT_TRUE(assessWater(water(6.5f, 2500), blueberry) == WATER_ISSUE_PH_HIGH);
}

static void test_report_lists_each_remedy() {
  char buf[2048];
  buildWaterReport(water(4.8f, 900), P, buf, sizeof(buf));
  EXPECT_TRUE(std::strstr(buf, "Nước trong bể CHƯA phù hợp"));
  EXPECT_TRUE(std::strstr(buf, "pH: 4.8 (cây cần 5.5-7.5)"));
  EXPECT_TRUE(std::strstr(buf, "Nước bẩn: thay toàn bộ nước"));
  EXPECT_TRUE(std::strstr(buf, "Nước hơi chua"));
  EXPECT_TRUE(std::strstr(buf, "giấy quỳ"));
  EXPECT_TRUE(!std::strstr(buf, "hơi kiềm"));
  EXPECT_TRUE(std::strlen(buf) < 1200);  // fits the Telegram outbox

  buildWaterReport(water(6.5f, 2500), P, buf, sizeof(buf));
  EXPECT_TRUE(std::strstr(buf, "Nước trong bể phù hợp"));
  EXPECT_TRUE(!std::strstr(buf, "Cách xử lý"));

  buildWaterReport(water(6.5f, 0), P, buf, sizeof(buf));
  EXPECT_TRUE(std::strstr(buf, "Chưa đánh giá đầy đủ"));
  EXPECT_TRUE(std::strstr(buf, "gạt công tắc D/A sang A"));
  EXPECT_TRUE(!std::strstr(buf, "Nước bẩn"));
}

static void test_problem_must_be_steady_before_notifying() {
  WaterMonitor m;
  EXPECT_TRUE(waterMonitorUpdate(m, WATER_ISSUE_DIRTY, 0) == WATER_NOTICE_NONE);
  EXPECT_TRUE(waterMonitorUpdate(m, WATER_ISSUE_DIRTY, 59 * SEC) == WATER_NOTICE_NONE);
  EXPECT_TRUE(waterMonitorUpdate(m, WATER_ISSUE_DIRTY, 60 * SEC) == WATER_NOTICE_PROBLEM);
  EXPECT_TRUE(waterMonitorUpdate(m, WATER_ISSUE_DIRTY, 2 * MIN) == WATER_NOTICE_NONE);
}

static void test_flapping_reading_never_notifies() {
  WaterMonitor m;
  for (unsigned long t = 0; t < 30 * MIN; t += 20 * SEC) {
    uint8_t issues = (t / (20 * SEC)) % 2 ? WATER_ISSUE_CLOUDY : 0;
    EXPECT_TRUE(waterMonitorUpdate(m, issues, t) == WATER_NOTICE_NONE);
  }
}

static void test_new_issue_and_reminder() {
  WaterMonitor m;
  waterMonitorUpdate(m, WATER_ISSUE_CLOUDY, 0);
  EXPECT_TRUE(waterMonitorUpdate(m, WATER_ISSUE_CLOUDY, MIN) == WATER_NOTICE_PROBLEM);
  uint8_t both = WATER_ISSUE_CLOUDY | WATER_ISSUE_PH_LOW;
  waterMonitorUpdate(m, both, 10 * MIN);
  EXPECT_TRUE(waterMonitorUpdate(m, both, 11 * MIN) == WATER_NOTICE_PROBLEM);  // new issue
  EXPECT_TRUE(waterMonitorUpdate(m, both, 11 * MIN + 6 * HOUR - SEC) == WATER_NOTICE_NONE);
  EXPECT_TRUE(waterMonitorUpdate(m, both, 11 * MIN + 6 * HOUR) == WATER_NOTICE_PROBLEM);  // reminder
}

static void test_recovery_is_reported_once_after_it_holds() {
  WaterMonitor m;
  waterMonitorUpdate(m, WATER_ISSUE_DIRTY, 0);
  waterMonitorUpdate(m, WATER_ISSUE_DIRTY, MIN);
  EXPECT_TRUE(waterMonitorUpdate(m, 0, 2 * MIN) == WATER_NOTICE_NONE);
  EXPECT_TRUE(waterMonitorUpdate(m, 0, 7 * MIN) == WATER_NOTICE_RESOLVED);
  EXPECT_TRUE(waterMonitorUpdate(m, 0, 20 * MIN) == WATER_NOTICE_NONE);
}

static void test_good_water_from_start_is_silent() {
  WaterMonitor m;
  for (unsigned long t = 0; t < 2 * HOUR; t += MIN) EXPECT_TRUE(waterMonitorUpdate(m, 0, t) == WATER_NOTICE_NONE);
}

int main() {
  test_assessment();
  test_ph_range_follows_the_plant();
  test_report_lists_each_remedy();
  test_problem_must_be_steady_before_notifying();
  test_flapping_reading_never_notifies();
  test_new_issue_and_reminder();
  test_recovery_is_reported_once_after_it_holds();
  test_good_water_from_start_is_silent();
  std::printf(failures ? "%d test(s) FAILED\n" : "All tests passed\n", failures);
  return failures ? 1 : 0;
}
