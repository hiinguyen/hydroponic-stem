// Weather forecast for the plant: parses Open-Meteo JSON, finds upcoming
// conditions that matter for this plant, and words the Telegram reminders.
// Pure code (ArduinoJson only), unit-tested on the host with a real response.
#pragma once
#include <ArduinoJson.h>
#include <stdint.h>
#include <string.h>
#include "plant_profile.h"
#include "report_text.h"

const int WEATHER_MAX_HOURS = 24;

// Thresholds that are about the weather itself rather than the plant type.
const float WX_HEAVY_RAIN_MM_PER_H = 4.0f;
const uint8_t WX_RAIN_PROBABILITY_PCT = 70;
const float WX_STRONG_WIND_KMH = 40.0f;
const float WX_HIGH_UV = 8.0f;

struct WeatherHour {
  int64_t time;          // unix seconds, start of the hour
  float tempC;
  uint8_t rainProbPct;
  float rainMm;
  float windKmh;
  float uv;
};

struct WeatherDay {
  float tempMinC, tempMaxC;
  float rainMm;
  uint8_t rainProbPct;
};

struct WeatherForecast {
  bool valid;
  int32_t utcOffsetSec;   // local time = unix time + offset
  int count;              // hours filled
  WeatherHour hours[WEATHER_MAX_HOURS];
  WeatherDay today, tomorrow;
};

inline int localHour(int64_t unixTime, int32_t utcOffsetSec) {
  int64_t local = unixTime + utcOffsetSec;
  return (int)(((local % 86400) + 86400) % 86400 / 3600);
}

inline int64_t localDay(int64_t unixTime, int32_t utcOffsetSec) {
  int64_t local = unixTime + utcOffsetSec;
  return local >= 0 ? local / 86400 : (local - 86399) / 86400;
}

// The URL query this parser expects (Open-Meteo, unix timestamps).
static const char OPEN_METEO_QUERY[] =
    "&hourly=temperature_2m,precipitation_probability,precipitation,wind_speed_10m,uv_index"
    "&daily=temperature_2m_max,temperature_2m_min,precipitation_sum,precipitation_probability_max"
    "&timeformat=unixtime&forecast_days=2&forecast_hours=24&timezone=auto";

inline bool readDay(JsonObjectConst daily, int i, WeatherDay *out) {
  JsonArrayConst tMax = daily["temperature_2m_max"], tMin = daily["temperature_2m_min"];
  JsonArrayConst rain = daily["precipitation_sum"], prob = daily["precipitation_probability_max"];
  if ((int)tMax.size() <= i || (int)tMin.size() <= i || (int)rain.size() <= i || (int)prob.size() <= i) {
    return false;
  }
  out->tempMaxC = tMax[i] | 0.0f;
  out->tempMinC = tMin[i] | 0.0f;
  out->rainMm = rain[i] | 0.0f;
  out->rainProbPct = prob[i] | 0;
  return true;
}

// Returns false (and leaves `out->valid` false) if any required series is missing.
inline bool parseOpenMeteo(const char *json, WeatherForecast *out) {
  *out = WeatherForecast{};
  JsonDocument doc;
  if (deserializeJson(doc, json)) return false;
  JsonObjectConst hourly = doc["hourly"];
  JsonArrayConst time = hourly["time"], temp = hourly["temperature_2m"];
  JsonArrayConst prob = hourly["precipitation_probability"], rain = hourly["precipitation"];
  JsonArrayConst wind = hourly["wind_speed_10m"], uv = hourly["uv_index"];
  size_t n = time.size();
  if (n == 0 || temp.size() != n || prob.size() != n || rain.size() != n || wind.size() != n || uv.size() != n) {
    return false;
  }
  if (n > WEATHER_MAX_HOURS) n = WEATHER_MAX_HOURS;
  for (size_t i = 0; i < n; i++) {
    WeatherHour &h = out->hours[i];
    h.time = time[i] | (int64_t)0;
    h.tempC = temp[i] | 0.0f;
    h.rainProbPct = prob[i] | 0;  // null (unknown) reads as 0
    h.rainMm = rain[i] | 0.0f;
    h.windKmh = wind[i] | 0.0f;
    h.uv = uv[i] | 0.0f;
  }
  out->count = (int)n;
  out->utcOffsetSec = doc["utc_offset_seconds"] | 0;
  JsonObjectConst daily = doc["daily"];
  if (!readDay(daily, 0, &out->today) || !readDay(daily, 1, &out->tomorrow)) return false;
  out->valid = true;
  return true;
}

