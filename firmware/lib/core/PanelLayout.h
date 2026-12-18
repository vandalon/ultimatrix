#pragma once
namespace layout {
constexpr int width = 64;
#ifndef UM_PANEL_ROWS
#define UM_PANEL_ROWS 64  // 32 for a 64x32 panel (ULTIMATRIX_PANEL_ROWS in CMake)
#endif
constexpr int height = UM_PANEL_ROWS;
// Pictures (notices, DLNA, MQTT pixels) stay 64x64; a 32-row panel shows their middle band
constexpr int imageTop = (64 - height) / 2;
constexpr unsigned frameMs = 50;
constexpr unsigned clockTransitionMs = 640;
constexpr unsigned clockDigitStaggerMs = 140;
}
