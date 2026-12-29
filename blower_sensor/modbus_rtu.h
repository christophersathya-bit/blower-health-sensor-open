// SPDX-License-Identifier: GPL-3.0-or-later
// modbus_rtu.h - minimal Modbus RTU slave: functions 03, 04, 06, 16; exceptions 01, 02, 03.
// Plain C.  The caller collects a frame (bytes separated by >= 3.5 character times of silence) and calls
// mb_process; it returns the number of response bytes to send (0: no answer - wrong address, bad CRC, broadcast).
#pragma once
#include <stdint.h>

static uint16_t mb_crc(const uint8_t *d, int n) {
  uint16_t c = 0xFFFF;
  for (int i = 0; i < n; i++) {
    c ^= d[i];
    for (int b = 0; b < 8; b++) c = (c & 1) ? (uint16_t)((c >> 1) ^ 0xA001) : (uint16_t)(c >> 1);
  }
  return c;
}

static int mb_finish(uint8_t *r, int n) {
  uint16_t c = mb_crc(r, n);
  r[n] = (uint8_t)(c & 0xFF); r[n + 1] = (uint8_t)(c >> 8);
  return n + 2;
}

static int mb_exception(uint8_t addr, uint8_t fc, uint8_t code, uint8_t *r) {
  r[0] = addr; r[1] = (uint8_t)(fc | 0x80); r[2] = code;
  return mb_finish(r, 3);
}

// write callback: return 0 to accept (it may store side effects), or an exception code (e.g. 3) to refuse
typedef int (*mb_write_cb)(uint16_t reg, uint16_t value);

static int mb_process(uint8_t addr, const uint8_t *q, int n, uint8_t *r, const uint16_t *inr, int nin,
                      uint16_t *hold, int nhold, mb_write_cb cb) {
  if (n < 4) return 0;
  uint16_t c = mb_crc(q, n - 2);
  if (q[n - 2] != (uint8_t)(c & 0xFF) || q[n - 1] != (uint8_t)(c >> 8)) return 0;
  uint8_t dest = q[0], fc = q[1];
  if (dest != addr && dest != 0) return 0;
  int bcast = dest == 0;
  if (fc == 3 || fc == 4) {
    if (n != 8 || bcast) return 0;
    int start = (q[2] << 8) | q[3], cnt = (q[4] << 8) | q[5];
    const uint16_t *tab = fc == 3 ? hold : inr;
    int size = fc == 3 ? nhold : nin;
    if (cnt < 1 || cnt > 125) return mb_exception(addr, fc, 3, r);
    if (start + cnt > size) return mb_exception(addr, fc, 2, r);
    r[0] = addr; r[1] = fc; r[2] = (uint8_t)(2 * cnt);
    for (int i = 0; i < cnt; i++) { r[3 + 2 * i] = (uint8_t)(tab[start + i] >> 8); r[4 + 2 * i] = (uint8_t)(tab[start + i] & 0xFF); }
    return mb_finish(r, 3 + 2 * cnt);
  }
  if (fc == 6) {
    if (n != 8) return 0;
    int reg = (q[2] << 8) | q[3];
    uint16_t val = (uint16_t)((q[4] << 8) | q[5]);
    if (reg >= nhold) return bcast ? 0 : mb_exception(addr, fc, 2, r);
    int e = cb ? cb((uint16_t)reg, val) : 0;
    if (e) return bcast ? 0 : mb_exception(addr, fc, (uint8_t)e, r);
    hold[reg] = val;
    if (bcast) return 0;
    for (int i = 0; i < 6; i++) r[i] = q[i];
    r[0] = addr;
    return mb_finish(r, 6);
  }
  if (fc == 16) {
    if (n < 9) return 0;
    int start = (q[2] << 8) | q[3], cnt = (q[4] << 8) | q[5], bytes = q[6];
    if (n != 9 + bytes) return 0;
    if (cnt < 1 || cnt > 123 || bytes != 2 * cnt) return bcast ? 0 : mb_exception(addr, fc, 3, r);
    if (start + cnt > nhold) return bcast ? 0 : mb_exception(addr, fc, 2, r);
    for (int i = 0; i < cnt; i++) {
      uint16_t val = (uint16_t)((q[7 + 2 * i] << 8) | q[8 + 2 * i]);
      int e = cb ? cb((uint16_t)(start + i), val) : 0;
      if (e) return bcast ? 0 : mb_exception(addr, fc, (uint8_t)e, r);
      hold[start + i] = val;
    }
    if (bcast) return 0;
    r[0] = addr; r[1] = 16; r[2] = q[2]; r[3] = q[3]; r[4] = q[4]; r[5] = q[5];
    return mb_finish(r, 6);
  }
  return bcast ? 0 : mb_exception(addr, fc, 1, r);
}
