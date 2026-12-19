// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
// Beat Time (Internet Time). A day is 1000 beats of 86.4 s that start at midnight in UTC+1, without summer time, so the number is
// the same everywhere. The face shows "@512" (the @ always in front), the hundredths of the beat (".37"), a gauge of the day and
// the local time. Three styles: 0 a bar with quarter ticks (amber), 1 a ring (64 rows) or a frame (32 rows) that fills clockwise
// from the top, with a white dot that goes round once per beat (cyan), 2 ten blocks of 100 beats (green and pink).
#include "Clockface.h"
#include <FaceKit.h>
#include <MiniFont.h>
#include <Settings.h>
#include <TimeService.h>
#include <math.h>

using namespace facekit;

namespace {

// 5 x 7 glyphs, five bits per row (left pixel = bit 4): the digits, then the @
const uint8_t GLYPHS[11][7] = {
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}, {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F},
    {0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E}, {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}, {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E},
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}, {0x0E, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0E}};

// Text of digits, '@' and '.' (one cell wide, on the bottom row) with cells of sx x sy pixels and sx pixels between the glyphs;
// the first glyph takes the colour `first`. Returns the x after the text.
int bigText(MatrixPanel_I2S_DMA &d, const char *s, int x, int y, int sx, int sy, uint16_t first, uint16_t rest) {
  uint16_t colour = first;
  for (; *s; ++s, colour = rest) {
    if (*s == '.') { box(d, x, y + 6 * sy, sx, sy, colour); x += 2 * sx; continue; }
    const uint8_t *g = GLYPHS[*s == '@' ? 10 : *s - '0'];
    for (int row = 0; row < 7; ++row)
      for (int col = 0; col < 5; ++col)
        if (g[row] >> (4 - col) & 1) box(d, x + col * sx, y + row * sy, sx, sy, colour);
    x += 6 * sx;
  }
  return x;
}
int bigWidth(const char *s, int sx) {
  int w = 0;
  for (; *s; ++s) w += (*s == '.' ? 2 : 6) * sx;
  return w - sx;
}

struct Palette { uint16_t main, accent, centi, track, sub, runner; };
const Palette STYLES[3] = {
    {rgb(255, 170, 0), rgb(255, 170, 0), rgb(140, 93, 0), rgb(50, 32, 0), rgb(150, 150, 150), rgb(255, 255, 255)},   // bar: amber
    {rgb(0, 210, 255), rgb(0, 210, 255), rgb(0, 124, 150), rgb(0, 48, 66), rgb(140, 150, 160), rgb(255, 255, 255)},  // ring: cyan
    {rgb(80, 255, 90), rgb(255, 60, 200), rgb(255, 60, 200), rgb(10, 40, 12), rgb(140, 160, 140), rgb(255, 255, 255)}};  // blocks: green, pink
const Palette NIGHT = {rgb(56, 0, 0), rgb(56, 0, 0), rgb(40, 0, 0), rgb(16, 0, 0), rgb(40, 0, 0), rgb(96, 0, 0)};

// A bar of w x h pixels that is `part` of `whole` full; the pixel at the front is mixed, so the bar grows smoothly
void gauge(MatrixPanel_I2S_DMA &d, int x, int y, int w, int h, uint32_t part, uint32_t whole, uint16_t colour, uint16_t track) {
  const uint32_t fill = (uint64_t)part * w * 256 / whole;
  const int full = fill >> 8;
  box(d, x, y, w, h, track);
  box(d, x, y, full, h, colour);
  if (full < w) box(d, x + full, y, 1, h, mix(track, colour, fill & 255));
}

// Pixel i of the outline of a W x h panel, clockwise from the middle of the top row
void framePoint(int i, int h, int &x, int &y) {
  const int n = 2 * (W + h) - 4;
  int p = (i + W / 2) % n;
  if (p < W) { x = p; y = 0; return; }
  p -= W;
  if (p < h - 1) { x = W - 1; y = p + 1; return; }
  p -= h - 1;
  if (p < W - 1) { x = W - 2 - p; y = h - 1; return; }
  p -= W - 1;
  x = 0; y = h - 2 - p;
}

}  // namespace

