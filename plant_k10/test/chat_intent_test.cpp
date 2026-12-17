// Host-side tests for chat_intent.h.
// Run from this folder:
//   g++ -std=c++17 -Wall -Wextra -I.. -I../../libraries/PlantProtocol/src -I../../libraries/ArduinoJson/src chat_intent_test.cpp -o /tmp/chat_intent_test && /tmp/chat_intent_test
#include <cstdio>
#include <cstring>
#include "chat_intent.h"

static int failures = 0;

#define EXPECT_TRUE(cond)                                                \
  do {                                                                   \
    if (!(cond)) {                                                       \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
      failures++;                                                        \
    }                                                                    \
  } while (0)

static char plant[48];
static char answer[256];

static ChatIntent parse(const char *text) {
  return parseChatReply(text, plant, sizeof(plant), answer, sizeof(answer));
}

static void test_water_intent() {
  EXPECT_TRUE(parse("{\"intent\":\"water\"}") == INTENT_WATER);
}

static void test_set_tree_carries_the_plant() {
  EXPECT_TRUE(parse("{\"intent\":\"set_tree\",\"plant\":\"rau mu\xe1\xbb\x91ng\"}") == INTENT_SET_TREE);
  EXPECT_TRUE(std::strcmp(plant, "rau mu\xe1\xbb\x91ng") == 0);
}

static void test_set_tree_without_plant_shows_current() {
  EXPECT_TRUE(parse("{\"intent\":\"set_tree\",\"plant\":\"\"}") == INTENT_SHOW_TREE);
}

static void test_show_tree_and_report() {
  EXPECT_TRUE(parse("{\"intent\":\"show_tree\"}") == INTENT_SHOW_TREE);
  EXPECT_TRUE(parse("{\"intent\":\"report\"}") == INTENT_REPORT);
  EXPECT_TRUE(parse("{\"intent\":\"water_check\"}") == INTENT_WATER_CHECK);
}

static void test_question_carries_the_answer() {
  EXPECT_TRUE(parse("```json\n{\"intent\":\"question\",\"answer\":\"C\xc3\xa2y \xe1\xbb\x95n.\"}\n```") ==
              INTENT_QUESTION);
  EXPECT_TRUE(std::strcmp(answer, "C\xc3\xa2y \xe1\xbb\x95n.") == 0);
}

static void test_unknown_intent_is_never_executed() {
  EXPECT_TRUE(parse("{\"intent\":\"delete_everything\",\"answer\":\"x\"}") == INTENT_QUESTION);
  EXPECT_TRUE(parse("{\"intent\":\"WATER\"}") == INTENT_QUESTION);  // exact names only
  EXPECT_TRUE(parse("{\"answer\":\"no intent\"}") == INTENT_QUESTION);
}

static void test_prose_reply_becomes_the_answer() {
  EXPECT_TRUE(parse("  Cay cua ban dang khat.") == INTENT_QUESTION);
  EXPECT_TRUE(std::strcmp(answer, "Cay cua ban dang khat.") == 0);
}

static void test_broken_json_becomes_the_answer() {
  EXPECT_TRUE(parse("{\"intent\":\"water\"") == INTENT_QUESTION);  // never water on garbage
}

int main() {
  test_water_intent();
  test_set_tree_carries_the_plant();
  test_set_tree_without_plant_shows_current();
  test_show_tree_and_report();
  test_question_carries_the_answer();
  test_unknown_intent_is_never_executed();
  test_prose_reply_becomes_the_answer();
  test_broken_json_becomes_the_answer();
  std::printf(failures ? "%d test(s) FAILED\n" : "All tests passed\n", failures);
  return failures ? 1 : 0;
}