// ---- Alerts ----

enum WeatherAlertType : uint8_t { WX_HEAVY_RAIN, WX_RAIN, WX_HEAT, WX_COLD, WX_WIND, WX_UV, WX_COUNT };

struct WeatherAlert {
  WeatherAlertType type;
  int64_t startTime;   // first hour the condition holds
  float peak;          // worst value in the window (mm/h, %, C, km/h, UV)
};

// Value of the hour for an alert type, and whether it triggers the alert.
inline bool hourTriggers(const WeatherHour &h, WeatherAlertType type, const PlantProfile &p, float *value) {
  switch (type) {
    case WX_HEAVY_RAIN: *value = h.rainMm; return h.rainMm >= WX_HEAVY_RAIN_MM_PER_H;
    case WX_RAIN: *value = h.rainProbPct; return h.rainProbPct >= WX_RAIN_PROBABILITY_PCT;
    case WX_HEAT: *value = h.tempC; return h.tempC > p.tempMax;
    case WX_COLD: *value = h.tempC; return h.tempC < p.tempMin;
    case WX_WIND: *value = h.windKmh; return h.windKmh >= WX_STRONG_WIND_KMH;
    case WX_UV: *value = h.uv; return h.uv >= WX_HIGH_UV;
    default: return false;
  }
}

// Finds conditions in [now's hour, now + horizonHours). "Rain" is dropped when
// "heavy rain" is also coming, since the stronger warning covers it.
inline int findWeatherAlerts(const WeatherForecast &f, const PlantProfile &p, int64_t now, int horizonHours,
                             WeatherAlert *out, int max) {
  if (!f.valid) return 0;
  int n = 0;
  bool heavyRain = false;
  for (int t = 0; t < WX_COUNT && n < max; t++) {
    WeatherAlertType type = (WeatherAlertType)t;
    if (type == WX_RAIN && heavyRain) continue;
    bool found = false;
    WeatherAlert alert = {type, 0, 0};
    for (int i = 0; i < f.count; i++) {
      const WeatherHour &h = f.hours[i];
      if (h.time + 3600 <= now || h.time >= now + (int64_t)horizonHours * 3600) continue;
      float value;
      if (!hourTriggers(h, type, p, &value)) continue;
      bool worse = type == WX_COLD ? value < alert.peak : value > alert.peak;
      if (!found) alert.startTime = h.time;
      if (!found || worse) alert.peak = value;
      found = true;
    }
    if (!found) continue;
    if (type == WX_HEAVY_RAIN) heavyRain = true;
    out[n++] = alert;
  }
  return n;
}

// ---- Wording (Telegram, UTF-8 Vietnamese) ----

inline void appendAlertLine(const WeatherAlert &a, const PlantProfile &p, int32_t utcOffsetSec, char *out,
                            size_t size, size_t *used) {
  int hour = localHour(a.startTime, utcOffsetSec);
  switch (a.type) {
    case WX_HEAVY_RAIN:
      appendf(out, size, used, "- Từ khoảng %dh có mưa lớn (tới %.1f mm/giờ): nếu cây để ngoài trời, hãy che "
              "chắn và kiểm tra thoát nước để rễ không bị úng.\n", hour, a.peak);
      break;
    case WX_RAIN:
      appendf(out, size, used, "- Từ khoảng %dh có thể mưa (khả năng %.0f%%): cây ngoài trời có thể không cần "
              "tưới thêm.\n", hour, a.peak);
      break;
    case WX_HEAT:
      appendf(out, size, used, "- Từ khoảng %dh nóng tới %.0f°C, vượt mức %s chịu được (%.0f°C): che nắng, "
              "tưới vào sáng sớm hoặc chiều mát.\n", hour, a.peak, p.name, p.tempMax);
      break;
    case WX_COLD:
      appendf(out, size, used, "- Từ khoảng %dh lạnh xuống %.0f°C, dưới mức %s ưa thích (%.0f°C): đưa cây vào "
              "chỗ kín gió, ấm hơn.\n", hour, a.peak, p.name, p.tempMin);
      break;
    case WX_WIND:
      appendf(out, size, used, "- Từ khoảng %dh gió mạnh (tới %.0f km/h): cố định chậu, buộc cọc cho cây "
              "cao.\n", hour, a.peak);
      break;
    case WX_UV:
      appendf(out, size, used, "- Từ khoảng %dh tia UV rất cao (chỉ số %.0f): che bớt nắng gắt buổi trưa.\n",
              hour, a.peak);
      break;
    default:
      break;
  }
}

