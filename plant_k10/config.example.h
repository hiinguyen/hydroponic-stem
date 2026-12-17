// Network and API settings for the K10 plant assistant.
// Template: copy to config.h (git-ignored) and fill in your secrets locally.
// Leave a value as "" to disable that feature (the dashboard still works).
#pragma once

// WiFi (2.4 GHz only; the ESP32-S3 has no 5 GHz radio)
#define WIFI_SSID ""
#define WIFI_PASSWORD ""

// OpenCode Go: create a key at https://opencode.ai/console (starts with oc_sk_)
#define OPENCODE_API_KEY ""
// Any chat model listed at https://opencode.ai/inference/go/v1/models whose
// "api" includes "chat-completions".
#define OPENCODE_MODEL "deepseek-v4.1-flash"

// Telegram: token from @BotFather; chat id from
// https://api.telegram.org/bot<TOKEN>/getUpdates after messaging the bot.
#define TELEGRAM_BOT_TOKEN ""
#define TELEGRAM_CHAT_ID ""

// Weather (Open-Meteo, no key needed): location of the plant.
#define WEATHER_LATITUDE ""
#define WEATHER_LONGITUDE ""
#define WEATHER_PLACE ""

// Report schedule
#define REPORT_INTERVAL_MINUTES 60      // periodic AI report
