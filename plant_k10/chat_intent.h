// Turns the model's reply to a free-text Telegram message into an action.
// The model answers with JSON: {"intent": ..., "plant": ..., "answer": ...}.
// Only the intents listed here can ever be executed; anything unexpected
// degrades to a plain answer. Pure logic (ArduinoJson only), host-tested.
#pragma once
#include <ArduinoJson.h>
#include <string.h>
#include "plant_profile.h"

enum ChatIntent : uint8_t {
  INTENT_QUESTION,   // answer the user (answer text provided)
  INTENT_WATER,      // water the plant now
  INTENT_SET_TREE,   // set the plant type (plant name provided)
  INTENT_SHOW_TREE,  // show the current plant type and thresholds
  INTENT_REPORT,     // send a full status report
  INTENT_WATER_CHECK,  // analyse the tank water and suggest fixes
};

inline ChatIntent intentFromName(const char *name) {
  if (!name) return INTENT_QUESTION;
  if (strcmp(name, "water") == 0) return INTENT_WATER;
  if (strcmp(name, "set_tree") == 0) return INTENT_SET_TREE;
  if (strcmp(name, "show_tree") == 0) return INTENT_SHOW_TREE;
  if (strcmp(name, "report") == 0) return INTENT_REPORT;
  if (strcmp(name, "water_check") == 0) return INTENT_WATER_CHECK;
  return INTENT_QUESTION;
}

// Parses the reply. Prose without JSON is treated as the answer itself, so a
// model that ignores the format still produces a useful reply.
inline ChatIntent parseChatReply(const char *text, char *plantOut, size_t plantSize, char *answerOut,
                                 size_t answerSize) {
  if (plantSize) plantOut[0] = '\0';
  if (answerSize) answerOut[0] = '\0';
  const char *start = strchr(text, '{');
  const char *end = strrchr(text, '}');
  JsonDocument doc;
  bool parsed = start && end && end > start && !deserializeJson(doc, start, (size_t)(end - start + 1));
  if (!parsed) {
    while (*text == ' ' || *text == '\n') text++;
    copyUtf8(text, answerOut, answerSize);
    return INTENT_QUESTION;
  }

  ChatIntent intent = intentFromName(doc["intent"] | "");
  copyUtf8(doc["plant"] | "", plantOut, plantSize);
  copyUtf8(doc["answer"] | "", answerOut, answerSize);
  if (intent == INTENT_SET_TREE && !plantOut[0]) intent = INTENT_SHOW_TREE;  // no name given
  return intent;
}
