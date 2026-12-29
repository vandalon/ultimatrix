#pragma once
// ESP32-S3 only (Adafruit Matrix Portal S3): picks the display orientation from the LIS3DH accelerometer on the board's I2C bus
// (SDA GPIO 16, SCL GPIO 17, address 0x19, WHO_AM_I 0x33; the HUB75 socket uses none of these pins). Header-only and not
// included by the classic ESP32 builds, so they do not grow.
//
// The sensor is read 20 times a second (50 Hz output rate, 8-bit, +-2 g). The reading is smoothed, a tilt towards flat is ignored,
// the current orientation stays until gravity is more than 60 degrees from it, and a new one must hold for 0.3 seconds (about half a second in all).
// On a 64x32 panel only 0 and 180 degrees are used and the other one must be within 60 degrees of gravity to take over.
// Two measured gravity vectors define the panel plane, even when the board is mounted on edge.
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include <Arduino.h>
#include <Wire.h>
#include <math.h>
#include "Console.h"
#include "PanelLayout.h"

namespace autorot {
constexpr uint8_t kAddr = 0x19, kSda = 16, kScl = 17;
constexpr uint32_t kReadMs = 50, kHoldMs = 300;
constexpr float kFlat = 0.4f;     // g in the panel plane below which the clock lies (nearly) flat: keep the orientation
constexpr int kTurns = layout::height == 32 ? 2 : 1;  // 64x32: only upright and upside down (a picture 64 wide does not fit when turned 90 degrees)
constexpr float kKeep = kTurns == 2 ? 120.0f : 60.0f;    // degrees from the current orientation before another one is considered
constexpr int kQuarterTurn = 90;

struct Vector {
  float x, y, z;
  float dot(Vector v) const { return x * v.x + y * v.y + z * v.z; }
  Vector scale(float k) const { return {x * k, y * k, z * k}; }
  Vector add(Vector v) const { return {x + v.x, y + v.y, z + v.z}; }
  float length() const { return sqrtf(dot(*this)); }
  Vector unit() const { return scale(1.0f / length()); }
};

// Project gravity onto the axes for driver rotations 0 and 3. Rotation 1 turns pixels clockwise.
struct Axes {
  Vector up, right;
  float angle(Vector g) const { return atan2f(-right.dot(g), up.dot(g)) * 57.29578f; }
  float planar(Vector g) const { return hypotf(up.dot(g), right.dot(g)); }
  bool valid() const {
    return fabsf(up.length() - 1) < 0.01f && fabsf(right.length() - 1) < 0.01f && fabsf(up.dot(right)) < 0.01f;
  }
};

// Measured calibration from the standard Matrix Portal S3 mounting. Hex floats
// retain the exact values read from the calibrated board.
inline constexpr Axes kFactoryAxes{{0x1.ffb99cp-1f, 0x1.0c7228p-5f, -0.0f},
                                   {-0x1.0c7228p-5f, 0x1.ffb99cp-1f, -0.0f}};

inline Axes legacyAxes(int upright, bool reversed) {
  float a = upright * (PI / 180.0f);
  Vector up{cosf(a), sinf(a), 0};
  return {up, Vector{up.y, -up.x, 0}.scale(reversed ? -1 : 1)};
}

struct State {
  enum Init { Probe, ConfigureRange, ConfigureRate, Settling, Ready } init = Probe;
  bool primed = false, hasHeading = false, sampleOk = false;
  uint8_t attempts = 0;
  uint32_t retryAt = 0;
  Vector gravity{}, measured{};
  int8_t current = 0, pending = -1;
  Axes axes = kFactoryAxes;
  uint32_t lastRead = 0, pendingSince = 0;
};
inline State &state() { static State s; return s; }

// A single physical panel can host one preview. Only its initiating tab gets the session ID.
struct Calibration {
  enum Stage { Idle, First, Side, Live, Pod } stage = Idle;
  char id[17]{};
  uint32_t started = 0, touched = 0, changed = 0;
  Vector anchor{}, last{}, first{}, side{};
  uint8_t samples = 0, base = 0, picture = 0, seen = 0, edgeRotation = 0;
  Axes original{};
  uint8_t podSide = 255, podPin = 0, buttonCandidate = 0;
  uint32_t buttonSince = 0;
  bool buttonsReleased = false, podSkipped = false;
  bool answered = false, drawn = false;

