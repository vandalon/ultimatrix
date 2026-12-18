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

constexpr int kRows = layout::height;   // 64, or 32 on a 64x32 panel
constexpr float kCentre = 32.0f;        // the scope's centre between pixels 31 and 32 across
constexpr float kCentreY = kRows / 2.0f;   // and down
constexpr bool kShort = kRows < 64;
constexpr int kTextRow = kRows - 12;    // the first line of the plane's card in the bottom corners (one more line 6 px lower)
constexpr int kTurn = 255;             // angle steps in a turn; 255 in the table means outside the scope

uint8_t *angleOf = nullptr;            // per pixel: its bearing from north, clockwise, in 1/255 turns; 255 = outside
uint8_t *ringCrisp = nullptr;           // the same, for a dimmed panel: a midpoint circle, one pixel thin and unbroken
uint8_t *ringTone = nullptr;           // per pixel: how bright the range rings are there (anti-aliased, so they look smooth)
uint8_t trail[kTurn];                  // how bright the sweep leaves a pixel, by steps behind the sweep

constexpr uint16_t kHome = rgb(215, 255, 245), kGrey = rgb(110, 110, 110), kWhite = rgb(255, 255, 255), kWhiteDim = rgb(150, 150, 150);
constexpr uint16_t kAirportDot = rgb(60, 110, 220), kAirportText = rgb(24, 44, 84);
constexpr uint16_t kFlight = rgb(240, 245, 250), kSmall = rgb(120, 140, 160), kTime = rgb(210, 220, 235), kScale = rgb(240, 180, 60);

int index(int x, int y) { return y * 64 + x; }   // the tables hold 64 x kRows pixels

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

uint16_t sweepColour(int level) { return rgb(0, level * 4 / 9, level * 2 / 5); }   // soft teal; level 200 is the brightest
uint16_t ringColour(int tone) { return rgb(tone / 25, tone * 7 / 25, tone * 2 / 7); }   // the outer ring at tone 255 is (10, 70, 74)

int stepsBehind(int head, int angle) { return (head - angle + kTurn) % kTurn; }

void line(MatrixPanel_I2S_DMA &d, const char *text, int x, int y, uint16_t colour) { miniText(d, text, x, y, colour); }

// Which pixels are taken by something other than an airport label: one bit per pixel, a row per 64-bit word
struct Taken {
  uint64_t row[kRows] = {};
  void mark(int x, int y) { if (x >= 0 && x < 64 && y >= 0 && y < kRows) row[y] |= 1ULL << x; }
  void markBox(int x, int y, int w, int h) { for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) mark(x + i, y + j); }
  bool free(int x, int y, int w, int h) const {   // is the box on the panel and empty?
    if (x < 0 || y < 0 || x + w > 64 || y + h > kRows) return false;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) if (row[y + j] >> (x + i) & 1) return false;
    return true;
  }
};

// The boxes round the text in the corners: the airport codes keep clear of them, and planes and airport marks under them are dimmed (shade())
constexpr uint16_t kPanel = rgb(10, 22, 34);
struct Panels {
  int n = 0;
  bool on = true;   // off on a dimmed panel: the text stands without a background
  int8_t x0[4], y0[4], x1[4], y1[4];   // inclusive boxes
  void add(int xa, int ya, int xb, int yb) { if (n < 4) { x0[n] = xa; y0[n] = ya; x1[n] = xb; y1[n] = yb; n++; } }
  bool has(int x, int y) const {
    if (!on) return false;
    for (int i = 0; i < n; i++)
      if (x >= x0[i] && x <= x1[i] && y >= y0[i] && y <= y1[i] && !((x == x0[i] || x == x1[i]) && (y == y0[i] || y == y1[i]))) return true;   // the corners are cut
    return false;
  }
  uint16_t shade(int x, int y, uint16_t colour) const { return has(x, y) ? mix(kPanel, colour, 90) : colour; }
};

// A plane is a solid dart that points the way it flies (16 headings, made once by init()), with a fading tail behind it;
// in a crowd (or close to another plane) it is one dot, without a direction
constexpr int kManyPlanes = kShort ? 5 : 12;   // with more planes than this in the scope the darts are smaller
constexpr float kTooClosePx = kShort ? 5 : 7;  // two planes closer than this (in x and y) both get a small dart
uint16_t dartMask[2][16][9];   // normal and small darts: per heading, a row of nine bits per row of the 9x9 box round the plane

