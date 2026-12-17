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

constexpr uint16_t kHome = rgb(215, 255, 245), kGrey = rgb(110, 110, 110), kWhite = rgb(255, 255, 255), kWhiteDim = rgb(150, 150, 150);
constexpr uint16_t kAirportDot = rgb(60, 110, 220), kAirportText = rgb(24, 44, 84);
constexpr uint16_t kFlight = rgb(240, 245, 250), kSmall = rgb(120, 140, 160), kTime = rgb(70, 100, 110), kScale = rgb(30, 120, 110);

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

// Which pixels are taken by something other than an airport label: one bit per pixel, a row per 64-bit word
struct Taken {
  uint64_t row[64] = {};
  void mark(int x, int y) { if (x >= 0 && x < 64 && y >= 0 && y < 64) row[y] |= 1ULL << x; }
  void markBox(int x, int y, int w, int h) { for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) mark(x + i, y + j); }
  bool free(int x, int y, int w, int h) const {   // is the box on the panel and empty?
    if (x < 0 || y < 0 || x + w > 64 || y + h > 64) return false;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) if (row[y + j] >> (x + i) & 1) return false;
    return true;
  }
};

// A plane is a solid dart that points the way it flies (16 headings, made once by init()), with a fading tail behind it
uint16_t dartMask[16][9];   // per heading, a row of nine bits per row of the 9x9 box round the plane

bool inDart(float x, float y) {   // the shape with the nose up: an arrowhead with a notch in the back
  static const float px[4] = {0, 2.3f, 0, -2.3f}, py[4] = {-3, 2.6f, 1.2f, 2.6f};
  bool in = false;
  for (int i = 0; i < 4; i++) {
    const int j = (i + 1) % 4;
    if ((py[i] > y) != (py[j] > y) && x < (px[j] - px[i]) * (y - py[i]) / (py[j] - py[i]) + px[i]) in = !in;
  }
  return in;
}

void buildDarts() {   // a pixel is lit when the shape covers about a third of it (4x4 samples)
  for (int h = 0; h < 16; h++) {
    const float t = h * 6.2831853f / 16, c = cosf(t), sn = sinf(t);
    for (int oy = -4; oy <= 4; oy++) {
      uint16_t row = 0;
      for (int ox = -4; ox <= 4; ox++) {
        int hits = 0;
        for (int sy = 0; sy < 4; sy++)
          for (int sx = 0; sx < 4; sx++) {
            const float dx = ox + (sx + 0.5f) / 4 - 0.5f, dy = oy + (sy + 0.5f) / 4 - 0.5f;
            hits += inDart(dx * c + dy * sn, -dx * sn + dy * c);
          }
        if (hits >= 7) row |= 1 << (ox + 4);
      }
      dartMask[h][oy + 4] = row;
    }
  }
}

void drawPlane(MatrixPanel_I2S_DMA &d, Taken &taken, float fx, float fy, float ux, float uy, uint16_t base, uint16_t colour) {
  static const uint8_t fade[4] = {102, 76, 51, 26};
  const int x = (int)floorf(fx), y = (int)floorf(fy);
  auto inside = [&](int px, int py) { return px >= 0 && px <= 63 && py >= 0 && py <= 63 && angleOf[index(px, py)] != 255; };
  for (int k = 3; k <= 6; k++) {
    const int tx = (int)floorf(fx - ux * k), ty = (int)floorf(fy - uy * k);
    if (!inside(tx, ty)) continue;
    put(d, tx, ty, dim(base, fade[k - 3]));
    taken.mark(tx, ty);
  }
  const int h = ((int)lroundf(atan2f(ux, -uy) * (16 / 6.2831853f))) & 15;
  for (int oy = 0; oy < 9; oy++)
    for (int ox = 0; ox < 9; ox++)
      if (dartMask[h][oy] >> ox & 1 && inside(x + ox - 4, y + oy - 4)) { put(d, x + ox - 4, y + oy - 4, colour); taken.mark(x + ox - 4, y + oy - 4); }
}

// The mark round the chosen plane: a steady diamond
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
  buildDarts();
  angleOf = angles;
}

