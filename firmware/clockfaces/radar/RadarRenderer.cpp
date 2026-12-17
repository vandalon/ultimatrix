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

uint8_t *angleOf = nullptr;            // per pixel: its bearing from north, clockwise, in 1/255 turns; 255 = outside
uint8_t *ringTone = nullptr;           // per pixel: how bright the range rings are there (anti-aliased, so they look smooth)
uint8_t trail[kTurn];                  // how bright the sweep leaves a pixel, by steps behind the sweep

constexpr uint16_t kHome = rgb(215, 255, 245), kGrey = rgb(110, 110, 110), kWhite = rgb(255, 255, 255), kWhiteDim = rgb(90, 90, 90);
constexpr uint16_t kAirportDot = rgb(60, 110, 220), kAirportText = rgb(24, 44, 84);
constexpr uint16_t kFlight = rgb(240, 245, 250), kSmall = rgb(120, 140, 160), kTime = rgb(70, 100, 110), kScale = rgb(30, 120, 110), kCard = rgb(6, 16, 26);

int index(int x, int y) { return y * 64 + x; }

float coverage(float distance, float radius) {   // how much of a one-pixel-wide ring at this radius a pixel covers
  const float c = 1.0f - fabsf(distance - radius) / 0.95f;
  return c > 0 ? c : 0;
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

uint16_t sweepColour(int level) { return rgb(0, level * 4 / 9, level * 2 / 5); }   // soft teal; level 130 is the brightest
uint16_t ringColour(int tone) { return rgb(tone / 25, tone * 7 / 25, tone * 2 / 7); }   // the outer ring at tone 255 is (10, 70, 74)

int stepsBehind(int head, int angle) { return (head - angle + kTurn) % kTurn; }

void line(MatrixPanel_I2S_DMA &d, const char *text, int x, int y, uint16_t colour) { miniText(d, text, x, y, colour); }

// A plane is an arrow: the nose, two wings behind it, a soft glow and a fading tail along the track
void drawPlane(MatrixPanel_I2S_DMA &d, float fx, float fy, float ux, float uy, uint16_t base, uint16_t nose) {
  static const uint8_t fade[5] = {117, 94, 70, 46, 23};
  const int x = (int)floorf(fx), y = (int)floorf(fy);
  auto inside = [&](int px, int py) { return px >= 0 && px <= 63 && py >= 0 && py <= 63 && angleOf[index(px, py)] != 255; };
  static const int8_t around[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
  for (const auto &a : around) if (inside(x + a[0], y + a[1])) put(d, x + a[0], y + a[1], dim(base, 46));
  for (int k = 1; k <= 5; k++) {
    const int tx = (int)floorf(fx - ux * k), ty = (int)floorf(fy - uy * k);
    if ((tx == x && ty == y) || !inside(tx, ty)) continue;
    put(d, tx, ty, dim(base, fade[k - 1]));
  }
  for (int side = -1; side <= 1; side += 2) {
    const int wx = (int)floorf(fx - ux * 1.4f - uy * side * 1.2f), wy = (int)floorf(fy - uy * 1.4f + ux * side * 1.2f);
    if ((wx == x && wy == y) || !inside(wx, wy)) continue;
    put(d, wx, wy, dim(base, 204));
  }
  put(d, x, y, nose);
}

// The mark round the chosen plane: a diamond that blinks
void drawDiamond(MatrixPanel_I2S_DMA &d, int x, int y, uint16_t colour) {
  for (int i = 0; i <= 4; i++)
    for (int sx = -1; sx <= 1; sx += 2)
      for (int sy = -1; sy <= 1; sy += 2) put(d, x + sx * i, y + sy * (4 - i), colour);
}

}  // namespace

bool inScope(float x, float y, float rangeKm) { return x * x + y * y <= rangeKm * rangeKm; }

void init() {
  if (angleOf) return;
  uint8_t *angles = new (std::nothrow) uint8_t[64 * 64];
  ringTone = new (std::nothrow) uint8_t[64 * 64];
  if (!angles || !ringTone) { delete[] angles; delete[] ringTone; ringTone = nullptr; return; }
  for (int y = 0; y < 64; y++)
    for (int x = 0; x < 64; x++) {
      const float dx = x + 0.5f - kCentre, dy = y + 0.5f - kCentre, distance = sqrtf(dx * dx + dy * dy);
      float tone = 255 * coverage(distance, kScopePx);   // three rings, the inner two fainter
      tone = fmaxf(tone, 128 * coverage(distance, kScopePx / 2));
      tone = fmaxf(tone, 87 * coverage(distance, kScopePx / 4));
      ringTone[index(x, y)] = (uint8_t)tone;
      if (distance > kScopePx + 0.7f) { angles[index(x, y)] = 255; continue; }
      float turns = atan2f(dx, -dy) / 6.2831853f;
      if (turns < 0) turns += 1;
      angles[index(x, y)] = (uint8_t)constrain((int)(turns * kTurn), 0, kTurn - 1);
    }
  for (int i = 0; i < kTurn; i++) trail[i] = (uint8_t)(255 * expf(-3.2f * i / kTrailSteps));
  angleOf = angles;
}

void draw(MatrixPanel_I2S_DMA &d, const Scene &s) {
  init();
  d.fillScreen(0);
  if (!angleOf || !ringTone) return;
  const int head = (int)((s.now % kSweepMs) * kTurn / kSweepMs);

  // the sweep with its trail, and the smooth rings where they are brighter than the trail
  for (int y = 0; y < 64; y++)
    for (int x = 0; x < 64; x++) {
      const int a = angleOf[index(x, y)], tone = ringTone[index(x, y)];
      const int level = a == 255 ? 0 : trail[stepsBehind(head, a)] * 130 / 255;
      if (level <= 3 && tone <= 6) continue;
      const uint16_t sweep = sweepColour(level), ring = ringColour(tone);
      d.drawPixel(x, y, green(ring) > green(sweep) ? ring : sweep);
    }

  // airports: a small blue diamond with a dim code, on the left of it when the right would run past the scope
  const float pxPerKm = kScopePx / s.rangeKm;
  for (int i = 0; i < s.markerCount; i++) {
    const Marker &m = s.markers[i];
    if (!inScope(m.x, m.y, s.rangeKm)) continue;
    const int x = (int)floorf(kCentre + m.x * pxPerKm), y = (int)floorf(kCentre - m.y * pxPerKm);
    const float edge = sqrtf(fmaxf(0, kScopePx * kScopePx - (y + 0.5f - kCentre) * (y + 0.5f - kCentre)));
    const bool left = x + 0.5f - kCentre + 3 + 11 > edge;
    line(d, m.code, left ? x - 12 : x + 3, y - 2, kAirportText);
    put(d, x + 1, y, kAirportDot); put(d, x - 1, y, kAirportDot); put(d, x, y + 1, kAirportDot); put(d, x, y - 1, kAirportDot);
  }

  // the planes: arrows by altitude colour, which flash towards white as the sweep passes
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
    int flash = 0;
    const int a = angleOf[index(x, y)];
    if (a != 255) {
      const int behind = stepsBehind(head, a);
      if (behind < 24) flash = (24 - behind) * 255 / 24;
    }
    const uint16_t nose = mix(base, kWhite, flash * 9 / 10);
    if (speed > 0.0001f) drawPlane(d, fx, fy, p.vx / speed, -p.vy / speed, base, nose);   // the way it flies on the screen
    else put(d, x, y, nose);
    if (i == s.selected) { chosen = &p; chosenX = x; chosenY = y; }
  }

  // home: a small bright dot in the middle
  box(d, 31, 31, 2, 2, kHome);

  if (chosen) drawDiamond(d, chosenX, chosenY, (s.now / 250) % 2 == 0 ? kWhite : kWhiteDim);

  // the scale and the time on top; the chosen plane gets a card at the bottom: flight and type, level and speed
  char scale[8], clock[8];
  snprintf(scale, sizeof(scale), "%dKM", s.scaleKm);
  line(d, scale, 2, 1, kScale);
  snprintf(clock, sizeof(clock), "%d:%02d", s.hour, s.minute);
  line(d, clock, 64 - miniWidth(clock) - 2, 1, kTime);
  if (chosen) {
    char flight[12], level[12], speed[12];
    radar::iataFlight(chosen->flight, flight, sizeof(flight));
    flight[8] = 0;
    if (chosen->altitude == radar::kGround) strcpy(level, "GND");
    else if (chosen->altitude == radar::kNoAltitude) strcpy(level, "---");
    else snprintf(level, sizeof(level), "FL%03d", (int)(chosen->altitude / 100));
    if (s.knots) snprintf(speed, sizeof(speed), "%uKT", (unsigned)chosen->knots);
    else snprintf(speed, sizeof(speed), "%dKM/H", (int)(chosen->knots * radar::kKnotKmh + 0.5f));
    box(d, 4, 50, 56, 1, kCard); box(d, 3, 51, 58, 11, kCard); box(d, 4, 62, 56, 1, kCard);   // rounded corners
    line(d, flight, 5, 52, kFlight);
    line(d, chosen->type, 59 - miniWidth(chosen->type), 52, kSmall);
    line(d, level, 5, 58, altitudeColour(chosen->altitude));
    line(d, speed, 59 - miniWidth(speed), 58, kSmall);
  }
}

}  // namespace radarview
