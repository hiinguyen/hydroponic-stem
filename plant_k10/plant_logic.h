// Plant assistant decision logic: turns raw readings into per-sensor verdicts
// and one headline advice. Pure functions, no hardware access, so it can be
// unit-tested on a PC (see test/plant_logic_test.cpp).
#pragma once
#include <stdint.h>
#include <PlantProtocol.h>
#include "plant_profile.h"

// Text is ASCII Vietnamese without diacritics: the K10 font has no
// Vietnamese glyphs.

enum Level : uint8_t { LEVEL_GOOD, LEVEL_WARN, LEVEL_BAD, LEVEL_UNKNOWN };

struct Verdict {
  Level level;
  const char *text;
};

// Plant-specific thresholds come from PlantProfile (set with /tree).
// Water quality does not depend on the plant.
// This turbidity module outputs a higher voltage for clearer water.
const uint16_t TURBIDITY_CLEAR_MV = 2000;
const uint16_t TURBIDITY_DIRTY_MV = 1200;
// Real water, however muddy, never reads near 0 V; that means no signal
// (loose probe cable or the D/A switch on D), not dirty water.
const uint16_t TURBIDITY_FAULT_MV = 100;

inline bool turbiditySensorFault(uint16_t mv) { return mv < TURBIDITY_FAULT_MV; }

inline Verdict judgeSoil(uint8_t pct, const PlantProfile &p) {
  if (pct < p.soilMin) return {LEVEL_BAD, "Kho - cay khat"};
  if (pct > p.soilMax) return {LEVEL_WARN, "Qua uot"};
  return {LEVEL_GOOD, "Du am"};
}

inline Verdict judgeTank(bool hasWater) {
  return hasWater ? Verdict{LEVEL_GOOD, "Con nuoc"} : Verdict{LEVEL_BAD, "HET NUOC"};
}

inline Verdict judgePh(float ph, const PlantProfile &p) {
  if (ph < p.phMin) return {LEVEL_WARN, "Chua"};
  if (ph > p.phMax) return {LEVEL_WARN, "Kiem"};
  return {LEVEL_GOOD, "Phu hop"};
}

inline Verdict judgeTurbidity(uint16_t mv) {
  if (turbiditySensorFault(mv)) return {LEVEL_UNKNOWN, "Loi cam bien"};
  if (mv < TURBIDITY_DIRTY_MV) return {LEVEL_BAD, "Ban"};
  if (mv < TURBIDITY_CLEAR_MV) return {LEVEL_WARN, "Hoi duc"};
  return {LEVEL_GOOD, "Sach"};
}

inline Verdict judgeRain(bool raining) {
  return raining ? Verdict{LEVEL_WARN, "Dang mua"} : Verdict{LEVEL_GOOD, "Khong mua"};
}

inline Verdict judgeTemperature(float c, const PlantProfile &p) {
  if (c < p.tempMin) return {LEVEL_WARN, "Lanh"};
  if (c > p.tempMax) return {LEVEL_WARN, "Nong"};
  return {LEVEL_GOOD, "De chiu"};
}

inline Verdict judgeAirHumidity(float pct, const PlantProfile &p) {
  if (pct < p.humidityMin) return {LEVEL_WARN, "Kho"};
  if (pct > p.humidityMax) return {LEVEL_WARN, "Rat am"};
  return {LEVEL_GOOD, "Tot"};
}

// LTR-303ALS lux from raw channels (datasheet formula, gain 1x, 100 ms).
// Float ratio with a zero guard: the vendor readALS() divides integers and
// crashes in full darkness.
inline uint16_t ltr303Lux(uint16_t ch0, uint16_t ch1) {
  uint32_t sum = (uint32_t)ch0 + ch1;
  if (sum == 0) return 0;
  float ratio = (float)ch1 / sum;
  float lux;
  if (ratio < 0.45f) lux = 1.7743f * ch0 + 1.1059f * ch1;
  else if (ratio < 0.64f) lux = 4.2785f * ch0 - 1.9548f * ch1;
  else if (ratio < 0.85f) lux = 0.5926f * ch0 + 0.1185f * ch1;
  else lux = 0;
  if (lux < 0) lux = 0;
  return lux > 65535.0f ? 65535 : (uint16_t)lux;
}

