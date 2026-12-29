// SPDX-License-Identifier: GPL-3.0-or-later
// blower_sensor - Matrika blower / pump health sensor (prototype on Seeed XIAO nRF52840 Sense)
//
// Measures vibration (on-board 6-axis IMU), sound (on-board PDM microphone) and housing temperature (NTC),
// learns the machine's normal behaviour on site, and reports level, cause and health over Modbus RTU on
// RS-485, so a plant's IoT gateway / PLC reads it like any other instrument.  USB serial (115200) also
// streams the values as text lines for set-up and testing.
//
// Wiring (see README.md): RS-485 module (3.3 V, auto direction or DE on D2): DI <- D6 (TX), RO -> D7 (RX),
// A/B to the plant bus.  NTC 10 k B3950 between A0 and GND, 10 k from 3V3 to A0.  Power: 24 V panel supply
// -> 5 V buck -> XIAO 5V pin.  Mount the XIAO rigidly on the bearing housing (screwed or epoxied bracket).
//
// Arduino IDE: board package "Seeed nRF52 mbed-enabled Boards", board "Seeed XIAO BLE Sense - nRF52840";
// library "Seeed Arduino LSM6DS3".  NOT YET TESTED ON HARDWARE: the signal processing (blowersense.h) and
// the Modbus code (modbus_rtu.h) were checked in simulation; timing, sensor mounting and the RS-485 link
// must be checked on the bench.
#include <PDM.h>
#include "LSM6DS3.h"
#include "Wire.h"
#include "blowersense.h"
#include "modbus_rtu.h"

#define FW_VERSION 100
#define DE_PIN D2                 // RS-485 driver enable: D2 to the RS-485 transceiver (e.g. MAX3485); an auto-direction
                                  // module ignores it.  -1 = do not use any pin
#define NTC_PIN A0

// ---------------------------------------------------------------- Modbus registers (see README.md)
enum { IR_STATUS, IR_HEALTH, IR_ANOMALY, IR_REASON, IR_VIB, IR_VX, IR_VY, IR_VZ, IR_ARMS, IR_CREST, IR_KURT,
       IR_FDOM, IR_VDOM, IR_B1, IR_B2, IR_B3, IR_B4, IR_DB, IR_CENTROID, IR_S1, IR_S2, IR_S3, IR_TEMP, IR_ZONE,
       IR_RUN_HI, IR_RUN_LO, IR_STARTS, IR_LEARNED, IR_FW, IR_UPTIME, IR_COUNT };
enum { HR_ADDR, HR_BAUD, HR_COMMAND, HR_WARN, HR_ALARM, HR_RUN_MG, HR_ZONE_AB, HR_ZONE_BC, HR_ZONE_CD,
       HR_TEMP_ALARM, HR_INTERVAL, HR_LEARN_N, HR_COUNT };
uint16_t ir[IR_COUNT];
uint16_t hr[HR_COUNT] = {1, 0, 0, 300, 500, 15, 140, 280, 450, 800, 5, 120};
const long BAUDS[3] = {9600, 19200, 38400};

LSM6DS3 imu(I2C_MODE, 0x6A);
static float acc[BS_N][3];
static int16_t pcm[BS_AN * BS_ASEG];
volatile int16_t ring[BS_AN * BS_ASEG];
volatile int ringHead = 0;
int16_t pdmBuf[256];
bs_baseline base;
bs_features feat;
bool learning = false, wasRunning = false, imuOk = false, micOk = false;
uint32_t runSeconds = 0, starts = 0;
unsigned long nextMeasure = 0;
uint8_t rx[260], tx[260];
int rxLen = 0;
unsigned long lastByteUs = 0;
String usbLine;

void onPDM() {
  int bytes = PDM.available();
  PDM.read(pdmBuf, bytes);
  for (int i = 0; i < bytes / 2; i++) { ring[ringHead] = pdmBuf[i]; ringHead = (ringHead + 1) % (BS_AN * BS_ASEG); }
}

void command(uint16_t c) {
  if (c == 1) { memset(&base, 0, sizeof(base)); learning = true; }        // start learning normal
  else if (c == 2) learning = false;                                       // stop learning
  else if (c == 3) { runSeconds = 0; starts = 0; }                         // reset run hours / starts
  else if (c == 4) { memset(&base, 0, sizeof(base)); learning = false; }  // forget the baseline
}

