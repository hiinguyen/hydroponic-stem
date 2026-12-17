// Plant assistant - Arduino Uno sensor + pump node.
// Reads soil, tank, pH, turbidity and rain sensors, drives the pump relay
// with safety interlocks, and serves a fixed-size snapshot as I2C slave 0x08
// to the UNIHIKER K10 (master), which owns display and advice.
//
// Wiring: Rain D2, Tank liquid D3, Relay D4, pH A0, Turbidity A1, Soil A3,
//         I2C SDA A4 / SCL A5 to K10 (K10 provides 3.3V pull-ups).

#include <EEPROM.h>
#include <Wire.h>
#include <PlantProtocol.h>

// ---- Pins ----
const uint8_t PIN_RAIN = 2;       // LOW = raining
const uint8_t PIN_TANK = 3;       // HIGH = water detected in tank
const uint8_t PIN_PUMP = 4;       // HIGH = relay on
const uint8_t PIN_PH = A0;
const uint8_t PIN_TURBIDITY = A1;
const uint8_t PIN_SOIL = A3;

// ---- Calibration (adjust after measuring your own sensors) ----
const int SOIL_RAW_DRY = 640;     // reading with probe in dry air
const int SOIL_RAW_WET = 300;     // reading with probe in water
const float PH_SLOPE = 3.5;       // pH per volt (DFRobot analog pH)
const float PH_OFFSET = 0.0;      // set with pH 7 buffer solution

// ---- Watering policy ----
const unsigned long PUMP_RUN_MS = 5000UL;      // one watering pulse
const unsigned long SOAK_WAIT_MS = 60000UL;    // let water soak in before re-checking
const unsigned long MANUAL_MIN_OFF_MS = 10000UL; // relay rest between manual runs
const uint8_t MAX_AUTO_RUNS_PER_HOUR = 6;      // flood guard if soil reads dry forever
const unsigned long HOUR_MS = 3600000UL;
const int SOIL_FAULT_MARGIN = 60;              // raw beyond dry/wet +- margin = sensor fault
const unsigned long SAMPLE_PERIOD_MS = 1000UL;

// ---- EEPROM layout ----
const int EEPROM_ADDR_MAGIC = 0;
const int EEPROM_ADDR_THIRST = 1;
const uint8_t EEPROM_MAGIC = 0xA7;     // marks a value written by this sketch

const float VREF = 5.0;
const uint8_t ADC_SAMPLES = 10;

// ---- State ----
uint8_t pumpState = PUMP_IDLE;
unsigned long pumpStartedAt = 0;
unsigned long lastPumpStopAt = 0;
bool hasWateredBefore = false;
uint8_t autoRunsThisHour = 0;
unsigned long hourWindowStart = 0;
volatile bool manualWaterRequested = false;
volatile int16_t pendingThirstPct = -1;  // set from I2C ISR, applied in loop()
uint8_t thirstPct = DEFAULT_THIRST_PCT;

uint8_t txBuffer[sizeof(PlantSnapshot)];
volatile bool txReady = false;

int readAveraged(uint8_t pin) {
  long sum = 0;
  for (uint8_t i = 0; i < ADC_SAMPLES; i++) {
    sum += analogRead(pin);
    delay(2);
  }
  return (int)(sum / ADC_SAMPLES);
}

uint16_t rawToMillivolts(int raw) {
  return (uint16_t)((long)raw * (long)(VREF * 1000) / 1023L);
}

uint8_t soilPercent(int raw) {
  long pct = map(raw, SOIL_RAW_DRY, SOIL_RAW_WET, 0, 100);
  return (uint8_t)constrain(pct, 0, 100);
}

bool restedFor(unsigned long ms, unsigned long now) {
  return !hasWateredBefore || now - lastPumpStopAt >= ms;
}

bool soilReadingPlausible(int raw) {
  int lo = min(SOIL_RAW_DRY, SOIL_RAW_WET) - SOIL_FAULT_MARGIN;
  int hi = max(SOIL_RAW_DRY, SOIL_RAW_WET) + SOIL_FAULT_MARGIN;
  return raw >= lo && raw <= hi;
}

bool autoBudgetLeft(unsigned long now) {
  if (now - hourWindowStart >= HOUR_MS) {
    hourWindowStart = now;
    autoRunsThisHour = 0;
  }
  return autoRunsThisHour < MAX_AUTO_RUNS_PER_HOUR;
}

void setPump(uint8_t newState, unsigned long now) {
  if (newState == pumpState) return;
  if (newState == PUMP_IDLE) {
    lastPumpStopAt = now;
    hasWateredBefore = true;
  } else {
    pumpStartedAt = now;
  }
  pumpState = newState;
  digitalWrite(PIN_PUMP, newState == PUMP_IDLE ? LOW : HIGH);
}

bool takeManualRequest() {
  noInterrupts();
  bool manual = manualWaterRequested;
  manualWaterRequested = false;
  interrupts();
  return manual;
}

// Decides the pump state. Tank-empty always wins so the pump never runs dry.
// A manual request is consumed immediately; one that arrives while the pump
// runs or the relay is resting is dropped, never queued.
void updatePump(const PlantSnapshot &s, unsigned long now) {
  bool manual = takeManualRequest();
  bool tankHasWater = s.flags & FLAG_TANK_HAS_WATER;

  if (pumpState != PUMP_IDLE) {
    if (!tankHasWater || now - pumpStartedAt >= PUMP_RUN_MS) setPump(PUMP_IDLE, now);
    return;
  }
  if (!tankHasWater) return;

  if (manual && restedFor(MANUAL_MIN_OFF_MS, now)) {
    setPump(PUMP_MANUAL, now);
    return;
  }

  bool thirsty = s.soilPct < thirstPct;
  bool canAuto = !(s.flags & (FLAG_RAINING | FLAG_SOIL_FAULT | FLAG_WATER_LIMIT));
  if (thirsty && canAuto && restedFor(SOAK_WAIT_MS, now)) {
    autoRunsThisHour++;
    setPump(PUMP_AUTO, now);
  }
}

