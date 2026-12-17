// Host-side tests for weather.h and weather_notifier.h.
// Run from this folder:
//   g++ -std=c++17 -Wall -Wextra -I.. -I../../libraries/PlantProtocol/src -I../../libraries/ArduinoJson/src weather_test.cpp -o /tmp/weather_test && /tmp/weather_test
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include "weather_notifier.h"

static int failures = 0;

#define EXPECT_TRUE(cond)                                                \
  do {                                                                   \
    if (!(cond)) {                                                       \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
      failures++;                                                        \
    }                                                                    \
  } while (0)

const int32_t ICT = 7 * 3600;                 // Vietnam, UTC+7
const int64_t DAY0 = 1797354000;              // 2026-12-16 00:00 local (from the fixture)
const int64_t H = 3600;

static PlantProfile profile() {
  PlantProfile p = defaultProfile();
  std::strcpy(p.name, "Rau mu\xe1\xbb\x91ng");
  p.tempMin = 18;
  p.tempMax = 32;
  return p;
}

// 24 calm hours starting at local midnight of DAY0 + startHour.
static WeatherForecast calm(int startHour) {
  WeatherForecast f = {};
  f.valid = true;
  f.utcOffsetSec = ICT;
  f.count = 24;
  for (int i = 0; i < 24; i++) f.hours[i] = {DAY0 + (startHour + i) * H, 25.0f, 10, 0.0f, 10.0f, 2.0f};
  f.today = {20, 28, 0.0f, 10};
  f.tomorrow = {19, 27, 1.0f, 30};
  return f;
}

static void test_parses_real_open_meteo_response() {
  std::ifstream in("fixture_open_meteo.json");
  std::stringstream ss;
  ss << in.rdbuf();
  WeatherForecast f;
  EXPECT_TRUE(parseOpenMeteo(ss.str().c_str(), &f));
  EXPECT_TRUE(f.valid && f.count == 24 && f.utcOffsetSec == ICT);
  EXPECT_TRUE(f.hours[0].time == 1797404400 && f.hours[0].tempC == 25.5f);
  EXPECT_TRUE(f.hours[1].rainProbPct == 57);
  EXPECT_TRUE(f.today.rainProbPct == 97 && f.tomorrow.tempMaxC == 26.0f);
}

static void test_rejects_incomplete_response() {
  WeatherForecast f;
  EXPECT_TRUE(!parseOpenMeteo("{\"hourly\":{\"time\":[1,2],\"temperature_2m\":[1]}}", &f));
  EXPECT_TRUE(!f.valid);
  EXPECT_TRUE(!parseOpenMeteo("not json", &f));
}

static void test_local_time_helpers() {
  EXPECT_TRUE(localHour(DAY0, ICT) == 0);
  EXPECT_TRUE(localHour(DAY0 + 15 * H, ICT) == 15);
  EXPECT_TRUE(localDay(DAY0 + 23 * H, ICT) == localDay(DAY0, ICT));
  EXPECT_TRUE(localDay(DAY0 + 24 * H, ICT) == localDay(DAY0, ICT) + 1);
}

static void test_heavy_rain_replaces_plain_rain_and_reports_peak() {
  WeatherForecast f = calm(0);
  f.hours[15] = {DAY0 + 15 * H, 24.0f, 90, 3.0f, 10.0f, 1.0f};
  f.hours[16] = {DAY0 + 16 * H, 24.0f, 95, 7.5f, 10.0f, 1.0f};
  WeatherAlert a[WX_COUNT];
  int n = findWeatherAlerts(f, profile(), DAY0 + 12 * H, 6, a, WX_COUNT);
  EXPECT_TRUE(n == 1 && a[0].type == WX_HEAVY_RAIN);
  EXPECT_TRUE(a[0].startTime == DAY0 + 16 * H && a[0].peak == 7.5f);
}

static void test_heat_and_cold_use_the_plant_profile() {
  WeatherForecast f = calm(0);
  f.hours[13].tempC = 34.0f;  // above this plant's 32 C
  f.hours[14].tempC = 36.0f;
  WeatherAlert a[WX_COUNT];
  int n = findWeatherAlerts(f, profile(), DAY0 + 12 * H, 6, a, WX_COUNT);
  EXPECT_TRUE(n == 1 && a[0].type == WX_HEAT && a[0].peak == 36.0f && a[0].startTime == DAY0 + 13 * H);
  PlantProfile tough = profile();
  tough.tempMax = 40;
  EXPECT_TRUE(findWeatherAlerts(f, tough, DAY0 + 12 * H, 6, a, WX_COUNT) == 0);

  WeatherForecast cold = calm(0);
  cold.hours[2].tempC = 15.0f;
  cold.hours[3].tempC = 12.0f;
  n = findWeatherAlerts(cold, profile(), DAY0, 6, a, WX_COUNT);
  EXPECT_TRUE(n == 1 && a[0].type == WX_COLD && a[0].peak == 12.0f);
}

