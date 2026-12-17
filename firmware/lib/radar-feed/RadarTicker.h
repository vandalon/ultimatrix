// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once

#include <Arduino.h>
#include <atomic>
#include <mutex>
#include "RadarTypes.h"

// The aircraft around the clock from adsb.fi (free ADS-B open data, no key, for personal use; 1 request a second at most), one request every 10 seconds in one task.
// The request carries the clock's position rounded to 0.1 degree (about 10 km), never the exact one; the distances
// are worked out here from the exact one. The result is a Snapshot the face copies out under a lock.
namespace radar {

class Ticker {
 public:
  void begin();
  // After an update check the task is gone: start it again once the update is over
  void resume();
  uint32_t version() const { return _version.load(); }
  void snapshot(Snapshot &out);
  bool ok() const { return _ok.load(); }

 private:
  static void task(void *self);
  bool refresh();

  std::mutex _lock;
  Snapshot _data;
  std::atomic<uint32_t> _version{0};
  std::atomic<bool> _ok{false};
  std::atomic<TaskHandle_t> _task{nullptr};
  bool _started = false;
};

}  // namespace radar