bool inDart(float x, float y, float scale) {   // the shape with the nose up: an arrowhead with a notch in the back
  x /= scale; y /= scale;
  static const float px[4] = {0, 2.3f, 0, -2.3f}, py[4] = {-3, 2.6f, 1.2f, 2.6f};
  bool in = false;
  for (int i = 0; i < 4; i++) {
    const int j = (i + 1) % 4;
    if ((py[i] > y) != (py[j] > y) && x < (px[j] - px[i]) * (y - py[i]) / (py[j] - py[i]) + px[i]) in = !in;
  }
  return in;
}

void buildDarts() {   // a pixel is lit when the shape covers about a third of it (4x4 samples)
  for (int size = 0; size < 2; size++)
  for (int h = 0; h < 16; h++) {
    const float t = h * 6.2831853f / 16, c = cosf(t), sn = sinf(t);
    for (int oy = -4; oy <= 4; oy++) {
      uint16_t row = 0;
      for (int ox = -4; ox <= 4; ox++) {
        int hits = 0;
        for (int sy = 0; sy < 4; sy++)
          for (int sx = 0; sx < 4; sx++) {
            const float dx = ox + (sx + 0.5f) / 4 - 0.5f, dy = oy + (sy + 0.5f) / 4 - 0.5f;
            hits += inDart(dx * c + dy * sn, -dx * sn + dy * c, size ? 0.55f : 1.0f);
          }
        if (hits >= 7) row |= 1 << (ox + 4);
      }
      dartMask[size][h][oy + 4] = row;
    }
  }
}

void drawPlane(MatrixPanel_I2S_DMA &d, Taken &taken, const Panels &panels, float fx, float fy, float ux, float uy, uint16_t base, uint16_t colour, bool small) {
  static const uint8_t fade[4] = {102, 76, 51, 26};
  const int x = (int)floorf(fx), y = (int)floorf(fy);
  if (small) {   // crowded: one dot, no direction
    if (x >= 0 && x <= 63 && y >= 0 && y < kRows) { put(d, x, y, panels.shade(x, y, colour)); taken.mark(x, y); }
    return;
  }
  auto inside = [&](int px, int py) { return px >= 0 && px <= 63 && py >= 0 && py < kRows && angleOf[index(px, py)] != 255; };
  for (int k = small ? 2 : 3; k <= (small ? 4 : 6); k++) {
    const int tx = (int)floorf(fx - ux * k), ty = (int)floorf(fy - uy * k);
    if (!inside(tx, ty)) continue;
    put(d, tx, ty, panels.shade(tx, ty, dim(base, fade[k - (small ? 2 : 3)])));
    taken.mark(tx, ty);
  }
  const int h = ((int)lroundf(atan2f(ux, -uy) * (16 / 6.2831853f))) & 15;
  for (int oy = 0; oy < 9; oy++)
    for (int ox = 0; ox < 9; ox++)
      if (dartMask[small][h][oy] >> ox & 1 && inside(x + ox - 4, y + oy - 4)) { put(d, x + ox - 4, y + oy - 4, panels.shade(x + ox - 4, y + oy - 4, colour)); taken.mark(x + ox - 4, y + oy - 4); }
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
  uint8_t *angles = new (std::nothrow) uint8_t[64 * kRows];
  ringTone = new (std::nothrow) uint8_t[64 * kRows];
  ringCrisp = new (std::nothrow) uint8_t[64 * kRows];
  if (!angles || !ringTone || !ringCrisp) { delete[] angles; delete[] ringTone; delete[] ringCrisp; ringTone = ringCrisp = nullptr; return; }
  memset(ringCrisp, 0, 64 * kRows);
  const float rr[3] = {kScopePx, kScopePx / 2, kScopePx / 4};
  const uint8_t br[3] = {255, 140, 100};
  for (int k = 2; k >= 0; k--)   // a midpoint circle: one pixel thin and unbroken, the same in all eight parts
    for (float u = 0.5f; ; u += 1) {
      const float v = floorf(sqrtf(rr[k] * rr[k] - u * u) + 0.5f - 0.5f) + 0.5f;   // pixel centre nearest to the ring in this column
      if (u > v) break;
      const float pt[8][2] = {{u, v}, {-u, v}, {u, -v}, {-u, -v}, {v, u}, {-v, u}, {v, -u}, {-v, -u}};
      for (auto &q : pt) {
        const int x = (int)floorf(kCentre + q[0]), y = (int)floorf(kCentreY + q[1]);
        if (x >= 0 && x < 64 && y >= 0 && y < kRows) ringCrisp[index(x, y)] = br[k];
      }
    }
  for (int y = 0; y < kRows; y++)
    for (int x = 0; x < 64; x++) {
      const float dx = x + 0.5f - kCentre, dy = y + 0.5f - kCentreY, distance = sqrtf(dx * dx + dy * dy);
      float tone = 255 * coverage(distance, kScopePx);   // full brightness: smooth anti-aliased rings, the inner two fainter
      tone = fmaxf(tone, 128 * coverage(distance, kScopePx / 2));
      tone = fmaxf(tone, 87 * coverage(distance, kScopePx / 4));
      ringTone[index(x, y)] = (uint8_t)tone;
      if (distance > kScopePx + 0.7f) { angles[index(x, y)] = 255; continue; }
      float turns = atan2f(dx, -dy) / 6.2831853f;
      if (turns < 0) turns += 1;
      angles[index(x, y)] = (uint8_t)constrain((int)(turns * kTurn), 0, kTurn - 1);
    }
  for (int i = 0; i < kTurn; i++) trail[i] = i < 2 ? 255 : i < 12 ? 100 : 0;   // a bright arm and one dimmer step: a smooth fade shows as bands at low brightness
  buildDarts();
  angleOf = angles;
}

