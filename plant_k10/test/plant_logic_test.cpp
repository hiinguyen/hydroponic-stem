// Host-side tests for plant_logic.h and PlantProtocol.h.
// Run from this folder:
//   g++ -std=c++17 -Wall -Wextra -I.. -I../../libraries/PlantProtocol/src -I../../libraries/ArduinoJson/src plant_logic_test.cpp -o /tmp/plant_logic_test && /tmp/plant_logic_test
#include <cstdio>
#include <cstring>
#include "plant_logic.h"

static const PlantProfile P = defaultProfile();

static int failures = 0;

#define EXPECT_EQ(actual, expected)                                              \
  do {                                                                           \
    if ((actual) != (expected)) {                                                \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #actual);              \
      failures++;                                                                \
    }                                                                            \
  } while (0)

#define EXPECT_STR(actual, expected) EXPECT_EQ(std::strcmp((actual), (expected)), 0)

static PlantReadings healthy() {
  PlantReadings r = {};
  r.nodeOnline = true;
  r.tankHasWater = true;
  r.raining = false;
  r.pumpOn = false;
  r.soilFault = false;
  r.waterLimit = false;
  r.climateValid = true;
  r.soilPct = 60;
  r.ph = 6.5f;
  r.turbidityMv = 2500;
  r.tempC = 27.0f;
  r.airHumidityPct = 65.0f;
  r.lightLux = 500;
  return r;
}

static void test_soil_verdicts() {
  EXPECT_EQ(judgeSoil(P.soilMin - 1, P).level, LEVEL_BAD);
  EXPECT_EQ(judgeSoil(P.soilMin, P).level, LEVEL_GOOD);
  EXPECT_EQ(judgeSoil(P.soilMax + 1, P).level, LEVEL_WARN);
}

static void test_ph_verdicts() {
  EXPECT_EQ(judgePh(4.0f, P).level, LEVEL_WARN);
  EXPECT_STR(judgePh(4.0f, P).text, "Chua");
  EXPECT_EQ(judgePh(6.5f, P).level, LEVEL_GOOD);
  EXPECT_STR(judgePh(8.5f, P).text, "Kiem");
}

static void test_turbidity_verdicts() {
  EXPECT_EQ(judgeTurbidity(TURBIDITY_DIRTY_MV - 1).level, LEVEL_BAD);
  EXPECT_EQ(judgeTurbidity(TURBIDITY_CLEAR_MV - 1).level, LEVEL_WARN);
  EXPECT_EQ(judgeTurbidity(TURBIDITY_CLEAR_MV).level, LEVEL_GOOD);
}

static void test_turbidity_without_signal_is_not_dirty_water() {
  EXPECT_EQ(judgeTurbidity(0).level, LEVEL_UNKNOWN);
  PlantReadings r = healthy();
  r.turbidityMv = 0;
  EXPECT_STR(headlineAdvice(r, P).text, "Cay dang khoe manh!");
}

static void test_healthy_plant_gets_good_news() {
  Advice a = headlineAdvice(healthy(), P);
  EXPECT_EQ(a.level, LEVEL_GOOD);
  EXPECT_STR(a.text, "Cay dang khoe manh!");
}

static void test_offline_node_beats_everything() {
  PlantReadings r = healthy();
  r.nodeOnline = false;
  r.tankHasWater = false;
  EXPECT_STR(headlineAdvice(r, P).text, "Mat ket noi Arduino!");
}

static void test_thirsty_with_empty_tank_is_bad() {
  PlantReadings r = healthy();
  r.soilPct = 10;
  r.tankHasWater = false;
  Advice a = headlineAdvice(r, P);
  EXPECT_EQ(a.level, LEVEL_BAD);
  EXPECT_STR(a.text, "Cay khat, be het nuoc!");
}

static void test_thirsty_while_raining_waits_for_rain() {
  PlantReadings r = healthy();
  r.soilPct = 10;
  r.raining = true;
  EXPECT_STR(headlineAdvice(r, P).text, "Dat kho, dang cho mua");
}

