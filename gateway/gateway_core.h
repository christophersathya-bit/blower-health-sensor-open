// SPDX-License-Identifier: GPL-3.0-or-later
// gateway_core.h - Modbus RTU master + JSON for the blower health sensor gateway (plain C, no Arduino code)
// Copyright (c) 2026 Christopher Sathya Satchi. Licensed under GPL-3.0-or-later (see LICENSE).
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define GW_NREG 30                     // input registers 30001-30030 of the sensor

static uint16_t gw_crc(const uint8_t *d, int n) {
  uint16_t c = 0xFFFF;
  for (int i = 0; i < n; i++) { c ^= d[i]; for (int b = 0; b < 8; b++) c = (c & 1) ? (uint16_t)((c >> 1) ^ 0xA001) : (uint16_t)(c >> 1); }
  return c;
}
static int gw_finish(uint8_t *q, int n) { uint16_t c = gw_crc(q, n); q[n] = (uint8_t)(c & 0xFF); q[n + 1] = (uint8_t)(c >> 8); return n + 2; }

// request: read input registers (function 04)
static int gw_req_read(uint8_t addr, uint16_t start, uint16_t cnt, uint8_t *q) {
  q[0] = addr; q[1] = 4; q[2] = (uint8_t)(start >> 8); q[3] = (uint8_t)start; q[4] = (uint8_t)(cnt >> 8); q[5] = (uint8_t)cnt;
  return gw_finish(q, 6);
}
// request: write one holding register (function 06)
static int gw_req_write(uint8_t addr, uint16_t reg, uint16_t val, uint8_t *q) {
  q[0] = addr; q[1] = 6; q[2] = (uint8_t)(reg >> 8); q[3] = (uint8_t)reg; q[4] = (uint8_t)(val >> 8); q[5] = (uint8_t)val;
  return gw_finish(q, 6);
}
// bytes expected in a normal reply (an exception reply is always 5 bytes)
static int gw_reply_len(const uint8_t *q) { return q[1] == 4 ? 5 + 2 * ((q[4] << 8) | q[5]) : 8; }

// check a reply. Returns 0 = OK, >0 = Modbus exception code from the sensor, <0 = error (see gw_err_text)
enum { GW_TIMEOUT = -1, GW_SHORT = -2, GW_CRC = -3, GW_WRONG = -4 };
static int gw_check(const uint8_t *q, const uint8_t *r, int n, uint16_t *regs) {
  if (n == 0) return GW_TIMEOUT;
  if (n >= 5 && r[1] == (q[1] | 0x80)) {
    if (gw_crc(r, 3) != (uint16_t)(r[3] | (r[4] << 8))) return GW_CRC;
    return r[2];
  }
  int want = gw_reply_len(q);
  if (n < want) return GW_SHORT;
  if (gw_crc(r, want - 2) != (uint16_t)(r[want - 2] | (r[want - 1] << 8))) return GW_CRC;
  if (r[0] != q[0] || r[1] != q[1]) return GW_WRONG;
  if (q[1] == 4) {
    int cnt = (q[4] << 8) | q[5];
    if (r[2] != 2 * cnt) return GW_WRONG;
    for (int i = 0; i < cnt; i++) regs[i] = (uint16_t)((r[3 + 2 * i] << 8) | r[4 + 2 * i]);
  } else if (memcmp(q, r, 6) != 0) return GW_WRONG;   // write echo
  return 0;
}
static const char *gw_err_text(int e) {
  switch (e) {
    case 0: return "ok";
    case GW_TIMEOUT: return "no answer (check power, A/B wires, address, baud rate)";
    case GW_SHORT: return "incomplete answer (noise on the cable?)";
    case GW_CRC: return "damaged answer (CRC error - check cable, termination)";
    case GW_WRONG: return "unexpected answer (two devices with the same address?)";
    case 1: return "sensor refused: illegal function";
    case 2: return "sensor refused: illegal register";
    case 3: return "sensor refused: illegal value";
    default: return "sensor refused the request";
  }
}

