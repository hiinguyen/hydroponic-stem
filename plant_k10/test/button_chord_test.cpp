// Host-side tests for button_chord.h.
// Run from this folder:
//   g++ -std=c++17 -Wall -Wextra -I.. button_chord_test.cpp -o /tmp/button_chord_test && /tmp/button_chord_test
#include <cstdio>
#include "button_chord.h"

static int failures = 0;

#define EXPECT_EQ(actual, expected)                                         \
  do {                                                                      \
    if ((actual) != (expected)) {                                           \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #actual);         \
      failures++;                                                           \
    }                                                                       \
  } while (0)

static void test_single_presses() {
  ButtonChord c;
  chordPress(c, true);
  EXPECT_EQ(chordRelease(c, true), ACTION_A);
  chordPress(c, false);
  EXPECT_EQ(chordRelease(c, false), ACTION_B);
}

static void test_chord_fires_only_ab() {
  ButtonChord c;
  chordPress(c, true);
  chordPress(c, false);
  EXPECT_EQ(chordRelease(c, true), ACTION_NONE);   // B still held
  EXPECT_EQ(chordRelease(c, false), ACTION_AB);
}

static void test_overlapping_presses_count_as_chord() {
  ButtonChord c;
  chordPress(c, true);
  chordPress(c, false);
  EXPECT_EQ(chordRelease(c, false), ACTION_NONE);  // A still held
  EXPECT_EQ(chordRelease(c, true), ACTION_AB);
}

static void test_state_resets_between_gestures() {
  ButtonChord c;
  chordPress(c, true);
  chordPress(c, false);
  chordRelease(c, true);
  chordRelease(c, false);
  chordPress(c, true);
  EXPECT_EQ(chordRelease(c, true), ACTION_A);
}

static void test_stray_release_does_nothing() {
  ButtonChord c;
  EXPECT_EQ(chordRelease(c, true), ACTION_NONE);
}

int main() {
  test_single_presses();
  test_chord_fires_only_ab();
  test_overlapping_presses_count_as_chord();
  test_state_resets_between_gestures();
  test_stray_release_does_nothing();
  std::printf(failures ? "%d test(s) FAILED\n" : "All tests passed\n", failures);
  return failures ? 1 : 0;
}
