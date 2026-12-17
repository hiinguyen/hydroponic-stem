// Plant assistant - UNIHIKER K10 display + advisor.
// I2C master: polls the Uno plant node (0x08) for soil/tank/pH/turbidity/rain/
// pump, reads the K10's own temperature, humidity and light sensors, and shows
// a dashboard with one headline advice. Button A asks the node to water now
// (the node still refuses if the tank is empty). Button B sends an AI report
// to Telegram; an hourly report is sent automatically. The plant
// type (set with /tree on Telegram) decides every threshold, and its watering
// threshold is pushed to the node, which echoes it back for verification.
// The plant also speaks its state aloud (offline Vietnamese voice lines);
// pressing A and B together makes it speak immediately. Spoken announcements
// are mirrored to Telegram, where /water waters the plant and free-text
// questions are answered by the AI from live readings.

#include "unihiker_k10.h"
#include <PlantProtocol.h>
#include "plant_logic.h"
#include "net_report.h"
#include "profile_store.h"
#include "button_chord.h"
#include "voice.h"
#include "voice_policy.h"
#include "voice_lines.h"
#include "water_outcome.h"
#include "water_quality.h"
#include "config.h"

UNIHIKER_K10 k10;
AHT20 aht20;

const uint8_t SCREEN_DIR = 2;                 // portrait 240x320
const unsigned long REFRESH_MS = 1000;
const unsigned long NODE_TIMEOUT_MS = 5000;   // no fresh snapshot -> offline
const unsigned long THIRST_SYNC_RETRY_MS = 2000;

// ---- Colors ----
const uint32_t COLOR_BG = 0x0E1A12;
const uint32_t COLOR_HEADER = 0x1F5C33;
const uint32_t COLOR_TEXT = 0xFFFFFF;
const uint32_t COLOR_LABEL = 0x9FB8A6;
const uint32_t COLOR_GOOD = 0x4CD964;
const uint32_t COLOR_WARN = 0xFFC233;
const uint32_t COLOR_BAD = 0xFF4D4D;
const uint32_t COLOR_UNKNOWN = 0x808080;

// ---- Layout ----
const int SCREEN_W = 240;
const int SCREEN_H = 320;
const int HEADER_H = 34;
const int ROW_TOP = 42;
const int ROW_H = 26;
const int LABEL_X = 8;
const int VALUE_X = 92;
const int ADVICE_Y = 280;
const int TITLE_X = 8;
const int NET_STATUS_X = 164;  // 24px title of <= 10 chars ends near x=155
const size_t TITLE_LARGE_MAX_CHARS = 10;  // 24px font, ~14.5 px per char
const size_t TITLE_SMALL_MAX_CHARS = 15;  // 16px font, ~10 px per char

struct NodeLink {
  PlantSnapshot snap;
  bool everReceived;
  uint8_t lastSeq;
  unsigned long lastFreshAt;
};

NodeLink node = {};
// Button gestures arrive from the K10's per-button tasks; the chord state is
// shared between them, so it is guarded, and the result is handed to loop().
portMUX_TYPE buttonMux = portMUX_INITIALIZER_UNLOCKED;
ButtonChord buttonChord;
volatile ButtonAction pendingAction = ACTION_NONE;

// One watering request at a time (button A or /water on Telegram). The outcome
// is judged from the node's snapshots, so the user hears what really happened.
struct WaterJob {
  bool active;
  bool fromTelegram;
  bool acked;
  unsigned long startedAt;
};
WaterJob waterJob = {};

VoicePolicy voicePolicy;
WaterMonitor waterMonitor;
Situation currentSituation = SIT_COUNT;  // from the latest refresh

const unsigned long NOTICE_MS = 3000;
const char *notice = nullptr;          // transient message replacing the button hint
uint32_t noticeColor = 0;
unsigned long noticeUntil = 0;

void showNotice(const char *text, uint32_t color) {
  notice = text;
  noticeColor = color;
  noticeUntil = millis() + NOTICE_MS;
}

uint32_t levelColor(Level level) {
  switch (level) {
    case LEVEL_GOOD: return COLOR_GOOD;
    case LEVEL_WARN: return COLOR_WARN;
    case LEVEL_BAD: return COLOR_BAD;
    default: return COLOR_UNKNOWN;
  }
}

// Reads one snapshot; accepts it only when version and checksum match.
bool pollNode(unsigned long now) {
  const uint8_t len = sizeof(PlantSnapshot);
  if (Wire.requestFrom(PLANT_NODE_I2C_ADDR, len) != len) return false;
  PlantSnapshot s;
  uint8_t *p = (uint8_t *)&s;
  for (uint8_t i = 0; i < len; i++) p[i] = Wire.read();
  if (s.version != PROTOCOL_VERSION || s.checksum != snapshotChecksum(s)) return false;

  if (!node.everReceived || s.seq != node.lastSeq) node.lastFreshAt = now;
  node.snap = s;
  node.lastSeq = s.seq;
  node.everReceived = true;
  return true;
}

