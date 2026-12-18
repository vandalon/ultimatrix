// The 32-row stand-in clock (lib/core/CompactClock.h) at several times, as 3x-scaled LED dots in one PPM contact sheet
// c++ -std=c++17 -DARDUINO=100 -DUM_PANEL_ROWS=32 -Ishim -I../../lib/core compact.cpp -o compact && ./compact sheet.ppm
#include <cstdio>
#include <vector>
#include "CompactClock.h"
void (*onFlip)(MatrixPanel_I2S_DMA *) = nullptr;
int main(int argc, char **argv) {
  struct At { int h, m, s, d, mo, wd; } times[] = {{21, 34, 0, 4, 11, 4}, {9, 5, 1, 12, 3, 2}, {12, 0, 0, 31, 12, 0}, {23, 59, 1, 1, 1, 6}, {10, 10, 0, 7, 7, 1}, {18, 48, 1, 25, 10, 5}};
  const int n = 6, cols = 2, rows = (n + 1) / 2, cell = 3, pad = 6, W = 64 * cell, H = UM_PANEL_ROWS * cell;
  const int sw = cols * (W + pad) + pad, sh = rows * (H + pad) + pad;
  std::vector<unsigned char> img(sw * sh * 3, 40);
  for (int i = 0; i < n; ++i) {
    MatrixPanel_I2S_DMA d;
    ClockTime t; t.hour = times[i].h; t.minute = times[i].m; t.second = times[i].s; t.day = times[i].d; t.month = times[i].mo; t.weekday = times[i].wd;
    compactclock::draw(d, &t);
    const int ox = pad + (i % cols) * (W + pad), oy = pad + (i / cols) * (H + pad);
    for (int y = 0; y < UM_PANEL_ROWS; ++y) for (int x = 0; x < 64; ++x) {
      uint16_t c = d.getBuffer()[y * 64 + x];
      unsigned char r = (c >> 11) << 3, g = ((c >> 5) & 63) << 2, b = (c & 31) << 3;
      for (int dy = 1; dy < cell; ++dy) for (int dx = 1; dx < cell; ++dx) {
        unsigned char *p = &img[((oy + y * cell + dy) * sw + ox + x * cell + dx) * 3]; p[0] = r; p[1] = g; p[2] = b;
      }
      for (int dy = 0; dy < cell; ++dy) for (int dx = 0; dx < cell; ++dx) if (!dy || !dx) { unsigned char *p = &img[((oy + y * cell + dy) * sw + ox + x * cell + dx) * 3]; p[0] = p[1] = p[2] = 0; }
    }
  }
  FILE *f = fopen(argc > 1 ? argv[1] : "sheet.ppm", "wb"); fprintf(f, "P6\n%d %d\n255\n", sw, sh); fwrite(img.data(), 1, img.size(), f); fclose(f);
}
