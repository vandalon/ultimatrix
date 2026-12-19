// A 64x64 (64 x UM_PANEL_ROWS) panel that is just a canvas; flipDMABuffer() remembers the picture
#pragma once
#include <Adafruit_GFX.h>
#include <vector>
#ifndef UM_PANEL_ROWS
#define UM_PANEL_ROWS 64
#endif

extern void (*onFlip)(class MatrixPanel_I2S_DMA *);  // the preview hooks in here

class MatrixPanel_I2S_DMA : public GFXcanvas16 {
 public:
  MatrixPanel_I2S_DMA() : GFXcanvas16(64, UM_PANEL_ROWS) {}
  int flips = 0;
  int calculated_refresh_rate = 100;  // the real driver reports the panel refresh here
  uint16_t color565(uint8_t r, uint8_t g, uint8_t b) const { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
  void flipDMABuffer() {
    flips++;
    if (onFlip) onFlip(this);
  }
};
