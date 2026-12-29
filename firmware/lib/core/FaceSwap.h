// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once
// ESP32-S3 only (Adafruit Matrix Portal S3): choose and install another face with the board's two buttons. Header-only and not
// included by the classic ESP32 builds.
//
// Adafruit's pinout page: UP is Arduino pin 6 (GPIO 6), DOWN is pin 7 (GPIO 7). The board has no pull-up resistors on them and a
// press pulls the pin low, so the internal pull-ups are switched on.
//
// UP and DOWN step through the other faces (the name is on the panel; the face that runs now is left out). kAskMs after the last press the panel asks: UP installs the face,
// DOWN goes back to the list. Without a press for kCloseMs the clock comes back (a line shows the time that is left, from kTimerMs on). The install is main.cpp's signed face install.
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include <Arduino.h>
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <MiniFont.h>
#include <TramDot.h>
#include "PanelLayout.h"

namespace faceswap {
constexpr uint8_t kUp = 6, kDown = 7;
constexpr uint32_t kSampleMs = 20, kAskMs = 3000, kCloseMs = 15000, kTimerMs = 2000, kMessageMs = 4000, kInstallMs = 300000, kRedrawMs = 100;

struct Face { const char *label, *mode; };
constexpr Face kFaces[] = {{"HOME", "home"},     {"FOOTBALL", "football"}, {"F1", "f1"},         {"MOTOGP", "motogp"}, {"TETRIS", "tetris"},
                           {"WORDS", "word"},    {"MARIO", "mario"},       {"LUIGI", "luigi"},   {"PAC-MAN", "pacman"}, {"INVADERS", "invaders"},
                           {"PONG", "pong"},     {"BINARY", "binary"},     {"BEAT TIME", "beat"}, {"NBA", "nba"},       {"MLB", "mlb"},
                           {"NFL", "nfl"},       {"RADAR", "radar"}};
constexpr int kFaceCount = sizeof(kFaces) / sizeof(kFaces[0]);

// What main.cpp does for the swapper: start the install of a face (false = refused), and tell how the running install goes
struct Host {
  bool (*install)(const char *mode);
  void (*progress)(bool &busy, bool &failed, int &percent);
};

enum State : uint8_t { Closed, Pick, Ask, Installing, Message };
struct Swap {
  State state = Closed;
  int index = 0;
  uint32_t lastSample = 0, since = 0, lastDraw = 0;
  uint8_t rotation = 0;
  bool upHeld = false, downHeld = false, dirty = false, sawBusy = false;
  bool waitRelease = false;
  int percent = -1;
  const char *message = "";
};
inline Swap &swap() { static Swap s; return s; }

// Pod side in the upright calibration pose: top, right, bottom, left.
// The taught pin was physically upper/left in that pose.
struct Mount {
  uint8_t side = 255, rotation = 0, pin = 0, reserved = 0;
  bool valid() const { return side < 4 && rotation < 4 && (pin == kUp || pin == kDown) && reserved == 0; }
};
inline Mount &mount() { static Mount m; return m; }

struct Direction { bool sideways, reverse; };
inline Direction direction(uint8_t rotation) {
  const Mount &m = mount();
  if (!m.valid()) return {(rotation & 1) != 0, rotation >= 2};  // older calibrations
  const int turns = (rotation + 4 - m.rotation) % 4;
  const int side = (m.side + 4 - turns) % 4;
  // The chosen upper/left button points up (0) or left (3) from its partner.
  const int anchor = (m.side & 1) ? 0 : 3;
  const int vector = (anchor + 4 - turns) % 4;
  const bool taughtIsPreferred = vector == 0 || vector == 3;
  return {(side & 1) == 0, taughtIsPreferred ? m.pin != kUp : m.pin == kUp};
}
inline void blockUntilReleased() { swap().waitRelease = true; }

inline void begin() { pinMode(kUp, INPUT_PULLUP); pinMode(kDown, INPUT_PULLUP); }
inline bool active() { return swap().state != Closed; }

inline int indexOf(const char *mode) {
  for (int i = 0; i < kFaceCount; i++) if (!strcmp(kFaces[i].mode, mode)) return i;
  return -1;
}

inline void trackRotation(Swap &s, uint8_t rotation) {
  if (s.rotation == rotation) return;
  s.rotation = rotation;
  s.dirty = true;
  s.waitRelease = true;
}

// Call from the main loop. current = the running face's mode name
inline void poll(uint32_t now, const char *current, const Host &host, uint8_t rotation) {
  Swap &s = swap();
  trackRotation(s, rotation);
  if (now - s.lastSample < kSampleMs) return;
  s.lastSample = now;
  const bool upPin = digitalRead(kUp) == LOW, downPin = digitalRead(kDown) == LOW;
  // Detect edges on the pins first. Turning the display must not turn a held button into a fresh press.
  const bool newUp = upPin && !s.upHeld, newDown = downPin && !s.downHeld;
  const bool turned = direction(s.rotation).reverse;
  const bool down = turned ? upPin : downPin;
  const bool pressUp = !s.waitRelease && (turned ? newDown : newUp);
  const bool pressDown = !s.waitRelease && (turned ? newUp : newDown);
  s.upHeld = upPin; s.downHeld = downPin;
  if (!upPin && !downPin) s.waitRelease = false;
  auto go = [&](State state) { s.state = state; s.since = now; s.dirty = true; };
  auto step = [&](int by) {  // the face that runs now is not in the list
    do s.index = (s.index + by + kFaceCount) % kFaceCount; while (!strcmp(kFaces[s.index].mode, current));
    go(Pick);
  };
  switch (s.state) {
    case Closed:
      if (pressUp || pressDown) { const int at = indexOf(current); s.index = at < 0 ? 0 : at; step(pressUp ? -1 : 1); }
      break;
    case Pick:
      if (pressUp) step(-1);
      else if (pressDown) step(1);
      else if (now - s.since >= kAskMs) {
        s.waitRelease = upPin || downPin;
        go(Ask);
      }
      break;
    case Ask:
      if (pressDown) go(Pick);
      else if (pressUp && !down) {
        if (host.install(kFaces[s.index].mode)) { s.percent = -1; s.sawBusy = false; go(Installing); }
        else { s.message = "NOT NOW"; go(Message); }
      } else if (now - s.since >= kCloseMs) go(Closed);
      break;
    case Installing: {  // the clock restarts into the new face by itself when the install is done
      bool busy = false, failed = false;
      int percent = -1;
      host.progress(busy, failed, percent);
      s.sawBusy = s.sawBusy || busy;
      if (percent != s.percent) { s.percent = percent; s.dirty = true; }
      if (failed && !busy) { s.message = "FAILED"; go(Message); }
      else if (now - s.since >= kInstallMs) go(Closed);
      break;
    }
    case Message:
      if (now - s.since >= kMessageMs) go(Closed);
      break;
  }
}

// Draws the swapper's screen when it changed (or every kRedrawMs, for the bar). Call only while active()
inline void draw(MatrixPanel_I2S_DMA &d, uint32_t now) {
  Swap &s = swap();
  trackRotation(s, d.getRotation());
  if (!s.dirty && now - s.lastDraw < kRedrawMs) return;  // not on every pass of a fast loop: an ESP32-S3 flickers when it is redrawn too soon
  s.dirty = false;
  s.lastDraw = now;
  const int W = layout::width, H = layout::height;
  const bool tall = H >= 64;
  const uint16_t white = d.color565(235, 240, 235), grey = d.color565(110, 115, 130), gold = d.color565(255, 200, 60),
                 green = d.color565(120, 230, 120), blue = d.color565(110, 190, 255), red = d.color565(240, 90, 70);
  // Centred text: the dot-matrix capitals when they fit, else the small font
  auto text = [&](const char *t, int y, uint16_t colour, bool small = false) {
    if (!small && facekit::tramWidth(t) <= W - 2) facekit::tramText(d, t, (W - facekit::tramWidth(t)) / 2, y, colour, 0, W);
    else facekit::miniText(d, t, (W - facekit::miniWidth(t)) / 2, y + (small ? 0 : 1), colour);
  };
  auto arrow = [&](int cx, int y, bool up, uint16_t colour) {
    for (int i = 0; i < 4; i++) { const int r = up ? i : 3 - i; d.drawFastHLine(cx - r, y + i, 2 * r + 1, colour); }
  };
  // An arrow and a word, centred as one
  auto choice = [&](const char *t, int y, bool install, uint16_t colour) {
    const bool big = tall && facekit::tramWidth(t) + 10 <= W - 2;
    const int w = (big ? facekit::tramWidth(t) : facekit::miniWidth(t)) + 10, x = (W - w) / 2;
    if (direction(s.rotation).sideways) {  // left installs, right cancels
      for (int i = 0; i < 4; i++) {
        const int r = install ? i : 3 - i;
        d.drawFastVLine(x + 1 + i, y + 3 - r, 2 * r + 1, colour);
      }
    } else {
      arrow(x + 3, y + (big ? 2 : 1), install, colour);
    }
    if (big) facekit::tramText(d, t, x + 10, y, colour, 0, W);
    else facekit::miniText(d, t, x + 10, y, colour);
  };
  auto bar = [&](int y, int percent, uint16_t colour) {
    d.drawRect(6, y, W - 12, 3, d.color565(60, 62, 70));
    if (percent > 0) d.drawFastHLine(7, y + 1, (W - 14) * (percent > 100 ? 100 : percent) / 100, colour);
  };
  const char *name = kFaces[s.index].label;
  d.fillScreen(0);
  switch (s.state) {
    case Pick:
      if (direction(s.rotation).sideways) {
        for (int i = 0; i < 4; ++i) {
          d.drawFastVLine(W / 2 - 3 + i, (tall ? 12 : 0) + 3 - i, 2 * i + 1, blue);
          const int r = 3 - i;
          d.drawFastVLine(W / 2 - 3 + i, (tall ? 48 : 25) + 3 - r, 2 * r + 1, blue);
        }
      } else {
        arrow(W / 2, tall ? 12 : 0, true, blue);
        arrow(W / 2, tall ? 48 : 28, false, blue);
      }
      text(name, tall ? 28 : 12, white);
      break;
    case Ask:
      text(name, tall ? 8 : 1, white);
      choice("INSTALL", tall ? 26 : 12, true, gold);
      choice("CANCEL", tall ? 40 : 21, false, grey);
      if (now - s.since >= kTimerMs) {  // after a short wait: a line that runs out when the question goes away
        const uint32_t left = now - s.since < kCloseMs ? kCloseMs - (now - s.since) : 0;
        d.drawFastHLine(6, H - 2, (int)((W - 12) * left / (kCloseMs - kTimerMs)), grey);
        if (tall) d.drawFastHLine(6, H - 3, (int)((W - 12) * left / (kCloseMs - kTimerMs)), grey);
      }
      break;
    case Installing: {
      char line[24];
      text(name, tall ? 8 : 1, white);
      if (tall) {
        text("INSTALLING", 26, green, true);
        if (s.percent >= 0) { snprintf(line, sizeof(line), "%d%%", s.percent); text(line, 36, green, true); }
      } else {
        if (s.percent >= 0) snprintf(line, sizeof(line), "INSTALL %d%%", s.percent); else strlcpy(line, "INSTALLING", sizeof(line));
        text(line, 13, green, true);
      }
      bar(tall ? 52 : 26, s.percent, green);
      break;
    }
    case Message:
      text(name, tall ? 8 : 1, white);
      text(s.message, tall ? 30 : 16, red);
      break;
    case Closed:
      break;
  }
  d.flipDMABuffer();
}
}  // namespace faceswap
#endif