  bool expired(uint32_t now) const { return stage != Idle && (now - touched >= 15000 || now - started >= 180000); }
  bool holding() const { return stage == First || stage == Side || stage == Pod; }
  bool steady(uint32_t now) const { return samples >= 7 && now - state().lastRead < 150; }
  void observe(Vector g) {
    answered = true;
    last = g;
    if (fabsf(g.length() - 1) > 0.2f) { samples = 0; return; }
    if (!samples || g.add(anchor.scale(-1)).length() > 0.1f) { anchor = g; samples = 1; }
    else if (samples < 7) ++samples;
  }
  void turn() {
    // At the second pose the only possible corrections are a quarter turn either way.
    picture = (picture + (stage == Side ? 2 : kTurns)) % 4;
  }
  bool makeAxes(Vector g, Axes &out);
  // The driver can report its rotation, but only the viewer can say whether the arrow points up.
  enum Pose { Moving = 0, Upright = 1, Right = 2, Inverted = 4, Left = 8 };
  bool ready(uint32_t now) const { return drawn && steady(now) && now - changed >= 350; }
  Pose pose(uint32_t now, uint8_t shown) const {
    if (stage != Live || !ready(now)) return Moving;
    Vector g = last.unit();
    if (first.dot(g) > 0.94f && shown == base) return Upright;
    if (first.dot(g) < -0.94f && shown == (base + 2) % 4) return Inverted;
    if (kTurns == 1) {
      if (side.dot(g) > 0.94f && shown == picture) return Right;
      if (side.dot(g) < -0.94f && shown == (picture + 2) % 4) return Left;
    }
    return Moving;
  }
  Pose wanted() const {
    if (kTurns == 1 && !(seen & Right)) return Right;
    if (!(seen & Inverted)) return Inverted;
    if (kTurns == 1 && !(seen & Left)) return Left;
    return Upright;  // Save is the final visual confirmation.
  }
  void flipPair(Pose position) {
    // Change only the selected pair. Rebuild the axes from the original poses, without accumulating turns.
    if (position == Right || position == Left) {
      picture = (picture + 2) % 4;
      seen &= ~(Right | Left);
    } else {
      base = (base + 2) % 4;
      seen &= ~(Upright | Inverted);
    }
  }
};
inline Calibration trial;

inline bool readRaw(uint8_t reg, uint8_t *buf, size_t n) {
  Wire.beginTransmission(kAddr); Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  return Wire.requestFrom((int)kAddr, (int)n) == (int)n && Wire.readBytes(buf, n) == n;
}
inline bool writeReg(uint8_t reg, uint8_t value) { Wire.beginTransmission(kAddr); Wire.write(reg); Wire.write(value); return Wire.endTransmission() == 0; }

inline float angleDiff(float a, float b) { float d = fmodf(a - b + 540.0f, 360.0f) - 180.0f; return d; }
inline int nearest(float angle) {
  int best = 0; float bestDiff = 1000;
  for (int r = 0; r < 4; r += kTurns) { float d = fabsf(angleDiff(angle, kQuarterTurn * r)); if (d < bestDiff) { bestDiff = d; best = r; } }
  return best;
}

inline bool readGravity(Vector &g) {
  uint8_t d[6];
  if (!readRaw(0x28 | 0x80, d, 6)) return false;  // OUT_X_L with register auto-increment; the high bytes are the 8-bit values
  g = Vector{float((int8_t)d[1]), float((int8_t)d[3]), float((int8_t)d[5])}.scale(0.016f);
  return true;
}

// One sample into the smoothed gravity (g). Returns false when the sensor did not answer
inline bool sample(float alpha) {
  State &s = state();
  Vector &g = s.measured;
  s.sampleOk = readGravity(g);
  if (!s.sampleOk) { trial.samples = 0; trial.answered = false; return false; }
  if (trial.stage != Calibration::Idle) trial.observe(g);
  s.gravity = s.primed ? s.gravity.scale(1 - alpha).add(g.scale(alpha)) : g;
  s.primed = true;
  return true;
}

inline bool usableHeading(const State &s) {
  return s.sampleOk && fabsf(s.measured.length() - 1) <= 0.2f && s.axes.planar(s.measured) >= kFlat;
}

// A fresh usable heading takes precedence over the stored boot pose, even when
// the clock was moved with power off. A flat or moving clock can keep the seed.
inline void seedHeading(State &s) {
  if (s.hasHeading || !usableHeading(s)) return;
  s.gravity = s.measured;
  s.current = nearest(s.axes.angle(s.gravity));
  s.hasHeading = true;
}

// Keep one boot pose after ten seconds of fresh, consistent readings. Coalesce
// successive changes and retry a failed write no sooner than one minute.
struct BootRotation {
  static constexpr uint8_t Unknown = 0xff;
  uint8_t saved = Unknown, candidate = Unknown;
  uint32_t since = 0, lastSample = 0, lastWrite = 0;
  bool attempted = false;