static void test_conditions_outside_horizon_are_ignored() {
  WeatherForecast f = calm(0);
  f.hours[20].windKmh = 60.0f;
  WeatherAlert a[WX_COUNT];
  EXPECT_TRUE(findWeatherAlerts(f, profile(), DAY0 + 12 * H, 6, a, WX_COUNT) == 0);
  EXPECT_TRUE(findWeatherAlerts(f, profile(), DAY0 + 15 * H, 6, a, WX_COUNT) == 1);
}

static void test_brief_once_per_day_inside_window() {
  WeatherForecast f = calm(0);
  WeatherNotifier w;
  EXPECT_TRUE(!weatherBriefDue(w, f, profile(), DAY0 + 5 * H));             // too early
  EXPECT_TRUE(weatherBriefDue(w, f, profile(), DAY0 + 6 * H));
  EXPECT_TRUE(!weatherBriefDue(w, f, profile(), DAY0 + 9 * H));             // already sent today
  EXPECT_TRUE(!weatherBriefDue(w, f, profile(), DAY0 + 24 * H + 5 * H));    // next day, too early
  EXPECT_TRUE(weatherBriefDue(w, f, profile(), DAY0 + 24 * H + 7 * H));     // next day 07:00
}

static void test_late_boot_still_gets_brief_but_not_at_night() {
  WeatherForecast f = calm(0);
  WeatherNotifier w;
  EXPECT_TRUE(weatherBriefDue(w, f, profile(), DAY0 + 14 * H));
  WeatherNotifier night;
  EXPECT_TRUE(!weatherBriefDue(night, f, profile(), DAY0 + 22 * H));
}

static void test_alert_cooldown_and_no_repeat_after_brief() {
  WeatherForecast f = calm(0);
  f.hours[8].rainMm = 6.0f;  // heavy rain at 08:00
  WeatherNotifier w;
  WeatherAlert a[WX_COUNT];
  EXPECT_TRUE(weatherBriefDue(w, f, profile(), DAY0 + 6 * H));          // brief covers it
  EXPECT_TRUE(weatherAlertsDue(w, f, profile(), DAY0 + 7 * H, a, WX_COUNT) == 0);

  WeatherNotifier fresh;
  EXPECT_TRUE(weatherAlertsDue(fresh, f, profile(), DAY0 + 4 * H, a, WX_COUNT) == 1);
  EXPECT_TRUE(weatherAlertsDue(fresh, f, profile(), DAY0 + 5 * H, a, WX_COUNT) == 0);  // cooldown
}

static void test_messages_are_readable() {
  WeatherForecast f = calm(0);
  f.hours[15].rainMm = 6.0f;
  char buf[1024];
  buildWeatherBrief(f, profile(), "Dien Bien Phu", DAY0 + 6 * H, buf, sizeof(buf));
  EXPECT_TRUE(std::strstr(buf, "[Thời tiết] Dự báo hôm nay tại Dien Bien Phu cho cây Rau mu\xe1\xbb\x91ng"));
  EXPECT_TRUE(std::strstr(buf, "Từ khoảng 15h có mưa lớn (tới 6.0 mm/giờ)"));
  EXPECT_TRUE(std::strstr(buf, "Ngày mai: 19-27°C"));

  WeatherForecast nice = calm(0);
  buildWeatherBrief(nice, profile(), "X", DAY0 + 6 * H, buf, sizeof(buf));
  EXPECT_TRUE(std::strstr(buf, "không có gì đáng lo"));

  size_t used = 0;
  buf[0] = '\0';
  appendWeatherForPrompt(f, "Dien Bien Phu", buf, sizeof(buf), &used);
  EXPECT_TRUE(std::strstr(buf, "tong mua 6.0 mm"));
}

int main() {
  test_parses_real_open_meteo_response();
  test_rejects_incomplete_response();
  test_local_time_helpers();
  test_heavy_rain_replaces_plain_rain_and_reports_peak();
  test_heat_and_cold_use_the_plant_profile();
  test_conditions_outside_horizon_are_ignored();
  test_brief_once_per_day_inside_window();
  test_late_boot_still_gets_brief_but_not_at_night();
  test_alert_cooldown_and_no_repeat_after_brief();
  test_messages_are_readable();
  std::printf(failures ? "%d test(s) FAILED\n" : "All tests passed\n", failures);
  return failures ? 1 : 0;
}
