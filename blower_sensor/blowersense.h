// SPDX-License-Identifier: GPL-3.0-or-later
// blowersense.h - signal processing, learning and health scoring of the Matrika blower / pump health sensor.
// Plain C (C99 / C++), no allocation, no library beyond math.h.  Checked in simulation against an independent
// reference implementation of the same arithmetic.
//
//  Vibration : BS_N samples per axis at BS_FS Hz (accelerometer, g)  -> velocity RMS 10-450 Hz (mm/s) per axis,
//              4 velocity bands, dominant frequency, acceleration RMS (mg), crest factor, kurtosis
//  Sound     : BS_ASEG x BS_AN samples at BS_AFS Hz (int16 PCM)      -> level (dBFS), spectral centroid (Hz),
//              3 band levels (dBFS)
//  Health    : per-site baseline learnt while the machine runs normally (Welford mean / variance of 15
//              features) -> anomaly score (RMS of z-scores), the feature that deviates most, health 0..100
#pragma once
#include <math.h>
#include <stdint.h>

#define BS_N 512            // vibration window (samples per axis)
#define BS_FS 1000.0f       // vibration sample rate (Hz)
#define BS_FLO 10.0f        // velocity band (Hz)
#define BS_FHI 450.0f
#define BS_AN 1024          // audio FFT size
#define BS_ASEG 4           // audio segments per window (4 x 1024 = 4096 samples, 0.256 s)
#define BS_AFS 16000.0f     // audio sample rate (Hz)
#define BS_K 15             // features used for the anomaly score
#define BS_G 9.80665f
#define BS_PI 3.14159265358979f

typedef struct {
  float vib;                // overall velocity RMS, max of the three axes (mm/s)
  float v[3];               // velocity RMS per axis (mm/s)
  float band[4];            // velocity RMS in 10-60, 60-120, 120-250, 250-450 Hz (mm/s, all axes combined)
  float fdom, vdom;         // dominant velocity component: frequency (Hz) and RMS (mm/s)
  float arms_mg;            // acceleration RMS without gravity, largest axis (mg)
  float crest;              // peak / RMS on that axis
  float kurt;               // kurtosis, largest of the three axes (3 = random, >4 = impacts)
  float db;                 // sound level (dBFS)
  float centroid;           // spectral centroid (Hz)
  float sband[3];           // sound level in 50-500, 500-2000, 2000-8000 Hz (dBFS)
  float temp;               // housing temperature (degC)
  int axis;                 // axis with the largest acceleration RMS (0 x, 1 y, 2 z)
} bs_features;

typedef struct { uint32_t n; float mean[BS_K]; float m2[BS_K]; } bs_baseline;

// Minimum spread of each feature (avoids division by a tiny learnt standard deviation)
static const float BS_FLOOR[BS_K] = {0.1f, 2.0f, 0.1f, 0.2f, 0.05f, 0.05f, 0.05f, 0.05f,
                                     1.0f, 0.05f, 1.0f, 1.0f, 1.0f, 3.0f, 0.05f};
// Features that can be the reported reason (they point to a cause); overall levels count in the score only
static const uint8_t BS_DIAG[BS_K] = {0, 0, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0};

static float bs_re[BS_AN], bs_im[BS_AN];

static void bs_fft(float *re, float *im, int n) {
  for (int i = 1, j = 0; i < n; i++) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
  }
  for (int len = 2; len <= n; len <<= 1) {
    for (int k = 0; k < len / 2; k++) {
      float ang = -2.0f * BS_PI * (float)k / (float)len, wr = cosf(ang), wi = sinf(ang);
      for (int i = 0; i < n; i += len) {
        int a = i + k, b = i + k + len / 2;
        float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
        re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti;
      }
    }
  }
}

static float bs_hann(int i, int n) { return 0.5f - 0.5f * cosf(2.0f * BS_PI * (float)i / (float)n); }

// acc: BS_N rows of {x, y, z} in g
static void bs_vibration(const float acc[][3], bs_features *f) {
  float U = 0.0f;
  for (int i = 0; i < BS_N; i++) { float w = bs_hann(i, BS_N); U += w * w; }
  U /= (float)BS_N;
  const float s = 2.0f / ((float)BS_N * (float)BS_N * U);
  float band2[4] = {0, 0, 0, 0}, best = -1.0f, rms_max = -1.0f;
  f->vib = 0.0f; f->kurt = 0.0f; f->fdom = 0.0f; f->vdom = 0.0f; f->axis = 0; f->crest = 0.0f;
  for (int a = 0; a < 3; a++) {
    float mean = 0.0f;
    for (int i = 0; i < BS_N; i++) mean += acc[i][a];
    mean /= (float)BS_N;
    float ms = 0.0f, m4 = 0.0f, peak = 0.0f;
    for (int i = 0; i < BS_N; i++) {
      float x = (acc[i][a] - mean) * BS_G;
      ms += x * x; m4 += x * x * x * x;
      if (fabsf(x) > peak) peak = fabsf(x);
      bs_re[i] = x * bs_hann(i, BS_N); bs_im[i] = 0.0f;
    }
    ms /= (float)BS_N; m4 /= (float)BS_N;
    float rms = sqrtf(ms);
    float kurt = ms > 1e-12f ? m4 / (ms * ms) : 0.0f;
    if (kurt > f->kurt) f->kurt = kurt;
    if (rms > rms_max) { rms_max = rms; f->axis = a; f->crest = rms > 1e-9f ? peak / rms : 0.0f; }
    bs_fft(bs_re, bs_im, BS_N);
    float vsum = 0.0f;
    for (int k = 1; k < BS_N / 2; k++) {
      float fr = (float)k * BS_FS / (float)BS_N;
      if (fr < BS_FLO || fr > BS_FHI) continue;
      float w2 = (2.0f * BS_PI * fr) * (2.0f * BS_PI * fr);
      float v2 = (bs_re[k] * bs_re[k] + bs_im[k] * bs_im[k]) / w2;
      vsum += v2;
      int b = fr < 60.0f ? 0 : fr < 120.0f ? 1 : fr < 250.0f ? 2 : 3;
      band2[b] += v2;
      if (v2 > best) { best = v2; f->fdom = fr; }
    }
    f->v[a] = 1000.0f * sqrtf(s * vsum);
    if (f->v[a] > f->vib) f->vib = f->v[a];
  }
  for (int b = 0; b < 4; b++) f->band[b] = 1000.0f * sqrtf(s * band2[b]);
  f->vdom = 1000.0f * sqrtf(s * best);
  f->arms_mg = rms_max / BS_G * 1000.0f;
}