void draw(MatrixPanel_I2S_DMA &d, const Scene &s) {
  init();
  d.fillScreen(0);
  if (!angleOf || !ringTone) return;
  const int head = (int)((s.now % kSweepMs) * kTurn / kSweepMs);

  // the sweep with its trail, and the smooth rings where they are brighter than the trail
  const bool card = s.selected >= 0;
  for (int y = 0; y < 64; y++)
    for (int x = 0; x < 64; x++) {
      const int a = angleOf[index(x, y)], tone = ringTone[index(x, y)];
      const int level = a == 255 ? 0 : trail[stepsBehind(head, a)] * 130 / 255;
      if (level <= 3 && tone <= 6) continue;
      const uint16_t sweep = sweepColour(level), ring = ringColour(tone), shown = green(ring) > green(sweep) ? ring : sweep;
      d.drawPixel(x, y, card && y >= 50 ? dim(shown, 70) : shown);   // behind the card text the scope is dimmed
    }

  // what the labels keep clear of: the top line, the details at the bottom, the home dot, then the airport marks, the planes and the diamond
  Taken taken;
  taken.markBox(0, 0, 64, 7);
  if (s.selected >= 0) taken.markBox(0, 51, 64, 13);
  taken.markBox(30, 30, 4, 4);

  // airports: a small blue diamond (their codes come after the planes, where there is room)
  const float pxPerKm = kScopePx / s.rangeKm;
  int markX[16], markY[16];
  for (int i = 0; i < s.markerCount && i < 16; i++) {
    const Marker &m = s.markers[i];
    markX[i] = markY[i] = -100;
    if (!inScope(m.x, m.y, s.rangeKm)) continue;
    const int x = (int)floorf(kCentre + m.x * pxPerKm), y = (int)floorf(kCentre - m.y * pxPerKm);
    markX[i] = x; markY[i] = y;
    put(d, x + 1, y, kAirportDot); put(d, x - 1, y, kAirportDot); put(d, x, y + 1, kAirportDot); put(d, x, y - 1, kAirportDot);
    taken.markBox(x - 1, y - 1, 3, 3);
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
    const uint16_t nose = mix(base, kWhite, flash * 7 / 10);   // the whole dart flashes
    if (speed > 0.0001f) drawPlane(d, taken, fx, fy, p.vx / speed, -p.vy / speed, base, nose);   // the way it flies on the screen
    else { put(d, x, y, nose); taken.mark(x, y); }
    if (i == s.selected) { chosen = &p; chosenX = x; chosenY = y; }
  }

  // home: a small bright dot in the middle
  box(d, 31, 31, 2, 2, kHome);

  if (chosen) {
    drawDiamond(d, chosenX, chosenY, kWhiteDim);
    for (int i = 0; i <= 4; i++) for (int sx = -1; sx <= 1; sx += 2) for (int sy = -1; sy <= 1; sy += 2) taken.mark(chosenX + sx * i, chosenY + sy * (4 - i));
  }

  // the airport codes: right of the diamond, else left, above or below; none when every place is taken or outside the scope
  for (int i = 0; i < s.markerCount && i < 16; i++) {
    if (markX[i] < -50) continue;
    const int x = markX[i], y = markY[i], w = miniWidth(s.markers[i].code);
    const int at[4][2] = {{x + 3, y - 2}, {x - 2 - w, y - 2}, {x - w / 2, y - 7}, {x - w / 2, y + 3}};
    for (const auto &c : at) {
      auto inScopePx = [](float px, float py) { return (px - kCentre) * (px - kCentre) + (py - kCentre) * (py - kCentre) <= (kScopePx + 0.5f) * (kScopePx + 0.5f); };
      if (!taken.free(c[0] - 1, c[1] - 1, w + 2, 7)) continue;   // one pixel of room all round
      if (!inScopePx(c[0] + 0.5f, c[1] + 0.5f) || !inScopePx(c[0] + w - 0.5f, c[1] + 0.5f) || !inScopePx(c[0] + 0.5f, c[1] + 4.5f) || !inScopePx(c[0] + w - 0.5f, c[1] + 4.5f)) continue;
      line(d, s.markers[i].code, c[0], c[1], kAirportText);
      taken.markBox(c[0] - 1, c[1] - 1, w + 2, 7);
      break;
    }
  }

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
    if (s.speedUnit == 1) snprintf(speed, sizeof(speed), "%uKT", (unsigned)chosen->knots);
    else if (s.speedUnit == 2) snprintf(speed, sizeof(speed), "%dMPH", (int)(chosen->knots * radar::kKnotKmh * 0.621371f + 0.5f));
    else snprintf(speed, sizeof(speed), "%dKM/H", (int)(chosen->knots * radar::kKnotKmh + 0.5f));
    line(d, flight, 5, 52, kFlight);
    line(d, chosen->type, 59 - miniWidth(chosen->type), 52, kSmall);
    line(d, level, 5, 58, altitudeColour(chosen->altitude));
    line(d, speed, 59 - miniWidth(speed), 58, kSmall);
  }
}

}  // namespace radarview
