// Active plant profile, shared by the UI loop and the network task and
// persisted in NVS so it survives power loss.
#pragma once
#include "plant_profile.h"

// Loads the saved profile (or defaults). Call once from setup().
void profileStoreBegin();

// Thread-safe copy of the active profile.
PlantProfile profileGet();

// Replaces the active profile and saves it. Returns false if saving failed
// (the profile is still applied for this session).
bool profileSet(const PlantProfile &profile);
