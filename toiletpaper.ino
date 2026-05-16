#include <Wire.h>
#include <VL53L0X.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <time.h>

/* ================= WIFI ================= */
#define WIFI_SSID ""
#define WIFI_PASS ""

/* ================= FIREBASE ================= */
#define DATABASE_URL "https://toilet-paper-monitor-538e9-default-rtdb.asia-southeast1.firebasedatabase.app"

/* ================= LINE ================= */
#define LINE_TOKEN "5whHD4e0WESn+VCA3G0UKWl3hmZ+0XordO+Se7wHQRplRMVnaVKhub+y1WnxOYE2oVJVKj+HtGxlSEYgcG08P1QLPOh1hxn6OMsRrqk87n5dRQtTlW+mCwzGjVehtZ52tVN3kaMxfr4QFKeovYX+wgdB04t89/1O/w1cDnyilFU="
#define LINE_USER_ID "U077f2583061e5a97d8928d15334a8928"
#define LINE_API "https://api.line.me/v2/bot/message/push"

/* ================= PIN ================= */
#define SDA_PIN 21
#define SCL_PIN 22
#define XSHUT_1 25
#define XSHUT_2 26

/* ================= CALIBRATION ================= */
#define FULL_1_MM 40
#define EMPTY_1_MM 105
#define FULL_2_MM 55
#define EMPTY_2_MM 118

/* ================= CONFIG ================= */
#define READ_INTERVAL_MS 300000   // 5 นาที
#define LOW_LEVEL 5
#define RECOVER_LEVEL 20

VL53L0X sensor1, sensor2;
WiFiClientSecure lineClient;

bool roll1LowSent = false;
bool roll2LowSent = false;

/* ================= SENSOR ================= */
int readAvg(VL53L0X &s) {
  long sum = 0;
  for (int i = 0; i < 5; i++) {
    sum += s.readRangeSingleMillimeters();
    delay(30);
  }
  return sum / 5;
}

int paperPercent(int mm, int fullMM, int emptyMM) {
  mm = constrain(mm, fullMM, emptyMM);
  return map(mm, emptyMM, fullMM, 0, 100);
}

/* ================= TIME (GMT+7) ================= */
void syncTime() {
  configTime(25200, 0, "pool.ntp.org", "time.nist.gov");

  struct tm timeinfo;
  while (!getLocalTime(&timeinfo)) {
    Serial.println("Waiting for NTP...");
    delay(1000);
  }
  Serial.println("Time synced (GMT+7)");
}

String getThaiTime() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) return "unknown";

  char buf[32];
  sprintf(buf, "%02d/%02d/%02d %02d:%02d",
          timeinfo.tm_mday,
          timeinfo.tm_mon + 1,
          (timeinfo.tm_year + 1900) % 100,
          timeinfo.tm_hour,
          timeinfo.tm_min);
  return String(buf);
}

/* ================= FIREBASE (OPEN-SEND-CLOSE) ================= */
void sendToFirebase(int p1, int p2, String timeStr) {
  HTTPClient http;
  WiFiClientSecure client;

  client.setInsecure();
  client.setTimeout(10000);

  String url = String(DATABASE_URL) + "/status.json";
  http.begin(client, url);
  http.addHeader("Content-Type", "application/json");

  String payload =
    "{"
      "\"roll1\":" + String(p1) + ","
      "\"roll2\":" + String(p2) + ","
      "\"updated\":\"" + timeStr + "\""
    "}";

  int code = http.PUT(payload);
  Serial.print("Firebase HTTP: ");
  Serial.println(code);

  http.end();
}

/* ================= LINE ================= */
void sendLine(String msg) {
  HTTPClient http;
  http.begin(lineClient, LINE_API);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", "Bearer " + String(LINE_TOKEN));

  String payload =
    "{"
      "\"to\":\"" + String(LINE_USER_ID) + "\","
      "\"messages\":[{\"type\":\"text\",\"text\":\"" + msg + "\"}]"
    "}";

  int code = http.POST(payload);
  Serial.print("LINE HTTP: ");
  Serial.println(code);
  http.end();
}

/* ================= SETUP ================= */
void setup() {
  Serial.begin(115200);
  delay(1000);

  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected");

  lineClient.setInsecure();

  syncTime();

  Wire.begin(SDA_PIN, SCL_PIN);
  pinMode(XSHUT_1, OUTPUT);
  pinMode(XSHUT_2, OUTPUT);

  digitalWrite(XSHUT_1, LOW);
  digitalWrite(XSHUT_2, LOW);
  delay(10);

  digitalWrite(XSHUT_1, HIGH);
  delay(10);
  sensor1.init();
  sensor1.setAddress(0x30);

  digitalWrite(XSHUT_2, HIGH);
  delay(10);
  sensor2.init();
  sensor2.setAddress(0x31);

  Serial.println("System ready");
}

/* ================= LOOP ================= */
void loop() {
  int p1 = paperPercent(readAvg(sensor1), FULL_1_MM, EMPTY_1_MM);
  int p2 = paperPercent(readAvg(sensor2), FULL_2_MM, EMPTY_2_MM);
  String timeStr = getThaiTime();

  Serial.printf("Roll1 %d%% | Roll2 %d%% | %s\n",
                p1, p2, timeStr.c_str());

  sendToFirebase(p1, p2, timeStr);

  if (p1 <= LOW_LEVEL && !roll1LowSent) {
    sendLine("🚨 ม้วนที่ 1 ใกล้หมด (" + String(p1) + "%)");
    roll1LowSent = true;
  }
  if (p1 > RECOVER_LEVEL && roll1LowSent) {
    sendLine("✅ ม้วนที่ 1 เติมแล้ว (" + String(p1) + "%)");
    roll1LowSent = false;
  }

  if (p2 <= LOW_LEVEL && !roll2LowSent) {
    sendLine("🚨 ม้วนที่ 2 ใกล้หมด (" + String(p2) + "%)");
    roll2LowSent = true;
  }
  if (p2 > RECOVER_LEVEL && roll2LowSent) {
    sendLine("✅ ม้วนที่ 2 เติมแล้ว (" + String(p2) + "%)");
    roll2LowSent = false;
  }

  delay(READ_INTERVAL_MS);
}
