#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <BH1750.h>

// Diagnostic firmware: leave the pump driver disconnected.
constexpr int SDA_PIN = 21, SCL_PIN = 22, SOIL_PIN = 34, WATER_PIN = 25, SERVO_PIN = 19;
Adafruit_SSD1306 display(128, 64, &Wire, -1);
BH1750 lightMeter;
bool displayReady = false, lightReady = false;
int servoIndex = 0;
const int servoAngles[] = {0, 45, 90};
unsigned long lastServoChange = 0, lastServoPulse = 0, lastRead = 0, lastLog = 0;

bool i2cPresent(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

void sendServoPulse(int angle) {
  // Match the previously working firmware's pulse range and timing.
  int pulseUs = map(angle, 0, 180, 550, 2400);
  digitalWrite(SERVO_PIN, HIGH);
  delayMicroseconds(pulseUs);
  digitalWrite(SERVO_PIN, LOW);
}

void setup() {
  Serial.begin(115200);
  pinMode(SOIL_PIN, INPUT);
  pinMode(WATER_PIN, INPUT_PULLUP);
  pinMode(SERVO_PIN, OUTPUT);
  digitalWrite(SERVO_PIN, LOW);
  Wire.begin(SDA_PIN, SCL_PIN);
  Serial.println("\nAgroStation sensor and servo test; pump disabled");
  Serial.println("I2C devices:");
  for (uint8_t address = 1; address < 127; ++address)
    if (i2cPresent(address)) Serial.printf("  0x%02X\n", address);

  uint8_t screenAddress = i2cPresent(0x3C) ? 0x3C : (i2cPresent(0x3D) ? 0x3D : 0);
  if (screenAddress) displayReady = display.begin(SSD1306_SWITCHCAPVCC, screenAddress);
  Serial.printf("OLED: %s\n", displayReady ? "initialized" : "not found / init failed");
  uint8_t lightAddress = i2cPresent(0x23) ? 0x23 : (i2cPresent(0x5C) ? 0x5C : 0);
  if (lightAddress) lightReady = lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE, lightAddress, &Wire);
  Serial.printf("BH1750: %s\n", lightReady ? "initialized" : "not found / init failed");
  Serial.println("BME280 is not read in this test firmware.");
}

void loop() {
  unsigned long now = millis();
  if (now - lastServoPulse >= 20) {
    lastServoPulse = now;
    sendServoPulse(servoAngles[servoIndex]);
  }
  if (now - lastServoChange >= 6000) {
    lastServoChange = now;
    servoIndex = (servoIndex + 1) % (sizeof(servoAngles) / sizeof(servoAngles[0]));
  }
  if (now - lastRead >= 250) {
    lastRead = now;
    int soil = analogRead(SOIL_PIN);
    bool waterContactClosed = digitalRead(WATER_PIN) == LOW;
    float lux = lightReady ? lightMeter.readLightLevel() : -1;
    if (now - lastLog >= 2000) {
      lastLog = now;
      Serial.printf("Soil raw: %d | Float: %s | Servo command: %d deg | ", soil,
                    waterContactClosed ? "CLOSED" : "OPEN", servoAngles[servoIndex]);
      if (lux >= 0) Serial.printf("Light: %.1f lx\n", lux);
      else Serial.println("Light: unavailable");
    }
    if (displayReady) {
      display.clearDisplay();
      display.setTextSize(1);
      display.setTextColor(SSD1306_WHITE);
      display.setCursor(0, 0);
      display.println("AGROSTATION TEST");
      display.printf("Soil raw: %d\n", soil);
      if (lux >= 0) display.printf("Light: %.1f lx\n", lux);
      else display.println("Light: ERR");
      display.printf("Tank: %s\n", waterContactClosed ? "OK" : "EMPTY");
      display.printf("Servo cmd: %d deg\n", servoAngles[servoIndex]);
      display.println("Pump disconnected");
      display.display();
    }
  }
}
