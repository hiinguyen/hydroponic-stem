// Decides when the plant speaks. Pure logic, unit-tested on the host.
//
// Rules:
//  - Say nothing during start-up warm-up while sensors settle.
//  - A new situation must hold steady for a few seconds before it is spoken,
//    so a reading hovering around a threshold does not make the plant chatter.
//    Watering is exempt: the pump state is exact and runs only a few seconds.
//  - Speak when the steady situation differs from the last one spoken
//    (including recovering to "happy", which thanks the user).
//  - The same line is not repeated within a cooldown, so the auto-watering
//    cycle (thirsty -> watering -> thirsty ...) does not loop the voice.
//  - An unresolved problem is repeated as a reminder; "happy" never is.
//  - Always leave a minimum gap between two lines.
#pragma once
#include "plant_logic.h"

const unsigned long VOICE_WARMUP_MS = 10000;
const unsigned long VOICE_STABLE_MS = 5000;
const unsigned long VOICE_MIN_GAP_MS = 20000;
const unsigned long VOICE_SAME_LINE_COOLDOWN_MS = 10UL * 60UL * 1000UL;
const unsigned long VOICE_REMIND_MS = 30UL * 60UL * 1000UL;

struct VoicePolicy {
  Situation candidate = SIT_COUNT;   // latest observed situation
  unsigned long candidateSince = 0;
  Situation lastSpoken = SIT_COUNT;  // SIT_COUNT = nothing spoken yet
  unsigned long lastSpokeAt = 0;
  bool spokenEver[SIT_COUNT] = {};
  unsigned long spokenAt[SIT_COUNT] = {};
};

// Records that `s` was spoken at `now` (also used for on-demand speech).
inline void voiceMarkSpoken(VoicePolicy &p, Situation s, unsigned long now) {
  p.lastSpoken = s;
  p.lastSpokeAt = now;
  p.spokenEver[s] = true;
  p.spokenAt[s] = now;
}

// Returns the situation to speak now, or SIT_COUNT to stay quiet.
inline Situation voiceDecide(VoicePolicy &p, Situation current, unsigned long now) {
  if (current >= SIT_COUNT) return SIT_COUNT;
  if (current != p.candidate) {
    p.candidate = current;
    p.candidateSince = now;
  }
  unsigned long stableFor = (current == SIT_WATERING) ? 0 : VOICE_STABLE_MS;
  if (now < VOICE_WARMUP_MS || now - p.candidateSince < stableFor) return SIT_COUNT;

  bool spokeBefore = p.lastSpoken != SIT_COUNT;
  if (spokeBefore && now - p.lastSpokeAt < VOICE_MIN_GAP_MS) return SIT_COUNT;

  unsigned long sinceThisLine = now - p.spokenAt[current];
  bool changed = current != p.lastSpoken;
  bool shouldSpeak;
  if (!p.spokenEver[current]) shouldSpeak = true;
  else if (changed) shouldSpeak = sinceThisLine >= VOICE_SAME_LINE_COOLDOWN_MS;
  else shouldSpeak = current != SIT_HAPPY && sinceThisLine >= VOICE_REMIND_MS;
  if (!shouldSpeak) return SIT_COUNT;

  voiceMarkSpoken(p, current, now);
  return current;
}