bool nodeOnline(unsigned long now) {
  return node.everReceived && now - node.lastFreshAt < NODE_TIMEOUT_MS;
}

// Sends a command to the node; returns true once it ACKs (one retry).
bool sendNodeCommand(const uint8_t *bytes, size_t len) {
  for (uint8_t attempt = 0; attempt < 2; attempt++) {
    Wire.beginTransmission(PLANT_NODE_I2C_ADDR);
    Wire.write(bytes, len);
    if (Wire.endTransmission() == 0) return true;
    delay(20);
  }
  return false;
}

bool sendWaterCommand() {
  const uint8_t cmd[] = {CMD_WATER_NOW};
  return sendNodeCommand(cmd, sizeof(cmd));
}

// Keeps the node's auto-water threshold equal to the plant profile. The node
// echoes its threshold in every snapshot, so a lost write is simply retried.
void syncThirstThreshold(const PlantProfile &profile, unsigned long now) {
  static unsigned long lastAttempt = 0;
  if (!nodeOnline(now) || node.snap.thirstPct == profile.soilMin) return;
  if (now - lastAttempt < THIRST_SYNC_RETRY_MS) return;
  lastAttempt = now;
  const uint8_t cmd[] = {CMD_SET_THIRST, profile.soilMin};
  sendNodeCommand(cmd, sizeof(cmd));
}

uint16_t readLightLux() {
  uint8_t buf[4];
  if (k10.readData(LTR303ALS_ADDR, LTR303_DATA_CH1_0, buf, 4) != 4) return 0;
  uint16_t ch1 = (buf[1] << 8) | buf[0];
  uint16_t ch0 = (buf[3] << 8) | buf[2];
  return ltr303Lux(ch0, ch1);
}

PlantReadings collectReadings(unsigned long now) {
  PlantReadings r = {};
  r.nodeOnline = nodeOnline(now);
  const PlantSnapshot &s = node.snap;
  r.tankHasWater = s.flags & FLAG_TANK_HAS_WATER;
  r.raining = s.flags & FLAG_RAINING;
  r.pumpOn = s.flags & FLAG_PUMP_ON;
  r.soilFault = s.flags & FLAG_SOIL_FAULT;
  r.waterLimit = s.flags & FLAG_WATER_LIMIT;
  r.soilPct = s.soilPct;
  r.ph = s.phX100 / 100.0f;
  r.turbidityMv = s.turbidityMv;
  r.tempC = aht20.getData(AHT20::eAHT20TempC);
  r.airHumidityPct = aht20.getData(AHT20::eAHT20HumiRH);
  // The library reports exactly 0/0 until the AHT20 task's first measurement.
  r.climateValid = !(r.tempC == 0.0f && r.airHumidityPct == 0.0f);
  r.lightLux = readLightLux();
  return r;
}

void drawText(const String &text, int x, int y, uint32_t color, bool large = false) {
  Canvas::eFontSize_t font = large ? Canvas::eCNAndENFont24 : Canvas::eCNAndENFont16;
  k10.canvas->canvasText(text, x, y, color, font, 40, false);
}

void drawRow(uint8_t index, const char *label, const String &value, Verdict v) {
  int y = ROW_TOP + index * ROW_H;
  uint32_t color = levelColor(v.level);
  k10.canvas->canvasRectangle(0, y, SCREEN_W, ROW_H, COLOR_BG, COLOR_BG, true);
  k10.canvas->canvasCircle(LABEL_X + 4, y + 10, 4, color, color, true);
  drawText(label, LABEL_X + 14, y + 2, COLOR_LABEL);
  String shown = value.length() ? value + "  " + v.text : String(v.text);
  drawText(shown, VALUE_X, y + 2, color);
}

void drawNodeRows(const PlantReadings &r, const PlantProfile &p) {
  const char *labels[] = {"Dat", "Be nuoc", "pH nuoc", "Do duc", "Troi", "Bom"};
  if (!r.nodeOnline) {
    for (uint8_t i = 0; i < 6; i++) drawRow(i, labels[i], "--", Verdict{LEVEL_UNKNOWN, ""});
    return;
  }
  if (r.soilFault) drawRow(0, labels[0], "--", Verdict{LEVEL_BAD, "Loi cam bien"});
  else drawRow(0, labels[0], String(r.soilPct) + "%", judgeSoil(r.soilPct, p));
  drawRow(1, labels[1], "", judgeTank(r.tankHasWater));
  drawRow(2, labels[2], String(r.ph, 1), judgePh(r.ph, p));
  drawRow(3, labels[3], String(r.turbidityMv / 1000.0f, 2) + "V", judgeTurbidity(r.turbidityMv));
  drawRow(4, labels[4], "", judgeRain(r.raining));
  drawRow(5, labels[5], "", Verdict{LEVEL_GOOD, r.pumpOn ? "Dang tuoi" : "Tat"});
}

