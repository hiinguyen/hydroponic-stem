// Plays the plant's embedded Vietnamese voice lines on the K10 speaker.
// Playback runs in its own task, so the UI never blocks while speaking.
#pragma once
#include "plant_logic.h"

// Starts the playback task. Call once from setup(), after k10.begin().
void voiceBegin();

// Queues a line; returns false if one is already playing or queued.
bool voiceSay(Situation situation);
