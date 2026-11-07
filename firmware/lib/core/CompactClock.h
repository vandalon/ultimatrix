// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once

#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <ClockTime.h>
#include "CompactDigit.h"
#include "PanelLayout.h"

// The stand-in face of a 32-row panel (UM_PANEL_ROWS=32): the faces are drawn for 64 rows, so each one hands its
// update() to this big clock until it has a layout of its own. Time in thin seven-stroke digits, the date underneath.
namespace compactclock {
// Draws when the minute, the colon phase or the date changes (or when forced, after the caller drew something else); the caller does nothing else for that frame.
inline void draw(MatrixPanel_I2S_DMA &gfx, ClockTime *time, bool force = false) {
  static int shown = -1;
  const int hour = time->getHour(), minute = time->getMinute(), colonOn = time->getSecond() & 1;
  const int key = ((time->getMonth() * 32 + time->getDay()) * 1440 + hour * 60 + minute) * 2 + colonOn;
  if (key == shown && !force) return;
  shown = key;
  const bool use24h = time->is24hFormat();
  const uint16_t ink = 0xFFFF, accent = (120 >> 3) << 11 | (200 >> 2) << 5 | 255 >> 3;
  constexpr int w = 11, h = 19, stroke = 2, gap = 3, colon = 6, top = 1;
  constexpr int total = 4 * w + 2 * gap + colon;
  const int left = (layout::width - total) / 2;
  gfx.fillScreen(0);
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
  gfx.setCursor((layout::width - (int)strlen(date) * 6) / 2, top + h + 4);
  gfx.print(date);
  gfx.flipDMABuffer();
}
}
