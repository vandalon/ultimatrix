// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once

#include <stdint.h>

// The aircraft around the clock, as the Radar face draws them. Positions are in kilometres from the clock (x east, y north),
// valid at the moment the answer arrived; the face moves each plane on from its speed and direction until the next answer.
namespace radar {

constexpr int kMaxPlanes = 128;                   // the nearest ones are kept (the sky holds more than 64 planes within 150 km)
constexpr int32_t kNoAltitude = INT32_MIN;        // no altitude reported
constexpr int32_t kGround = -1;                   // on the ground ("ground" in the feed)
constexpr float kKnotKmh = 1.852f;
constexpr int kRangeLowKm = 5, kRangeHighKm = 250, kRangeStepKm = 5;   // what the settings can ask for; the scope zooms between the user's smallest and widest range by itself

struct Plane {
  float x = 0, y = 0;         // km from the clock at the time of the answer
  float vx = 0, vy = 0;       // km per second
  int32_t altitude = kNoAltitude;  // feet (kGround on the ground)
  uint16_t knots = 0;         // ground speed
  char hex[7] = "";
  char flight[9] = "";        // callsign as sent (ICAO airline + number), trimmed
  char type[5] = "";          // aircraft type, e.g. A320
};

struct Snapshot {
  Plane planes[kMaxPlanes];
  int count = 0;
  uint32_t fetchedAt = 0;     // millis() of the answer
  uint32_t version = 0;
};

}  // namespace radar
