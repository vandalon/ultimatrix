// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#include "RadarRenderer.h"

#include <FaceKit.h>
#include <MiniFont.h>
#include <Airlines.h>
#include <math.h>
#include <new>
#include <stdio.h>
#include <string.h>

using namespace facekit;

namespace radarview {
namespace {

constexpr float kCentre = 32.0f;       // the scope's centre between pixels 31 and 32
constexpr int kTurn = 255;             // angle steps in a turn; 255 in the table means outside the scope
constexpr int kTrailSteps = kTurn / 3; // the trail fades over a third of a turn
constexpr int kRingMax = 400;

uint8_t *angleOf = nullptr;            // per pixel: its bearing from north, clockwise, in 1/255 turns; 255 = outside
uint16_t *ring = nullptr;              // pixel indexes of the three range rings
uint16_t *cross = nullptr;             // and of the dotted cross
int ringCount = 0, crossCount = 0;
uint8_t trail[kTurn];                  // how bright the sweep leaves a pixel, by steps behind the sweep

constexpr uint16_t kHome = rgb(190, 255, 190), kRing = rgb(0, 46, 6), kCross = rgb(0, 30, 4), kGrey = rgb(110, 110, 110);
constexpr uint16_t kAirportDot = rgb(30, 90, 255), kAirportText = rgb(16, 28, 62);
constexpr uint16_t kFlight = rgb(235, 235, 235), kSmall = rgb(120, 130, 150), kTime = rgb(60, 66, 80), kNorth = rgb(40, 76, 44);

int index(int x, int y) { return y * 64 + x; }

void addRing(float radius, int &n) {
  const int steps = (int)(radius * 6.3f * 2) + 8;
  int last[3] = {-1, -1, -1};
  for (int i = 0; i < steps && n < kRingMax * 3; i++) {
    const float a = 6.2831853f * i / steps;
    const int x = (int)floorf(kCentre + radius * sinf(a)), y = (int)floorf(kCentre - radius * cosf(a));
    if (x < 0 || x > 63 || y < 0 || y > 63) continue;
    const int at = index(x, y);
    if (at == last[0] || at == last[1] || at == last[2]) continue;
    last[2] = last[1]; last[1] = last[0]; last[0] = at;
    ring[n++] = at;
  }
}

uint16_t fromHue(float hue) {   // full colour at this hue (degrees)
  const float h = hue / 60.0f;
  const int sector = (int)h;
  const float f = h - sector;
  float r = 0, g = 0, b = 0;
  switch (sector) {
    case 0: r = 1; g = f; break;
    case 1: r = 1 - f; g = 1; break;
    case 2: g = 1; b = f; break;
    case 3: g = 1 - f; b = 1; break;
    default: b = 1; r = f * 0.5f; break;
  }
  return rgb((uint8_t)(r * 255), (uint8_t)(g * 255), (uint8_t)(b * 255));
}

// Orange at the ground to cyan at 40,000 ft, through yellow and green; grey when on the ground or without altitude
uint16_t altitudeColour(int32_t ft) {
  if (ft == radar::kNoAltitude || ft <= 0) return kGrey;
  const float t = ft >= 40000 ? 1.0f : ft / 40000.0f;
  return fromHue(24.0f + 156.0f * t);
}

uint16_t sweepColour(int level) { return rgb(level / 20, level * 3 / 5, level / 10); }

int stepsBehind(int head, int angle) { return (head - angle + kTurn) % kTurn; }

void line(MatrixPanel_I2S_DMA &d, const char *text, int x, int y, uint16_t colour) { miniText(d, text, x, y, colour); }

void drawBrackets(MatrixPanel_I2S_DMA &d, int x, int y, uint16_t colour) {
  for (int sx = -1; sx <= 1; sx += 2)
    for (int sy = -1; sy <= 1; sy += 2) {
      put(d, x + sx * 3, y + sy * 3, colour);
      put(d, x + sx * 2, y + sy * 3, colour);
      put(d, x + sx * 3, y + sy * 2, colour);
    }
}

}  // namespace

bool inScope(float x, float y, float rangeKm) { return x * x + y * y <= rangeKm * rangeKm; }

void init() {
  if (angleOf) return;
  angleOf = new (std::nothrow) uint8_t[64 * 64];
  ring = new (std::nothrow) uint16_t[kRingMax * 3];
  cross = new (std::nothrow) uint16_t[96];
  if (!angleOf || !ring || !cross) return;
  for (int y = 0; y < 64; y++)
    for (int x = 0; x < 64; x++) {
      const float dx = x + 0.5f - kCentre, dy = y + 0.5f - kCentre;
      if (dx * dx + dy * dy > (kScopePx + 0.7f) * (kScopePx + 0.7f)) { angleOf[index(x, y)] = 255; continue; }
      float turns = atan2f(dx, -dy) / 6.2831853f;
      if (turns < 0) turns += 1;
      angleOf[index(x, y)] = (uint8_t)constrain((int)(turns * kTurn), 0, kTurn - 1);
    }
  ringCount = 0;
  addRing(kScopePx / 4, ringCount);
  addRing(kScopePx / 2, ringCount);
  addRing(kScopePx, ringCount);
  crossCount = 0;
  for (int i = 3; i < 26; i += 2)   // a dot every other pixel on both axes, either side of the middle
    for (int axis = 0; axis < 2; axis++)
      for (int side = 0; side < 2; side++) {
        const int a = side ? 31 - i : 32 + i;
        const int x = axis ? a : 31, y = axis ? 31 : a;
        if (x >= 0 && x < 64 && y >= 0 && y < 64 && angleOf[index(x, y)] != 255 && crossCount < 96) cross[crossCount++] = index(x, y);
      }
  for (int i = 0; i < kTurn; i++) trail[i] = (uint8_t)(255 * expf(-3.2f * i / kTrailSteps));
}

void draw(MatrixPanel_I2S_DMA &d, const Scene &s) {
  init();
  d.fillScreen(0);
  if (!angleOf || !ring || !cross) return;
  const int head = (int)((s.now % kSweepMs) * kTurn / kSweepMs);

  // the sweep and its trail, then the rings and the cross where they are brighter than the trail
  for (int y = 0; y < 64; y++)
    for (int x = 0; x < 64; x++) {
      const int a = angleOf[index(x, y)];
      if (a == 255) continue;
      const int level = trail[stepsBehind(head, a)];
      if (level > 3) d.drawPixel(x, y, sweepColour(level * 130 / 255));
    }
  auto overlay = [&](uint16_t at, uint16_t colour) {
    const int a = angleOf[at];
    const int level = a == 255 ? 0 : trail[stepsBehind(head, a)] * 130 / 255;
    const uint16_t sweep = sweepColour(level);
    d.drawPixel(at & 63, at >> 6, green(sweep) > green(colour) ? sweep : colour);
  };
  for (int i = 0; i < crossCount; i++) overlay(cross[i], kCross);
  for (int i = 0; i < ringCount; i++) overlay(ring[i], kRing);

  // airports: a blue dot with a dim code, on the left of the dot when the right would run past the scope
  const float pxPerKm = kScopePx / s.rangeKm;
  for (int i = 0; i < s.markerCount; i++) {
    const Marker &m = s.markers[i];
    const int x = (int)floorf(kCentre + m.x * pxPerKm), y = (int)floorf(kCentre - m.y * pxPerKm);
    if (!inScope(m.x, m.y, s.rangeKm)) continue;
    const float edge = sqrtf(fmaxf(0, kScopePx * kScopePx - (y + 0.5f - kCentre) * (y + 0.5f - kCentre)));
    const bool left = x + 0.5f - kCentre + 2 + 11 > edge;
    line(d, m.code, left ? x - 1 - 11 : x + 2, y - 2, kAirportText);
    put(d, x, y, kAirportDot);
  }

  // the planes: a fading tail of three pixels, then the blip, which flashes towards white as the sweep passes
  const radar::Plane *chosen = nullptr;
  int chosenX = 0, chosenY = 0;
  for (int i = 0; i < s.count; i++) {
    const radar::Plane &p = s.planes[i];
    float px, py;
    position(p, s.age, px, py);
    if (!inScope(px, py, s.rangeKm)) continue;
    const float fx = kCentre + px * pxPerKm, fy = kCentre - py * pxPerKm;
    const int x = (int)floorf(fx), y = (int)floorf(fy);
    if (x < 0 || x > 63 || y < 0 || y > 63) continue;
    const uint16_t base = altitudeColour(p.altitude);
    const float speed = sqrtf(p.vx * p.vx + p.vy * p.vy);
    if (speed > 0.0001f) {
      const float ux = p.vx / speed, uy = -p.vy / speed;   // the way it flies on the screen
      static const uint8_t fade[3] = {110, 62, 28};
      for (int k = 1; k <= 3; k++) {
        const int tx = (int)floorf(fx - ux * k), ty = (int)floorf(fy - uy * k);
        if ((tx == x && ty == y) || tx < 0 || tx > 63 || ty < 0 || ty > 63 || angleOf[index(tx, ty)] == 255) continue;
        put(d, tx, ty, dim(base, fade[k - 1]));
      }
    }
    int flash = 0;
    const int a = angleOf[index(x, y)];
    if (a != 255) {
      const int behind = stepsBehind(head, a);
      if (behind < 24) flash = (24 - behind) * 255 / 24;
    }
    put(d, x, y, mix(base, rgb(255, 255, 255), flash * 9 / 10));
    if (i == s.selected) { chosen = &p; chosenX = x; chosenY = y; }
  }

  // home: a small bright dot in the middle
  box(d, 31, 31, 2, 2, kHome);

  if (chosen && (s.now / 250) % 2 == 0) drawBrackets(d, chosenX, chosenY, rgb(255, 255, 255));

  // text: flight (IATA form) and type on top, flight level and speed at the bottom; the time between the top two when it fits
  char left[12] = "", right[12] = "", level[12] = "", speed[12] = "";
  if (chosen) {
    radar::iataFlight(chosen->flight, left, sizeof(left));
    left[8] = 0;
    strlcpy(right, chosen->type, sizeof(right));
    if (chosen->altitude == radar::kGround) strcpy(level, "GND");
    else if (chosen->altitude == radar::kNoAltitude) strcpy(level, "---");
    else snprintf(level, sizeof(level), "FL%03d", (int)(chosen->altitude / 100));
    if (s.knots) snprintf(speed, sizeof(speed), "%uKT", (unsigned)chosen->knots);
    else snprintf(speed, sizeof(speed), "%dKM/H", (int)(chosen->knots * radar::kKnotKmh + 0.5f));
    line(d, left, 0, 0, kFlight);
    line(d, right, 64 - miniWidth(right), 0, kSmall);
    line(d, level, 0, 59, altitudeColour(chosen->altitude));
    line(d, speed, 64 - miniWidth(speed), 59, kSmall);
  }
  char clock[8];
  snprintf(clock, sizeof(clock), "%d:%02d", s.hour, s.minute);
  const int from = left[0] ? miniWidth(left) + 2 : 0, to = right[0] ? 64 - miniWidth(right) - 2 : 64;
  if (to - from >= miniWidth(clock)) line(d, clock, from + (to - from - miniWidth(clock)) / 2, 0, kTime);
  int visible = 0;
  for (int i = 0; i < s.count; i++) {
    float px, py;
    position(s.planes[i], s.age, px, py);
    visible += inScope(px, py, s.rangeKm);
  }
  if (!visible) line(d, "N", 31, 8, kNorth);   // nothing in the sky: the scope still shows where north is
}

}  // namespace radarview
