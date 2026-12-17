#include "net_report.h"

#include <Arduino.h>
#include <WiFi.h>
#include <stdlib.h>
#include <time.h>

#include "chat_intent.h"
#include "config.h"
#include "net_http.h"
#include "profile_store.h"
#include "water_quality.h"
#include "weather_notifier.h"

namespace {

const uint32_t NOTIFY_BUTTON = 1u << REPORT_BUTTON;

const unsigned long REPORT_INTERVAL_MS = REPORT_INTERVAL_MINUTES * 60UL * 1000UL;
const unsigned long WIFI_CONNECT_TIMEOUT_MS = 15000;
const unsigned long OFFLINE_RETRY_MS = 5000;
const unsigned long POLL_ERROR_BACKOFF_MS = 3000;
const uint8_t TELEGRAM_POLL_SECONDS = 5;   // long-poll; bounds button-report latency
const int TELEGRAM_BATCH = 5;
const size_t TELEGRAM_MAX_CHARS = 4000;    // Telegram limit is 4096
const size_t OUTBOX_TEXT_MAX = 1200;  // fits a full water analysis
const UBaseType_t OUTBOX_DEPTH = 4;

const unsigned long WEATHER_REFRESH_MS = 30UL * 60UL * 1000UL;
const time_t VALID_EPOCH = 1700000000;     // anything earlier means NTP has not synced yet

struct OutboxItem {
  char text[OUTBOX_TEXT_MAX];
};

SemaphoreHandle_t readingsMutex = nullptr;
PlantReadings latestReadings = {};
bool haveReadings = false;
TaskHandle_t netTask = nullptr;
volatile NetStatus status = NET_DISABLED;
QueueHandle_t outbox = nullptr;
portMUX_TYPE waterMux = portMUX_INITIALIZER_UNLOCKED;
bool waterRequested = false;

// Telegram update cursor. Until the first poll succeeds we only learn the
// newest update id, so commands sent while the K10 was off are not replayed.
int64_t telegramOffset = -1;
bool telegramSynced = false;
int64_t allowedChatId = 0;

// Static to keep the task stack small; only the network task touches them.
char promptBuf[1600];
char aiBuf[1600];
char answerBuf[1600];
char messageBuf[TELEGRAM_MAX_CHARS + 1];
TelegramMessage inbox[TELEGRAM_BATCH];
OutboxItem outgoing;

// Weather state is owned by the network task alone.
WeatherForecast forecast = {};
WeatherNotifier weatherNotifier;
bool clockStarted = false;
bool weatherFetchedOnce = false;
unsigned long lastWeatherFetchAt = 0;
char weatherLine[400];

bool isSet(const char *value) { return value && value[0]; }

bool ensureWifi() {
  if (WiFi.status() == WL_CONNECTED) return true;
  status = NET_CONNECTING;
  WiFi.disconnect();
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_CONNECT_TIMEOUT_MS) delay(250);
  return WiFi.status() == WL_CONNECTED;
}

// ---- Clock and weather ----

void ensureClock() {
  if (clockStarted) return;
  configTime(0, 0, "pool.ntp.org", "time.google.com");  // UTC; forecasts carry the local offset
  clockStarted = true;
}

// Unix time, or 0 until NTP has synced.
int64_t nowUnix() {
  time_t t = time(nullptr);
  return t > VALID_EPOCH ? (int64_t)t : 0;
}

// Keeps the last good forecast if a refresh fails; old hours are ignored by
// the alert logic because it filters on the current time.
void refreshWeather() {
  if (weatherFetchedOnce && millis() - lastWeatherFetchAt < WEATHER_REFRESH_MS) return;
  weatherFetchedOnce = true;
  lastWeatherFetchAt = millis();
  String url = String("https://api.open-meteo.com/v1/forecast?latitude=") + WEATHER_LATITUDE +
               "&longitude=" + WEATHER_LONGITUDE + OPEN_METEO_QUERY;
  String body;
  int code = netHttpGet(url.c_str(), &body);
  WeatherForecast fresh;
  if (code == 200 && parseOpenMeteo(body.c_str(), &fresh)) {
    forecast = fresh;
  } else {
    Serial.printf("[net] weather HTTP %d, keeping previous forecast\n", code);
  }
}

