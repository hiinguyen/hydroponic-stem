// Plant care profile: per-plant thresholds, parsing of the AI's JSON answer
// with safety clamping, and the Telegram /tree command grammar.
// Pure code (ArduinoJson only), unit-tested on the host.
#pragma once
#include <ArduinoJson.h>
#include <ctype.h>
#include <stdint.h>
#include <string.h>
#include <PlantProtocol.h>

const uint8_t PROFILE_SCHEMA_VERSION = 1;
const size_t PLANT_NAME_MAX = 48;      // UTF-8 bytes incl. NUL (Telegram text)
const size_t DISPLAY_NAME_MAX = 18;    // ASCII bytes incl. NUL (K10 font)

struct PlantProfile {
  uint8_t schema;
  bool custom;                    // false = generic defaults
  char name[PLANT_NAME_MAX];      // e.g. "Rau muống"
  char displayName[DISPLAY_NAME_MAX];  // e.g. "Rau muong"
  uint8_t soilMin;                // water below this (sent to the Uno)
  uint8_t soilMax;                // warn above this
  float phMin, phMax;
  float tempMin, tempMax;
  float humidityMin, humidityMax;
  uint16_t lightMin, lightMax;
};

inline PlantProfile defaultProfile() {
  PlantProfile p = {};
  p.schema = PROFILE_SCHEMA_VERSION;
  p.custom = false;
  strncpy(p.name, "Cay chung", sizeof(p.name) - 1);
  strncpy(p.displayName, "Cay chung", sizeof(p.displayName) - 1);
  p.soilMin = DEFAULT_THIRST_PCT;
  p.soilMax = 85;
  p.phMin = 5.5f;
  p.phMax = 7.5f;
  p.tempMin = 15.0f;
  p.tempMax = 35.0f;
  p.humidityMin = 40.0f;
  p.humidityMax = 90.0f;
  p.lightMin = 100;
  p.lightMax = 30000;
  return p;
}

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Keeps printable ASCII only (drops UTF-8 diacritic bytes), trims, bounds length.
inline void toDisplayAscii(const char *src, char *out, size_t size) {
  size_t n = 0;
  for (const char *p = src; *p && n + 1 < size; p++) {
    unsigned char c = (unsigned char)*p;
    if (c >= 0x20 && c < 0x7F && !(n == 0 && c == ' ')) out[n++] = (char)c;
  }
  while (n > 0 && out[n - 1] == ' ') n--;
  out[n] = '\0';
}

// Copies a UTF-8 string, truncating only on a character boundary.
inline void copyUtf8(const char *src, char *out, size_t size) {
  size_t n = strlen(src);
  if (n >= size) {
    n = size - 1;
    while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) n--;  // inside a multibyte char
  }
  memcpy(out, src, n);
  out[n] = '\0';
}

// Reads a required number field; false if missing or not numeric.
inline bool readNumber(JsonVariantConst v, float *out) {
  if (!v.is<float>()) return false;
  *out = v.as<float>();
  return true;
}

enum ProfileParseResult : uint8_t { PROFILE_OK, PROFILE_NOT_A_PLANT, PROFILE_BAD_JSON, PROFILE_MISSING_FIELD };

