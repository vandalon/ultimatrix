// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once

#include <Arduino.h>
#include "IClockface.h"
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#define CLOCKFACE_NAME "beat"

// Beat Time (Internet Time): the day in 1000 beats of 86.4 s, counted from midnight in UTC+1 (no summer time), shown as @000 to @999
// with hundredths of a beat, a day gauge and the local time. Three styles (Settings::beatStyle): bar, ring, blocks.
class Clockface : public IClockface {
public:
  explicit Clockface(MatrixPanel_I2S_DMA *display) : _display(display) {}
  void setup(ClockTime *time) override { _time = time; }
  void update() override;
  void setNight(bool night) { _night = night; }   // IClockface (no override keyword: the preview's interface has no setNight, as on Mario); at night (with the red night clock switched off) the face is all dark red
  int ditherPolicy() const override { return 0; }          // flat colours: the pattern only adds noise

private:
  MatrixPanel_I2S_DMA *_display;
  ClockTime *_time = nullptr;
  bool _night = false;
};
