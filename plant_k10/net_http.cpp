#include "net_http.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <initializer_list>

#include "config.h"
#include "plant_profile.h"
#include "root_certs.h"

namespace {

const char OPENCODE_CHAT_URL[] = "https://opencode.ai/inference/go/openai/v1/chat/completions";
const char TELEGRAM_API_HOST[] = "https://api.telegram.org/bot";
const char USER_AGENT[] = "plant-assistant-k10/1.0";

const uint16_t HTTP_CONNECT_TIMEOUT_MS = 10000;
const uint16_t AI_RESPONSE_TIMEOUT_MS = 60000;   // reasoning models can be slow
const uint16_t TELEGRAM_TIMEOUT_MS = 15000;
const uint16_t POLL_GRACE_MS = 10000;            // on top of the long-poll timeout
const int AI_MAX_TOKENS = 2000;                  // room for reasoning + answer

struct Header {
  const char *name;
  String value;
};

// OpenCode Go routes and caches by a stable per-conversation session id.
// Every request shares the same system prompts, so one id per device is used.
const String &opencodeSessionId() {
  static String id = String("plant-k10-") + String((uint32_t)ESP.getEfuseMac(), HEX);
  return id;
}

String telegramUrl(const char *method) {
  return String(TELEGRAM_API_HOST) + TELEGRAM_BOT_TOKEN + "/" + method;
}

// POSTs JSON over verified HTTPS. Returns the HTTP status (<0 on transport error).
int postJson(const String &url, std::initializer_list<Header> headers, const String &body,
             uint16_t timeoutMs, String *response) {
  WiFiClientSecure client;
  client.setCACert(ROOT_CA_BUNDLE);
  HTTPClient http;
  http.setConnectTimeout(HTTP_CONNECT_TIMEOUT_MS);
  http.setTimeout(timeoutMs);
  http.setUserAgent(USER_AGENT);
  if (!http.begin(client, url)) return -1;
  http.addHeader("Content-Type", "application/json");
  for (const Header &h : headers) http.addHeader(h.name, h.value);
  int code = http.POST(body);
  if (response && code > 0) *response = http.getString();
  http.end();
  return code;
}

}  // namespace

int netHttpGet(const char *url, String *response) {
  WiFiClientSecure client;
  client.setCACert(ROOT_CA_BUNDLE);
  HTTPClient http;
  http.setConnectTimeout(HTTP_CONNECT_TIMEOUT_MS);
  http.setTimeout(TELEGRAM_TIMEOUT_MS);
  http.setUserAgent(USER_AGENT);
  if (!http.begin(client, url)) return -1;
  int code = http.GET();
  if (response && code > 0) *response = http.getString();
  http.end();
  return code;
}

bool netAskModel(const char *systemPrompt, const char *userPrompt, char *out, size_t size) {
  out[0] = '\0';
  if (!OPENCODE_API_KEY[0]) return false;

  JsonDocument req;
  req["model"] = OPENCODE_MODEL;
  req["max_tokens"] = AI_MAX_TOKENS;
  JsonArray messages = req["messages"].to<JsonArray>();
  JsonObject sys = messages.add<JsonObject>();
  sys["role"] = "system";
  sys["content"] = systemPrompt;
  JsonObject user = messages.add<JsonObject>();
  user["role"] = "user";
  user["content"] = userPrompt;
  String body;
  serializeJson(req, body);

  String response;
  int code = postJson(OPENCODE_CHAT_URL,
                      {{"Authorization", String("Bearer ") + OPENCODE_API_KEY},
                       {"x-opencode-session", opencodeSessionId()}},
                      body, AI_RESPONSE_TIMEOUT_MS, &response);
  if (code != 200) {
    Serial.printf("[net] OpenCode HTTP %d: %.200s\n", code, response.c_str());
    return false;
  }

  JsonDocument filter;
  filter["choices"][0]["message"]["content"] = true;
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, response, DeserializationOption::Filter(filter));
  if (err) {
    Serial.printf("[net] OpenCode JSON error: %s\n", err.c_str());
    return false;
  }
  copyUtf8(doc["choices"][0]["message"]["content"] | "", out, size);
  return out[0] != '\0';
}

bool netSendTelegram(const char *text) {
  JsonDocument req;
  req["chat_id"] = TELEGRAM_CHAT_ID;
  req["text"] = text;
  String body;
  serializeJson(req, body);

  String response;
  int code = postJson(telegramUrl("sendMessage"), {}, body, TELEGRAM_TIMEOUT_MS, &response);
  if (code != 200) Serial.printf("[net] Telegram HTTP %d: %.200s\n", code, response.c_str());
  return code == 200;
}

void netSendTyping() {
  JsonDocument req;
  req["chat_id"] = TELEGRAM_CHAT_ID;
  req["action"] = "typing";
  String body;
  serializeJson(req, body);
  postJson(telegramUrl("sendChatAction"), {}, body, TELEGRAM_TIMEOUT_MS, nullptr);
}

int netGetUpdates(int64_t offset, uint8_t timeoutSec, TelegramMessage *out, int max) {
  JsonDocument req;
  req["offset"] = offset;
  req["timeout"] = timeoutSec;
  req["limit"] = max;
  req["allowed_updates"][0] = "message";
  String body;
  serializeJson(req, body);

  String response;
  uint16_t timeoutMs = (uint16_t)timeoutSec * 1000 + POLL_GRACE_MS;
  int code = postJson(telegramUrl("getUpdates"), {}, body, timeoutMs, &response);
  if (code != 200) {
    Serial.printf("[net] getUpdates HTTP %d: %.200s\n", code, response.c_str());
    return -1;
  }

  JsonDocument filter;
  filter["ok"] = true;
  filter["result"][0]["update_id"] = true;
  filter["result"][0]["message"]["chat"]["id"] = true;
  filter["result"][0]["message"]["text"] = true;
  JsonDocument doc;
  if (deserializeJson(doc, response, DeserializationOption::Filter(filter)) || !(doc["ok"] | false)) return -1;

  int n = 0;
  for (JsonObjectConst update : doc["result"].as<JsonArrayConst>()) {
    if (n >= max) break;
    TelegramMessage &m = out[n++];
    m.updateId = update["update_id"] | (int64_t)0;
    m.chatId = update["message"]["chat"]["id"] | (int64_t)0;
    copyUtf8(update["message"]["text"] | "", m.text, sizeof(m.text));
  }
  return n;
}
