#pragma once
#include <Arduino.h>
#include <Settings.h>
#include <memory>

class DisplayControl {
public:
  struct LightControlReading {
    uint32_t sum;
    uint16_t samples, window;
    int rounded() const { return samples ? (int)((sum + samples / 2) / samples) : -1; }
  };
  LightControlReading lightControlReading(const Settings &s) const;
  uint8_t update(const Settings &settings, uint32_t now, bool timeSynced, unsigned localMinute, bool setupScreen);
  int lightReading() const;
  float lightReadingAverage() const { return lightAverage(shortCount()); }
  float lightReadingAverage5s() const { return comparisonAverage(kMediumWindow); }
  float lightReadingAverage10s() const { return comparisonAverage(kLongWindow); }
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
  static constexpr uint16_t kHistoryCapacity = kLdrAverageMax * 10;
  uint8_t shortCount() const { return std::min<uint16_t>(_count, kWindow); }
  uint16_t _shortSamples[kWindow];
  std::unique_ptr<uint16_t[]> _longSamples;
  uint32_t _controlSum = 0;
  uint32_t sumWindow(uint16_t count) const;
  float lightAverage(uint16_t count) const;
  float comparisonAverage(uint16_t window) const { return lightAverage(_count >= window ? window : 0); }
  uint16_t _count = 0, _next = 0, _controlWindow = 0;
  uint8_t _pin = 0;
  uint16_t capacity() const { return _longSamples ? kHistoryCapacity : kWindow; }
  uint16_t controlWindow(const Settings &s) const { return std::min<uint16_t>(capacity(), std::max(1, s.ldrAverageSeconds * 10)); }
  void resetLightSamples() { _count = _next = _controlWindow = 0; }
  int _level = -1;  // the auto brightness actually applied: it ignores small sensor noise and eases towards bigger changes
  bool _night = false, _dark = false, _sunDown = false, _clock = true;
};
