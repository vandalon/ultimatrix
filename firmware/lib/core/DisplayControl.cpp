#include "DisplayControl.h"
#include "SunTimes.h"
#include <new>

uint32_t DisplayControl::sumWindow(uint16_t count) const {
  const uint16_t *samples = _longSamples ? _longSamples.get() : _shortSamples;
  const uint16_t limit = capacity();
  uint16_t index = _next;
  uint32_t sum = 0;
  while (count--) {
    if (!index) index = limit;
    sum += samples[--index];
  }
  return sum;
}

int DisplayControl::lightReading() const {
  const auto count = shortCount();
  return count ? (int)((sumWindow(count) + count / 2) / count) : -1;
}

float DisplayControl::lightAverage(uint16_t count) const {
  return count ? (float)sumWindow(count) / count : -1.0f;
}

DisplayControl::LightControlReading DisplayControl::lightControlReading(const Settings &s) const {
  const uint16_t window = controlWindow(s);
  const uint16_t samples = lightReadingCurrent(s) && _controlWindow == window ? std::min(_count, window) : 0;
  return {_controlSum, samples, window};
}

uint8_t DisplayControl::update(const Settings &s, uint32_t now, bool synced, unsigned minute, bool setupScreen) {
  unsigned value = s.brightness;
  if (!s.autoBrightness) {
    resetLightSamples();
    _longSamples.reset();
  } else if (now - _sampleAt >= 100) {
    _sampleAt = now;
    if (s.ldrPin != _pin) { _pin = s.ldrPin; resetLightSamples(); }
    // Keep brightness and night-mode sampling available if the comparison buffer won't fit.
    if (!_count && !_longSamples) _longSamples.reset(new (std::nothrow) uint16_t[kHistoryCapacity]);
    uint16_t *samples = _longSamples ? _longSamples.get() : _shortSamples;
    const uint16_t limit = capacity();
    samples[_next++] = analogRead(s.ldrPin);
    if (_next == limit) _next = 0;
    if (_count < limit) ++_count;
    _controlWindow = controlWindow(s);
    _controlSum = sumWindow(std::min(_count, _controlWindow));
  }
  const uint16_t controlCount = std::min(_count, _controlWindow);
  const int reading = LightControlReading{_controlSum, controlCount, _controlWindow}.rounded();
  if (s.autoBrightness && controlCount && s.ldrLight > s.ldrDark) {
    long sample = constrain((long)reading, (long)s.ldrDark, (long)s.ldrLight);
    long target = map(sample, s.ldrDark, s.ldrLight, std::min(s.minimumBrightness, s.brightness), s.brightness);
    // Sensor noise would nudge the panel up and down by a level or two: hold still inside a small deadband, ease towards real changes
    long diff = target - _level;
    if (_level < 0 || target <= 1 || target >= 255) _level = target;
    else if (std::abs(diff) > 3) _level += diff / 8 ? diff / 8 : (diff > 0 ? 1 : -1);
    value = _level;
  } else _level = -1;
  if (s.autoBrightness && controlCount >= std::max(1, _controlWindow / 2)) {
    // Compare the unrounded average without division. Clear one ADC count above the dark threshold.
    const uint32_t threshold = (uint32_t)s.ldrDark * controlCount;
    if (_controlSum >= threshold + controlCount) _sensorDark = false;
    else if (_controlSum < threshold || _controlSum == 0) _sensorDark = true;
  } else _sensorDark = false;
  bool inSchedule = s.nightEnabled && synced && s.nightStart != s.nightEnd &&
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
  if (s.nightEnabled && s.nightSun && s.hasLocation && synced) inSchedule = sunDown;
  // Keep the sensor state outside scheduled hours so it can take effect as soon as the schedule opens.
  _dark = _sensorDark && (!s.nightEnabled || inSchedule);
  _night = !s.autoBrightness && inSchedule;
  _clock = s.nightClock;  // switched off: the face stays up at night, still dimmed to the minimum brightness
  _sunDown = s.hasLocation && synced && sunDown;
  // Night mode dims every face, also one that paints its own night (its sky follows the sun, apart from this)
  if (nightActive()) value = std::min(s.minimumBrightness, s.brightness);
  // Keep provisioning QR and startup text readable, even during scheduled dimming.
  if (setupScreen) value = std::max<unsigned>(value, 32);
  return (uint8_t)constrain(value, 1U, 255U);
}