PlantSnapshot readSensors() {
  PlantSnapshot s = {};
  s.version = PROTOCOL_VERSION;
  if (digitalRead(PIN_RAIN) == LOW) s.flags |= FLAG_RAINING;
  if (digitalRead(PIN_TANK) == HIGH) s.flags |= FLAG_TANK_HAS_WATER;

  s.soilRaw = readAveraged(PIN_SOIL);
  s.soilPct = soilPercent(s.soilRaw);
  if (!soilReadingPlausible(s.soilRaw)) s.flags |= FLAG_SOIL_FAULT;
  if (!autoBudgetLeft(millis())) s.flags |= FLAG_WATER_LIMIT;
  s.phMv = rawToMillivolts(readAveraged(PIN_PH));
  float ph = PH_SLOPE * (s.phMv / 1000.0) + PH_OFFSET;
  s.phX100 = (uint16_t)constrain(ph * 100.0, 0, 1400);
  s.turbidityMv = rawToMillivolts(readAveraged(PIN_TURBIDITY));
  s.thirstPct = thirstPct;
  return s;
}

void publish(PlantSnapshot s) {
  static uint8_t seq = 0;
  s.pumpState = pumpState;
  if (pumpState != PUMP_IDLE) s.flags |= FLAG_PUMP_ON;
  s.seq = ++seq;
  s.checksum = snapshotChecksum(s);

  noInterrupts();
  memcpy(txBuffer, &s, sizeof(s));
  txReady = true;
  interrupts();
}

void printSnapshot(const PlantSnapshot &s) {
  Serial.print(F("Mua=")); Serial.print(s.flags & FLAG_RAINING ? 1 : 0);
  Serial.print(F(" Be=")); Serial.print(s.flags & FLAG_TANK_HAS_WATER ? 1 : 0);
  Serial.print(F(" Dat=")); Serial.print(s.soilPct); Serial.print(F("% raw="));
  Serial.print(s.soilRaw);
  Serial.print(F(" pH=")); Serial.print(s.phX100 / 100.0, 2);
  Serial.print(F(" Duc=")); Serial.print(s.turbidityMv); Serial.print(F("mV"));
  Serial.print(F(" Bom=")); Serial.print(s.pumpState);
  Serial.print(F(" Nguong=")); Serial.print(s.thirstPct); Serial.println('%');
}

// ---- I2C handlers (run in interrupt context, keep short) ----
void onI2cRequest() {
  if (txReady) {
    Wire.write(txBuffer, sizeof(txBuffer));
  } else {
    uint8_t empty[sizeof(PlantSnapshot)] = {0};
    Wire.write(empty, sizeof(empty));
  }
}

void onI2cReceive(int count) {
  (void)count;
  if (!Wire.available()) return;
  uint8_t cmd = Wire.read();
  if (cmd == CMD_WATER_NOW) {
    manualWaterRequested = true;
  } else if (cmd == CMD_SET_THIRST && Wire.available()) {
    pendingThirstPct = Wire.read();
  }
  while (Wire.available()) Wire.read();  // drop anything unexpected
}

uint8_t loadThirstPct() {
  if (EEPROM.read(EEPROM_ADDR_MAGIC) != EEPROM_MAGIC) return DEFAULT_THIRST_PCT;
  return clampThirstPct(EEPROM.read(EEPROM_ADDR_THIRST));
}

// Applies a threshold received over I2C; persists only real changes to save
// EEPROM write cycles.
void applyPendingThirst() {
  noInterrupts();
  int16_t pending = pendingThirstPct;
  pendingThirstPct = -1;
  interrupts();
  if (pending < 0) return;
  uint8_t value = clampThirstPct(pending);
  if (value == thirstPct) return;
  thirstPct = value;
  EEPROM.update(EEPROM_ADDR_THIRST, thirstPct);
  EEPROM.update(EEPROM_ADDR_MAGIC, EEPROM_MAGIC);
}

void setup() {
  Serial.begin(9600);
  // Pull-up: an unplugged rain sensor must read "dry", or it would block
  // auto-watering forever. The module drives the pin LOW when wet.
  pinMode(PIN_RAIN, INPUT_PULLUP);
  pinMode(PIN_TANK, INPUT);
  pinMode(PIN_PUMP, OUTPUT);
  digitalWrite(PIN_PUMP, LOW);
  thirstPct = loadThirstPct();

  Wire.begin(PLANT_NODE_I2C_ADDR);
  // Wire enables 5V internal pull-ups; disable them so the K10's 3.3V bus
  // is not pulled toward 5V. The K10's own pull-ups keep the bus high.
  digitalWrite(SDA, LOW);
  digitalWrite(SCL, LOW);
  Wire.onRequest(onI2cRequest);
  Wire.onReceive(onI2cReceive);

  Serial.println(F("=== Plant node start ==="));
}

void loop() {
  static unsigned long lastSample = 0;
  unsigned long now = millis();
  if (now - lastSample < SAMPLE_PERIOD_MS && pumpState == PUMP_IDLE) return;
  lastSample = now;

  applyPendingThirst();
  PlantSnapshot s = readSensors();
  updatePump(s, millis());
  publish(s);
  printSnapshot(s);
}
