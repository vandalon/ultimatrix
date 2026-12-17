// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
// Radar face: glue between the feed (lib/radar-feed), the settings and the drawing (RadarRenderer.cpp).
#include "Clockface.h"
#include "RadarRenderer.h"
#include "RadarTicker.h"
#include <Airports.h>
#include <Settings.h>
#include <math.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

namespace {

constexpr int kMaxMarkers = 10;
constexpr uint32_t kStaleMs = 60000;      // without a new answer for this long the planes are dropped
constexpr float kKmPerDegree = 111.2f;

radar::Ticker *ticker = nullptr;          // heap: the face's data must not be reserved by an update-only boot that never loads it
radar::Snapshot *snap = nullptr;
uint32_t seenVersion = 0;

radarview::Marker markers[kMaxMarkers];
int markerCount = 0;
uint32_t markerKey = 0;                   // what the markers were made from: position, range, switch and own airports

char selectedHex[7] = "";
uint32_t selectedAt = 0;                  // millis() of the last change of the chosen plane

uint32_t hashOf(const Settings &s) {
  uint32_t h = 2166136261u;
  auto add = [&h](const void *data, size_t n) { for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t *)data)[i]) * 16777619u; };
  add(&s.latitude, sizeof(s.latitude)); add(&s.longitude, sizeof(s.longitude));
  add(&s.radar, sizeof(s.radar));
  add(s.radarCustom.c_str(), s.radarCustom.length());
  return h;
}

void keepNearest(const char *code, float x, float y, float rangeKm) {
  if (x * x + y * y > rangeKm * rangeKm * 0.94f) return;   // inside the scope, not on its edge
  radarview::Marker m;
  strlcpy(m.code, code, sizeof(m.code));
  m.x = x; m.y = y;
  if (markerCount < kMaxMarkers) { markers[markerCount++] = m; return; }
  int far = 0;
  for (int i = 1; i < markerCount; i++) if (markers[i].x * markers[i].x + markers[i].y * markers[i].y > markers[far].x * markers[far].x + markers[far].y * markers[far].y) far = i;
  if (x * x + y * y < markers[far].x * markers[far].x + markers[far].y * markers[far].y) markers[far] = m;
}

// The airports in range: the built-in list and the user's own ("AMS 52.31 4.76, RTM 51.96 4.44")
void buildMarkers(const Settings &s) {
  markerCount = 0;
  if (!s.radar.airports || (s.latitude == 0 && s.longitude == 0)) return;
  const float lat0 = s.latitude, lon0 = s.longitude, kmLon = kKmPerDegree * cosf(lat0 * (float)M_PI / 180.0f), range = s.radar.range;
  const char *text = s.radarCustom.c_str();
  for (int n = 0; *text && n < 8;) {
    char code[4];
    float lat, lon;
    int used = 0;
    if (sscanf(text, " %3[A-Za-z] %f %f%n", code, &lat, &lon, &used) == 3 && used > 0) {
      for (char *c = code; *c; c++) *c = toupper((unsigned char)*c);
      keepNearest(code, (lon - lon0) * kmLon, (lat - lat0) * kKmPerDegree, range);
      n++;
      text += used;
    }
    const char *comma = strchr(text, ',');
    if (!comma) break;
    text = comma + 1;
  }
  for (int i = 0; i < radar::kAirportCount; i++) {
    const radar::Airport &a = radar::kAirports[i];
    const float dy = (a.lat / 100.0f - lat0) * kKmPerDegree;
    if (fabsf(dy) > range) continue;
    char code[4] = {a.code[0], a.code[1], a.code[2], 0};
    keepNearest(code, (a.lon / 100.0f - lon0) * kmLon, dy, range);
  }
}

}  // namespace

void Clockface::setup(ClockTime *time) {
  _time = time;
  _display->setRotation(0);
  if (!snap) snap = new radar::Snapshot;
  if (!ticker) ticker = new radar::Ticker;
  radarview::init();
  seenVersion = 0;
  markerKey = 0;
  selectedHex[0] = 0;
  ticker->begin();
  ticker->resume();
}

void Clockface::update() {
  const uint32_t now = millis();
  if (now - _drawnAt < 33) return;   // about 30 frames a second: the sweep stays smooth
  _drawnAt = now;
  ticker->resume();                  // after an update check the feed task is gone

  const Settings &settings = *Settings::getInstance();
  if (ticker->version() != seenVersion) {
    ticker->snapshot(*snap);
    seenVersion = snap->version;
  }
  const uint32_t key = hashOf(settings) | 1;
  if (key != markerKey) { markerKey = key; buildMarkers(settings); }

  radarview::Scene scene;
  scene.now = now;
  scene.rangeKm = constrain((int)settings.radar.range, 10, 50);
  scene.knots = settings.radar.units == 1;
  scene.hour = _time->getHour();
  scene.minute = _time->getMinute();
  scene.markers = markers;
  scene.markerCount = markerCount;
  if (seenVersion && now - snap->fetchedAt < kStaleMs) {
    scene.planes = snap->planes;
    scene.count = snap->count;
    scene.age = (now - snap->fetchedAt) / 1000.0f;
  }

  // The planes in the scope, nearest first; each gets radarview::kSelectMs in the corners, then the next one
  int order[radar::kMaxPlanes], inside = 0;
  float distance[radar::kMaxPlanes];
  for (int i = 0; i < scene.count; i++) {
    float x, y;
    radarview::position(scene.planes[i], scene.age, x, y);
    if (!radarview::inScope(x, y, scene.rangeKm)) continue;
    const float d = x * x + y * y;
    int at = inside++;
    while (at > 0 && distance[at - 1] > d) { distance[at] = distance[at - 1]; order[at] = order[at - 1]; at--; }
    distance[at] = d; order[at] = i;
  }
  int rank = -1;
  for (int i = 0; i < inside; i++) if (!strcmp(scene.planes[order[i]].hex, selectedHex)) rank = i;
  if (inside && (rank < 0 || now - selectedAt >= radarview::kSelectMs)) {
    rank = rank < 0 ? 0 : (rank + 1) % inside;
    strlcpy(selectedHex, scene.planes[order[rank]].hex, sizeof(selectedHex));
    selectedAt = now;
  }
  scene.selected = inside && rank >= 0 ? order[rank] : -1;

  radarview::draw(*_display, scene);
  _display->flipDMABuffer();
}
