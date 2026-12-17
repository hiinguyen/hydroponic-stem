// Turns raw A/B press/release events into one action per gesture, so that
// pressing A and B together means "A+B" and never also fires A or B alone.
// The action is decided when the last held button is released.
// Pure logic, unit-tested on the host; callers serialise access.
#pragma once
#include <stdint.h>

enum ButtonAction : uint8_t { ACTION_NONE, ACTION_A, ACTION_B, ACTION_AB };

struct ButtonChord {
  bool aDown = false;
  bool bDown = false;
  bool aInGesture = false;
  bool bInGesture = false;
};

inline void chordPress(ButtonChord &c, bool isA) {
  if (isA) {
    c.aDown = true;
    c.aInGesture = true;
  } else {
    c.bDown = true;
    c.bInGesture = true;
  }
}

// Returns the gesture's action once both buttons are up, else ACTION_NONE.
inline ButtonAction chordRelease(ButtonChord &c, bool isA) {
  if (isA) c.aDown = false;
  else c.bDown = false;
  if (c.aDown || c.bDown) return ACTION_NONE;

  ButtonAction action = ACTION_NONE;
  if (c.aInGesture && c.bInGesture) action = ACTION_AB;
  else if (c.aInGesture) action = ACTION_A;
  else if (c.bInGesture) action = ACTION_B;
  c.aInGesture = c.bInGesture = false;
  return action;
}
