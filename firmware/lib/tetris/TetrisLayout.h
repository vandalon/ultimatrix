// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once

#include <stdint.h>
#include "TetrisDigits.h"

// Where the digits of the Tetris clock go. No drawing and no state: hour, minute, day and month in, positions out.
namespace tetris {

#ifndef UM_PANEL_ROWS
#define UM_PANEL_ROWS 64
#endif
// A 32-row panel shows only the time in blocks, as big as on 64 rows; the date is a line of text under it (drawn by the face)
constexpr bool kShort = UM_PANEL_ROWS < 64;
constexpr int kScale = 2;                       // panel pixels per block
constexpr int kDigitSpacing = 7;   // blocks between digit origins
constexpr int kGroupGap = 3;       // extra blocks between the first and the second pair of digits
constexpr int kTimeBottom = kShort ? 21 : 26;    // row where the time lands
constexpr int kDateBottom = kShort ? 30 : 58;    // row where the date lands
constexpr int kSeparatorY = kShort ? 24 : 45;    // the white mark between day and month
constexpr int kSeparatorWidth = 2 * kScale;
constexpr int kSeparatorHeight = kScale;
constexpr int kColonTop = kShort ? 5 : 10;      // the two colon squares, kScale * 2 pixels each
constexpr int kColonBottom = kShort ? 13 : 18;
constexpr int kBlank = -1;         // a digit slot that shows nothing

// Pixels from the line's x to the left of the digit in this slot (0..3)
constexpr int slotOffset(int slot) { return slot * kDigitSpacing * kScale + (slot >= 2 ? kGroupGap * kScale : 0); }

struct TimeLayout {
  int8_t digits[4];  // hours, minutes; kBlank in front of a one-digit hour
  int8_t x;
  int8_t colonX;
};

struct DateLayout {
  int8_t digits[4];  // day, month; kBlank for a missing tens or the unused slot after a one-digit month
  int8_t x;
  int8_t separatorX;
};

TimeLayout timeLayout(int hour, int minute, bool zeroHour = false);   // zeroHour: a 24-hour clock shows 09, not 9
DateLayout dateLayout(int day, int month);

}  // namespace tetris