void Clockface::update() {
  MatrixPanel_I2S_DMA &d = *_display;
  const bool tall = d.height() >= 64;
  uint8_t style = Settings::getInstance()->beatStyle;
  if (style > 2) style = 0;
  const Palette &c = _night ? NIGHT : STYLES[style];

  // Milliseconds of the day in UTC+1; the second can turn between the two reads, so read the seconds again when it did
  long ms = _time->getMilliseconds();
  time_t utc = ultime::now();
  const long after = _time->getMilliseconds();
  if (after < ms) { utc = ultime::now(); ms = after; }
  const uint32_t dayMs = (uint32_t)((utc + 3600) % 86400) * 1000 + (uint32_t)ms;
  const uint32_t centi = dayMs / 864;            // hundredths of a beat: 0 to 99999
  const uint32_t beatMs = dayMs % 86400;         // how far the current beat is (a beat is 86400 ms)

  char beats[8], part[8], local[8];
  snprintf(beats, sizeof(beats), "@%03u", (unsigned)(centi / 100));
  snprintf(part, sizeof(part), ".%02u", (unsigned)(centi % 100));
  if (_time->is24hFormat()) snprintf(local, sizeof(local), "%02d:%02d", _time->getHour24(), _time->getMinute());
  else snprintf(local, sizeof(local), "%d:%02d", _time->getHour(), _time->getMinute());

  d.fillScreen(0);
  if (style == 1) {
    if (tall) {
      // Ring between radius 26 and 30 round the middle (31.5, 31.5), in doubled coordinates so the middle is a whole number.
      // u is the pixel as seen from the middle (y up), h the direction of the day's angle; s > 0 when the pixel is before it.
      const float angle = centi * (2.0f * (float)M_PI / 100000.0f);
      const int hx = lroundf(1024 * sinf(angle)), hy = lroundf(1024 * cosf(angle));
      const bool secondHalf = centi > 50000;
      for (int y = 1; y < 63; ++y)
        for (int x = 1; x < 63; ++x) {
          const int ux = 2 * x - 63, uy = 63 - 2 * y, r2 = ux * ux + uy * uy;
          if (r2 < 52 * 52 || r2 > 60 * 60) continue;
          const bool before = hx * uy - hy * ux > 0;
          put(d, x, y, (secondHalf ? ux > 0 || before : ux > 0 && before) ? c.main : c.track);
        }
      const float turn = beatMs * (2.0f * (float)M_PI / 86400.0f);
      box(d, lroundf(31 + 28 * sinf(turn)), lroundf(31 - 28 * cosf(turn)), 2, 2, c.runner);
      bigText(d, beats, (W - bigWidth(beats, 2)) / 2, 19, 2, 2, c.accent, c.main);
      miniCentered(d, part, 37, c.centi);
      miniCentered(d, local, 45, c.sub);
    } else {
      const int h = d.height(), n = 2 * (W + h) - 4;
      const uint32_t fill = (uint64_t)centi * n * 256 / 100000;
      for (int i = 0, x, y; i < n; ++i) {
        framePoint(i, h, x, y);
        put(d, x, y, i < (int)(fill >> 8) ? c.main : i == (int)(fill >> 8) ? mix(c.track, c.main, fill & 255) : c.track);
      }
      int x, y;
      framePoint(beatMs * n / 86400, h, x, y);
      put(d, x, y, c.runner);
      bigText(d, beats, (W - bigWidth(beats, 2)) / 2, 4, 2, 2, c.accent, c.main);
      miniText(d, local, 14, 22, c.sub);
      miniText(d, part, 38, 22, c.centi);
    }
  } else {
    // Bar (0) and blocks (2): the number, the hundredths, the gauge, the local time
    const int gaugeY = tall ? 47 : 18;
    if (tall) {
      bigText(d, beats, (W - bigWidth(beats, 2)) / 2, 3, 2, 3, c.accent, c.main);
      bigText(d, part, (W - bigWidth(part, 2)) / 2, 28, 2, 2, c.centi, c.centi);
    } else {
      bigText(d, beats, 1, 1, 2, 2, c.accent, c.main);
      bigText(d, part, 49, 8, 1, 1, c.centi, c.centi);
    }
    if (style == 0) {
      const int x0 = tall ? 2 : 1, w = W - 2 * x0, h = tall ? 4 : 3;
      gauge(d, x0, gaugeY, w, h, centi, 100000, c.main, c.track);
      if (tall)
        for (int k = 0; k <= 4; ++k) put(d, x0 + (w - 1) * k / 4, gaugeY + h + 1, c.centi);   // midnight, a quarter, half, three quarters
    } else {
      for (int k = 0; k < 10; ++k) {   // a block per 100 beats
        const uint32_t done = centi < (uint32_t)k * 10000 ? 0 : centi - k * 10000;
        gauge(d, 2 + k * 6, gaugeY, 5, tall ? 5 : 4, done > 10000 ? 10000 : done, 10000, c.main, c.track);
      }
    }
    miniCentered(d, local, tall ? 57 : 25, c.sub);
  }
  d.flipDMABuffer();
}