// pcm: BS_ASEG * BS_AN samples
static void bs_audio(const int16_t *pcm, bs_features *f) {
  const int n = BS_AN * BS_ASEG;
  float mean = 0.0f, ms = 0.0f;
  for (int i = 0; i < n; i++) mean += (float)pcm[i] / 32768.0f;
  mean /= (float)n;
  float U = 0.0f;
  for (int i = 0; i < BS_AN; i++) { float w = bs_hann(i, BS_AN); U += w * w; }
  U /= (float)BS_AN;
  float ptot = 0.0f, pf = 0.0f, pb[3] = {0, 0, 0};
  for (int sgi = 0; sgi < BS_ASEG; sgi++) {
    for (int i = 0; i < BS_AN; i++) {
      float x = (float)pcm[sgi * BS_AN + i] / 32768.0f - mean;
      ms += x * x;
      bs_re[i] = x * bs_hann(i, BS_AN); bs_im[i] = 0.0f;
    }
    bs_fft(bs_re, bs_im, BS_AN);
    for (int k = 1; k < BS_AN / 2; k++) {
      float fr = (float)k * BS_AFS / (float)BS_AN, p = bs_re[k] * bs_re[k] + bs_im[k] * bs_im[k];
      ptot += p; pf += p * fr;
      if (fr >= 50.0f && fr < 500.0f) pb[0] += p;
      else if (fr >= 500.0f && fr < 2000.0f) pb[1] += p;
      else if (fr >= 2000.0f && fr < 8000.0f) pb[2] += p;
    }
  }
  f->db = 20.0f * log10f(sqrtf(ms / (float)n) + 1e-9f);
  f->centroid = ptot > 0.0f ? pf / ptot : 0.0f;
  const float s = 2.0f / ((float)BS_AN * (float)BS_AN * U) / (float)BS_ASEG;
  for (int b = 0; b < 3; b++) f->sband[b] = 10.0f * log10f(s * pb[b] + 1e-12f);
}

// NTC 10 k / B 3950 to GND, 10 k from 3.3 V: frac = ADC reading / full scale
static float bs_ntc(float frac) {
  if (frac <= 0.001f || frac >= 0.999f) return NAN;
  float r = 10000.0f * frac / (1.0f - frac);
  return 1.0f / (1.0f / 298.15f + logf(r / 10000.0f) / 3950.0f) - 273.15f;
}

static void bs_vector(const bs_features *f, float *v) {
  v[0] = f->vib; v[1] = f->arms_mg; v[2] = f->crest; v[3] = f->kurt;
  for (int b = 0; b < 4; b++) v[4 + b] = log10f(f->band[b] + 1e-3f);
  v[8] = f->db; v[9] = f->centroid / 1000.0f;
  for (int b = 0; b < 3; b++) v[10 + b] = f->sband[b];
  v[13] = isnan(f->temp) ? 0.0f : f->temp;
  v[14] = log10f(f->vdom + 1e-3f);
}

static void bs_learn(bs_baseline *b, const float *v) {
  b->n++;
  for (int i = 0; i < BS_K; i++) {
    float d = v[i] - b->mean[i];
    b->mean[i] += d / (float)b->n;
    b->m2[i] += d * (v[i] - b->mean[i]);
  }
}

// anomaly = RMS of the z-scores over all features; *worst = 1 + index of the diagnostic feature (BS_DIAG) with
// the largest |z|: the reason code reported to the operator
static float bs_anomaly(const bs_baseline *b, const float *v, int *worst) {
  float sum = 0.0f, zmax = -1.0f;
  *worst = 0;
  for (int i = 0; i < BS_K; i++) {
    float sd = b->n > 1 ? sqrtf(b->m2[i] / (float)(b->n - 1)) : 0.0f;
    float den = fmaxf(sd, 0.05f * fabsf(b->mean[i]) + BS_FLOOR[i]);
    float z = (v[i] - b->mean[i]) / den;
    sum += z * z;
    if (BS_DIAG[i] && fabsf(z) > zmax) { zmax = fabsf(z); *worst = i + 1; }
  }
  return sqrtf(sum / (float)BS_K);
}

static int bs_health(float anomaly) {
  float h = 100.0f - 12.0f * (anomaly - 1.0f);
  if (h > 100.0f) h = 100.0f;
  if (h < 0.0f) h = 0.0f;
  return (int)(h + 0.5f);
}

// ISO 10816-3 style zone from velocity RMS; lim = A/B, B/C, C/D boundaries in 0.01 mm/s
static int bs_zone(float vib, const uint16_t *lim) {
  float v = vib * 100.0f;
  return v < lim[0] ? 1 : v < lim[1] ? 2 : v < lim[2] ? 3 : 4;
}