void drawK10Rows(const PlantReadings &r, const PlantProfile &p) {
  if (r.climateValid) {
    drawRow(6, "Nhiet do", String(r.tempC, 1) + "C", judgeTemperature(r.tempC, p));
    drawRow(7, "Do am KK", String(r.airHumidityPct, 0) + "%", judgeAirHumidity(r.airHumidityPct, p));
  } else {
    drawRow(6, "Nhiet do", "--", Verdict{LEVEL_UNKNOWN, "Dang doc"});
    drawRow(7, "Do am KK", "--", Verdict{LEVEL_UNKNOWN, "Dang doc"});
  }
  drawRow(8, "Anh sang", String(r.lightLux) + "lx", judgeLight(r.lightLux, p));
}

void drawAdvice(const PlantReadings &r, const PlantProfile &p) {
  Advice a = headlineAdvice(r, p);
  uint32_t color = levelColor(a.level);
  k10.canvas->canvasRectangle(0, ADVICE_Y - 4, SCREEN_W, SCREEN_H - ADVICE_Y + 4, COLOR_BG, COLOR_BG, true);
  k10.canvas->canvasLine(0, ADVICE_Y - 4, SCREEN_W, ADVICE_Y - 4, color);
  drawText(a.text, LABEL_X, ADVICE_Y, color);
  bool noticeActive = notice && (long)(noticeUntil - millis()) > 0;
  if (noticeActive) drawText(notice, LABEL_X, ADVICE_Y + 20, noticeColor);
  else drawText("A:tuoi B:bao cao AB:noi", LABEL_X, ADVICE_Y + 20, COLOR_LABEL);

  uint32_t led = a.level == LEVEL_GOOD ? 0x003300 : (a.level == LEVEL_WARN ? 0x332200 : 0x330000);
  k10.rgb->write(-1, led);
}

// Shows the plant name once one is set; picks the font so it fits left of
// the network status.
void drawHeader(const PlantProfile &p) {
  k10.canvas->canvasRectangle(0, 0, NET_STATUS_X, HEADER_H, COLOR_HEADER, COLOR_HEADER, true);
  String title = p.custom ? String(p.displayName) : String("TRO LY CAY");
  if (title.length() <= TITLE_LARGE_MAX_CHARS) {
    drawText(title, TITLE_X, 5, COLOR_TEXT, true);
  } else {
    drawText(title.substring(0, TITLE_SMALL_MAX_CHARS), TITLE_X, 9, COLOR_TEXT);
  }
}

// Short label (<= 7 chars) so it fits right of the title.
void drawNetStatus() {
  const char *text = "";
  uint32_t color = COLOR_LABEL;
  switch (netStatus()) {
    case NET_DISABLED: text = "No WiFi"; break;
    case NET_CONNECTING: text = "WiFi.."; break;
    case NET_ONLINE: text = "Online"; color = COLOR_GOOD; break;
    case NET_SENDING: text = "Gui AI"; color = COLOR_WARN; break;
    case NET_SENT: text = "Da gui"; color = COLOR_GOOD; break;
    case NET_FAILED: text = "Loi gui"; color = COLOR_BAD; break;
  }
  k10.canvas->canvasRectangle(NET_STATUS_X, 0, SCREEN_W - NET_STATUS_X, HEADER_H, COLOR_HEADER, COLOR_HEADER, true);
  drawText(text, NET_STATUS_X, 9, color);
}

void onButtonEvent(bool isA, bool pressed) {
  portENTER_CRITICAL(&buttonMux);
  if (pressed) {
    chordPress(buttonChord, isA);
  } else {
    ButtonAction action = chordRelease(buttonChord, isA);
    if (action != ACTION_NONE) pendingAction = action;
  }
  portEXIT_CRITICAL(&buttonMux);
}

void onAPressed() { onButtonEvent(true, true); }
void onAReleased() { onButtonEvent(true, false); }
void onBPressed() { onButtonEvent(false, true); }
void onBReleased() { onButtonEvent(false, false); }

ButtonAction takePendingAction() {
  portENTER_CRITICAL(&buttonMux);
  ButtonAction action = pendingAction;
  pendingAction = ACTION_NONE;
  portEXIT_CRITICAL(&buttonMux);
  return action;
}

