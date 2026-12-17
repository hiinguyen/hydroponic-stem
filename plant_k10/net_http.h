// HTTPS clients for OpenCode Go and the Telegram Bot API. Blocking calls:
// use only from the network task.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <WString.h>

// Sends one system + user message to the configured model. Leaves `out`
// empty and returns false on any failure.
bool netAskModel(const char *systemPrompt, const char *userPrompt, char *out, size_t size);

// Sends plain text to the configured chat.
bool netSendTelegram(const char *text);

// Shows "typing..." in the chat while a slow answer is being prepared.
void netSendTyping();

const size_t TELEGRAM_TEXT_MAX = 200;  // longer commands are truncated

struct TelegramMessage {
  int64_t updateId;
  int64_t chatId;
  char text[TELEGRAM_TEXT_MAX];
};

// GETs a URL over verified HTTPS. Returns the HTTP status (<0 on error).
int netHttpGet(const char *url, String *response);

// Long-polls getUpdates. Returns the number of messages written to `out`
// (0..max), or -1 on error. offset < 0 fetches only the newest update.
int netGetUpdates(int64_t offset, uint8_t timeoutSec, TelegramMessage *out, int max);
