#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <OneWire.h>
#include <DallasTemperature.h>

/* ================= WIFI ================= */

const char* ssid = "YOUR_WIFI_NAME";
const char* password = "YOUR_WIFI_PASSWORD";

String serverURL = "http://192.168.173.76:5000/predict";

/* ================= HARDWARE ================= */

Adafruit_MPU6050 mpu;

#define ONE_WIRE_BUS 4
OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature tempSensor(&oneWire);

#define POT_PIN 34
#define ALERT_LED 2
#define ALERT_BUZZER 15

/* ================= PARAMETERS ================= */

#define WINDOW 40

float vWindow[WINDOW];
float tWindow[WINDOW];
float vibWindow[WINDOW];

int indexPos = 0;
bool windowFilled = false;

float baseV, baseT, baseVib;
bool baselineReady = false;

float healthScore = 100;

unsigned long lastSample = 0;
#define SAMPLE_TIME 1000

/* ================= UTILITY FUNCTIONS ================= */

float mean(float *arr) {
  float sum = 0;
  for (int i = 0; i < WINDOW; i++)
    sum += arr[i];

  return sum / WINDOW;
}

float stdDev(float *arr, float m) {
  float sum = 0;

  for (int i = 0; i < WINDOW; i++)
    sum += (arr[i] - m) * (arr[i] - m);

  return sqrt(sum / WINDOW);
}

/* ================= SETUP ================= */

void setup() {

  Serial.begin(115200);
  Wire.begin();

  pinMode(ALERT_LED, OUTPUT);
  pinMode(ALERT_BUZZER, OUTPUT);

  tempSensor.begin();

  if (!mpu.begin()) {
    Serial.println("MPU6050 not found!");
    while (1);
  }

  Serial.println("Self-Learning Edge Predictive Failure System Started");

  /* -------- WIFI CONNECT -------- */

  WiFi.begin(ssid, password);

  Serial.print("Connecting WiFi");

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.println("WiFi Connected");
  Serial.println(WiFi.localIP());
}

/* ================= LOOP ================= */

void loop() {

  if (millis() - lastSample < SAMPLE_TIME)
    return;

  lastSample = millis();

  /* -------- SENSOR READ -------- */

  float voltage = analogRead(POT_PIN) * (3.3 / 4095.0);

  tempSensor.requestTemperatures();
  float temperature = tempSensor.getTempCByIndex(0);

  sensors_event_t a, g, t;
  mpu.getEvent(&a, &g, &t);

  float vibration = sqrt(
    a.acceleration.x * a.acceleration.x +
    a.acceleration.y * a.acceleration.y +
    a.acceleration.z * a.acceleration.z
  );

  /* -------- STORE WINDOW -------- */

  vWindow[indexPos] = voltage;
  tWindow[indexPos] = temperature;
  vibWindow[indexPos] = vibration;

  indexPos++;

  if (indexPos >= WINDOW) {
    indexPos = 0;
    windowFilled = true;
  }

  if (!windowFilled)
    return;

  /* -------- BASELINE LEARNING -------- */

  if (!baselineReady) {

    baseV = mean(vWindow);
    baseT = mean(tWindow);
    baseVib = mean(vibWindow);

    baselineReady = true;

    Serial.println("Baseline learned");

    return;
  }

  /* -------- DEGRADATION -------- */

  float dv = voltage - baseV;
  float dt = temperature - baseT;
  float vibNoise = stdDev(vibWindow, baseVib);

  float degradation =
      abs(dv) * 10 +
      abs(dt) * 8 +
      vibNoise * 20;

  healthScore -= degradation * 0.02;

  if (healthScore < 0)
    healthScore = 0;

  /* -------- ALERT -------- */

  if (healthScore < 60) {

    digitalWrite(ALERT_LED, HIGH);
    tone(ALERT_BUZZER, 2000);

  } else {

    digitalWrite(ALERT_LED, LOW);
    noTone(ALERT_BUZZER);
  }

  /* -------- SEND DATA TO SERVER -------- */

  if (WiFi.status() == WL_CONNECTED) {

    HTTPClient http;

    http.begin(serverURL);
    http.addHeader("Content-Type", "application/json");

    String json = "{";
    json += "\"voltage\":" + String(voltage) + ",";
    json += "\"temperature\":" + String(temperature) + ",";
    json += "\"vibration\":" + String(vibration) + ",";
    json += "\"current\":" + String(0.5);
    json += "}";

    int httpResponseCode = http.POST(json);

    if (httpResponseCode > 0) {

      String response = http.getString();

      Serial.println("Server Response:");
      Serial.println(response);

    } else {

      Serial.print("HTTP Error: ");
      Serial.println(httpResponseCode);
    }

    http.end();
  }

  /* -------- SERIAL OUTPUT -------- */

  Serial.println("----- STATUS -----");

  Serial.print("Health Score: ");
  Serial.println(healthScore);

  Serial.print("Voltage Drift: ");
  Serial.println(dv);

  Serial.print("Temp Drift: ");
  Serial.println(dt);

  Serial.print("Vibration Noise: ");
  Serial.println(vibNoise);

  if (healthScore < 40)
    Serial.println("🚨 FAILURE PREDICTED SOON");
}