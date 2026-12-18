// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once

#include <FaceKit.h>
#include <MiniFont.h>
#include <TramDot.h>
#include <stdio.h>
#include <string.h>
#include "PanelLayout.h"

// The pages of the NBA, MLB and NFL faces on a 32-row panel (UM_PANEL_ROWS=32), all in TramDot text: a title row, then
// the game (two team rows) or a list (three rows in the 3x5 mini font). Header only; the 64-row build does not use it.
namespace compactboard {
using namespace facekit;

constexpr int kRows = 3, kRowStep = 7, kFirstRow = 10;  // a list: 1 px clear, the title at y 1 (7 px), then three rows of 5 px with 2 px between, 3 px clear below

inline void rightText(MatrixPanel_I2S_DMA &d, const char *s, int right, int y, uint16_t colour) { tramText(d, s, right - tramWidth(s), y, colour); }

// The title row: a label on the left, a status on the right
inline void title(MatrixPanel_I2S_DMA &d, const char *label, uint16_t labelColour, const char *status, uint16_t statusColour) {
  tramText(d, label, 1, 1, labelColour);
  char shorter[16];
  if (status && !strncmp(status, "FINAL ", 6)) { snprintf(shorter, sizeof(shorter), "F/%s", status + 6); status = shorter; }  // "FINAL 11" would run into the label
  if (status && status[0]) rightText(d, status, W - 1, 1, statusColour);
}

// One team row of a game: abbreviation in the team colour, score on the right; a highlight bar behind a favourite
inline void teamRow(MatrixPanel_I2S_DMA &d, int y, const char *abbr, uint16_t colour, const char *score, uint16_t scoreColour, bool favourite, uint16_t favColour) {
  if (favourite) box(d, 0, y - 1, W, 9, dim(favColour, 40));
  tramText(d, abbr, 2, y, colour);
  rightText(d, score, W - 2, y, scoreColour);
}

// A thin progress bar along the bottom (0..1)
inline void bar(MatrixPanel_I2S_DMA &d, float fraction, uint16_t colour, uint16_t trackColour) {
  const int y = layout::height - 2, filled = (int)(fraction * W + 0.5f);
  box(d, 0, y, W, 1, trackColour);
  if (filled > 0) box(d, 0, y, filled > W ? W : filled, 1, colour);
}

// One list row in the mini font: text left (colour), text right
inline void listRow(MatrixPanel_I2S_DMA &d, int row, const char *left, uint16_t leftColour, const char *right, uint16_t rightColour, bool favourite = false, uint16_t favColour = 0) {
  const int y = kFirstRow + row * kRowStep;
  if (favourite) box(d, 0, y - 1, W, 7, dim(favColour, 40));
  miniText(d, left, 2, y, leftColour);
  if (right && right[0]) miniText(d, right, W - 2 - miniWidth(right), y, rightColour);
}

}  // namespace compactboard
