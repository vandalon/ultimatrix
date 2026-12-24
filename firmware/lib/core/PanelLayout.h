#pragma once
namespace layout {
constexpr int width = 64;
#ifndef UM_PANEL_ROWS
#define UM_PANEL_ROWS 64  // 32 for a 64x32 panel (ULTIMATRIX_PANEL_ROWS in CMake)
#endif
constexpr int height = UM_PANEL_ROWS;
// The panel image sits in the middle of the shared 64x64 picture buffer
constexpr int imageTop = (64 - height) / 2;
constexpr unsigned frameMs = 50;
constexpr unsigned clockTransitionMs = 640;
constexpr unsigned clockDigitStaggerMs = 140;
}
