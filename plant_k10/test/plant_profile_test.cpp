// Host-side tests for plant_profile.h (AI JSON parsing, clamping, /tree parsing).
// Run from this folder:
//   g++ -std=c++17 -Wall -Wextra -I.. -I../../libraries/PlantProtocol/src -I../../libraries/ArduinoJson/src plant_profile_test.cpp -o /tmp/plant_profile_test && /tmp/plant_profile_test
#include <cstdio>
#include <cstring>
#include "plant_profile.h"

static int failures = 0;

#define EXPECT_TRUE(cond)                                                \
  do {                                                                   \
    if (!(cond)) {                                                       \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
      failures++;                                                        \
    }                                                                    \
  } while (0)

static const char GOOD_JSON[] =
    "{\"found\":true,\"name\":\"Rau mu\xe1\xbb\x91ng\",\"name_ascii\":\"Rau muong\","
    "\"soil_min\":60,\"soil_max\":85,\"ph_min\":6.0,\"ph_max\":7.0,\"temp_min\":20,"
    "\"temp_max\":35,\"humidity_min\":60,\"humidity_max\":90,\"light_min\":10000,"
    "\"light_max\":50000,\"tip\":\"Giu dat luon am.\"}";

static void test_parses_complete_answer() {
  PlantProfile p;
  char tip[64];
  EXPECT_TRUE(parseProfileJson(GOOD_JSON, "rau muong", &p, tip, sizeof(tip)) == PROFILE_OK);
  EXPECT_TRUE(p.custom);
  EXPECT_TRUE(std::strcmp(p.name, "Rau mu\xe1\xbb\x91ng") == 0);
  EXPECT_TRUE(std::strcmp(p.displayName, "Rau muong") == 0);
  EXPECT_TRUE(p.soilMin == 60 && p.soilMax == 85);
  EXPECT_TRUE(p.lightMin == 10000 && p.lightMax == 50000);
  EXPECT_TRUE(std::strcmp(tip, "Giu dat luon am.") == 0);
}

static void test_tolerates_code_fence_around_json() {
  char text[600];
  std::snprintf(text, sizeof(text), "```json\n%s\n```", GOOD_JSON);
  PlantProfile p;
  EXPECT_TRUE(parseProfileJson(text, "rau muong", &p) == PROFILE_OK);
}

static void test_unknown_plant_is_rejected() {
  PlantProfile p;
  EXPECT_TRUE(parseProfileJson("{\"found\":false}", "xe may", &p) == PROFILE_NOT_A_PLANT);
}

static void test_missing_field_is_rejected() {
  PlantProfile p;
  EXPECT_TRUE(parseProfileJson("{\"found\":true,\"soil_min\":40}", "x", &p) == PROFILE_MISSING_FIELD);
}

static void test_garbage_is_rejected() {
  PlantProfile p;
  EXPECT_TRUE(parseProfileJson("Xin loi, toi khong biet.", "x", &p) == PROFILE_BAD_JSON);
  EXPECT_TRUE(parseProfileJson("{not json}", "x", &p) == PROFILE_BAD_JSON);
}

static void test_dangerous_values_are_clamped() {
  const char *wild =
      "{\"found\":true,\"name\":\"X\",\"soil_min\":2,\"soil_max\":1,\"ph_min\":-3,\"ph_max\":20,"
      "\"temp_min\":-40,\"temp_max\":90,\"humidity_min\":0,\"humidity_max\":500,"
      "\"light_min\":-5,\"light_max\":999999}";
  PlantProfile p;
  EXPECT_TRUE(parseProfileJson(wild, "x", &p) == PROFILE_OK);
  EXPECT_TRUE(p.soilMin == THIRST_MIN_PCT);
  EXPECT_TRUE(p.soilMax >= p.soilMin + 5);
  EXPECT_TRUE(p.phMin >= 3.5f && p.phMax <= 9.5f && p.phMax > p.phMin);
  EXPECT_TRUE(p.tempMin >= -5.0f && p.tempMax <= 50.0f);
  EXPECT_TRUE(p.humidityMax <= 100.0f);
  EXPECT_TRUE(p.lightMin == 0 && p.lightMax == 65535);
}

static void test_thirst_never_exceeds_safe_max() {
  const char *soggy =
      "{\"found\":true,\"name\":\"Sen\",\"soil_min\":99,\"soil_max\":100,\"ph_min\":6,\"ph_max\":7,"
      "\"temp_min\":20,\"temp_max\":30,\"humidity_min\":50,\"humidity_max\":80,"
      "\"light_min\":1000,\"light_max\":20000}";
  PlantProfile p;
  EXPECT_TRUE(parseProfileJson(soggy, "sen", &p) == PROFILE_OK);
  EXPECT_TRUE(p.soilMin == THIRST_MAX_PCT);
}