// Morning summary: today, alerts for the rest of the day, and tomorrow.
inline void buildWeatherBrief(const WeatherForecast &f, const PlantProfile &p, const char *place, int64_t now,
                              char *out, size_t size) {
  size_t used = 0;
  if (size) out[0] = '\0';
  appendf(out, size, &used, "[Thời tiết] Dự báo hôm nay tại %s cho cây %s:\n", place, p.name);
  appendf(out, size, &used, "- Nhiệt độ: %.0f-%.0f°C\n- Mưa: %.1f mm (khả năng %u%%)\n", f.today.tempMinC,
          f.today.tempMaxC, f.today.rainMm, (unsigned)f.today.rainProbPct);
  WeatherAlert alerts[WX_COUNT];
  int n = findWeatherAlerts(f, p, now, WEATHER_MAX_HOURS, alerts, WX_COUNT);
  if (n > 0) {
    appendf(out, size, &used, "Lưu ý:\n");
    for (int i = 0; i < n; i++) appendAlertLine(alerts[i], p, f.utcOffsetSec, out, size, &used);
  } else {
    appendf(out, size, &used, "Thời tiết thuận lợi, không có gì đáng lo cho cây.\n");
  }
  appendf(out, size, &used, "Ngày mai: %.0f-%.0f°C, mưa %.1f mm (khả năng %u%%).", f.tomorrow.tempMinC,
          f.tomorrow.tempMaxC, f.tomorrow.rainMm, (unsigned)f.tomorrow.rainProbPct);
}

// One upcoming-condition reminder.
inline void buildWeatherAlertMessage(const WeatherAlert &a, const WeatherForecast &f, const PlantProfile &p,
                                     char *out, size_t size) {
  size_t used = 0;
  if (size) out[0] = '\0';
  appendf(out, size, &used, "[Thời tiết sắp tới] Lưu ý cho cây %s:\n", p.name);
  appendAlertLine(a, p, f.utcOffsetSec, out, size, &used);
}

// Compact forecast line for AI prompts (ASCII, like the rest of the prompt).
inline void appendWeatherForPrompt(const WeatherForecast &f, const char *place, char *out, size_t size,
                                   size_t *used) {
  if (!f.valid) return;
  float tMin = 1000, tMax = -1000, rain = 0, wind = 0, uv = 0;
  unsigned prob = 0;
  for (int i = 0; i < f.count; i++) {
    const WeatherHour &h = f.hours[i];
    if (h.tempC < tMin) tMin = h.tempC;
    if (h.tempC > tMax) tMax = h.tempC;
    rain += h.rainMm;
    if (h.rainProbPct > prob) prob = h.rainProbPct;
    if (h.windKmh > wind) wind = h.windKmh;
    if (h.uv > uv) uv = h.uv;
  }
  appendf(out, size, used,
          "Du bao thoi tiet 24h toi tai %s: nhiet do %.0f-%.0fC, tong mua %.1f mm, kha nang mua cao nhat "
          "%u%%, gio manh nhat %.0f km/h, UV cao nhat %.0f. Ngay mai: %.0f-%.0fC, mua %.1f mm (%u%%).\n",
          place, tMin, tMax, rain, prob, wind, uv, f.tomorrow.tempMinC, f.tomorrow.tempMaxC, f.tomorrow.rainMm,
          (unsigned)f.tomorrow.rainProbPct);
}
