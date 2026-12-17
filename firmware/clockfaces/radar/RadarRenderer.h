// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once

#include <Arduino.h>
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include "RadarTypes.h"

// Draws the Radar face: the scope with its rings and sweep, the aircraft, the airports and the text of the chosen plane.
// Shared with the native preview (tools/preview/radar.py).
namespace radarview {

constexpr int kSweepMs = 4000;      // one turn of the sweep
constexpr int kSelectMs = 6000;     // each plane gets this long in the corners
constexpr int kSwapMs = 3000;       // top left shows the flight number, then the flight level, in turns
constexpr float kScopePx = 25.5f;   // radius of the scope

struct Marker { char code[4]; float x, y; };   // an airport: its code and km from the clock (east, north)

struct Scene {
  const radar::Plane *planes = nullptr;
  int count = 0;
  float age = 0;                  // seconds since the plane positions were true
  float rangeKm = 20;             // radius of the scope now (moves smoothly while the scope zooms)
  int scaleKm = 20;               // the range the scope zooms to: shown bottom left
  uint32_t selectedMs = 0;        // how long the chosen plane has been chosen
  uint32_t now = 0;               // millis()
  int selected = -1;              // plane with the corner brackets and the text, or -1
  const Marker *markers = nullptr;
  int markerCount = 0;
  int hour = 0, minute = 0;
  bool knots = false;
};

// Makes the tables (about 4 KB); draw() does it by itself the first time
void init();
void draw(MatrixPanel_I2S_DMA &display, const Scene &scene);
// Where a plane is now, in km from the clock
inline void position(const radar::Plane &p, float age, float &x, float &y) { x = p.x + p.vx * age; y = p.y + p.vy * age; }
// Is the plane inside the scope (it is drawn and can be chosen)?
bool inScope(float x, float y, float rangeKm);

}  // namespace radarview