void requestReportFromButton() {
  if (netStatus() == NET_DISABLED) {
    showNotice("Chua cai WiFi/Telegram", COLOR_WARN);
  } else {
    netRequestReport(REPORT_BUTTON);
    showNotice("Dang gui bao cao AI...", COLOR_GOOD);
  }
}

void speakNow() {
  if (currentSituation == SIT_COUNT) return;
  if (voiceSay(currentSituation)) voiceMarkSpoken(voicePolicy, currentSituation, millis());
}

void startWatering(bool fromTelegram, unsigned long now) {
  if (waterJob.active) {
    if (fromTelegram) netNotify("Dang xu ly lenh tuoi truoc do, doi vai giay.");
    return;
  }
  waterJob = {true, fromTelegram, sendWaterCommand(), now};
  if (!fromTelegram) showNotice("Dang gui lenh tuoi...", COLOR_LABEL);
}

void updateWatering(unsigned long now) {
  if (!waterJob.active) return;
  bool pumpOn = node.snap.flags & FLAG_PUMP_ON;
  bool tankHasWater = node.snap.flags & FLAG_TANK_HAS_WATER;
  WaterOutcome outcome = waterOutcome(waterJob.acked, nodeOnline(now), pumpOn, tankHasWater,
                                      now - waterJob.startedAt);
  if (outcome == WATER_PENDING) return;
  waterJob.active = false;
  if (waterJob.fromTelegram) netNotify(waterOutcomeTelegramText(outcome));
  else showNotice(waterOutcomeScreenText(outcome), outcome == WATER_STARTED ? COLOR_GOOD : COLOR_BAD);
}

// Tells the owner on Telegram when the tank water stops (or starts again)
// being fit for the plant, with remedies.
void checkWaterSource(const PlantReadings &r, const PlantProfile &profile, unsigned long now) {
  if (!r.nodeOnline) return;
  WaterNotice notice = waterMonitorUpdate(waterMonitor, assessWater(r, profile), now);
  if (notice == WATER_NOTICE_PROBLEM) {
    static char report[1200];
    buildWaterReport(r, profile, report, sizeof(report));
    netNotify(report);
  } else if (notice == WATER_NOTICE_RESOLVED) {
    netNotify("[Nguon nuoc] Nuoc trong be da phu hop tro lai, co the dung de tuoi.");
  }
}

// Returns true if a button gesture was handled (the screen should redraw).
bool handleButtons() {
  switch (takePendingAction()) {
    case ACTION_A:
      startWatering(false, millis());
      return true;
    case ACTION_B:
      requestReportFromButton();
      return true;
    case ACTION_AB:
      speakNow();
      return false;
    default:
      return false;
  }
}

// Speaks automatic announcements aloud and mirrors them to Telegram.
void maybeSpeak(Situation situation, unsigned long now) {
  Situation say = voiceDecide(voicePolicy, situation, now);
  if (say == SIT_COUNT) return;
  voiceSay(say);
  const char *line = voiceLineText(say);
  if (!line) return;
  char text[200];
  buildVoiceNotice(line, text, sizeof(text));
  netNotify(text);
}

void setup() {
  k10.begin();
  k10.initScreen(SCREEN_DIR);
  k10.creatCanvas();
  k10.setScreenBackground(COLOR_BG);
  k10.canvas->canvasClear();
  k10.buttonA->setPressedCallback(onAPressed);
  k10.buttonA->setUnPressedCallback(onAReleased);
  k10.buttonB->setPressedCallback(onBPressed);
  k10.buttonB->setUnPressedCallback(onBReleased);
  profileStoreBegin();
  voiceBegin();
  netBegin();
  k10.canvas->updateCanvas();
}

void loop() {
  static unsigned long lastRefresh = 0;
  if (handleButtons()) lastRefresh = 0;  // redraw now so feedback is immediate

  unsigned long now = millis();
  if (now - lastRefresh < REFRESH_MS) {
    delay(20);
    return;
  }
  lastRefresh = now;

  pollNode(now);
  if (netTakeWaterRequest()) startWatering(true, now);
  updateWatering(now);
  PlantProfile profile = profileGet();
  syncThirstThreshold(profile, now);
  PlantReadings r = collectReadings(now);
  drawHeader(profile);
  drawNodeRows(r, profile);
  drawK10Rows(r, profile);
  drawAdvice(r, profile);
  drawNetStatus();
  k10.canvas->updateCanvas();

  netPublishReadings(r);
  currentSituation = headlineAdvice(r, profile).situation;
  maybeSpeak(currentSituation, now);
  checkWaterSource(r, profile, now);
}
