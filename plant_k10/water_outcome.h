// Decides what actually happened after a "water now" command, by watching the
// node's snapshots rather than trusting the I2C ACK alone: the node may accept
// the command yet refuse to run the pump (empty tank, relay resting).
// Pure logic, unit-tested on the host.
#pragma once
#include <stdint.h>

const unsigned long WATER_CONFIRM_TIMEOUT_MS = 4000;  // node samples every ~1 s

enum WaterOutcome : uint8_t {
  WATER_PENDING,       // keep watching
  WATER_STARTED,       // pump is running
  WATER_NODE_OFFLINE,  // no fresh data from the Arduino
  WATER_NOT_ACKED,     // the command never reached the Arduino
  WATER_TANK_EMPTY,    // refused: protects the pump from running dry
  WATER_REFUSED,       // accepted but pump stayed off (relay resting after a run)
};

inline WaterOutcome waterOutcome(bool acked, bool nodeOnline, bool pumpOn, bool tankHasWater,
                                 unsigned long elapsedMs) {
  if (!nodeOnline) return WATER_NODE_OFFLINE;
  if (!acked) return WATER_NOT_ACKED;
  if (pumpOn) return WATER_STARTED;
  if (!tankHasWater) return WATER_TANK_EMPTY;
  if (elapsedMs < WATER_CONFIRM_TIMEOUT_MS) return WATER_PENDING;
  return WATER_REFUSED;
}

// Short ASCII text for the K10 screen (no Vietnamese glyphs in its font).
inline const char *waterOutcomeScreenText(WaterOutcome o) {
  switch (o) {
    case WATER_STARTED: return "Dang tuoi cay...";
    case WATER_NODE_OFFLINE: return "Mat ket noi Arduino!";
    case WATER_NOT_ACKED: return "Khong gui duoc lenh!";
    case WATER_TANK_EMPTY: return "Be het nuoc, khong tuoi";
    case WATER_REFUSED: return "Vua tuoi xong, doi chut";
    default: return "";
  }
}

// Reply for a /water request on Telegram.
inline const char *waterOutcomeTelegramText(WaterOutcome o) {
  switch (o) {
    case WATER_STARTED: return "Dang tuoi cay (khoang 5 giay).";
    case WATER_NODE_OFFLINE: return "Khong tuoi duoc: K10 mat ket noi voi Arduino.";
    case WATER_NOT_ACKED: return "Khong tuoi duoc: lenh khong den duoc Arduino. Kiem tra day I2C.";
    case WATER_TANK_EMPTY: return "Khong tuoi: be het nuoc (bom khong chay khi can de bao ve bom). Hay do them nuoc.";
    case WATER_REFUSED: return "Khong tuoi: bom vua chay xong, can nghi it nhat 10 giay. Thu lai sau.";
    default: return "";
  }
}