// Parses the model's answer. Tolerates prose or code fences around the JSON
// object. Every threshold is clamped to a physically safe range so a wrong
// answer can never make the pump over- or under-water badly.
// `tipOut` (optional) receives the model's one-line care tip.
inline ProfileParseResult parseProfileJson(const char *text, const char *requestedName, PlantProfile *out,
                                           char *tipOut = nullptr, size_t tipSize = 0) {
  const char *start = strchr(text, '{');
  const char *end = strrchr(text, '}');
  if (!start || !end || end < start) return PROFILE_BAD_JSON;

  JsonDocument doc;
  if (deserializeJson(doc, start, (size_t)(end - start + 1))) return PROFILE_BAD_JSON;
  if (!(doc["found"] | false)) return PROFILE_NOT_A_PLANT;

  float soilMin, soilMax, phMin, phMax, tMin, tMax, hMin, hMax, lMin, lMax;
  bool complete = readNumber(doc["soil_min"], &soilMin) && readNumber(doc["soil_max"], &soilMax) &&
                  readNumber(doc["ph_min"], &phMin) && readNumber(doc["ph_max"], &phMax) &&
                  readNumber(doc["temp_min"], &tMin) && readNumber(doc["temp_max"], &tMax) &&
                  readNumber(doc["humidity_min"], &hMin) && readNumber(doc["humidity_max"], &hMax) &&
                  readNumber(doc["light_min"], &lMin) && readNumber(doc["light_max"], &lMax);
  if (!complete) return PROFILE_MISSING_FIELD;

  PlantProfile p = defaultProfile();
  p.custom = true;
  copyUtf8(doc["name"] | requestedName, p.name, sizeof(p.name));
  toDisplayAscii(doc["name_ascii"] | "", p.displayName, sizeof(p.displayName));
  if (!p.displayName[0]) toDisplayAscii(requestedName, p.displayName, sizeof(p.displayName));
  if (!p.displayName[0]) strncpy(p.displayName, "Cay cua ban", sizeof(p.displayName) - 1);

  p.soilMin = clampThirstPct((int)(soilMin + 0.5f));
  p.soilMax = (uint8_t)clampf(soilMax, p.soilMin + 5, 95);
  p.phMin = clampf(phMin, 3.5f, 8.5f);
  p.phMax = clampf(phMax, p.phMin + 0.3f, 9.5f);
  p.tempMin = clampf(tMin, -5.0f, 35.0f);
  p.tempMax = clampf(tMax, p.tempMin + 3.0f, 50.0f);
  p.humidityMin = clampf(hMin, 10.0f, 90.0f);
  p.humidityMax = clampf(hMax, p.humidityMin + 5.0f, 100.0f);
  p.lightMin = (uint16_t)clampf(lMin, 0.0f, 50000.0f);
  p.lightMax = (uint16_t)clampf(lMax, p.lightMin + 100.0f, 65535.0f);
  if (tipOut && tipSize) copyUtf8(doc["tip"] | "", tipOut, tipSize);
  *out = p;
  return PROFILE_OK;
}

// ---- Telegram commands ----

enum BotCommand : uint8_t { BOT_NONE, BOT_TREE_SET, BOT_TREE_SHOW, BOT_WATER, BOT_WATER_CHECK, BOT_WEATHER, BOT_HELP,
                            BOT_QUESTION };

// Matches "/word" or "/word@SomeBot" case-insensitively; returns the text after it.
inline const char *matchCommand(const char *text, const char *word) {
  if (text[0] != '/') return nullptr;
  size_t n = strlen(word);
  for (size_t i = 0; i < n; i++) {
    if (tolower((unsigned char)text[1 + i]) != word[i]) return nullptr;
  }
  const char *rest = text + 1 + n;
  if (*rest == '@') {
    while (*rest && *rest != ' ') rest++;
  } else if (*rest && *rest != ' ') {
    return nullptr;  // e.g. "/trees"
  }
  return rest;
}

// "/tree <name>" sets the plant, bare "/tree" shows it, "/water" waters now,
// "/weather" sends the forecast, "/watercheck" analyses the tank water,
// /start and /help explain. Plain text (no leading '/') is a question for the
// AI and is returned in `nameOut`. Unknown commands return BOT_NONE.
inline BotCommand parseBotCommand(const char *text, char *nameOut, size_t nameSize) {
  if (nameSize) nameOut[0] = '\0';
  if (!text) return BOT_NONE;
  while (*text == ' ' || *text == '\n') text++;
  if (!*text) return BOT_NONE;
  if (*text != '/') {
    copyUtf8(text, nameOut, nameSize);
    return BOT_QUESTION;
  }
  const char *rest = matchCommand(text, "tree");
  if (rest) {
    while (*rest == ' ') rest++;
    copyUtf8(rest, nameOut, nameSize);
    size_t n = strlen(nameOut);
    while (n > 0 && nameOut[n - 1] == ' ') nameOut[--n] = '\0';
    return n ? BOT_TREE_SET : BOT_TREE_SHOW;
  }
  if (matchCommand(text, "water")) return BOT_WATER;
  if (matchCommand(text, "weather")) return BOT_WEATHER;
  if (matchCommand(text, "watercheck")) return BOT_WATER_CHECK;
  if (matchCommand(text, "start") || matchCommand(text, "help")) return BOT_HELP;
  return BOT_NONE;
}
