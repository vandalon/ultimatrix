// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once

#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <ClockTime.h>
#include <math.h>
#include "CompactDigit.h"
#include "PanelLayout.h"

// The stand-in face of a 32-row panel (UM_PANEL_ROWS=32): the faces are drawn for 64 rows, so each one hands its
// update() to this big clock until it has a layout of its own. Time in thin seven-stroke digits, the date underneath.
namespace compactclock {
// The stadium behind the clock of the ball sports, like the 64-row football clock: dim crowd dots in the stands above the digits,
// a line and two rows of grass or floor (`floorColour`) under the date.
inline void stadium(MatrixPanel_I2S_DMA &gfx, uint16_t floorColour) {
  static const uint8_t crowd[5][3] = {{120, 30, 30}, {30, 60, 130}, {130, 120, 40}, {110, 110, 118}, {30, 100, 60}};
  for (int y = 0; y < 21; y += 2)
    for (int x = (y / 2) % 2; x < layout::width; x += 2) {
      uint32_t h = ((uint32_t)x * 73856093u) ^ ((uint32_t)y * 19349663u);
      h = (h ^ (h >> 13)) * 1274126177u;
      if ((h >> 8) % 100 >= 70) continue;
      const uint8_t *c = crowd[(h >> 16) % 5];
      const int level = 70 + y * 4;  // dimmer higher up
      gfx.drawPixel(x, y, (uint16_t)(((c[0] * level / 255) >> 3) << 11 | ((c[1] * level / 255) >> 2) << 5 | (c[2] * level / 255) >> 3));
    }
  gfx.fillRect(0, layout::height - 3, layout::width, 1, (uint16_t)((60 >> 3) << 11 | (130 >> 2) << 5 | 70 >> 3));
  gfx.fillRect(0, layout::height - 2, layout::width, 2, floorColour);
}
// The 7 x 7 ball of the 64-row football face at x, y (its top left): four dark patches that turn by `angle` as it rolls, shading to the lower right
// Rows above dimAbove are drawn at dimLevel of 255 (the ball behind a see-through band)
// The football's shape: (i, j) in its 7 x 7 box; and the ring of one pixel around it
inline bool soccerBallCovers(int i, int j) {
  static const uint8_t rows[7] = {0x1C, 0x3E, 0x7F, 0x7F, 0x7F, 0x3E, 0x1C};
  return i >= 0 && i < 7 && j >= 0 && j < 7 && (rows[j] >> (6 - i) & 1);
}
inline bool soccerBallRing(int i, int j) {
  return !soccerBallCovers(i, j) && (soccerBallCovers(i - 1, j) || soccerBallCovers(i + 1, j) || soccerBallCovers(i, j - 1) || soccerBallCovers(i, j + 1));
}
inline void soccerBall(MatrixPanel_I2S_DMA &gfx, int x, int y, float angle, int dimAbove = 0, int dimLevel = 255) {
  static const uint8_t cover[7][7] = {{0, 0, 1, 1, 1, 0, 0}, {0, 1, 1, 1, 1, 1, 0}, {1, 1, 1, 1, 1, 1, 1}, {1, 1, 1, 1, 1, 1, 1}, {1, 1, 1, 1, 1, 1, 1}, {0, 1, 1, 1, 1, 1, 0}, {0, 0, 1, 1, 1, 0, 0}};
  static const char *const shade[7] = {".......", ".......", ".......", "......g", "....ggG", "....GG.", "..GGG.."};
  static const int patches[4][2] = {{0, -2}, {-2, 0}, {2, 0}, {0, 2}};
  const float c = cosf(angle), sn = sinf(angle);
  bool patch[7][7] = {};
  for (const auto &q : patches) patch[(int)roundf(3 + q[0] * sn + q[1] * c)][(int)roundf(3 + q[0] * c - q[1] * sn)] = true;
  // A black ring of one pixel around the ball, so that it stays clear in front of light digits (a caller can paint what is
  // behind the ball back into the ring, dimmed: see soccerBallRing)
  for (int j = -1; j < 8; j++)
    for (int i = -1; i < 8; i++) {
      const int px = x + i, py = y + j;
      if (soccerBallRing(i, j) && px >= 0 && px < layout::width && py >= 0 && py < layout::height) gfx.drawPixel(px, py, 0);
    }
  for (int j = 0; j < 7; j++)
    for (int i = 0; i < 7; i++) {
      const int px = x + i, py = y + j;
      if (!cover[j][i] || px < 0 || px >= layout::width || py < 0 || py >= layout::height) continue;
      uint16_t c = patch[j][i] ? 0 : shade[j][i] == 'g' ? 0xBDF7 : shade[j][i] == 'G' ? 0x7BEF : 0xF7BE;
      if (py < dimAbove) c = (uint16_t)((((c >> 11) * dimLevel / 255) << 11) | ((((c >> 5) & 63) * dimLevel / 255) << 5) | ((c & 31) * dimLevel / 255));
      gfx.drawPixel(px, py, c);
    }
}
// Draws when the minute, the colon phase or the date changes (or when forced, after the caller drew something else); the caller does nothing else for that frame.
inline void draw(MatrixPanel_I2S_DMA &gfx, ClockTime *time, bool force = false, uint16_t floorColour = 0, uint8_t ballStyle = 0) {
  static int shown = -1;
  const int hour = time->getHour(), minute = time->getMinute(), colonOn = time->getSecond() & 1;
  // The ball of the sport moves along the floor, about 11 px a second: a football hops now and then, a basketball bounces,
  // a baseball stops for a second half way (a catch), an American football just rolls
  long tick = floorColour ? (long)(millis() / 90) : 0;
  if (ballStyle == 2) { tick %= layout::width + 8 + 11; if (tick >= layout::width / 2 + 4) tick -= tick < layout::width / 2 + 15 ? tick - (layout::width / 2 + 4) : 11; }
  const int ballX = floorColour ? (int)(tick % (layout::width + 8)) - 4 : 0;
  const int lift = !floorColour ? 0 : ballStyle == 1 ? (ballX + 4) % 16 * (16 - (ballX + 4) % 16) / 16 * 3 / 4 : ballStyle == 0 && (ballX + 4) % 14 >= 1 && (ballX + 4) % 14 <= 3 ? 1 : 0;  // pixels up: a parabola of 3 rows, or a 1 px hop
  const int key = ((((time->getMonth() * 32 + time->getDay()) * 1440 + hour * 60 + minute) * 2 + colonOn) * 80 + ballX + 4) * 8 + lift;
  if (key == shown && !force) return;
  shown = key;
  const bool use24h = time->is24hFormat();
  const uint16_t ink = 0xFFFF, accent = (120 >> 3) << 11 | (200 >> 2) << 5 | 255 >> 3;
  constexpr int w = 11, h = 19, stroke = 2, gap = 3, colon = 6, top = 1;
  constexpr int total = 4 * w + 2 * gap + colon;
  const int left = (layout::width - total) / 2;
  gfx.fillScreen(0);
  if (floorColour) {
    stadium(gfx, floorColour);
    const int by = layout::height - 3 - lift;  // the ball of the sport, 3 rows high: 0 football (soccer), 1 basketball, 2 baseball, 3 American football
    auto dot = [&](int dx, int dy, uint16_t c) { gfx.drawPixel(ballX + dx, by + dy, c); };
    const uint16_t white = 0xFFFF, dark = 0x4208, orange = (255 >> 3) << 11 | (120 >> 2) << 5 | 20 >> 3, red = 0xF800, brown = (160 >> 3) << 11 | (90 >> 2) << 5 | 40 >> 3;
    if (ballStyle == 0) {  // the 7 x 7 ball of the 64-row football face
      soccerBall(gfx, ballX - 2, layout::height - 7 - lift, (ballX + 4) / 3.5f);
    } else if (ballStyle == 3) {
      gfx.fillRect(ballX, by + 1, 5, 1, brown);
      gfx.fillRect(ballX + 1, by, 3, 3, brown);
      dot(2, 1, white);
    } else {
      const uint16_t body = ballStyle == 1 ? orange : white;
      gfx.fillRect(ballX, by + 1, 3, 1, body);
      gfx.fillRect(ballX + 1, by, 1, 3, body);
      if (ballStyle == 1) { gfx.fillRect(ballX, by, 3, 3, orange); gfx.fillRect(ballX, by + 1, 3, 1, dark); }
      else if (ballStyle == 2) { dot(0, 1, red); dot(2, 1, red); }
      else dot(1, 1, dark);
    }
  }
  auto digit = [&](int value, int x0) { compactdigit::draw(gfx, value, x0, top, w, h, stroke, ink); };
  if (use24h || hour > 9) digit(hour / 10, left);  // a 12-hour clock has no leading zero
  digit(hour % 10, left + w + gap);
  if (colonOn) compactdigit::colon(gfx, left + 2 * w + gap + (colon - stroke) / 2, top, h, stroke, ink);
  const int minutesX = left + 2 * w + gap + colon;
  digit(minute / 10, minutesX);
  digit(minute % 10, minutesX + w + gap);
  static const char *const kDays[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  static const char *const kMonths[12] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
  char date[16];
  const int month = time->getMonth();
  snprintf(date, sizeof(date), "%s %d %s", kDays[time->getWeekday() % 7], time->getDay(), kMonths[(month > 0 ? month - 1 : 0) % 12]);
  gfx.setTextSize(1);
  gfx.setTextWrap(false);
  gfx.setTextColor(accent);
  gfx.setCursor((layout::width - (int)strlen(date) * 6) / 2, top + h + (floorColour ? 2 : 4));
  gfx.print(date);
  gfx.flipDMABuffer();
}
}