int onWrite(uint16_t reg, uint16_t v) {
  if (reg == HR_ADDR && (v < 1 || v > 247)) return 3;
  if (reg == HR_BAUD && v > 2) return 3;
  if (reg == HR_INTERVAL && (v < 1 || v > 3600)) return 3;
  if (reg == HR_COMMAND) { command(v); return 0; }
  return 0;
}

void rs485Begin() { Serial1.begin(BAUDS[hr[HR_BAUD]]); }

void modbusPoll() {
  while (Serial1.available() && rxLen < (int)sizeof(rx)) { rx[rxLen++] = (uint8_t)Serial1.read(); lastByteUs = micros(); }
  long charUs = 11000000L / BAUDS[hr[HR_BAUD]];
  if (rxLen > 0 && micros() - lastByteUs > (unsigned long)max(4L * charUs, 1750L)) {
    uint16_t oldBaud = hr[HR_BAUD];
    int n = mb_process((uint8_t)hr[HR_ADDR], rx, rxLen, tx, ir, IR_COUNT, hr, HR_COUNT, onWrite);
    rxLen = 0;
    if (n > 0) {
      if (DE_PIN >= 0) digitalWrite(DE_PIN, HIGH);
      Serial1.write(tx, n);
      Serial1.flush();
      if (DE_PIN >= 0) { delayMicroseconds(charUs); digitalWrite(DE_PIN, LOW); }   // let the last byte leave first
    }
    if (hr[HR_COMMAND]) hr[HR_COMMAND] = 0;
    if (hr[HR_BAUD] != oldBaud) rs485Begin();
  }
}

void sendHello() {
  Serial.println("#hello board=blower_sensor fw=1.0 ch=vib:vrms,vx,vy,vz,arms,crest,kurt,fdom@0.2;"
                 "snd:db,centroid,low,mid,high@0.2;env:temp@0.2;health:score,anomaly,reason,zone,running,learning@0.2");
}

void usbCommand(String c) {
  c.trim();
  if (c == "hello") sendHello();
  else if (c == "learn start") { command(1); Serial.println("#ok learn start"); }
  else if (c == "learn stop") { command(2); Serial.println("#ok learn stop"); }
  else if (c == "reset") { command(3); Serial.println("#ok reset"); }
  else if (c == "clear") { command(4); Serial.println("#ok clear"); }
  else { Serial.print("#err unknown command: "); Serial.println(c); }
}

static int16_t s16(float v) { return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : lroundf(v)); }
static uint16_t u16(float v) { return (uint16_t)(v > 65535 ? 65535 : v < 0 ? 0 : lroundf(v)); }

