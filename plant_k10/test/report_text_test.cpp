// Host-side tests for report_text.h.
// Run from this folder:
//   g++ -std=c++17 -Wall -Wextra -I.. -I../../libraries/PlantProtocol/src -I../../libraries/ArduinoJson/src report_text_test.cpp -o /tmp/report_text_test && /tmp/report_text_test
#include <cstdio>
#include <cstring>
#include "report_text.h"

static const PlantProfile P = defaultProfile();

static int failures = 0;

#define EXPECT_TRUE(cond)                                                \
  do {                                                                   \
    if (!(cond)) {                                                       \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
      failures++;                                                        \
    }                                                                    \
  } while (0)

static PlantReadings sample() {
  PlantReadings r = {};
  r.nodeOnline = true;
  r.tankHasWater = true;
  r.climateValid = true;
  r.soilPct = 20;
  r.ph = 6.4f;
  r.turbidityMv = 2700;
  r.tempC = 31.5f;
  r.airHumidityPct = 55.0f;
  r.lightLux = 820;
  return r;
}

static void test_prompt_contains_every_reading() {
  char buf[1024];
  buildAiPrompt(sample(), P, "", buf, sizeof(buf));
  EXPECT_TRUE(std::strstr(buf, "Do am dat: 20% (Kho - cay khat)"));
  EXPECT_TRUE(std::strstr(buf, "pH nuoc: 6.4"));
  EXPECT_TRUE(std::strstr(buf, "Do duc: 2.70V"));
  EXPECT_TRUE(std::strstr(buf, "Nhiet do: 31.5C"));
  EXPECT_TRUE(std::strstr(buf, "Anh sang: 820 lux"));
}

static void test_offline_node_omits_node_readings() {
  PlantReadings r = sample();
  r.nodeOnline = false;
  char buf[1024];
  buildAiPrompt(r, P, "", buf, sizeof(buf));
  EXPECT_TRUE(std::strstr(buf, "Mat ket noi Arduino"));
  EXPECT_TRUE(!std::strstr(buf, "Do am dat"));
}

static void test_invalid_climate_is_left_out() {
  PlantReadings r = sample();
  r.climateValid = false;
  char buf[1024];
  buildAiPrompt(r, P, "", buf, sizeof(buf));
  EXPECT_TRUE(!std::strstr(buf, "Nhiet do"));
}

static void test_telegram_message_has_reason_headline_and_analysis() {
  char buf[2048];
  buildTelegramMessage(sample(), P, REPORT_BUTTON, "Hay tuoi cay ngay.", buf, sizeof(buf));
  EXPECT_TRUE(std::strncmp(buf, "[Tro ly cay trong] Bao cao theo yeu cau - Cay chung\n", 52) == 0);
  EXPECT_TRUE(std::strstr(buf, "Cay khat, sap tuoi"));
  EXPECT_TRUE(std::strstr(buf, "Phan tich AI:\nHay tuoi cay ngay."));
}

static void test_telegram_message_without_analysis_says_so() {
  char buf[2048];
  buildTelegramMessage(sample(), P, REPORT_PERIODIC, "", buf, sizeof(buf));
  EXPECT_TRUE(std::strstr(buf, "(Khong lay duoc phan tich AI)"));
}

static void test_small_buffer_truncates_without_overflow() {
  char buf[40];
  std::memset(buf, 'X', sizeof(buf));
  buildTelegramMessage(sample(), P, REPORT_BUTTON, "abc", buf, 32);
  EXPECT_TRUE(std::strlen(buf) == 31);
  EXPECT_TRUE(buf[32] == 'X');
}

static void test_prompt_names_the_plant_and_its_ranges() {
  PlantProfile p = defaultProfile();
  p.custom = true;
  std::strcpy(p.name, "Rau muong");
  p.soilMin = 60;
  p.soilMax = 80;
  char buf[1024];
  buildAiPrompt(sample(), p, "", buf, sizeof(buf));
  EXPECT_TRUE(std::strstr(buf, "Loai cay: Rau muong\n"));
  EXPECT_TRUE(std::strstr(buf, "do am dat 60-80%"));
}

static void test_profile_reply_lists_thresholds_and_tip() {
  PlantProfile p = defaultProfile();
  p.custom = true;
  std::strcpy(p.name, "Xuong rong");
  p.soilMin = 15;
  p.soilMax = 30;
  char buf[512];
  buildProfileReply(p, "It tuoi.", buf, sizeof(buf));
  EXPECT_TRUE(std::strncmp(buf, "Loai cay: Xuong rong\n", 21) == 0);
  EXPECT_TRUE(std::strstr(buf, "tu tuoi khi duoi 15%"));
  EXPECT_TRUE(std::strstr(buf, "Loi khuyen: It tuoi."));
}

static void test_question_prompt_has_context_and_question() {
  char buf[1024];
  buildQuestionPrompt(sample(), P, "Du bao: mua.\n", "Cay co can bon phan khong?", buf, sizeof(buf));
  EXPECT_TRUE(std::strstr(buf, "Loai cay: Cay chung"));
  EXPECT_TRUE(std::strstr(buf, "Do am dat: 20%"));
  EXPECT_TRUE(std::strstr(buf, "Du bao: mua.\n\nTin nhan"));
  const char *q = std::strstr(buf, "Tin nhan cua nguoi dung: Cay co can bon phan khong?");
  EXPECT_TRUE(q && q[std::strlen("Tin nhan cua nguoi dung: Cay co can bon phan khong?")] == '\0');
}

static void test_voice_notice_quotes_the_line() {
  char buf[128];
  buildVoiceNotice("N\xc3\xb3ng qu\xc3\xa1!", buf, sizeof(buf));
  EXPECT_TRUE(std::strcmp(buf, "[Cay noi] N\xc3\xb3ng qu\xc3\xa1!") == 0);
}

int main() {
  test_prompt_contains_every_reading();
  test_offline_node_omits_node_readings();
  test_invalid_climate_is_left_out();
  test_telegram_message_has_reason_headline_and_analysis();
  test_telegram_message_without_analysis_says_so();
  test_small_buffer_truncates_without_overflow();
  test_prompt_names_the_plant_and_its_ranges();
  test_profile_reply_lists_thresholds_and_tip();
  test_question_prompt_has_context_and_question();
  test_voice_notice_quotes_the_line();
  std::printf(failures ? "%d test(s) FAILED\n" : "All tests passed\n", failures);
  return failures ? 1 : 0;
}
