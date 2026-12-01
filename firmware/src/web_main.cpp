#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <BH1750.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <math.h>

// Demonstration access point: change the password before using it elsewhere.
constexpr char AP_NAME[] = "AgroStation";
constexpr char AP_PASSWORD[] = "agro2026";
constexpr int SDA_PIN = 21;
constexpr int SCL_PIN = 22;
constexpr int SOIL_PIN = 34;
constexpr int WATER_PIN = 25;
constexpr unsigned long READ_INTERVAL_MS = 1000;
constexpr unsigned long RETRY_INTERVAL_MS = 5000;

WebServer server(80);
BH1750 lightMeter;
Adafruit_SSD1306 display(128, 64, &Wire, -1);
bool displayReady = false;
bool lightReady = false;
bool readingValid = false;
float lightLux = 0;
int soilRaw = 0;
bool waterContactClosed = false;
bool inputsReady = false;
unsigned long lastRead = 0;
unsigned long lastRetry = 0;

const char PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="theme-color" content="#183f2c"><title>Агростанция</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#f1f5ee;color:#183626;font:16px system-ui,-apple-system,sans-serif}
main{max-width:560px;margin:0 auto;padding:32px 20px}header{display:flex;align-items:center;gap:12px;font-weight:700;letter-spacing:.02em}
.leaf{background:#d8e9d3;border-radius:14px;padding:10px;font-size:23px}h1{font-size:30px;margin:36px 0 8px}p{line-height:1.5;color:#566b5a}
.card{background:white;border:1px solid #dfe9db;border-radius:22px;padding:24px;margin-top:24px;box-shadow:0 10px 30px #24452b0d}
.label{font-weight:600;color:#526b57}.value{font-size:52px;font-weight:750;letter-spacing:-.04em;margin:12px 0}
.unit{font-size:23px;color:#6b806e;font-weight:500;letter-spacing:0}.status{display:flex;align-items:center;gap:8px;font-size:14px;color:#556b59}
.dot{width:9px;height:9px;background:#d39735;border-radius:50%}.ok{background:#4b9b61}.error{background:#c15b50}
footer{font-size:13px;color:#718174;margin-top:26px;line-height:1.5}
</style></head><body><main><header><span class="leaf">🌱</span> АГРОСТАНЦИЯ</header>
<h1>Состояние теплицы</h1><p>Показания датчиков агростанции.</p>
<section class="card"><div class="label">Освещённость</div><div class="value"><span id="lux">—</span> <span class="unit">лк</span></div>
<div class="status" role="status"><span id="dot" class="dot"></span><span id="status">Подключаемся к станции…</span></div></section>
<section class="card"><div class="label">Влажность почвы</div><div class="value"><span id="soil">—</span></div><div class="status">Сырое значение АЦП (0–4095). Для процентов нужна калибровка.</div></section>
<section class="card"><div class="label">Поплавок</div><p id="water">Ожидание данных…</p><div class="status">Состояние контакта; уровень воды ещё не проверен.</div></section>
<section class="card"><div class="label">Сервопривод</div><p id="servo">Ожидание данных…</p><div class="status">Положение не измеряется. Питание и подключение нужно проверить перед тестом.</div></section>
<footer>Данные обновляются автоматически. Показания зависят от расположения датчика.</footer>
</main><script>
const value=document.getElementById('lux'),status=document.getElementById('status'),dot=document.getElementById('dot'),soil=document.getElementById('soil'),water=document.getElementById('water'),servo=document.getElementById('servo');
let failures=0;
async function update(){try{const controller=new AbortController();const timer=setTimeout(()=>controller.abort(),3000);
let response;try{response=await fetch('/api/status',{cache:'no-store',signal:controller.signal});}finally{clearTimeout(timer)}
if(!response.ok)throw Error('http');const data=await response.json();failures=0;
if(data.ok&&typeof data.lux==='number'){value.textContent=data.lux.toLocaleString('ru-RU',{maximumFractionDigits:1});status.textContent='Датчик подключён';dot.className='dot ok'}
else{value.textContent='—';status.textContent='Нет показаний датчика';dot.className='dot error'}
soil.textContent=typeof data.soil_raw==='number'?data.soil_raw:'—';water.textContent=data.water_closed===null?'Ожидание данных…':data.water_closed?'Контакт замкнут':'Контакт разомкнут';servo.textContent='Тест отключён';
}catch(e){if(++failures>=2){value.textContent='—';soil.textContent='—';water.textContent='Нет связи';servo.textContent='Нет связи';status.textContent='Нет связи со станцией';dot.className='dot error'}}}
async function loop(){await update();setTimeout(loop,2000)}loop();
</script></body></html>)HTML";

bool i2cPresent(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

bool startLightSensor() {
  const uint8_t address = i2cPresent(0x23) ? 0x23 : (i2cPresent(0x5C) ? 0x5C : 0);
  if (!address) return false;
  return lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE, address, &Wire);
}

void updateDisplay() {
  if (!displayReady) return;
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("AGROSTATION");
  if (readingValid) display.printf("Light: %.1f lx\n", lightLux);
  else display.println("Light: unavailable");
  if (inputsReady) {
    display.printf("Soil raw: %d\n", soilRaw);
    display.printf("Float: %s\n", waterContactClosed ? "CLOSED" : "OPEN");
  } else {
    display.println("Soil: waiting");
    display.println("Float: waiting");
  }
  display.println("Servo: test OFF");
  display.println("WiFi: AgroStation");
  display.println("192.168.4.1");
  display.display();
}

void setup() {
  Serial.begin(115200);
  pinMode(SOIL_PIN, INPUT);
  pinMode(WATER_PIN, INPUT_PULLUP);
  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setTimeOut(50);
  const uint8_t screenAddress = i2cPresent(0x3C) ? 0x3C : (i2cPresent(0x3D) ? 0x3D : 0);
  if (screenAddress) displayReady = display.begin(SSD1306_SWITCHCAPVCC, screenAddress);
  Serial.printf("OLED: %s\n", displayReady ? "initialized" : "not found / init failed");
  lightReady = startLightSensor();
  Serial.printf("BH1750: %s\n", lightReady ? "initialized" : "not found; retrying");

  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP(AP_NAME, AP_PASSWORD)) {
    Serial.println("Could not start Wi-Fi access point");
    return;
  }
  server.on("/", HTTP_GET, []() { server.send_P(200, "text/html; charset=utf-8", PAGE); });
  server.on("/api/light", HTTP_GET, []() {
    server.sendHeader("Cache-Control", "no-store");
    if (readingValid) server.send(200, "application/json", String("{\"ok\":true,\"lux\":") + String(lightLux, 1) + "}");
    else server.send(200, "application/json", "{\"ok\":false,\"lux\":null}");
  });
  server.on("/api/status", HTTP_GET, []() {
    server.sendHeader("Cache-Control", "no-store");
    String json = String("{\"ok\":") + (readingValid ? "true" : "false") + ",\"lux\":";
    json += readingValid ? String(lightLux, 1) : "null";
    json += ",\"soil_raw\":";
    json += inputsReady ? String(soilRaw) : "null";
    json += ",\"water_closed\":";
    json += inputsReady ? (waterContactClosed ? "true" : "false") : "null";
    json += "}";
    server.send(200, "application/json", json);
  });
  server.onNotFound([]() { server.send(404, "text/plain; charset=utf-8", "Not found"); });
  server.begin();
  Serial.printf("Wi-Fi: %s\nOpen http://%s/\n", AP_NAME, WiFi.softAPIP().toString().c_str());
}

void loop() {
  server.handleClient();
  const unsigned long now = millis();
  static unsigned long lastInputs = 0;
  if (!inputsReady || now - lastInputs >= READ_INTERVAL_MS) {
    lastInputs = now;
    uint32_t sum = 0;
    for (int i = 0; i < 8; ++i) sum += analogRead(SOIL_PIN);
    soilRaw = sum / 8;
    waterContactClosed = digitalRead(WATER_PIN) == LOW;
    inputsReady = true;
    Serial.printf("Soil raw: %d | Float contact: %s\n", soilRaw, waterContactClosed ? "CLOSED" : "OPEN");
  }
  if (!lightReady && now - lastRetry >= RETRY_INTERVAL_MS) {
    lastRetry = now;
    lightReady = startLightSensor();
    if (lightReady) lastRead = now; // Allow a measurement to complete.
  }
  if (lightReady && now - lastRead >= READ_INTERVAL_MS) {
    lastRead = now;
    const float value = lightMeter.readLightLevel();
    if (isfinite(value) && value >= 0) {
      lightLux = value;
      readingValid = true;
      Serial.printf("Light: %.1f lx\n", lightLux);
    } else {
      readingValid = false;
      lightReady = false;
      lastRetry = now;
      Serial.println("BH1750 read failed; retrying");
    }
  }
  static unsigned long lastDisplay = 0;
  if (now - lastDisplay >= READ_INTERVAL_MS) {
    lastDisplay = now;
    updateDisplay();
  }
}