void measure() {
  unsigned long t = micros();
  for (int i = 0; i < BS_N; i++) {                      // 512 samples at 1 kHz (0.51 s)
    while ((long)(micros() - t) < 0) {}
    acc[i][0] = imu.readFloatAccelX(); acc[i][1] = imu.readFloatAccelY(); acc[i][2] = imu.readFloatAccelZ();
    t += 1000;
  }
  noInterrupts();
  for (int i = 0; i < BS_AN * BS_ASEG; i++) pcm[i] = ring[(ringHead + i) % (BS_AN * BS_ASEG)];
  interrupts();
  bs_vibration(acc, &feat);
  bs_audio(pcm, &feat);
  feat.temp = bs_ntc((float)analogRead(NTC_PIN) / 4095.0f);
  float v[BS_K];
  bs_vector(&feat, v);
  bool running = feat.arms_mg > hr[HR_RUN_MG];
  if (running) { runSeconds += hr[HR_INTERVAL]; if (!wasRunning) starts++; }
  wasRunning = running;
  if (learning && running) { bs_learn(&base, v); if (base.n >= hr[HR_LEARN_N]) learning = false; }
  bool ready = base.n >= 10 && !learning;
  int reason = 0;
  float a = (ready && running) ? bs_anomaly(&base, v, &reason) : 0.0f;
  if (a < 2.0f) reason = 0;
  int zone = running ? bs_zone(feat.vib, &hr[HR_ZONE_AB]) : 1;
  bool warn = ready && running && (a * 100 >= hr[HR_WARN] || zone >= 3);
  bool tempAlarm = !isnan(feat.temp) && feat.temp * 10 >= hr[HR_TEMP_ALARM];
  bool alarm = (ready && running && (a * 100 >= hr[HR_ALARM] || zone == 4)) || tempAlarm;
  int health = ready && running ? bs_health(a) : (ready ? 100 : 255);

  ir[IR_STATUS] = running | learning << 1 | ready << 2 | warn << 3 | alarm << 4 | (!imuOk) << 5 | (!micOk) << 6 |
                  isnan(feat.temp) << 7;
  ir[IR_HEALTH] = health; ir[IR_ANOMALY] = u16(a * 100); ir[IR_REASON] = reason;
  ir[IR_VIB] = u16(feat.vib * 100); ir[IR_VX] = u16(feat.v[0] * 100); ir[IR_VY] = u16(feat.v[1] * 100);
  ir[IR_VZ] = u16(feat.v[2] * 100); ir[IR_ARMS] = u16(feat.arms_mg); ir[IR_CREST] = u16(feat.crest * 100);
  ir[IR_KURT] = u16(feat.kurt * 100); ir[IR_FDOM] = u16(feat.fdom * 10); ir[IR_VDOM] = u16(feat.vdom * 100);
  for (int b = 0; b < 4; b++) ir[IR_B1 + b] = u16(feat.band[b] * 100);
  ir[IR_DB] = (uint16_t)s16(feat.db * 10); ir[IR_CENTROID] = u16(feat.centroid);
  for (int b = 0; b < 3; b++) ir[IR_S1 + b] = (uint16_t)s16(feat.sband[b] * 10);
  ir[IR_TEMP] = (uint16_t)s16(isnan(feat.temp) ? -32768 : feat.temp * 10);
  ir[IR_ZONE] = zone; ir[IR_RUN_HI] = runSeconds >> 16; ir[IR_RUN_LO] = runSeconds & 0xFFFF;
  ir[IR_STARTS] = u16(starts); ir[IR_LEARNED] = u16(base.n); ir[IR_FW] = FW_VERSION; ir[IR_UPTIME] = u16(millis() / 60000);

  unsigned long ms = millis();                          // text lines on USB
  Serial.print("vib,"); Serial.print(ms);
  float vb[8] = {feat.vib, feat.v[0], feat.v[1], feat.v[2], feat.arms_mg, feat.crest, feat.kurt, feat.fdom};
  for (int i = 0; i < 8; i++) { Serial.print(","); Serial.print(vb[i], 3); }
  Serial.println();
  Serial.print("snd,"); Serial.print(ms); Serial.print(","); Serial.print(feat.db, 2); Serial.print(",");
  Serial.print(feat.centroid, 1);
  for (int b = 0; b < 3; b++) { Serial.print(","); Serial.print(feat.sband[b], 2); }
  Serial.println();
  Serial.print("env,"); Serial.print(ms); Serial.print(","); Serial.println(feat.temp, 2);
  Serial.print("health,"); Serial.print(ms); Serial.print(","); Serial.print(health); Serial.print(",");
  Serial.print(a, 3); Serial.print(","); Serial.print(reason); Serial.print(","); Serial.print(zone);
  Serial.print(","); Serial.print(running ? 1 : 0); Serial.print(","); Serial.println(learning ? 1 : 0);
  digitalWrite(LEDR, alarm ? LOW : HIGH);
  digitalWrite(LEDG, (!alarm && !warn && running) ? LOW : HIGH);
  digitalWrite(LEDB, learning ? LOW : HIGH);
}

void setup() {
  Serial.begin(115200);
  pinMode(LEDR, OUTPUT); pinMode(LEDG, OUTPUT); pinMode(LEDB, OUTPUT);
  if (DE_PIN >= 0) { pinMode(DE_PIN, OUTPUT); digitalWrite(DE_PIN, LOW); }
  analogReadResolution(12);
  imu.settings.gyroEnabled = 0;
  imu.settings.accelRange = 4;              // +-4 g
  imu.settings.accelSampleRate = 1666;      // Hz (read at 1 kHz)
  imu.settings.accelBandWidth = 400;        // Hz anti-alias filter
  imuOk = imu.begin() == 0;
  Wire.setClock(400000);
  PDM.onReceive(onPDM);
  micOk = PDM.begin(1, (int)BS_AFS);
  rs485Begin();
  delay(200);
  sendHello();
}

void loop() {
  modbusPoll();
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') { usbCommand(usbLine); usbLine = ""; } else if (c != '\r') usbLine += c;
  }
  if (millis() >= nextMeasure) {
    nextMeasure = millis() + 1000UL * hr[HR_INTERVAL];
    measure();
  }
}
