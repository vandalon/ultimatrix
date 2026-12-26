#pragma once
#include <Arduino.h>
#include <Settings.h>
#include <memory>

class DisplayControl {
public:
  uint8_t update(const Settings &settings, uint32_t now, bool timeSynced, unsigned localMinute, bool setupScreen);
  int lightReading() const { const auto count = shortCount(); return count ? (int)((_sum + count / 2) / count) : -1; }
  float lightReadingAverage() const { const auto count = shortCount(); return count ? (float)_sum / count : -1.0f; }
  float lightReadingAverage5s() const { return _count >= kMediumWindow ? (float)_sum5 / kMediumWindow : -1.0f; }
  float lightReadingAverage10s() const { return _count == kLongWindow ? (float)_sum10 / kLongWindow : -1.0f; }
  bool lightReadingCurrent(const Settings &s) const { return s.autoBrightness && _count && s.ldrPin == _pin; }
  // The night schedule or a dark sensor reading dims the panel on every face.
  bool nightActive() const { return _night || _dark; }
  // Only the dark room (the light sensor): for a face that paints its own night, this is what brings the red night clock
  bool roomDark() const { return _dark; }
  // The red night clock replaces the face: only when it is switched on. Night itself (the dimming) does not depend on that.
  bool nightClockShown(bool faceHandlesNight) const { return _clock && (faceHandlesNight ? _dark : nightActive()); }
  bool nightScheduled() const { return _night; }  // the night hours or sunset to sunrise, whatever the light sensor says
  // The sun is down at the clock's location, whatever the night settings say: a face that paints its own night follows this
  bool sunDown() const { return _sunDown; }
private:
  uint32_t _sampleAt = 0;
  static constexpr uint8_t kWindow = 20;  // 20 samples at 100 ms: a 2 s moving average
  static constexpr uint8_t kMediumWindow = 50, kLongWindow = 100;
  uint8_t shortCount() const { return std::min(_count, kWindow); }
  uint16_t _shortSamples[kWindow];
  std::unique_ptr<uint16_t[]> _longSamples;
  uint32_t _sum = 0, _sum5 = 0, _sum10 = 0;
  uint8_t _count = 0, _next = 0, _pin = 0;
  void resetLightSamples() { _count = _next = 0; _sum = _sum5 = _sum10 = 0; }
  int _level = -1;  // the auto brightness actually applied: it ignores small sensor noise and eases towards bigger changes
  bool _night = false, _dark = false, _sunDown = false, _clock = true;
};
