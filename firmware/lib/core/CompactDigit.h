// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once

#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>

// The big digits of a 32-row panel (UM_PANEL_ROWS=32): seven strokes of one thickness, the outer corners cut by a pixel.
// Header only; the 64-row build does not use it.
namespace compactdigit {
// One pixel of a w x h digit with strokes `s` thick
inline bool lit(int value, int x, int y, int w, int h, int s) {
  static const uint8_t kSegments[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};  // a b c d e f g in bits 0..6
  const int mid = (h - s) / 2;
  if (value == 1) {  // a stem with a small flag, in the middle of the cell
    const int stem = (w - s) / 2 + 1;
    return (x >= stem && x < stem + s) || (y == 1 && x == stem - 1) || (y == 2 && x == stem - 2) || (y == 2 && x == stem - 1);
  }
  const uint8_t on = kSegments[value];
  const bool inner = x >= 1 && x < w - 1, top = y >= 1 && y < mid + s, bottom = y >= mid && y < h - 1;
  return ((on & 1) && y < s && inner) ||                       // a: top
         ((on & 2) && x >= w - s && top) ||                    // b: upper right
         ((on & 4) && x >= w - s && bottom) ||                 // c: lower right
         ((on & 8) && y >= h - s && inner) ||                  // d: bottom
         ((on & 16) && x < s && bottom) ||                     // e: lower left
         ((on & 32) && x < s && top) ||                        // f: upper left
         ((on & 64) && y >= mid && y < mid + s && inner);      // g: middle
}

inline void draw(MatrixPanel_I2S_DMA &d, int value, int x0, int y0, int w, int h, int s, uint16_t colour) {
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      if (lit(value, x, y, w, h, s)) d.drawPixel(x0 + x, y0 + y, colour);
}

// The colon: two squares of one stroke, level with the thirds of the digit
inline void colon(MatrixPanel_I2S_DMA &d, int x0, int y0, int h, int s, uint16_t colour) {
  d.fillRect(x0, y0 + h / 3 - s / 2, s, s, colour);
  d.fillRect(x0, y0 + 2 * h / 3 - s / 2, s, s, colour);
}
}  // namespace compactdigit
