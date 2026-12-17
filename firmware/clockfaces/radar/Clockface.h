// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once

#include <Arduino.h>
#include "IClockface.h"
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#define CLOCKFACE_NAME "radar"

// A live radar of the aircraft around the clock: a soft sweep over smooth range rings, one arrow per plane (colour by altitude),
// airports as blue diamonds, and every four seconds the details of the next nearest plane in a card at the bottom. The scale and the time sit small on top.
class Clockface : public IClockface {
public:
  explicit Clockface(MatrixPanel_I2S_DMA *display) : _display(display) {}
  void setup(ClockTime *time) override;
  void update() override;
  int ditherPolicy() const override { return 0; }       // flat dots: the pattern only adds noise

private:
  MatrixPanel_I2S_DMA *_display;
  ClockTime *_time = nullptr;
  uint32_t _drawnAt = 0;
};
