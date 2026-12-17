// When to send weather messages. Pure logic, unit-tested on the host.
//  - One morning brief per local day, sent from WEATHER_BRIEF_HOUR (or at the
//    first chance later that day, e.g. after a power cut), but not at night.
//  - Between briefs, a reminder when a condition is coming within the next
//    few hours; each alert type at most once per cooldown, and conditions the
//    brief just announced are not repeated.
#pragma once
#include "weather.h"

const int WEATHER_BRIEF_HOUR = 6;
const int WEATHER_BRIEF_LAST_HOUR = 20;      // no brief at or after 20:00
const int WEATHER_ALERT_HORIZON_HOURS = 6;
const int64_t WEATHER_ALERT_COOLDOWN_SEC = 6 * 3600;

struct WeatherNotifier {
  int64_t lastBriefDay = -1;
  bool alertedEver[WX_COUNT] = {};
  int64_t alertedAt[WX_COUNT] = {};
};

inline void markAlerted(WeatherNotifier &w, WeatherAlertType type, int64_t now) {
  w.alertedEver[type] = true;
  w.alertedAt[type] = now;
}

// True once per local day inside the brief window; records the brief and the
// near-term conditions it covers.
inline bool weatherBriefDue(WeatherNotifier &w, const WeatherForecast &f, const PlantProfile &p, int64_t now) {
  if (!f.valid) return false;
  int hour = localHour(now, f.utcOffsetSec);
  int64_t day = localDay(now, f.utcOffsetSec);
  if (hour < WEATHER_BRIEF_HOUR || hour >= WEATHER_BRIEF_LAST_HOUR || day == w.lastBriefDay) return false;
  w.lastBriefDay = day;
  WeatherAlert covered[WX_COUNT];
  int n = findWeatherAlerts(f, p, now, WEATHER_ALERT_HORIZON_HOURS, covered, WX_COUNT);
  for (int i = 0; i < n; i++) markAlerted(w, covered[i].type, now);
  return true;
}

// Alerts to send now (coming within the horizon, not sent within the cooldown).
inline int weatherAlertsDue(WeatherNotifier &w, const WeatherForecast &f, const PlantProfile &p, int64_t now,
                            WeatherAlert *out, int max) {
  WeatherAlert found[WX_COUNT];
  int n = findWeatherAlerts(f, p, now, WEATHER_ALERT_HORIZON_HOURS, found, WX_COUNT);
  int due = 0;
  for (int i = 0; i < n && due < max; i++) {
    WeatherAlertType type = found[i].type;
    if (w.alertedEver[type] && now - w.alertedAt[type] < WEATHER_ALERT_COOLDOWN_SEC) continue;
    markAlerted(w, type, now);
    out[due++] = found[i];
  }
  return due;
}
