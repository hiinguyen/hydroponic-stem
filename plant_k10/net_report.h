// Background reporting: WiFi, OpenCode Go analysis, Telegram delivery.
// Runs in its own FreeRTOS task so slow HTTPS calls never block the UI loop.
#pragma once
#include "plant_logic.h"
#include "report_text.h"

enum NetStatus : uint8_t {
  NET_DISABLED,    // WiFi or Telegram not configured in config.h
  NET_CONNECTING,
  NET_ONLINE,
  NET_SENDING,
  NET_SENT,
  NET_FAILED,
};

// Starts the network task when config.h has WiFi and Telegram settings.
void netBegin();

// Hands the latest readings to the network task (called from loop()).
void netPublishReadings(const PlantReadings &readings);

// Asks for a report as soon as possible (button press).
void netRequestReport(ReportReason reason);

// Queues a short Telegram message (non-blocking; dropped if the outbox is
// full or the network is not configured). Safe to call from loop().
bool netNotify(const char *text);

// True once per /water command received on Telegram; loop() performs the
// watering and reports the outcome with netNotify().
bool netTakeWaterRequest();

NetStatus netStatus();