// reason codes of the sensor, in words
static const char *gw_reason_text(int r) {
  switch (r) {
    case 0: return "none";
    case 3: return "crest factor (impacts / early bearing defect)";
    case 4: return "impacts (kurtosis - bearing defect)";
    case 5: return "1x running speed (imbalance)";
    case 6: return "2x running speed (misalignment)";
    case 7: return "band 120-250 Hz (looseness / bearing defect)";
    case 8: return "band 250-450 Hz (bearing / gear / vane pass)";
    case 10: return "sound pitch changed (bearing wear / cavitation)";
    case 11: return "sound 50-500 Hz (rumble / looseness)";
    case 12: return "sound 500-2000 Hz (vane pass / flow noise)";
    case 13: return "sound 2000-8000 Hz (bearing wear / cavitation / air leak)";
    case 14: return "temperature";
    default: return "other";
  }
}

static int16_t gw_s(uint16_t v) { return (int16_t)v; }

// JSON for one reading. ok = gw_check result. Returns length written.
static int gw_json(char *out, int size, const char *site, uint8_t addr, unsigned long uptime_s, int ok,
                   const uint16_t *g) {
  if (ok != 0)
    return snprintf(out, size, "{\"site\":\"%s\",\"sensor\":%u,\"gw_uptime_s\":%lu,\"ok\":false,\"error\":\"%s\"}",
                    site, addr, uptime_s, gw_err_text(ok));
  uint16_t st = g[0];
  int health = g[1] == 255 ? -1 : g[1];
  int zone = g[23];
  int alert = (st & 16) || (health >= 0 && health < 50);
  char temp[16];
  if (g[22] == 0x8000) snprintf(temp, sizeof temp, "null"); else snprintf(temp, sizeof temp, "%.1f", gw_s(g[22]) / 10.0);
  char hs[8];
  if (health < 0) snprintf(hs, sizeof hs, "null"); else snprintf(hs, sizeof hs, "%d", health);
  return snprintf(out, size,
    "{\"site\":\"%s\",\"sensor\":%u,\"gw_uptime_s\":%lu,\"ok\":true,"
    "\"running\":%s,\"learning\":%s,\"learnt\":%s,\"warning\":%s,\"alarm\":%s,\"alert\":%s,"
    "\"health\":%s,\"anomaly\":%.2f,\"reason\":%u,\"reason_text\":\"%s\",\"zone\":\"%c\","
    "\"vib_mm_s\":%.2f,\"vib_xyz_mm_s\":[%.2f,%.2f,%.2f],\"acc_rms_mg\":%u,\"crest\":%.2f,\"kurtosis\":%.2f,"
    "\"peak_hz\":%.1f,\"peak_mm_s\":%.2f,\"bands_mm_s\":[%.2f,%.2f,%.2f,%.2f],"
    "\"sound_dbfs\":%.1f,\"sound_centroid_hz\":%u,\"sound_bands_dbfs\":[%.1f,%.1f,%.1f],"
    "\"temp_c\":%s,\"run_hours\":%.2f,\"starts\":%u,\"learnt_windows\":%u,\"fw\":%.2f,\"sensor_uptime_min\":%u,"
    "\"faults\":{\"imu\":%s,\"mic\":%s,\"temp\":%s}}",
    site, addr, uptime_s,
    (st & 1) ? "true" : "false", (st & 2) ? "true" : "false", (st & 4) ? "true" : "false",
    (st & 8) ? "true" : "false", (st & 16) ? "true" : "false", alert ? "true" : "false",
    hs, g[2] / 100.0, g[3], gw_reason_text(g[3]), (zone >= 1 && zone <= 4) ? "ABCD"[zone - 1] : '-',
    g[4] / 100.0, g[5] / 100.0, g[6] / 100.0, g[7] / 100.0, g[8], g[9] / 100.0, g[10] / 100.0,
    g[11] / 10.0, g[12] / 100.0, g[13] / 100.0, g[14] / 100.0, g[15] / 100.0, g[16] / 100.0,
    gw_s(g[17]) / 10.0, g[18], gw_s(g[19]) / 10.0, gw_s(g[20]) / 10.0, gw_s(g[21]) / 10.0,
    temp, (((uint32_t)g[24] << 16) | g[25]) / 3600.0, g[26], g[27], g[28] / 100.0, g[29],
    (st & 32) ? "true" : "false", (st & 64) ? "true" : "false", (st & 128) ? "true" : "false");
}