static void test_dirty_water_outranks_ph() {
  PlantReadings r = healthy();
  r.turbidityMv = 500;
  r.ph = 3.0f;
  EXPECT_STR(headlineAdvice(r, P).text, "Nuoc ban, hay thay nuoc");
}

static void test_pump_running_reports_watering() {
  PlantReadings r = healthy();
  r.soilPct = 10;
  r.pumpOn = true;
  EXPECT_STR(headlineAdvice(r, P).text, "Dang tuoi cay...");
}

static void test_snapshot_layout_and_checksum() {
  EXPECT_EQ(sizeof(PlantSnapshot), 15u);
  PlantSnapshot s = {};
  s.version = PROTOCOL_VERSION;
  s.soilPct = 42;
  s.phX100 = 650;
  s.checksum = snapshotChecksum(s);
  EXPECT_EQ(s.checksum, snapshotChecksum(s));
  PlantSnapshot corrupted = s;
  corrupted.soilPct = 43;
  EXPECT_EQ(corrupted.checksum == snapshotChecksum(corrupted), false);
}

static void test_lux_is_zero_in_full_darkness() {
  EXPECT_EQ(ltr303Lux(0, 0), 0);
}

static void test_lux_uses_fractional_ratio() {
  // ratio 0.5 selects the second formula: 427.85 - 195.48 = 232.37 -> 232
  EXPECT_EQ(ltr303Lux(100, 100), 232);
  // ratio 0 selects the first formula: 1.7743*1000 = 1774
  EXPECT_EQ(ltr303Lux(1000, 0), 1774);
}

static void test_soil_fault_is_reported_before_thirst() {
  PlantReadings r = healthy();
  r.soilFault = true;
  r.soilPct = 0;
  Advice a = headlineAdvice(r, P);
  EXPECT_EQ(a.level, LEVEL_BAD);
  EXPECT_STR(a.text, "Kiem tra cam bien dat!");
}

static void test_water_limit_while_still_dry() {
  PlantReadings r = healthy();
  r.soilPct = 10;
  r.waterLimit = true;
  EXPECT_STR(headlineAdvice(r, P).text, "Tuoi nhieu ma dat van kho!");
}

static void test_missing_climate_data_does_not_claim_cold() {
  PlantReadings r = healthy();
  r.climateValid = false;
  r.tempC = 0.0f;
  r.airHumidityPct = 0.0f;
  EXPECT_STR(headlineAdvice(r, P).text, "Cay dang khoe manh!");
}

static void test_profile_changes_thirst_verdict() {
  PlantProfile cactus = defaultProfile();
  cactus.soilMin = 15;
  PlantReadings r = healthy();
  r.soilPct = 20;  // dry for the default profile, fine for a cactus
  EXPECT_EQ(judgeSoil(20, P).level, LEVEL_BAD);
  EXPECT_EQ(judgeSoil(20, cactus).level, LEVEL_GOOD);
  EXPECT_STR(headlineAdvice(r, cactus).text, "Cay dang khoe manh!");
}

static void test_too_much_light_for_shade_plant() {
  PlantProfile fern = defaultProfile();
  fern.lightMax = 5000;
  PlantReadings r = healthy();
  r.lightLux = 20000;
  EXPECT_STR(headlineAdvice(r, fern).text, "Nang qua gat, che bot");
}

int main() {
  test_soil_verdicts();
  test_ph_verdicts();
  test_turbidity_verdicts();
  test_healthy_plant_gets_good_news();
  test_turbidity_without_signal_is_not_dirty_water();
  test_offline_node_beats_everything();
  test_thirsty_with_empty_tank_is_bad();
  test_thirsty_while_raining_waits_for_rain();
  test_dirty_water_outranks_ph();
  test_pump_running_reports_watering();
  test_snapshot_layout_and_checksum();
  test_lux_is_zero_in_full_darkness();
  test_lux_uses_fractional_ratio();
  test_soil_fault_is_reported_before_thirst();
  test_water_limit_while_still_dry();
  test_missing_climate_data_does_not_claim_cold();
  test_profile_changes_thirst_verdict();
  test_too_much_light_for_shade_plant();
  std::printf(failures ? "%d test(s) FAILED\n" : "All tests passed\n", failures);
  return failures ? 1 : 0;
}