inline Verdict judgeLight(uint16_t lux, const PlantProfile &p) {
  if (lux < p.lightMin) return {LEVEL_WARN, "Thieu sang"};
  if (lux > p.lightMax) return {LEVEL_WARN, "Nang gat"};
  return {LEVEL_GOOD, "Du sang"};
}

struct PlantReadings {
  bool nodeOnline;
  bool tankHasWater;
  bool raining;
  bool pumpOn;
  bool soilFault;      // soil probe reading implausible (loose/broken)
  bool waterLimit;     // auto-watering paused by hourly cap
  bool climateValid;   // K10 temperature/humidity sensor has produced data
  uint8_t soilPct;
  float ph;
  uint16_t turbidityMv;
  float tempC;
  float airHumidityPct;
  uint16_t lightLux;
};

// Every distinct state the assistant can report. The screen text, the
// Telegram headline and the plant's voice line all derive from this one
// value, so they can never disagree.
enum Situation : uint8_t {
  SIT_NODE_OFFLINE,
  SIT_WATERING,
  SIT_SOIL_FAULT,
  SIT_THIRSTY_TANK_EMPTY,
  SIT_TANK_EMPTY,
  SIT_THIRSTY_RAINING,
  SIT_WATER_LIMIT,
  SIT_THIRSTY,
  SIT_DIRTY_WATER,
  SIT_PH_BAD,
  SIT_SOGGY,
  SIT_DARK,
  SIT_HARSH_LIGHT,
  SIT_HOT,
  SIT_COLD,
  SIT_HAPPY,
  SIT_COUNT
};

struct Advice {
  Level level;
  const char *text;
  Situation situation;
};

// Picks the single most urgent thing to tell the user, in priority order.
inline Advice headlineAdvice(const PlantReadings &r, const PlantProfile &p) {
  if (!r.nodeOnline) return {LEVEL_BAD, "Mat ket noi Arduino!", SIT_NODE_OFFLINE};
  if (r.pumpOn) return {LEVEL_GOOD, "Dang tuoi cay...", SIT_WATERING};
  if (r.soilFault) return {LEVEL_BAD, "Kiem tra cam bien dat!", SIT_SOIL_FAULT};
  bool thirsty = r.soilPct < p.soilMin;
  if (thirsty && !r.tankHasWater) return {LEVEL_BAD, "Cay khat, be het nuoc!", SIT_THIRSTY_TANK_EMPTY};
  if (!r.tankHasWater) return {LEVEL_BAD, "Hay do them nuoc vao be", SIT_TANK_EMPTY};
  if (thirsty && r.raining) return {LEVEL_WARN, "Dat kho, dang cho mua", SIT_THIRSTY_RAINING};
  if (thirsty && r.waterLimit) return {LEVEL_BAD, "Tuoi nhieu ma dat van kho!", SIT_WATER_LIMIT};
  if (thirsty) return {LEVEL_WARN, "Cay khat, sap tuoi", SIT_THIRSTY};
  if (!turbiditySensorFault(r.turbidityMv) && r.turbidityMv < TURBIDITY_DIRTY_MV) {
    return {LEVEL_BAD, "Nuoc ban, hay thay nuoc", SIT_DIRTY_WATER};
  }
  if (r.ph < p.phMin || r.ph > p.phMax) return {LEVEL_WARN, "pH nuoc chua hop cay", SIT_PH_BAD};
  if (r.soilPct > p.soilMax) return {LEVEL_WARN, "Dat qua uot, ngung tuoi", SIT_SOGGY};
  if (r.lightLux < p.lightMin) return {LEVEL_WARN, "Cay can them anh sang", SIT_DARK};
  if (r.lightLux > p.lightMax) return {LEVEL_WARN, "Nang qua gat, che bot", SIT_HARSH_LIGHT};
  if (!r.climateValid) return {LEVEL_GOOD, "Cay dang khoe manh!", SIT_HAPPY};
  if (r.tempC > p.tempMax) return {LEVEL_WARN, "Troi nong, che mat cho cay", SIT_HOT};
  if (r.tempC < p.tempMin) return {LEVEL_WARN, "Troi lanh, giu am cho cay", SIT_COLD};
  return {LEVEL_GOOD, "Cay dang khoe manh!", SIT_HAPPY};
}
