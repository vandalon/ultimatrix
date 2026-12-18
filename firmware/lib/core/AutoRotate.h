#pragma once
// ESP32-S3 only (Adafruit Matrix Portal S3): picks the display orientation from the LIS3DH accelerometer on the board's I2C bus
// (SDA GPIO 16, SCL GPIO 17, address 0x19, WHO_AM_I 0x33; the HUB75 socket uses none of these pins). Header-only and not
// included by the classic ESP32 builds, so they do not grow.
//
// The sensor is read 4 times a second (10 Hz output rate, 8-bit, +-2 g). The reading is smoothed, a tilt towards flat is ignored,
// the current orientation stays until gravity is more than 60 degrees from it, and a new one must hold for 3 seconds.
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include <Arduino.h>
#include <Wire.h>
#include <math.h>

namespace autorot {
constexpr uint8_t kAddr = 0x19, kSda = 16, kScl = 17;
constexpr uint32_t kReadMs = 250, kHoldMs = 3000;
constexpr float kFlat = 0.4f;     // g in the panel plane below which the clock lies (nearly) flat: keep the orientation
constexpr float kKeep = 60.0f;    // degrees from the current orientation before another one is considered
// Gravity angle (atan2(y, x) of the sensor, degrees) when the picture is upright (rotation 0), and the direction rotation 1..3 turn it
constexpr float kAngle0 = -90.0f, kStep = 90.0f;

struct State {
  bool found = false, primed = false;
  float x = 0, y = 0;
  int8_t current = 0, pending = -1;
  uint32_t lastRead = 0, pendingSince = 0;
};
inline State &state() { static State s; return s; }

inline bool readRaw(uint8_t reg, uint8_t *buf, size_t n) {
  Wire.beginTransmission(kAddr); Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  return Wire.requestFrom((int)kAddr, (int)n) == (int)n && Wire.readBytes(buf, n) == n;
}
inline bool writeReg(uint8_t reg, uint8_t value) { Wire.beginTransmission(kAddr); Wire.write(reg); Wire.write(value); return Wire.endTransmission() == 0; }

inline float angleDiff(float a, float b) { float d = fmodf(a - b + 540.0f, 360.0f) - 180.0f; return d; }
inline int nearest(float angle) {
  int best = 0; float bestDiff = 1000;
  for (int r = 0; r < 4; ++r) { float d = fabsf(angleDiff(angle, kAngle0 + kStep * r)); if (d < bestDiff) { bestDiff = d; best = r; } }
  return best;
}

// One sample into the smoothed x/y (g). Returns false when the sensor did not answer
inline bool sample(float alpha) {
  uint8_t d[6];
  if (!readRaw(0x28 | 0x80, d, 6)) return false;  // OUT_X_L with register auto-increment; the high bytes are the 8-bit values
  float gx = (int8_t)d[1] * 0.016f, gy = (int8_t)d[3] * 0.016f;
  State &s = state();
  if (!s.primed) { s.x = gx; s.y = gy; s.primed = true; } else { s.x += alpha * (gx - s.x); s.y += alpha * (gy - s.y); }
  return true;
}

// Finds the sensor and returns the orientation it shows now (0..3), or -1 when there is none
inline int begin() {
  State &s = state();
  Wire.begin(kSda, kScl, 100000);
  Wire.setTimeOut(10);
  uint8_t id = 0;
  if (!readRaw(0x0F, &id, 1) || id != 0x33 || !writeReg(0x20, 0x27) || !writeReg(0x23, 0x00)) { Wire.end(); return -1; }  // CTRL_REG1: 10 Hz, X/Y/Z on; CTRL_REG4: +-2 g
  s.found = true;
  delay(120);  // the first sample after power-up
  if (sample(1.0f) && hypotf(s.x, s.y) >= kFlat) s.current = nearest(atan2f(s.y, s.x) * 57.29578f);
  return s.current;
}

inline bool present() { return state().found; }

// Call from the main loop with millis(). Returns the orientation to show (0..3)
inline int poll(uint32_t now) {
  State &s = state();
  if (!s.found || now - s.lastRead < kReadMs) return s.current;
  s.lastRead = now;
  if (!sample(0.3f)) return s.current;
  if (hypotf(s.x, s.y) < kFlat) { s.pending = -1; return s.current; }
  float angle = atan2f(s.y, s.x) * 57.29578f;
  if (fabsf(angleDiff(angle, kAngle0 + kStep * s.current)) < kKeep) { s.pending = -1; return s.current; }
  int candidate = nearest(angle);
  if (candidate != s.pending) { s.pending = candidate; s.pendingSince = now; }
  else if (now - s.pendingSince >= kHoldMs) { s.current = candidate; s.pending = -1; }
  return s.current;
}
}  // namespace autorot
#endif
