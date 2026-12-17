#include "profile_store.h"

#include <Arduino.h>
#include <Preferences.h>

namespace {

const char NVS_NAMESPACE[] = "plant";
const char NVS_KEY[] = "profile";

SemaphoreHandle_t mutex = nullptr;
PlantProfile active;

// A stored blob is trusted only if its size and schema match this build.
bool loadFromNvs(PlantProfile *out) {
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, true)) return false;
  PlantProfile p;
  size_t n = prefs.getBytes(NVS_KEY, &p, sizeof(p));
  prefs.end();
  if (n != sizeof(p) || p.schema != PROFILE_SCHEMA_VERSION) return false;
  p.name[sizeof(p.name) - 1] = '\0';
  p.displayName[sizeof(p.displayName) - 1] = '\0';
  p.soilMin = clampThirstPct(p.soilMin);
  *out = p;
  return true;
}

bool saveToNvs(const PlantProfile &p) {
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, false)) return false;
  bool ok = prefs.putBytes(NVS_KEY, &p, sizeof(p)) == sizeof(p);
  prefs.end();
  return ok;
}

}  // namespace

void profileStoreBegin() {
  mutex = xSemaphoreCreateMutex();
  if (!loadFromNvs(&active)) active = defaultProfile();
}

PlantProfile profileGet() {
  xSemaphoreTake(mutex, portMAX_DELAY);
  PlantProfile copy = active;
  xSemaphoreGive(mutex);
  return copy;
}

bool profileSet(const PlantProfile &profile) {
  xSemaphoreTake(mutex, portMAX_DELAY);
  active = profile;
  xSemaphoreGive(mutex);
  return saveToNvs(profile);
}
