// Kiem tra 5 cam bien: Mua D2, Chat long D3, pH A0, Do duc A1, Do am dat A3
// Mo Serial Monitor 9600 baud.

const uint8_t PIN_RAIN = 2;
const uint8_t PIN_LIQUID = 3;
const uint8_t PIN_PH = A0;
const uint8_t PIN_TURBIDITY = A1;
const uint8_t PIN_SOIL = A3;

const float VREF = 5.0;
const float PH_OFFSET = 0.0;  // hieu chinh voi dung dich chuan pH 7
const uint8_t SAMPLES = 10;

float readVoltage(uint8_t pin) {
  long sum = 0;
  for (uint8_t i = 0; i < SAMPLES; i++) {
    sum += analogRead(pin);
    delay(5);
  }
  return (sum / (float)SAMPLES) * VREF / 1023.0;
}

void setup() {
  Serial.begin(9600);
  pinMode(PIN_RAIN, INPUT);
  pinMode(PIN_LIQUID, INPUT);
  Serial.println(F("=== Sensor check start ==="));
}

void loop() {
  int rain = digitalRead(PIN_RAIN);
  int liquid = digitalRead(PIN_LIQUID);
  float vPh = readVoltage(PIN_PH);
  float vTurb = readVoltage(PIN_TURBIDITY);
  int soilRaw = analogRead(PIN_SOIL);

  Serial.print(F("Mua(D2)="));
  Serial.print(rain);
  Serial.print(rain == LOW ? F(" [CO MUA]") : F(" [kho]"));
  Serial.print(F(" | ChatLong(D3)="));
  Serial.print(liquid);
  Serial.print(F(" | pH(A0) V="));
  Serial.print(vPh, 2);
  Serial.print(F(" pH="));
  Serial.print(3.5 * vPh + PH_OFFSET, 2);
  Serial.print(F(" | DoDuc(A1) V="));
  Serial.print(vTurb, 2);
  Serial.print(F(" | DoAmDat(A3) raw="));
  Serial.println(soilRaw);

  delay(1000);
}
