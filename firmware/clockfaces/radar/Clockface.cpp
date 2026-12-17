// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
// Radar face: glue between the feed (lib/radar-feed), the settings and the drawing (RadarRenderer.cpp).
#include "Clockface.h"
#include "RadarRenderer.h"
#include "RadarTicker.h"
#include <Airports.h>
#include <PanelLevel.h>
#include <Settings.h>
#include <math.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

namespace {

constexpr int kMaxMarkers = 16;
constexpr uint32_t kStaleMs = 60000;      // without a new answer for this long the planes are dropped
constexpr float kKmPerDegree = 111.2f;
constexpr int kFitPlanes = 3;             // the scope zooms to the smallest range that holds the nearest planes: this many
constexpr uint32_t kZoomInMs = 5000;      // a smaller range is chosen only after it fitted for this long: no flicker between two ranges

radar::Ticker *ticker = nullptr;          // heap: the face's data must not be reserved by an update-only boot that never loads it
radar::Snapshot *snap = nullptr;
uint32_t seenVersion = 0;

radarview::Marker markers[kMaxMarkers];
int markerCount = 0;
uint32_t markerKey = 0;                   // what the markers were made from: position, range, switch and own airports

char selectedHex[7] = "";
uint32_t selectedAt = 0;                  // millis() of the last change of the chosen plane

int targetKm = 100;                       // the range the scope zooms to: the settings' smallest to widest range in steps of kRangeStepKm
float shownKm = 100;                      // the range on the screen: moves smoothly to targetKm
uint32_t fitsSmallerSince = 0;            // millis() since when a smaller range holds the nearest planes, 0 = it does not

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
  const float lat0 = s.latitude, lon0 = s.longitude, kmLon = kKmPerDegree * cosf(lat0 * (float)M_PI / 180.0f), range = s.radar.maxKm;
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
  if (!snap) snap = new radar::Snapshot;
  if (!ticker) ticker = new radar::Ticker;
  radarview::init();
  seenVersion = 0;
  markerKey = 0;
  selectedHex[0] = 0;
  targetKm = shownKm = Settings::getInstance()->radar.maxKm; fitsSmallerSince = 0;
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
  scene.speedUnit = settings.radar.units;
  scene.crispRings = ultime::panelDimmed;
  scene.hour = _time->getHour();
  scene.minute = _time->getMinute();
  scene.markers = markers;
  scene.markerCount = markerCount;
  if (seenVersion && now - snap->fetchedAt < kStaleMs) {
    scene.planes = snap->planes;
    scene.count = snap->count;
    scene.age = (now - snap->fetchedAt) / 1000.0f;
  }

  // Zoom: the smallest range (settings: min to max, steps of 5) that holds the nearest planes; the widest one with no planes
  float nearest[kFitPlanes];
  int nearestCount = 0;
  for (int i = 0; i < scene.count; i++) {
    if (scene.planes[i].altitude == radar::kGround) continue;   // taxiing planes do not set the zoom
    float x, y;
    radarview::position(scene.planes[i], scene.age, x, y);
    float d = sqrtf(x * x + y * y);
    int at = nearestCount < kFitPlanes ? nearestCount++ : kFitPlanes;
    if (at == kFitPlanes) { if (d >= nearest[kFitPlanes - 1]) continue; at--; }
    while (at > 0 && nearest[at - 1] > d) { nearest[at] = nearest[at - 1]; at--; }
    nearest[at] = d;
  }
  const int minKm = settings.radar.minKm, maxKm = settings.radar.maxKm;
  int needKm = maxKm;
  if (nearestCount) {
    needKm = ((int)ceilf(nearest[nearestCount - 1] / 0.95f / radar::kRangeStepKm)) * radar::kRangeStepKm;   // the plane sits inside the edge
    needKm = constrain(needKm, minKm, maxKm);
  }
  if (targetKm > maxKm || targetKm < minKm) { targetKm = constrain(targetKm, minKm, maxKm); fitsSmallerSince = 0; }   // the settings changed
  if (needKm >= targetKm) {
    targetKm = needKm;
    fitsSmallerSince = 0;
  } else if (!fitsSmallerSince) {
    fitsSmallerSince = now;
  } else if (now - fitsSmallerSince >= kZoomInMs) {
    targetKm = needKm;
    fitsSmallerSince = 0;
  }
  shownKm += (targetKm - shownKm) * 0.12f;
  if (fabsf(targetKm - shownKm) < 0.05f) shownKm = targetKm;
  scene.rangeKm = shownKm;
  scene.scaleKm = targetKm;

  // The planes in the scope, nearest first; each gets radarview::kSelectMs in the card, then the next one
  int order[radar::kMaxPlanes], inside = 0;
  float distance[radar::kMaxPlanes];
  for (int i = 0; i < scene.count; i++) {
    if (scene.planes[i].altitude == radar::kGround) continue;   // and are never chosen for the details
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
