#include "DisplayControl.h"
#include "SunTimes.h"
#include <new>

uint8_t DisplayControl::update(const Settings &s, uint32_t now, bool synced, unsigned minute, bool setupScreen) {
  unsigned value = s.brightness;
  if (!s.autoBrightness) {
    resetLightSamples();
    _longSamples.reset();
  } else if (now - _sampleAt >= 100) {
    _sampleAt = now;
    if (s.ldrPin != _pin) { _pin = s.ldrPin; resetLightSamples(); }
    // Keep brightness and night-mode sampling available if the comparison buffer won't fit.
    if (!_count && !_longSamples) _longSamples.reset(new (std::nothrow) uint16_t[kLongWindow]);
    uint16_t *samples = _longSamples ? _longSamples.get() : _shortSamples;
    const uint8_t capacity = _longSamples ? kLongWindow : kWindow;
    const uint16_t sample = analogRead(s.ldrPin);
    // The sample leaving each window is that many positions behind the next write.
    if (_count >= kWindow) _sum -= samples[(_next + capacity - kWindow) % capacity];
    if (_longSamples) {
      if (_count >= kMediumWindow) _sum5 -= samples[(_next + kLongWindow - kMediumWindow) % kLongWindow];
      if (_count == kLongWindow) _sum10 -= samples[_next];
      _sum5 += sample;
      _sum10 += sample;
    }
    if (_count < capacity) ++_count;
    samples[_next] = sample;
    _sum += sample;
    _next = (_next + 1) % capacity;
  }
  if (s.autoBrightness && _count && s.ldrLight > s.ldrDark) {
    long sample = constrain((long)lightReading(), (long)s.ldrDark, (long)s.ldrLight);
    long target = map(sample, s.ldrDark, s.ldrLight, std::min(s.minimumBrightness, s.brightness), s.brightness);
    // Sensor noise would nudge the panel up and down by a level or two: hold still inside a small deadband, ease towards real changes
    long diff = target - _level;
    if (_level < 0 || target <= 1 || target >= 255) _level = target;
    else if (std::abs(diff) > 3) _level += diff / 8 ? diff / 8 : (diff > 0 ? 1 : -1);
    value = _level;
  } else _level = -1;
  if (s.autoBrightness && _count >= kWindow / 2) {
    const int gap = s.ldrGap == kLdrGapAuto ? std::max<int>(5, s.ldrDark / 10) : s.ldrGap;
    // The first count above the gap clears dark mode. Keep that count within the ADC range.
    const int clearAt = std::min<int>(kLdrAdcMax, s.ldrDark + gap + 1);
    const int reading = lightReading();
    if (reading < s.ldrDark || (s.ldrDark == 0 && reading == 0)) _dark = true;
    else if (reading >= clearAt) _dark = false;
  } else _dark = false;
  _night = s.nightEnabled && synced && s.nightStart != s.nightEnd &&
      (s.nightStart < s.nightEnd ? minute >= s.nightStart && minute < s.nightEnd : minute >= s.nightStart || minute < s.nightEnd);
  // Sunset to sunrise at the clock's location, once it is known; until then the fixed hours above still apply.
  // The sun moves slowly: worked out once a minute (and again when the location changes), not at the frame rate.
  static bool sunDown = false;
  static long sunMinute = -1;
  static float sunLat = 0, sunLon = 0;
  if (s.hasLocation && synced) {
    const long thisMinute = (long)(time(nullptr) / 60);
    if (thisMinute != sunMinute || s.latitude != sunLat || s.longitude != sunLon) {
      sunDown = sun::isNight(s.latitude, s.longitude, time(nullptr), minute);
      sunMinute = thisMinute; sunLat = s.latitude; sunLon = s.longitude;
    }
  } else sunMinute = -1;
  if (s.nightEnabled && s.nightSun && s.hasLocation && synced) _night = sunDown;
  _clock = s.nightClock;  // switched off: the face stays up at night, still dimmed to the minimum brightness
  _sunDown = s.hasLocation && synced && sunDown;
  // Night mode dims every face, also one that paints its own night (its sky follows the sun, apart from this)
  if (nightActive()) value = std::min(s.minimumBrightness, s.brightness);
  // Keep provisioning QR and startup text readable, even during scheduled dimming.
  if (setupScreen) value = std::max<unsigned>(value, 32);
  return (uint8_t)constrain(value, 1U, 255U);
}