  static bool supported(uint8_t r) { return r < 4 && r % kTurns == 0; }
  void reset() { candidate = Unknown; }
  bool ready(uint32_t now, uint8_t rotation, uint32_t sampleAt) {
    if (!supported(rotation) || rotation == saved || now - sampleAt >= 150) { reset(); return false; }
    if (rotation != candidate || sampleAt - lastSample >= 150) {
      candidate = rotation;
      since = sampleAt;
    }
    lastSample = sampleAt;
    if (sampleAt - since < 10000 || (attempted && now - lastWrite < 60000)) return false;
    lastWrite = now;
    attempted = true;
    return true;
  }
};

// Only this driver uses Wire. Close a failed bus so the next attempt really starts it again.
constexpr uint8_t kFastAttempts = 3;
inline bool present() { return state().init == State::Ready; }
inline bool detecting() { return !present() && state().attempts < kFastAttempts; }

// One timed I2C operation per pass. True only when the first sample arrives.
inline bool detect(uint32_t now) {
  State &s = state();
  if (present() || ((s.attempts || s.init == State::Settling) && static_cast<int32_t>(now - s.retryAt) < 0)) return false;
  const char *failure = nullptr;
  switch (s.init) {
    case State::Probe: {
      Wire.setTimeOut(10);
      if (!Wire.begin(kSda, kScl, 100000)) { failure = "bus start"; break; }
      uint8_t id = 0;
      if (!readRaw(0x0F, &id, 1)) { failure = "ID read"; break; }
      if (id != 0x33) { failure = "wrong ID"; break; }
      s.init = State::ConfigureRange;
      return false;
    }
    case State::ConfigureRange:
      if (!writeReg(0x23, 0x00)) { failure = "range setup"; break; }  // +-2 g
      s.init = State::ConfigureRate;
      return false;
    case State::ConfigureRate:
      if (!writeReg(0x20, 0x47)) { failure = "rate setup"; break; }  // 50 Hz, X/Y/Z on
      s.init = State::Settling;
      s.retryAt = millis() + 120;
      return false;
    case State::Settling:
      if (!sample(1.0f)) { failure = "first sample"; break; }
      s.lastRead = now;
      seedHeading(s);
      s.init = State::Ready;
      return true;
    case State::Ready: return false;
  }
  Wire.end();
  s.init = State::Probe;
  if (s.attempts < kFastAttempts) {
    ++s.attempts;
    consoleLog("[Rotate] accelerometer attempt %u failed (%s)\n", (unsigned)s.attempts, failure);
  }
  s.retryAt = millis() + (detecting() ? 200 : 10000);
  return false;
}

// Call from the main loop with millis(). Returns the orientation to show (0..3)
inline int poll(uint32_t now) {
  State &s = state();
  if (!present() || now - s.lastRead < kReadMs) return s.current;
  if (now - s.lastRead >= 150) trial.samples = 0;
  s.lastRead = now;
  if (!sample(0.35f)) { s.pending = -1; return s.current; }
  if (!s.hasHeading) { seedHeading(s); return s.current; }
  if (s.axes.planar(s.gravity) < kFlat) { s.pending = -1; return s.current; }
  float angle = s.axes.angle(s.gravity);
  if (fabsf(angleDiff(angle, kQuarterTurn * s.current)) < kKeep) { s.pending = -1; return s.current; }
  int candidate = nearest(angle);
  if (candidate != s.pending) { s.pending = candidate; s.pendingSince = now; }
  else if (now - s.pendingSince >= kHoldMs) { s.current = candidate; s.pending = -1; }
  return s.current;
}

inline int apply(Axes axes, Vector g) {
  State &s = state();
  s.axes = axes;
  s.pending = -1;
  s.gravity = g;
  s.primed = true;
  if (axes.planar(g) >= kFlat && (kTurns == 1 || fabsf(angleDiff(axes.angle(g), kQuarterTurn * s.current)) >= kKeep))
    s.current = nearest(axes.angle(g));
  return s.current;
}

// In this basis the measured poses initially map to rotations 0 and 3.
// Reflect only the side axis for +1 instead of -1, then rotate both axes
// together to add the same chosen base rotation to every pose.
inline bool Calibration::makeAxes(Vector g, Axes &out) {
  const float along = first.dot(g);
  if (fabsf(along) > 0.3421f) return false;  // 70..110 degrees between unit vectors
  side = g.add(first.scale(-along)).unit();
  out = {first, side};
  if (kTurns == 1) {
    if ((picture + 4 - base) % 2 == 0) return false;
    if (picture == (base + 1) % 4) out.right = side.scale(-1);
  }
  for (int i = 0; i < base; ++i) out = {out.right, out.up.scale(-1)};
  return out.valid();
}
}  // namespace autorot
#endif
