// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once
#include <atomic>
#include <memory>
#include <stddef.h>
#include <stdint.h>
#include "PanelLayout.h"

namespace notice {
constexpr size_t kDownloadUrlMax = 1024; // longest accepted picture URL (signed media URLs are long)
struct Image {
  enum Status { LOADING, READY, FAILED };
  std::atomic<Status> status{LOADING};
  uint16_t pixels[64 * 64] = {};
};
// How a w x h picture goes into the panel (64 x layout::height, in the middle of the 64x64 buffer): fit keeps the whole picture and leaves
// black bars, fill covers the panel and crops to the middle. sw x sh: the part of the source that is used; ow x oh: its size on the panel.
inline void pictureBox(bool fill, int w, int h, int &sw, int &sh, int &ow, int &oh) {
  const int W = 64, H = layout::height;
  const bool wide = w * H >= h * W;  // wider than the panel
  auto least = [](int v) { return v < 1 ? 1 : v; };
  if (fill) { ow = W; oh = H; sw = wide ? least(h * W / H) : w; sh = wide ? h : least(w * H / W); }
  else { sw = w; sh = h; ow = wide ? W : least(H * w / h); oh = wide ? least(W * h / w) : H; }
}
enum FeedHolder : uint8_t { HOLD_NOTICE = 1, HOLD_DLNA = 2, HOLD_MQTT_PIXELS = 4, HOLD_MQTT_NOTICE = 8, HOLD_GIF_SEARCH = 16 };
// Parks the football/F1/MotoGP/Home feeds and hands back their heap while a picture loads or shows; call every poll
void holdFeeds(FeedHolder who, bool hold);
// One bounded HTTP(S) JPEG/PNG download at a time, outside the display task. Null means try later.
std::shared_ptr<Image> loadImage(const char *url, bool fill);
}