// Forecast summary for AI prompts ("" when unavailable).
const char *weatherContext() {
  size_t used = 0;
  weatherLine[0] = '\0';
  appendWeatherForPrompt(forecast, WEATHER_PLACE, weatherLine, sizeof(weatherLine), &used);
  return weatherLine;
}

bool sendWeatherBrief(int64_t now) {
  if (!forecast.valid) return netSendTelegram("Chua lay duoc du bao thoi tiet. Hay thu lai sau it phut.");
  if (!now) now = forecast.hours[0].time;  // clock not synced yet: start of the forecast
  buildWeatherBrief(forecast, profileGet(), WEATHER_PLACE, now, messageBuf, sizeof(messageBuf));
  return netSendTelegram(messageBuf);
}

void checkWeatherNotifications() {
  int64_t now = nowUnix();
  if (!forecast.valid || !now) return;
  PlantProfile profile = profileGet();
  if (weatherBriefDue(weatherNotifier, forecast, profile, now)) sendWeatherBrief(now);
  WeatherAlert alerts[WX_COUNT];
  int n = weatherAlertsDue(weatherNotifier, forecast, profile, now, alerts, WX_COUNT);
  for (int i = 0; i < n; i++) {
    buildWeatherAlertMessage(alerts[i], forecast, profile, messageBuf, sizeof(messageBuf));
    netSendTelegram(messageBuf);
  }
}

bool copyLatest(PlantReadings *out) {
  xSemaphoreTake(readingsMutex, portMAX_DELAY);
  bool ok = haveReadings;
  if (ok) *out = latestReadings;
  xSemaphoreGive(readingsMutex);
  return ok;
}

// Runs `work` with the header showing "sending", then sent/failed.
template <typename Work>
void withSendingStatus(Work work) {
  status = NET_SENDING;
  status = work() ? NET_SENT : NET_FAILED;
}

void sendReport(ReportReason reason) {
  PlantReadings readings;
  if (!copyLatest(&readings)) return;
  PlantProfile profile = profileGet();
  withSendingStatus([&] {
    buildAiPrompt(readings, profile, weatherContext(), promptBuf, sizeof(promptBuf));
    netAskModel(AI_SYSTEM_PROMPT, promptBuf, aiBuf, sizeof(aiBuf));
    buildTelegramMessage(readings, profile, reason, aiBuf, messageBuf, sizeof(messageBuf));
    return netSendTelegram(messageBuf);
  });
}

const char *profileErrorText(ProfileParseResult result) {
  switch (result) {
    case PROFILE_NOT_A_PLANT: return "AI khong nhan ra day la ten mot loai cay. Hay thu ten khac.";
    case PROFILE_MISSING_FIELD: return "AI tra ve thieu thong tin. Hay thu lai.";
    default: return "Khong doc duoc cau tra loi cua AI. Hay thu lai.";
  }
}

// /tree <name>: ask the model for a care profile, validate, apply, confirm.
bool setPlantFromName(const char *name) {
  if (!isSet(OPENCODE_API_KEY)) return netSendTelegram("Chua cai OPENCODE_API_KEY trong config.h.");
  snprintf(messageBuf, sizeof(messageBuf), "Dang tra cuu cach cham soc \"%s\"...", name);
  netSendTelegram(messageBuf);

  if (!netAskModel(PROFILE_SYSTEM_PROMPT, name, aiBuf, sizeof(aiBuf))) {
    netSendTelegram("Khong goi duoc AI luc nay. Hay thu lai sau.");
    return false;
  }
  PlantProfile profile;
  char tip[200];
  ProfileParseResult result = parseProfileJson(aiBuf, name, &profile, tip, sizeof(tip));
  if (result != PROFILE_OK) {
    netSendTelegram(profileErrorText(result));
    return false;
  }

  bool saved = profileSet(profile);
  buildProfileReply(profile, tip, messageBuf, sizeof(messageBuf));
  if (!saved) strlcat(messageBuf, "\n(Canh bao: khong luu duoc, se mat khi tat nguon)", sizeof(messageBuf));
  return netSendTelegram(messageBuf);
}

