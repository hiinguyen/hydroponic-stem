// Shared I2C protocol between the Uno plant node (slave) and the K10 (master).
// Installed as an Arduino library so both sketches share one copy.
#pragma once
#include <stdint.h>

const uint8_t PLANT_NODE_I2C_ADDR = 0x08;
const uint8_t PROTOCOL_VERSION = 2;

// Auto-water threshold: soil moisture % below which the plant is thirsty.
// The K10 sets it per plant type; the node stores it and echoes it back in
// every snapshot so the two boards can be checked for agreement.
const uint8_t DEFAULT_THIRST_PCT = 35;
const uint8_t THIRST_MIN_PCT = 10;   // never let the soil dry below this
const uint8_t THIRST_MAX_PCT = 80;   // never keep the soil wetter than this

inline uint8_t clampThirstPct(int pct) {
  if (pct < THIRST_MIN_PCT) return THIRST_MIN_PCT;
  if (pct > THIRST_MAX_PCT) return THIRST_MAX_PCT;
  return (uint8_t)pct;
}

// Master -> slave command bytes
const uint8_t CMD_WATER_NOW = 0x01;     // 1 byte
const uint8_t CMD_SET_THIRST = 0x02;    // 2 bytes: command, threshold %

// flags bits
const uint8_t FLAG_RAINING = 1 << 0;
const uint8_t FLAG_TANK_HAS_WATER = 1 << 1;
const uint8_t FLAG_PUMP_ON = 1 << 2;
const uint8_t FLAG_SOIL_FAULT = 1 << 3;   // soil reading out of plausible range
const uint8_t FLAG_WATER_LIMIT = 1 << 4;  // auto-watering paused: hourly cap reached

// pumpState values
const uint8_t PUMP_IDLE = 0;
const uint8_t PUMP_AUTO = 1;
const uint8_t PUMP_MANUAL = 2;

// Little-endian on both AVR and ESP32, so the packed layout matches.
struct __attribute__((packed)) PlantSnapshot {
  uint8_t version;
  uint8_t seq;          // increments every publish; unchanged = stale node
  uint8_t flags;
  uint8_t pumpState;
  uint8_t soilPct;      // 0 = dry, 100 = wet
  uint16_t soilRaw;
  uint16_t phX100;      // pH * 100
  uint16_t phMv;
  uint16_t turbidityMv;
  uint8_t thirstPct;    // auto-water threshold the node is enforcing
  uint8_t checksum;     // XOR of all previous bytes
};

inline uint8_t snapshotChecksum(const PlantSnapshot &s) {
  const uint8_t *p = (const uint8_t *)&s;
  uint8_t x = 0;
  for (unsigned i = 0; i < sizeof(PlantSnapshot) - 1; i++) x ^= p[i];
  return x;
}