void draw(MatrixPanel_I2S_DMA &d, const Scene &s) {
  init();
  d.fillScreen(0);
  if (!angleOf || !ringTone) return;
  const int head = (int)((s.now % kSweepMs) * kTurn / kSweepMs);

  // the text and the panels behind it: the scale and the time on top; the chosen plane's details in the bottom corners
  char scale[8], clock[8], flight[12] = "", level[12] = "", type[12] = "", speed[12] = "";
  snprintf(scale, sizeof(scale), "%dKM", s.scaleKm);
  snprintf(clock, sizeof(clock), "%d:%02d", s.hour, s.minute);
  const radar::Plane *sel = s.selected >= 0 && s.selected < s.count ? &s.planes[s.selected] : nullptr;
  if (sel) {
    radar::iataFlight(sel->flight, flight, sizeof(flight));
    flight[8] = 0;
    strlcpy(type, sel->type, sizeof(type));
    if (sel->altitude == radar::kGround) strcpy(level, "GND");
    else if (sel->altitude == radar::kNoAltitude) strcpy(level, "---");
    else snprintf(level, sizeof(level), "FL%03d", (int)(sel->altitude / 100));
    if (s.speedUnit == 1) snprintf(speed, sizeof(speed), "%uKT", (unsigned)sel->knots);
    else if (s.speedUnit == 2) snprintf(speed, sizeof(speed), "%dMPH", (int)(sel->knots * radar::kKnotKmh * 0.621371f + 0.5f));
    else snprintf(speed, sizeof(speed), "%dKM/H", (int)(sel->knots * radar::kKnotKmh + 0.5f));
  }
  const int scaleW = miniWidth(scale), clockW = miniWidth(clock);
  const int leftW = fmaxf(miniWidth(flight), miniWidth(level)), rightW = fmaxf(miniWidth(type), miniWidth(speed));
  Panels panels;
  panels.on = false;   // no background behind the text: the scope is drawn plain
  panels.add(0, 0, scaleW + 3, 6);
  panels.add(60 - clockW, 0, 63, 6);
  if (sel) { panels.add(0, kTextRow - 1, leftW + 3, kRows - 1); panels.add(60 - rightW, kTextRow - 1, 63, kRows - 1); }

  // the sweep with its trail, and the smooth rings where they are brighter than the trail
  for (int y = 0; y < kRows; y++)
    for (int x = 0; x < 64; x++) {
      const int a = angleOf[index(x, y)];
      const int tone = (s.crispRings ? ringCrisp : ringTone)[index(x, y)];   // dimmed: a pixel is on the ring or it is not
      const int level = a == 255 ? 0 : trail[stepsBehind(head, a)] * 200 / 255;
      const bool none = level <= 3 && tone <= 6;
      if (none && !panels.has(x, y)) continue;
      const uint16_t sweep = sweepColour(level), ring = ringColour(tone);
      d.drawPixel(x, y, panels.shade(x, y, none ? 0 : (green(ring) > green(sweep) ? ring : sweep)));
    }

  panels.on = true;   // from here on, planes and airport marks under the text are dimmed
  // what the labels keep clear of: the panels, the home dot, then the airport marks, the planes and the diamond
  Taken taken;
  for (int i = 0; i < panels.n; i++) taken.markBox(panels.x0[i], panels.y0[i], panels.x1[i] - panels.x0[i] + 1, panels.y1[i] - panels.y0[i] + 1);
  taken.markBox(30, kRows / 2 - 2, 4, 4);

  // airports: a small blue diamond (the codes come last, where there is room)
  const float pxPerKm = kScopePx / s.rangeKm;
  int markX[16], markY[16];
  for (int i = 0; i < s.markerCount && i < 16; i++) {
    const Marker &m = s.markers[i];
    markX[i] = markY[i] = -100;
    if (!inScope(m.x, m.y, s.rangeKm)) continue;
    const int x = (int)floorf(kCentre + m.x * pxPerKm), y = (int)floorf(kCentreY - m.y * pxPerKm);
    markX[i] = x; markY[i] = y;
    taken.markBox(x - 1, y - 1, 3, 3);
    static const int8_t arm[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (const auto &a : arm) put(d, x + a[0], y + a[1], panels.shade(x + a[0], y + a[1], kAirportDot));
  }

  // the planes in the air: solid darts by altitude colour, which flash towards white as the sweep passes; planes on the ground are not shown
  const radar::Plane *chosen = nullptr;
  int chosenX = 0, chosenY = 0;
  // smaller darts when the scope is crowded, and for planes that are close to another one (they would merge)
  int airborne = 0;
  float planeX[radar::kMaxPlanes], planeY[radar::kMaxPlanes];
  bool inAir[radar::kMaxPlanes], tight[radar::kMaxPlanes], outside[radar::kMaxPlanes];
  for (int i = 0; i < s.count && i < radar::kMaxPlanes; i++) {
    float px, py;
    position(s.planes[i], s.age, px, py);
    inAir[i] = s.planes[i].altitude != radar::kGround;
    outside[i] = !inScope(px, py, s.rangeKm);   // beyond the outer ring: shown as a dot out to the edge of the panel
    planeX[i] = kCentre + px * pxPerKm; planeY[i] = kCentreY - py * pxPerKm;
    tight[i] = false;
    airborne += inAir[i] && !outside[i];
  }
  for (int i = 0; i < s.count && i < radar::kMaxPlanes; i++)
    for (int j = i + 1; j < s.count && j < radar::kMaxPlanes; j++)
      if (inAir[i] && inAir[j] && fabsf(planeX[i] - planeX[j]) < kTooClosePx && fabsf(planeY[i] - planeY[j]) < kTooClosePx) tight[i] = tight[j] = true;
  const bool smallIcons = airborne > kManyPlanes;
  for (int i = 0; i < s.count && i < radar::kMaxPlanes; i++) {
    if (!inAir[i]) continue;
    const radar::Plane &p = s.planes[i];
    const float fx = planeX[i], fy = planeY[i];
    const int x = (int)floorf(fx), y = (int)floorf(fy);
    if (x < 0 || x > 63 || y < 0 || y >= kRows) continue;
    const uint16_t base = altitudeColour(p.altitude);
    const float speedKm = sqrtf(p.vx * p.vx + p.vy * p.vy);
    int flash = 0;
    const int a = angleOf[index(x, y)];
    if (a != 255) {
      const int behind = stepsBehind(head, a);
      if (behind < 24) flash = (24 - behind) * 255 / 24;
    }
    const uint16_t nose = mix(base, kWhite, flash * 7 / 10);   // the whole dart flashes
    if (speedKm > 0.0001f) drawPlane(d, taken, panels, fx, fy, p.vx / speedKm, -p.vy / speedKm, base, nose, smallIcons || tight[i] || outside[i]);   // the way it flies on the screen
    else { put(d, x, y, panels.shade(x, y, nose)); taken.mark(x, y); }
    if (i == s.selected) { chosen = &p; chosenX = x; chosenY = y; }
  }

  // home: a small bright dot in the middle
  box(d, 31, kRows / 2 - 1, 2, 2, kHome);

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
      auto inScopePx = [](float px, float py) { return (px - kCentre) * (px - kCentre) + (py - kCentreY) * (py - kCentreY) <= (kScopePx + 0.5f) * (kScopePx + 0.5f); };
      if (!taken.free(c[0] - 1, c[1] - 1, w + 2, 7)) continue;   // one pixel of room all round
      if (!inScopePx(c[0] + 0.5f, c[1] + 0.5f) || !inScopePx(c[0] + w - 0.5f, c[1] + 0.5f) || !inScopePx(c[0] + 0.5f, c[1] + 4.5f) || !inScopePx(c[0] + w - 0.5f, c[1] + 4.5f)) continue;
      line(d, s.markers[i].code, c[0], c[1], kAirportText);
      taken.markBox(c[0] - 1, c[1] - 1, w + 2, 7);
      break;
    }
  }

  line(d, scale, 2, 1, kScale);
  line(d, clock, 62 - clockW, 1, kTime);
  if (sel) {
    line(d, flight, 2, kTextRow, kFlight);
    line(d, level, 2, kTextRow + 6, altitudeColour(sel->altitude));
    line(d, type, 62 - miniWidth(type), kTextRow, kSmall);
    line(d, speed, 62 - miniWidth(speed), kTextRow + 6, kSmall);
  }
}

}  // namespace radarview