void requestWatering() {
  portENTER_CRITICAL(&waterMux);
  waterRequested = true;
  portEXIT_CRITICAL(&waterMux);
}

bool sendWaterCheck() {
  PlantReadings readings;
  if (!copyLatest(&readings) || !readings.nodeOnline) {
    return netSendTelegram("Chua co so lieu nuoc tu Arduino. Kiem tra ket noi roi thu lai.");
  }
  buildWaterReport(readings, profileGet(), messageBuf, sizeof(messageBuf));
  return netSendTelegram(messageBuf);
}

void showCurrentPlant() {
  buildProfileReply(profileGet(), "", messageBuf, sizeof(messageBuf));
  netSendTelegram(messageBuf);
}

// Free-text message: one model call both classifies the request (from a fixed
// allow-list, see chat_intent.h) and, for questions, answers it from the live
// readings. Actions are announced before they run, as the owner chose.
bool handleChat(const char *message) {
  PlantReadings readings;
  if (!copyLatest(&readings)) return netSendTelegram("Chua co so lieu cam bien, hay doi vai giay roi nhan lai.");
  if (!isSet(OPENCODE_API_KEY)) return netSendTelegram("Chua cai OPENCODE_API_KEY trong config.h.");
  netSendTyping();
  buildQuestionPrompt(readings, profileGet(), weatherContext(), message, promptBuf, sizeof(promptBuf));
  if (!netAskModel(CHAT_SYSTEM_PROMPT, promptBuf, aiBuf, sizeof(aiBuf))) {
    netSendTelegram("Khong goi duoc AI luc nay. Hay thu lai sau.");
    return false;
  }

  char plant[PLANT_NAME_MAX];
  switch (parseChatReply(aiBuf, plant, sizeof(plant), answerBuf, sizeof(answerBuf))) {
    case INTENT_WATER:
      netSendTelegram("Da hieu: tuoi cay ngay.");
      requestWatering();  // loop() runs it and replies with the real outcome
      return true;
    case INTENT_SET_TREE:
      snprintf(messageBuf, sizeof(messageBuf), "Da hieu: cai loai cay \"%s\".", plant);
      netSendTelegram(messageBuf);
      return setPlantFromName(plant);
    case INTENT_SHOW_TREE:
      showCurrentPlant();
      return true;
    case INTENT_WATER_CHECK:
      return sendWaterCheck();
    case INTENT_REPORT:
      netSendTelegram("Da hieu: gui bao cao tinh trang cay.");
      sendReport(REPORT_BUTTON);
      return status == NET_SENT;
    case INTENT_QUESTION:
    default:
      return netSendTelegram(answerBuf[0] ? answerBuf : "Xin loi, toi chua hieu. Gui /help de xem cac lenh.");
  }
}

void handleMessage(const TelegramMessage &msg) {
  if (msg.chatId != allowedChatId || !msg.text[0]) return;  // only the owner's chat
  char arg[TELEGRAM_TEXT_MAX];  // plant name or question
  switch (parseBotCommand(msg.text, arg, sizeof(arg))) {
    case BOT_TREE_SET: {
      char name[PLANT_NAME_MAX];
      copyUtf8(arg, name, sizeof(name));  // never splits a Vietnamese character
      withSendingStatus([&] { return setPlantFromName(name); });
      break;
    }
    case BOT_TREE_SHOW:
      showCurrentPlant();
      break;
    case BOT_WATER:
      requestWatering();  // loop() runs it and replies with the real outcome
      break;
    case BOT_WATER_CHECK:
      sendWaterCheck();
      break;
    case BOT_WEATHER:
      sendWeatherBrief(nowUnix());
      break;
    case BOT_QUESTION:
      withSendingStatus([&] { return handleChat(arg); });
      break;
    case BOT_HELP:
    case BOT_NONE:
      netSendTelegram(HELP_TEXT);
      break;
  }
}

