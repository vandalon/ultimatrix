// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#include "BootScreen.h"
#include <Fonts/Picopixel.h>
#include "NumericFont.h"
#include "PanelLayout.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
extern "C" {
#include "qrcodegen.h"
}

namespace boot {
namespace {

// 0..255 raised cosine, 64 steps per period
const uint8_t kPulse[64] = {
    0,   1,   2,   5,   10,  15,  21,  29,  37,  47,  57,  67,  79,  90,  103, 115,
    127, 140, 152, 165, 176, 188, 198, 208, 218, 226, 234, 240, 245, 250, 253, 254,
    255, 254, 253, 250, 245, 240, 234, 226, 218, 208, 198, 188, 176, 165, 152, 140,
    128, 115, 103, 90,  79,  67,  57,  47,  37,  29,  21,  15,  10,  5,   2,   1};

constexpr int kSize = 64;
constexpr int kH = UM_PANEL_ROWS;  // the panel's rows: the 64-row screens, or the 32-row ones drawn for a 64x32 panel
constexpr uint32_t kInvertMs = 5000;     // the access point code flips between normal and inverted
#if UM_PANEL_ROWS < 64
constexpr int kAddressTop = 24;  // the address under the icon, rows 24..30
#else
constexpr int kAddressTop = 54;
#endif
constexpr uint32_t kWelcomeTextMs = 10000, kWelcomeQrMs = 5000;  // the Welcome screen cycles instructions (long enough to read the scrolling address), the QR code, and the QR code inverted
constexpr uint32_t kFadeMs = 1400;       // the logo's fade-in
constexpr uint32_t kMixMs = 900;         // the Wi-Fi symbol turning from blue to green once linked
constexpr uint32_t kDimMs = 900;         // the U dimming down once the Wi-Fi symbol comes in
constexpr uint32_t kLabelPeriodMs = 1800;
constexpr uint32_t kPulsePeriodHalf(uint32_t period) { return period / 2; }  // the peak

struct Rgb { uint8_t r, g, b; };
struct Rgb16 { int r, g, b; };  // 8.8 fixed point (0..65280 = level 0..255), for the dithered plot
constexpr Rgb kCyan{70, 210, 255}, kBlue{40, 110, 255}, kGreen{80, 220, 120}, kOrange{255, 130, 30}, kViolet{190, 120, 255}, kWhite{255, 255, 255};
unsigned iconPercent = 75;  // the icons' peak brightness, and the input level at the bottom of the lit U: they follow the panel's colour quality level
unsigned uFloor = 65, iconGradient = 100;
constexpr unsigned kUpdateTextLevel = 90;  // the update screens' text and the progress bar's border
constexpr Rgb kAddress{165, 180, 215};  // the address digits: one flat, slightly dimmed and blue-tinted white, apart from the blue/cyan logo and icons

const uint8_t *levelMap = nullptr;
unsigned mapped(unsigned v) { return levelMap ? levelMap[v > 255 ? 255 : v] : v; }

uint16_t pack(unsigned r, unsigned g, unsigned b) { return (uint16_t)(((mapped(r) >> 3) << 11) | ((mapped(g) >> 2) << 5) | (mapped(b) >> 3)); }

uint16_t shade(Rgb c, unsigned level) {  // level 0..255
  return pack(c.r * level / 255, c.g * level / 255, c.b * level / 255);
}

// The icons' gradient: t 0 (top) to 1 (bottom) runs from a lighter to a deeper shade of the colour
Rgb16 tint(Rgb c, float t) {
  float keep = iconGradient / 100.0f, lift = 0.3f * (1 - t) * keep, deepen = 1 - 0.22f * t * keep;
  auto channel = [&](uint8_t v) { return (int)(fminf(255, (v + (255 - v) * lift) * deepen) * 256); };
  return {channel(c.r), channel(c.g), channel(c.b)};
}

// Picopixel's cursor is the baseline and its advance is 4 px
void centredSmall(Adafruit_GFX &gfx, const char *text, int baseline, uint16_t color) {
  gfx.setFont(&Picopixel);
  int16_t bx, by;
  uint16_t bw, bh;
  gfx.getTextBounds(text, 0, baseline, &bx, &by, &bw, &bh);  // the font's glyphs differ in width (spaces are narrow): centre the ink itself
  int x = (kSize - (int)bw) / 2 - bx;
  gfx.setCursor(x < 0 ? 0 : x, baseline);
  gfx.setTextColor(color);
  gfx.print(text);
  gfx.setFont(nullptr);
}

// Full-screen backdrop: a dim lattice of single LEDs (every other pixel) with a U lit in it, fading toward the
// bottom. The icons are drawn over it, so it stays well below their brightness.
#if UM_PANEL_ROWS < 64
constexpr float kCentreY = 16, kOuterX = 28, kOuterY = 15, kInnerX = 16, kInnerY = 9;  // the U squeezed into 32 rows: its opening (rows 0..25) holds the 22 row Wi-Fi symbol
#else
constexpr float kCentreY = 40, kOuterX = 28, kOuterY = 22, kInnerX = 16, kInnerY = 14;
#endif

// Brightness 0..255 of the backdrop at a pixel (0 between the lattice LEDs). glow 0 is the dim backdrop, 255 the U
// shown at full brightness as the logo.
unsigned backdropLevel(int x, int y, unsigned glow = 0) {
  if (!(y & 1)) return 0;
  if (!(x & 1)) return 0;  // lit on odd columns only, so the U is symmetric around column 32
  float dx = x - 32.0f, dy = y - kCentreY;
  bool outer = y <= kCentreY ? fabsf(dx) <= kOuterX : (dx * dx) / (kOuterX * kOuterX) + (dy * dy) / (kOuterY * kOuterY) <= 1;
  bool inner = y <= kCentreY ? fabsf(dx) <= kInnerX : (dx * dx) / (kInnerX * kInnerX) + (dy * dy) / (kInnerY * kInnerY) <= 1;
  if (!(outer && !inner)) return 0;  // no background: only the U is lit
  unsigned dim = 70, bright = 255 - (255 - uFloor) * y / kH;  // the dimmed U is one flat level, only the lit logo has the gradient
  return dim + (bright - dim) * glow / 255;
}

Plot888 plot888 = nullptr;

void plot(Adafruit_GFX &gfx, int x, int y, uint16_t r, uint16_t g, uint16_t b, bool fine) { plot888(gfx, x, y, r, g, b, fine); }

void backdrop(Adafruit_GFX &gfx, unsigned glow = 0, unsigned fade = 255) {  // fade 0..255: the logo's fade-in, a wipe down from the top
  for (int y = 1; y < kH; y += 2) {
    int edge = (int)(fade * 13 / 10) - y * 255 / kH;  // the wipe's soft edge is 76 (0.3 of the height) wide
    unsigned rowFade = edge <= 0 ? 0 : edge >= 76 ? 255 : edge * 255 / 76;
    for (int x = 1; x < kSize; x += 2) {
      int t = 255 * y / kH * (int)glow / 255;  // cyan at the top to blue at the bottom when lit; the dimmed U is plain cyan
      Rgb c{(uint8_t)(kCyan.r + (kBlue.r - kCyan.r) * t / 255), (uint8_t)(kCyan.g + (kBlue.g - kCyan.g) * t / 255),
            (uint8_t)(kCyan.b + (kBlue.b - kCyan.b) * t / 255)};
      unsigned level = backdropLevel(x, y, glow) * rowFade / 255;
      if (plot888) plot(gfx, x, y, c.r * level, c.g * level, c.b * level, false);
      else gfx.drawPixel(x, y, shade(c, level));
    }
  }
}

// The icons are 32-wide pixel art at their original size: the Wi-Fi symbol
// and a round clock with an alert badge for a missing time. Each is centred above the address and drawn as a blend
// between the backdrop and the icon colour, so a pulse fades the icon into the U instead of to black.
enum Icon : int8_t { kWifi, kNoTime, kUpdate };

const char *const kWifiArt[] = {
    "............########............",
    "........################........",
    "......####################......",
    "....########################....",
    "...##########################...",
    ".############......############.",
    "##########............##########",
    ".#######................#######.",
    "..####.......######.......####..",
    "...##.....############.....##...",
    "........################........",
    ".......##################.......",
    "......####################......",
    ".......##################.......",
    "........####........####........",
    ".........##..........##.........",
    "................................",
    ".............######.............",
    "............########............",
    ".............######.............",
    "..............####..............",
    "...............##...............",
};

const char *const kNoTimeArt[] = {
    ".......##########...............",
    ".....##############.............",
    "....####........####............",
    "...###............###...........",
    "..###......##......###..........",
    ".###.......##.......###.........",
    ".##........##........##.........",
    "###........##........###........",
    "##.........##.........##........",
    "##.........##.........##........",
    "##.........##.........##........",
    "##.........########...##........",
    "##.........########...##........",
    "##....................##........",
    "##....................##........",
    "##....................##........",
    "###..................#..........",
    ".##.............................",
    ".###..................######....",
    "..###................########...",
    "...###..............##########..",
    "....####........#..#####..#####.",
    ".....###########..######..######",
    ".......#########..######..######",
    "..................######..######",
    "..................######..######",
    "..................######..######",
    "..................##############",
    "...................#####..#####.",
    "....................####..####..",
    ".....................########...",
    "......................######....",
};

// A download arrow dropping into a tray: new firmware is waiting
const char *const kUpdateArt[] = {
    ".............######.............",
    ".............######.............",
    ".............######.............",
    ".............######.............",
    ".............######.............",
    ".............######.............",
    "......####################......",
    ".......##################.......",
    "........################........",
    ".........##############.........",
    "..........############..........",
    "...........##########...........",
    "............########............",
    ".............######.............",
    "..............####..............",
    "...............##...............",
    "..##........................##..",
    "..##........................##..",
    "..##........................##..",
    "..############################..",
    "..############################..",
};

// Blend a towards b; t 0..31
Rgb16 mixRgb(Rgb16 a, Rgb16 b, unsigned t) {
  return {a.r + (b.r - a.r) * (int)t / 31, a.g + (b.g - a.g) * (int)t / 31, a.b + (b.b - a.b) * (int)t / 31};
}

#if UM_PANEL_ROWS < 64
bool iconLabelled = false;  // an address or label under the icon: it sits at the very top, otherwise centred in the U's opening
int shortTop(Icon icon) { return icon == kWifi && !iconLabelled ? 1 : 0; }
#endif

// Works out which panel pixels the icon covers (once per icon) and the rows it spans
void buildIcon(IconCache &cache, Icon icon) {
  const char *const *art = icon == kWifi ? kWifiArt : icon == kNoTime ? kNoTimeArt : kUpdateArt;
  const int rows = icon == kWifi ? sizeof(kWifiArt) / sizeof(*kWifiArt)
      : icon == kNoTime ? sizeof(kNoTimeArt) / sizeof(*kNoTimeArt) : sizeof(kUpdateArt) / sizeof(*kUpdateArt);
  const int width = icon == kWifi ? 31 : 32;  // the Wi-Fi symbol drops its middle column: 1px narrower, symmetric, and it sits evenly in the U's opening (centred on column 32)
#if UM_PANEL_ROWS < 64
  const int left = icon == kWifi ? kSize / 2 - width / 2 : (kSize - 32) / 2, top = shortTop(icon);
#else
  const int left = icon == kWifi ? kSize / 2 - width / 2 : (kSize - 32) / 2, top = (icon == kUpdate ? 23 : 26) - rows / 2;  // centred on (32, 26); the update icon sits higher so icon and two-line label centre together
#endif
  memset(cache.cover, 0, sizeof(cache.cover));
  for (int y = 0; y < rows; ++y)
    for (int x = 0; x < width; ++x)
      if (art[y][x + (icon == kWifi && x >= width / 2 + 1)] == '#') cache.cover[(top + y) * kSize + left + x] = 255;
  cache.top = top;
  cache.bottom = top + rows - 1;
  cache.icon = icon;
}

// Draws an icon in colour c over the backdrop; level 0..255 is how far it has faded in. The colour runs from
// lighter at the top to deeper at the bottom.
// logo: the Wi-Fi symbol wears the logo's own cyan-to-blue gradient (by panel row) instead of a tinted blue, blending
// towards green's gradient by toGreen 0..31.
#if UM_PANEL_ROWS < 64
bool noBackdrop = false;  // the update screens of a 32-row panel are plain violet on black: the icon fades into black, not into the blue lattice
#endif
void drawIcon(Adafruit_GFX &gfx, IconCache &cache, Icon icon, Rgb c, unsigned level, unsigned glow, bool plain = false, bool logo = false, unsigned toGreen = 0) {
#if UM_PANEL_ROWS < 64
  if (cache.icon != icon || cache.top != shortTop(icon)) buildIcon(cache, icon);
#else
  if (cache.icon != icon) buildIcon(cache, icon);
#endif
  if (plain) {  // the setup display (2 bit): solid white, no gradient or backdrop, so it never shows stray colours
    if (level < 128) return;  // no fade: the in-between greys quantise to different R/G/B steps and show as colours
    for (int y = cache.top; y <= cache.bottom; ++y)
      for (int x = 0; x < kSize; ++x)
        if (cache.cover[y * kSize + x]) gfx.drawPixel(x, y, 0xFFFF);
    return;
  }
  level = level * iconPercent / 100;
  for (int y = cache.top; y <= cache.bottom; ++y) {
    Rgb16 g = tint(c, (float)(y - cache.top) / (cache.bottom - cache.top));
    if (logo) {
      unsigned t = 255 * y / kH;
      Rgb16 lg{(kCyan.r * 256) + (kBlue.r - kCyan.r) * 256 * (int)t / 255, (kCyan.g * 256) + (kBlue.g - kCyan.g) * 256 * (int)t / 255,
               (kCyan.b * 256) + (kBlue.b - kCyan.b) * 256 * (int)t / 255};
      g = mixRgb(lg, g, toGreen);
    }
    for (int x = 0; x < kSize; ++x) {
      uint32_t w = cache.cover[y * kSize + x] * level;  // 0..65025
      if (!w) continue;
#if UM_PANEL_ROWS < 64
      unsigned back = noBackdrop ? 0 : backdropLevel(x, y, glow);
#else
      unsigned back = backdropLevel(x, y, glow);
#endif
      uint32_t r = ((uint32_t)(kCyan.r * 256 * back / 255) * (65025 - w) + (uint32_t)g.r * w) / 65025;
      uint32_t gr = ((uint32_t)(kCyan.g * 256 * back / 255) * (65025 - w) + (uint32_t)g.g * w) / 65025;
      uint32_t b = ((uint32_t)(kCyan.b * 256 * back / 255) * (65025 - w) + (uint32_t)g.b * w) / 65025;
      if (plot888) plot(gfx, x, y, (uint16_t)r, (uint16_t)gr, (uint16_t)b, true);  // every pixel dithers on its own, the icons are solid
      else gfx.drawPixel(x, y, pack(r >> 8, gr >> 8, b >> 8));
    }
  }
}

// A tick in a ring: someone has joined the access point
void joinedIcon(Adafruit_GFX &gfx, uint16_t color) {
#if UM_PANEL_ROWS < 64
  gfx.fillCircle(32, 10, 10, color);
  gfx.fillCircle(32, 10, 8, 0);
  for (int d = 0; d < 2; ++d) {
    gfx.drawLine(28, 10 + d, 31, 13 + d, color);
    gfx.drawLine(31, 13 + d, 37, 7 + d, color);
  }
#else
  gfx.fillCircle(32, 22, 17, color);
  gfx.fillCircle(32, 22, 14, 0);
  for (int d = 0; d < 3; ++d) {
    gfx.drawLine(23, 22 + d, 29, 28 + d, color);
    gfx.drawLine(29, 28 + d, 42, 15 + d, color);
  }
#endif
}

// An address in the one-pixel-stroke block digits (4 x 7, as in the football score), centred. The dots are 2 x 2;
// an address too wide for that (255.255.255.255) gets 1 x 2 dots, and one still too wide falls back to the
// small font
void blockText(Adafruit_GFX &gfx, const char *text, int top, Rgb color) {
  auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
  int digits = 0, dots = 0;
  for (const char *c = text; *c; ++c) isDigit(*c) ? ++digits : ++dots;
  int dotWidth = 2;
  int width = digits * 5 + dots * (dotWidth + 1) - 1;
  if (width > kSize) { dotWidth = 1; width = digits * 5 + dots * dotWidth - 1; }
  if (width > kSize) { centredSmall(gfx, text, top + 6, shade(color, 255)); return; }
  int x = (kSize - width) / 2;
  for (const char *c = text; *c; ++c) {
    if (isDigit(*c)) {
      for (int j = 0; j < 7; ++j)
        for (int i = 0; i < 4; ++i)
          if (numericfont::smallPixel(*c - '0', i, j)) gfx.drawPixel(x + i, top + j, shade(color, 255));
      x += 5;
    } else {
      for (int j = 5; j < 7; ++j) gfx.fillRect(x, top + j, dotWidth, 1, shade(color, 255));
      x += dotWidth + (dotWidth > 1 ? 1 : 0);
    }
  }
}

// Escape the characters that are special in the WIFI: payload
void append(char *out, size_t size, const char *text) {
  size_t n = strlen(out);
  for (; *text && n + 2 < size; ++text) {
    if (strchr("\\;,:\"", *text)) out[n++] = '\\';
    out[n++] = *text;
  }
  out[n] = 0;
}

}  // namespace

void setPlot888(Plot888 plot) { plot888 = plot; }
void setLevelMap(const uint8_t *map) { levelMap = map; }
void setQuality(unsigned icons, unsigned floor, unsigned gradient) { iconPercent = icons; uFloor = floor; iconGradient = gradient; }

uint8_t pulse(uint32_t ms, uint32_t period, uint32_t offset) {
  if (!period) return 255;
  return kPulse[((ms + offset) % period) * 64 / period];
}

void Screen::setAccessPoint(const char *ssid, const char *password, const char *address) {
  snprintf(ssid_, sizeof(ssid_), "%s", ssid ? ssid : "");
  snprintf(address_, sizeof(address_), "%s", address ? address : "");
  // An open network leaves T:nopass out (an omitted type means open): with an access point name of 8 characters
  // or fewer the text is 17 bytes or less and fits the smallest code (21 modules)
  bool open = !password || !*password;
  char payload[160];
  snprintf(payload, sizeof(payload), open ? "WIFI:S:" : "WIFI:T:WPA;S:");
  append(payload, sizeof(payload), ssid_);
  if (!open) {
    strncat(payload, ";P:", sizeof(payload) - strlen(payload) - 1);
    append(payload, sizeof(payload), password);
  }
  strncat(payload, ";;", sizeof(payload) - strlen(payload) - 1);
  uint8_t temp[qrcodegen_BUFFER_LEN_FOR_VERSION(6)];
  static_assert(sizeof(qr_) >= qrcodegen_BUFFER_LEN_FOR_VERSION(6), "qr_ too small");
  qrReady_ = qrcodegen_encodeText(payload, temp, qr_, qrcodegen_Ecc_LOW, 1, 6, qrcodegen_Mask_AUTO, true);
  drawn_ = false;
}

void Screen::setSettingsUrl(const char *url) {
  snprintf(url_, sizeof(url_), "%s", url);
  uint8_t temp[qrcodegen_BUFFER_LEN_FOR_VERSION(3)];
  urlQrReady_ = qrcodegen_encodeText(url, temp, urlQr_, qrcodegen_Ecc_LOW, 1, 3, qrcodegen_Mask_AUTO, false);
  drawn_ = false;
}

bool Screen::update(Adafruit_GFX &out, Kind kind, uint32_t since, const char *text) {
  // One pulse clock runs across Connecting/Syncing/Error, so the next screen carries on from the phase
  bool pulsing = kind == Kind::Connecting || kind == Kind::Syncing || kind == Kind::Error;
  bool wasPulsing = lastKind_ == Kind::Connecting || lastKind_ == Kind::Syncing || lastKind_ == Kind::Error;
  if (kind != lastKind_) {
    if (!(pulsing && wasPulsing)) clock_ = since;
    // Entering Connected from a pulse: keep pulsing until the next peak, then hold it
    settling_ = kind == Kind::Connected && wasPulsing;
    if (settling_) settleAt_ = clock_ + (kPulsePeriodHalf(kLabelPeriodMs) + kLabelPeriodMs - clock_ % kLabelPeriodMs) % kLabelPeriodMs;
    lastKind_ = kind;
  } else if (since >= lastSince_) {
    clock_ += since - lastSince_;
  }
  lastSince_ = since;

  Frame now;
  memset(&now, 0, sizeof(now));
  now.kind = (uint8_t)kind;
  snprintf(now.text, sizeof(now.text), "%s", text ? text : "");
  switch (kind) {
    case Kind::Logo:
      now.level = pulse(since < kFadeMs ? since : kFadeMs, 2 * kFadeMs) >> 3;  // 0..31, rising once
      now.glow = 31;
      break;
    case Kind::Joined:
      now.level = 31;
      break;
    case Kind::Welcome: {
      uint32_t phase = welcomeVisited_ ? since % kWelcomeTextMs : since % (kWelcomeTextMs + 2 * kWelcomeQrMs);
      now.page = welcomeVisited_ || phase < kWelcomeTextMs ? 0 : phase < kWelcomeTextMs + kWelcomeQrMs ? 1 : 2;
      now.text[0] = welcomeVisited_ ? 'V' : 0;  // part of the frame, so the redraw happens when the page is first opened
      now.text[1] = welcomeVisited_ || phase >= kWelcomeTextMs ? 0 : (char)((kWelcomeTextMs - phase + 999) / 1000);  // seconds until the QR code: a change redraws
      if (!now.page) {  // the address is wider than the panel: it glides to the end and back, resting a moment at each end
        int overflow = (int)strlen(url_) * 4 - kSize;  // Picopixel advances 4 px
        if (overflow > 0) {
          uint32_t half = kWelcomeTextMs / 2, leg = phase < half ? phase : kWelcomeTextMs - phase;  // 0..half..0
          uint32_t rest = half / 6, travel = half - 2 * rest;
          uint32_t moved = leg < rest ? 0 : leg - rest > travel ? travel : leg - rest;
          now.level = (uint8_t)((uint32_t)overflow * moved / travel);
        }
      }
      break;
    }
    case Kind::Setup:
      now.page = (since / kInvertMs) & 1;  // 0: white modules on black (the first), 1: black on white
      break;
    case Kind::Connected:
      if (settling_ && clock_ < settleAt_) now.level = pulse(clock_, kLabelPeriodMs) >> 3;
      else { settling_ = false; now.level = 31; }  // steady green
      now.mix = 31;
      break;
    default:
      now.level = pulse(pulsing ? clock_ : since, kLabelPeriodMs) >> 3;
      if (kind == Kind::Installing) {
        now.level = 31;  // steady: the download keeps the CPU busy and a pulse turns choppy
        now.page = progress_ < 0 ? 255 : (uint8_t)(progress_ > 100 ? 100 : progress_);
        uint32_t step = (since / 60) % (2 * 30);  // the light travels along the bar and back: 30 positions each way
        now.mix = step < 30 ? step : 2 * 30 - step - 1;
      }
      if (kind == Kind::Syncing) now.mix = since < kMixMs ? 31 * since / kMixMs : 31;  // blue melts into green
      if (kind == Kind::Connecting && since < kDimMs) now.glow = 31 - 31 * since / kDimMs;  // the logo's U dims as the symbol comes in
      break;
  }
  if (drawn_ && !memcmp(&now, &last_, sizeof(now))) return false;
  last_ = now;
  drawn_ = true;

  unsigned level = now.level * 255 / 31;
  Adafruit_GFX &gfx = out;
  gfx.fillScreen(0);
  gfx.setTextWrap(false);
  gfx.setTextSize(1);
  gfx.setFont(nullptr);
  unsigned glow = now.glow * 255 / 31;
#if UM_PANEL_ROWS < 64
  noBackdrop = kind == Kind::Update || kind == Kind::Installing;
  if (!noBackdrop)
#endif
  if (kind != Kind::Setup && (kind == Kind::Logo || !plain_)) backdrop(gfx, glow, kind == Kind::Logo ? level : 255);
#if UM_PANEL_ROWS < 64
  iconLabelled = kind == Kind::Syncing || kind == Kind::Connected;
#endif
  switch (kind) {
    case Kind::Logo:  // just the U, faded in
      break;
    case Kind::Connecting:  // blue and pulsing until the network is up
      drawIcon(gfx, icon_, kWifi, kGreen, level, glow, plain_, true, 0);
      break;
    case Kind::Syncing:  // linked, waiting for the time: blue fading to green, pulsing
      drawIcon(gfx, icon_, kWifi, kGreen, level, glow, plain_, true, now.mix);
      blockText(gfx, now.text, kAddressTop, kAddress);
      break;
    case Kind::Connected:  // linked and time synced: green
      drawIcon(gfx, icon_, kWifi, kGreen, level, glow, plain_);
      blockText(gfx, now.text, kAddressTop, kAddress);
      break;
    case Kind::Error:  // linked, but no time: the settings page is reachable at the address
#if UM_PANEL_ROWS < 64
      centredSmall(gfx, "NO TIME", 12, shade(kOrange, level));  // the 32 row clock icon would fill the panel: words instead
      blockText(gfx, now.text, 17, kAddress);
#else
      drawIcon(gfx, icon_, kNoTime, kOrange, level, glow);
      blockText(gfx, now.text, kAddressTop, kAddress);
#endif
      break;
    case Kind::Update:  // a newer signed firmware is on the server: violet and pulsing
      drawIcon(gfx, icon_, kUpdate, kViolet, level, glow);
#if UM_PANEL_ROWS < 64
      centredSmall(gfx, "UPDATE AVAILABLE", 29, shade(kViolet, kUpdateTextLevel));
#else
      centredSmall(gfx, "UPDATE", 43, shade(kViolet, kUpdateTextLevel));
      centredSmall(gfx, "AVAILABLE", 50, shade(kViolet, kUpdateTextLevel));
#endif
      break;
    case Kind::Installing: {  // the update runs on its own, with no face loaded: pulsing arrow, label and a progress bar
#if UM_PANEL_ROWS < 64
      centredSmall(gfx, "UPDATING", 13, shade(kViolet, kUpdateTextLevel));  // no room for the arrow beside the bar
      const int x = 12, y = 18, w = 40;
#else
      drawIcon(gfx, icon_, kUpdate, kViolet, level, glow);
      centredSmall(gfx, "UPDATING", 43, shade(kViolet, kUpdateTextLevel));
      const int x = 12, y = 50, w = 40;
#endif
      gfx.drawRect(x, y, w, 5, shade(kViolet, kUpdateTextLevel));
      if (now.page <= 100) {
        int filled = (w - 2) * now.page / 100;
        if (filled > 0) gfx.fillRect(x + 1, y + 1, filled, 3, shade(kViolet, 255));  // the panel driver reads a zero width as a full row
      }
      else for (int i = 0; i < 8; ++i)  // a short light, brightest in the middle, so it looks the same in both directions
        gfx.fillRect(x + 1 + now.mix + i, y + 1, 1, 3, shade(kViolet, 70 + 185 * (i < 4 ? i : 7 - i) / 3));
      break;
    }
    case Kind::Joined:
      joinedIcon(gfx, shade(plain_ ? kWhite : kGreen, 255));
      blockText(gfx, address_, kAddressTop, kAddress);
      break;
    case Kind::Welcome: {  // dark modules on a white block with a quiet zone: the usual form every camera reads
#if UM_PANEL_ROWS < 64
      if (now.page == 0 || !urlQrReady_ || qrcodegen_getSize(urlQr_) > layout::height) {  // a code taller than the panel is left out: the address in words
        gfx.fillScreen(0);
        centredSmall(gfx, "QR CODE COMES UP", 7, shade(kWhite, 255));
        centredSmall(gfx, "OR GO TO ADDRESS", 14, shade(kWhite, 255));
        if (welcomeVisited_) centredSmall(gfx, "TAP START CLOCK", 29, shade(kWhite, 255));
        else if (now.text[1]) {
          char left[16];
          snprintf(left, sizeof(left), "QR CODE IN %d", now.text[1]);
          centredSmall(gfx, left, 29, shade(kWhite, 255));
        }
        {  // the full address, scrolling when wider than the panel
          int width = (int)strlen(url_) * 4 - 1;
          int x = width <= kSize ? (kSize - width) / 2 : -(int)now.level;
          gfx.setFont(&Picopixel);
          gfx.setTextColor(shade(kCyan, 255));
          gfx.setCursor(x, 22);
          gfx.print(url_);
          gfx.setFont(nullptr);
        }
        break;
      }
#else
      if (now.page == 0 || !urlQrReady_) {
        gfx.fillScreen(0);
        centredSmall(gfx, "QR CODE COMES UP", 8, shade(kWhite, 255));
        centredSmall(gfx, "SCAN IT OR GO TO", 19, shade(kWhite, 255));
        centredSmall(gfx, "THIS ADDRESS IN", 26, shade(kWhite, 255));
        centredSmall(gfx, "YOUR BROWSER", 33, shade(kWhite, 255));
        if (!welcomeVisited_ && now.text[1]) {
          char left[16];
          snprintf(left, sizeof(left), "QR CODE IN %d", now.text[1]);
          centredSmall(gfx, left, 62, shade(kWhite, 255));
        }
        if (welcomeVisited_) {
          centredSmall(gfx, "TAP START CLOCK", 56, shade(kWhite, 255));
          centredSmall(gfx, "IN SETTINGS", 63, shade(kWhite, 255));
        }
        {  // the full address with its scheme (browsers may try https first); wider than the panel, so it scrolls
          int width = (int)strlen(url_) * 4 - 1;
          int x = width <= kSize ? (kSize - width) / 2 : -(int)now.level;
          gfx.setFont(&Picopixel);
          gfx.setTextColor(shade(kCyan, 255));
          gfx.setCursor(x, 47);
          gfx.print(url_);
          gfx.setFont(nullptr);
        }
        break;
      }
#endif
      int size = qrcodegen_getSize(urlQr_), scale = layout::height / size;  // full screen, like the setup code: the largest whole-pixel module size
      if (scale < 1) scale = 1;
      int margin = (kSize - size * scale) / 2, marginY = (layout::height - size * scale) / 2;
      bool inverted = now.page == 2;
      uint16_t white = shade(kWhite, 255), background = inverted ? white : 0, module = inverted ? 0 : white;
      gfx.fillScreen(background);
      for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
          if (qrcodegen_getModule(urlQr_, x, y)) gfx.fillRect(margin + x * scale, marginY + y * scale, scale, scale, module);
      break;
    }
    case Kind::Setup: {
      int size = qrReady_ ? qrcodegen_getSize(qr_) : 0;
#if UM_PANEL_ROWS < 64
      if (size && size > layout::height) {  // a 32-row panel cannot show the code at one pixel a module: the network and the address in words
        centredSmall(gfx, "JOIN WI-FI", 7, shade(kWhite, 255));
        centredSmall(gfx, ssid_, 14, shade(kCyan, 255));
        centredSmall(gfx, "THEN OPEN", 21, shade(kWhite, 255));
        centredSmall(gfx, "192.168.4.1", 28, shade(kCyan, 255));
      } else
#endif
      if (size) {
        // The largest whole-pixel module size that fits (3 px for the smallest code, 63 px); the rest is the border
        int scale = layout::height / size;
        if (scale < 1) scale = 1;
        int margin = (kSize - size * scale) / 2, marginY = (layout::height - size * scale) / 2;
        uint16_t white = shade(kWhite, 255), background = now.page ? white : 0, module = now.page ? 0 : white;  // page 0: white on black
        gfx.fillScreen(background);
        for (int y = 0; y < size; ++y)
          for (int x = 0; x < size; ++x)
            if (qrcodegen_getModule(qr_, x, y))
              gfx.fillRect(margin + x * scale, marginY + y * scale, scale, scale, module);
      } else {
        backdrop(gfx, 255);  // no code to show: the logo
      }
      break;
    }
  }
  return true;
}

}  // namespace boot