static void test_display_name_falls_back_to_ascii_of_request() {
  const char *noAscii =
      "{\"found\":true,\"name\":\"C\xc3\xa0 chua\",\"soil_min\":50,\"soil_max\":70,\"ph_min\":6,"
      "\"ph_max\":6.8,\"temp_min\":18,\"temp_max\":30,\"humidity_min\":50,\"humidity_max\":80,"
      "\"light_min\":5000,\"light_max\":40000}";
  PlantProfile p;
  EXPECT_TRUE(parseProfileJson(noAscii, "ca chua", &p) == PROFILE_OK);
  EXPECT_TRUE(std::strcmp(p.displayName, "ca chua") == 0);
}

static void test_utf8_name_truncates_on_char_boundary() {
  char out[6];
  copyUtf8("ab\xe1\xbb\x91" "cd", out, sizeof(out));  // "abố" + "cd": cut must not split ố
  EXPECT_TRUE(std::strcmp(out, "ab\xe1\xbb\x91") == 0);
  copyUtf8("ab\xe1\xbb\x91", out, 4);
  EXPECT_TRUE(std::strcmp(out, "ab") == 0);
}

static void test_tree_command_parsing() {
  char name[48];
  EXPECT_TRUE(parseBotCommand("/tree rau muong", name, sizeof(name)) == BOT_TREE_SET);
  EXPECT_TRUE(std::strcmp(name, "rau muong") == 0);
  EXPECT_TRUE(parseBotCommand("  /TREE   Xuong rong  ", name, sizeof(name)) == BOT_TREE_SET);
  EXPECT_TRUE(std::strcmp(name, "Xuong rong") == 0);
  EXPECT_TRUE(parseBotCommand("/tree@PlantBot hoa hong", name, sizeof(name)) == BOT_TREE_SET);
  EXPECT_TRUE(std::strcmp(name, "hoa hong") == 0);
  EXPECT_TRUE(parseBotCommand("/tree", name, sizeof(name)) == BOT_TREE_SHOW);
  EXPECT_TRUE(parseBotCommand("/tree   ", name, sizeof(name)) == BOT_TREE_SHOW);
  EXPECT_TRUE(parseBotCommand("/trees abc", name, sizeof(name)) == BOT_NONE);
  EXPECT_TRUE(parseBotCommand("/start", name, sizeof(name)) == BOT_HELP);
  EXPECT_TRUE(parseBotCommand("/help", name, sizeof(name)) == BOT_HELP);
  EXPECT_TRUE(parseBotCommand("/water", name, sizeof(name)) == BOT_WATER);
  EXPECT_TRUE(parseBotCommand("/WATER@PlantBot", name, sizeof(name)) == BOT_WATER);
  EXPECT_TRUE(parseBotCommand("/watering", name, sizeof(name)) == BOT_NONE);
  EXPECT_TRUE(parseBotCommand("/weather", name, sizeof(name)) == BOT_WEATHER);
  EXPECT_TRUE(parseBotCommand("/watercheck", name, sizeof(name)) == BOT_WATER_CHECK);
  EXPECT_TRUE(parseBotCommand("/xyz", name, sizeof(name)) == BOT_NONE);
  EXPECT_TRUE(parseBotCommand("  Cay co khoe khong?", name, sizeof(name)) == BOT_QUESTION);
  EXPECT_TRUE(std::strcmp(name, "Cay co khoe khong?") == 0);
  EXPECT_TRUE(parseBotCommand("   ", name, sizeof(name)) == BOT_NONE);
  EXPECT_TRUE(parseBotCommand("/", name, sizeof(name)) == BOT_NONE);
  EXPECT_TRUE(parseBotCommand(nullptr, name, sizeof(name)) == BOT_NONE);
}

int main() {
  test_parses_complete_answer();
  test_tolerates_code_fence_around_json();
  test_unknown_plant_is_rejected();
  test_missing_field_is_rejected();
  test_garbage_is_rejected();
  test_dangerous_values_are_clamped();
  test_thirst_never_exceeds_safe_max();
  test_display_name_falls_back_to_ascii_of_request();
  test_utf8_name_truncates_on_char_boundary();
  test_tree_command_parsing();
  std::printf(failures ? "%d test(s) FAILED\n" : "All tests passed\n", failures);
  return failures ? 1 : 0;
}
