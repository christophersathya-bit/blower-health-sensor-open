// SPDX-License-Identifier: GPL-3.0-or-later
// Blower health sensor - Wi-Fi gateway (ESP32)
// Copyright (c) 2026 Christopher Sathya Satchi. Licensed under GPL-3.0-or-later (see LICENSE).
//
// Reads the blower health sensors over RS-485 (Modbus RTU) every POLL_S seconds and sends each reading as JSON
// to a web server (HTTP POST). Readings that cannot be sent (Wi-Fi or server down) are kept and sent later.
// The server can answer with commands, e.g. "learn 1" = start learning normal on sensor address 1.
//
// Board: any ESP32 DevKit (Arduino IDE: install "esp32 by Espressif Systems", select "ESP32 Dev Module").
// No extra libraries needed.
//
// Wiring (see README.md):  RS-485 module (3.3 V, auto direction)  VCC <- 3V3, GND <- GND,
//                          DI <- GPIO17 (TX2), RO -> GPIO16 (RX2), A/B -> the sensor's A/B
//                          (module with DE/RE pins: join DE+RE to GPIO4 and set PIN_DE 4)
//                          Power: 24 V -> buck converter -> 5 V into the ESP32's 5V/VIN pin, GND to GND.

#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include "gateway_core.h"

// ---------------- settings: change these ----------------
const char *WIFI_SSID  = "YOUR_WIFI_NAME";
const char *WIFI_PASS  = "YOUR_WIFI_PASSWORD";
const char *SERVER_URL = "http://192.168.1.50:8080/api/reading";   // your own server endpoint
const char *API_KEY    = "change-me";                              // must match the server's key
const char *SITE       = "plant-1";                                // name of this plant / site
const uint8_t SENSORS[] = {1};                                     // Modbus addresses, e.g. {1, 2, 3}
const unsigned POLL_S  = 10;                                       // seconds between readings
const long BAUD        = 9600;                                     // same as the sensors (8N1)
const int PIN_RX = 16, PIN_TX = 17, PIN_DE = -1;                   // PIN_DE -1 = auto-direction module
const int PIN_LED = 2;                                             // on-board LED (most DevKits)
// For https:// servers paste the server's root certificate here (PEM); empty = http only
const char *ROOT_CA = "";
// ---------------------------------------------------------

const int NS = sizeof(SENSORS) / sizeof(SENSORS[0]);
const int QMAX = 60;                 // readings kept while offline (oldest dropped first)
String queue_[QMAX];
unsigned long queueT[QMAX];           // when each reading was taken (millis)
int qHead = 0, qCount = 0;
unsigned long lastPoll = 0, lastWifiTry = 0, sentOk = 0, sendFail = 0, busErr = 0;
String lastJson;

// ---------- RS-485 / Modbus ----------
int modbus(const uint8_t *q, int qn, uint8_t *r, int rmax) {
  while (Serial2.available()) Serial2.read();                     // drop old bytes
  if (PIN_DE >= 0) digitalWrite(PIN_DE, HIGH);
  Serial2.write(q, qn);
  Serial2.flush();
  if (PIN_DE >= 0) digitalWrite(PIN_DE, LOW);
  int want = gw_reply_len(q), n = 0;
  unsigned long t0 = millis(), last = millis();
  while (millis() - t0 < 1500) {                                   // the sensor can be busy measuring for ~0.7 s
    while (Serial2.available() && n < rmax) { r[n++] = (uint8_t)Serial2.read(); last = millis(); }
    if (n >= want) break;
    if (n >= 5 && r[1] == (q[1] | 0x80)) break;                    // exception reply
    if (n > 0 && millis() - last > 20) break;                     // silence after a partial answer
    delay(1);
  }
  return n;
}

int readSensor(uint8_t addr, uint16_t *regs) {
  uint8_t q[8], r[80];
  int e = GW_TIMEOUT;
  for (int tryNo = 0; tryNo < 2 && e != 0; tryNo++) {              // 2 attempts
    int qn = gw_req_read(addr, 0, GW_NREG, q);
    int n = modbus(q, qn, r, sizeof r);
    e = gw_check(q, r, n, regs);
    if (e > 0) break;                                              // the sensor answered "no": don't repeat
    if (e != 0) delay(50);
  }
  if (e != 0) busErr++;
  return e;
}

int writeSensor(uint8_t addr, uint16_t reg, uint16_t val) {
  uint8_t q[8], r[16];
  uint16_t dummy[1];
  int qn = gw_req_write(addr, reg, val, q);
  int e = gw_check(q, r, modbus(q, qn, r, sizeof r), dummy);
  Serial.printf("write sensor %u register 4%04u = %u: %s\n", addr, reg + 1, val, gw_err_text(e));
  return e;
}