void drainOutbox() {
  while (xQueueReceive(outbox, &outgoing, 0) == pdTRUE) netSendTelegram(outgoing.text);
}

void pollTelegram() {
  uint8_t timeout = telegramSynced ? TELEGRAM_POLL_SECONDS : 0;
  int n = netGetUpdates(telegramOffset, timeout, inbox, TELEGRAM_BATCH);
  if (n < 0) {
    delay(POLL_ERROR_BACKOFF_MS);
    return;
  }
  for (int i = 0; i < n; i++) {
    telegramOffset = inbox[i].updateId + 1;
    if (telegramSynced) handleMessage(inbox[i]);
  }
  // A negative offset returns only the newest update; once synced, switch to
  // normal paging so bursts of several messages are all delivered.
  if (telegramOffset < 0) telegramOffset = 0;
  telegramSynced = true;
}

bool pickReason(uint32_t bits, unsigned long *lastPeriodicAt, ReportReason *reason) {
  if (bits & NOTIFY_BUTTON) *reason = REPORT_BUTTON;
  else if (millis() - *lastPeriodicAt >= REPORT_INTERVAL_MS) *reason = REPORT_PERIODIC;
  else return false;
  if (*reason == REPORT_PERIODIC) *lastPeriodicAt = millis();
  return true;
}

void netTaskLoop(void *) {
  WiFi.mode(WIFI_STA);
  unsigned long lastPeriodicAt = millis();
  for (;;) {
    bool online = ensureWifi();
    if (online && (status == NET_CONNECTING || status == NET_DISABLED)) status = NET_ONLINE;
    if (online) {
      ensureClock();
      refreshWeather();
      checkWeatherNotifications();
      drainOutbox();
      pollTelegram();  // blocks up to TELEGRAM_POLL_SECONDS
      drainOutbox();
    }

    uint32_t bits = 0;
    xTaskNotifyWait(0, UINT32_MAX, &bits, online ? 0 : pdMS_TO_TICKS(OFFLINE_RETRY_MS));
    ReportReason reason;
    if (!pickReason(bits, &lastPeriodicAt, &reason)) continue;
    if (!online) {
      status = NET_FAILED;
      continue;
    }
    sendReport(reason);
  }
}

}  // namespace

void netBegin() {
  readingsMutex = xSemaphoreCreateMutex();
  if (!isSet(WIFI_SSID) || !isSet(TELEGRAM_BOT_TOKEN) || !isSet(TELEGRAM_CHAT_ID)) {
    status = NET_DISABLED;
    return;
  }
  allowedChatId = strtoll(TELEGRAM_CHAT_ID, nullptr, 10);
  outbox = xQueueCreate(OUTBOX_DEPTH, sizeof(OutboxItem));
  status = NET_CONNECTING;
  xTaskCreatePinnedToCore(netTaskLoop, "net_report", 12 * 1024, nullptr, 1, &netTask, 0);
}

void netPublishReadings(const PlantReadings &readings) {
  if (!readingsMutex) return;
  xSemaphoreTake(readingsMutex, portMAX_DELAY);
  latestReadings = readings;
  haveReadings = true;
  xSemaphoreGive(readingsMutex);
}

void netRequestReport(ReportReason reason) {
  if (netTask) xTaskNotify(netTask, 1u << reason, eSetBits);
}

NetStatus netStatus() { return status; }

bool netNotify(const char *text) {
  if (!outbox) return false;
  OutboxItem item;
  copyUtf8(text, item.text, sizeof(item.text));
  return xQueueSend(outbox, &item, 0) == pdTRUE;
}

bool netTakeWaterRequest() {
  portENTER_CRITICAL(&waterMux);
  bool requested = waterRequested;
  waterRequested = false;
  portEXIT_CRITICAL(&waterMux);
  return requested;
}