// ---------- commands: from USB serial or from the server's answer ----------
// learn <addr>       start learning normal (blower must run in good condition)
// stoplearn <addr>   stop learning     reset <addr>  reset run time     forget <addr>  forget baseline
// set <addr> <register 40001-40012> <value>         read  (print the latest reading)
void command(String line) {
  line.trim();
  if (line.length() == 0) return;
  char word[16] = {0};
  unsigned a = 0, reg = 0, val = 0;
  int n = sscanf(line.c_str(), "%15s %u %u %u", word, &a, &reg, &val);
  String w = word;
  if (w == "read") { Serial.println(lastJson); return; }
  if (n < 2 || a < 1 || a > 247) { Serial.println("commands: learn N | stoplearn N | reset N | forget N | set N 4000x value | read"); return; }
  if (w == "learn") writeSensor(a, 2, 1);
  else if (w == "stoplearn") writeSensor(a, 2, 2);
  else if (w == "reset") writeSensor(a, 2, 3);
  else if (w == "forget") writeSensor(a, 2, 4);
  else if (w == "set" && n == 4 && reg >= 40001 && reg <= 40012) writeSensor(a, reg - 40001, val);
  else Serial.println("unknown command: " + line);
}

// ---------- Wi-Fi and server ----------
void wifiCheck() {
  if (WiFi.status() == WL_CONNECTED) return;
  if (lastWifiTry && millis() - lastWifiTry < 30000) return;       // retry every 30 s
  lastWifiTry = millis();
  Serial.printf("connecting to Wi-Fi %s ...\n", WIFI_SSID);
  WiFi.disconnect();
  WiFi.begin(WIFI_SSID, WIFI_PASS);
}

// POST one reading; the answer may contain commands (one per line). Returns true when the server accepted it.
bool post(const String &json, unsigned long takenMs) {
  if (WiFi.status() != WL_CONNECTED) return false;
  HTTPClient http;
  WiFiClient plain;
  WiFiClientSecure secure;
  bool ok;
  if (strncmp(SERVER_URL, "https", 5) == 0) {
    if (strlen(ROOT_CA) == 0) { Serial.println("https needs ROOT_CA"); return false; }
    secure.setCACert(ROOT_CA);
    ok = http.begin(secure, SERVER_URL);
  } else ok = http.begin(plain, SERVER_URL);
  if (!ok) return false;
  http.setTimeout(5000);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-Api-Key", API_KEY);
  // age_s: seconds since the reading was taken (readings sent late after an outage keep their real time)
  String body0 = "{\"age_s\":" + String((millis() - takenMs) / 1000) + "," + json.substring(1, json.length());
  int code = http.POST(body0);
  String body = code > 0 ? http.getString() : String("");
  http.end();
  if (code < 200 || code >= 300) {
    Serial.printf("server: %d %s\n", code, code < 0 ? "no connection" : body.c_str());
    return false;
  }
  int start = 0;                                                   // commands from the server
  while (start < (int)body.length()) {
    int end = body.indexOf('\n', start);
    if (end < 0) end = body.length();
    String c = body.substring(start, end);
    c.trim();
    if (c.length() && c != "ok") { Serial.println("server command: " + c); command(c); }
    start = end + 1;
  }
  return true;
}

void enqueue(const String &json) {
  if (qCount == QMAX) { qHead = (qHead + 1) % QMAX; qCount--; }   // full: drop the oldest
  queueT[(qHead + qCount) % QMAX] = millis();
  queue_[(qHead + qCount) % QMAX] = json;
  qCount++;
}

void flushQueue() {
  while (qCount > 0) {
    if (!post(queue_[qHead], queueT[qHead])) { sendFail++; return; }
    queue_[qHead] = "";
    qHead = (qHead + 1) % QMAX;
    qCount--;
    sentOk++;
  }
}

void setup() {
  Serial.begin(115200);
  Serial2.begin(BAUD, SERIAL_8N1, PIN_RX, PIN_TX);
  if (PIN_DE >= 0) { pinMode(PIN_DE, OUTPUT); digitalWrite(PIN_DE, LOW); }
  pinMode(PIN_LED, OUTPUT);
  WiFi.mode(WIFI_STA);
  wifiCheck();
  Serial.printf("blower gateway: %d sensor(s), every %u s -> %s\n", NS, POLL_S, SERVER_URL);
}

void loop() {
  static String usb;
  while (Serial.available()) {                                     // USB commands
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') { command(usb); usb = ""; } else if (usb.length() < 80) usb += c;
  }
  wifiCheck();
  if (lastPoll == 0 || millis() - lastPoll >= POLL_S * 1000UL) {
    lastPoll = millis();
    for (int i = 0; i < NS; i++) {
      uint16_t regs[GW_NREG];
      int e = readSensor(SENSORS[i], regs);
      char buf[1100];
      gw_json(buf, sizeof buf, SITE, SENSORS[i], millis() / 1000, e, regs);
      lastJson = buf;
      Serial.println(lastJson);
      enqueue(lastJson);
    }
    flushQueue();
    digitalWrite(PIN_LED, qCount == 0 ? HIGH : LOW);               // LED on = everything delivered
    Serial.printf("sent %lu, waiting %d, send failures %lu, bus errors %lu, Wi-Fi %s\n", sentOk, qCount,
                  sendFail, busErr, WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "offline");
  }
}
