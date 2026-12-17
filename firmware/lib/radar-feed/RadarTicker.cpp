// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#include "RadarTicker.h"

#include <Console.h>
#include <EspnFeed.h>
#include <HTTPClient.h>
#include <JsonScan.h>
#include <NetworkBudget.h>
#include <Settings.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <memory>
#include <string.h>

extern std::atomic<uint32_t> memoryAllocationFailures;  // main.cpp

namespace radar {
namespace {

constexpr uint32_t kStackBytes = 10240, kMinFreeBlock = 36000;  // a TLS connection needs a block of this size
constexpr unsigned long kPollMs = 10000, kRetryMs = 20000;
constexpr float kMarginKm = 5;       // planes are kept this far outside the scope, so they fly in from the edge
constexpr float kRoundingKm = 8;     // the request is centred up to 0.05 degree (7.8 km) from the clock: its circle must still cover the scope
constexpr float kKmPerDegree = 111.2f;

// ac.N.<key>: the aircraft of one answer. A plane is finished when the next index starts (or the text ends)
// The body of the answer. the ADS-B servers (adsb.lol answers HTTP/1.0 with error 426) want HTTP/1.1, so the answer can come in chunks:
// each chunk is a hex size line, the bytes, a line break; a chunk of size 0 ends it. This unwraps them one byte at a time.
struct Body {
  YieldingReader &in;
  bool chunked;
  long left = 0;
  bool end = false;
  int read() {
    if (!chunked) return in.read();
    if (end) return -1;
    while (left == 0) {
      long size = 0;
      int digits = 0;
      bool extension = false;
      for (;;) {
        const int c = in.read();
        if (c < 0) return -1;
        if (c == '\n') { if (digits) break; continue; }   // a line break after the bytes of the last chunk has no digits yet
        if (c == '\r' || extension) continue;
        if (c == ';') { extension = true; continue; }
        const int v = (c >= '0' && c <= '9') ? c - '0' : ((c | 32) >= 'a' && (c | 32) <= 'f') ? (c | 32) - 'a' + 10 : -1;
        if (v < 0 || ++digits > 7) return -1;
        size = size * 16 + v;
      }
      if (size == 0) { end = true; return -1; }
      left = size;
    }
    left--;
    return in.read();
  }
};

struct Scan {
  Snapshot *out;
  double lat0, lon0;
  float kmPerDegLon, limitKm;
  int index = -1;
  bool active = false, haveLat = false, haveLon = false;
  double lat = 0, lon = 0;
  float track = 0, seen = 0;
  bool haveTrack = false;
  Plane plane;

  static float distance(const Plane &p) { return sqrtf(p.x * p.x + p.y * p.y); }

  void begin(int i) {
    finish();
    index = i; active = true; haveLat = haveLon = haveTrack = false; seen = 0; track = 0;
    plane = Plane();
  }

  void finish() {
    if (!active) return;
    active = false;
    if (!haveLat || !haveLon || seen > 30) return;   // no position, or one that is old
    plane.x = (float)((lon - lon0) * kmPerDegLon);
    plane.y = (float)((lat - lat0) * kKmPerDegree);
    if (haveTrack && plane.knots) {
      const float speed = plane.knots * kKnotKmh / 3600.0f, rad = track * (float)M_PI / 180.0f;
      plane.vx = speed * sinf(rad); plane.vy = speed * cosf(rad);
      plane.x += plane.vx * seen; plane.y += plane.vy * seen;   // the position is seen seconds old
    }
    if (plane.altitude == kGround) return;   // planes on the ground are not shown, so they do not take a place
    const float d = distance(plane);
    if (d > limitKm) return;
    if (out->count < kMaxPlanes) { out->planes[out->count++] = plane; return; }
    int far = 0;   // full: the farthest one makes room for a nearer one
    for (int i = 1; i < out->count; i++) if (distance(out->planes[i]) > distance(out->planes[far])) far = i;
    if (d < distance(out->planes[far])) out->planes[far] = plane;
  }

  static void leaf(void *sink, const char (*path)[JsonScan::KEY], int n, const char *value, bool text) {
    Scan &s = *static_cast<Scan *>(sink);
    if (n != 3 || strcmp(path[0], "ac")) return;
    const int i = atoi(path[1]);
    if (i != s.index || !s.active) s.begin(i);
    const char *key = path[2];
    Plane &p = s.plane;
    if (!strcmp(key, "lat")) { s.lat = atof(value); s.haveLat = true; }
    else if (!strcmp(key, "lon")) { s.lon = atof(value); s.haveLon = true; }
    else if (!strcmp(key, "alt_baro")) p.altitude = text ? kGround : atoi(value);
    else if (!strcmp(key, "gs")) { const float knots = atof(value); p.knots = knots < 0 ? 0 : knots > 2000 ? 2000 : (uint16_t)(knots + 0.5f); }
    else if (!strcmp(key, "track")) { s.track = atof(value); s.haveTrack = true; }
    else if (!strcmp(key, "seen_pos")) s.seen = atof(value);
    else if (!strcmp(key, "hex")) strlcpy(p.hex, value, sizeof(p.hex));
    else if (!strcmp(key, "t")) strlcpy(p.type, value, sizeof(p.type));
    else if (!strcmp(key, "flight")) {
      strlcpy(p.flight, value, sizeof(p.flight));
      for (int k = strlen(p.flight); k > 0 && p.flight[k - 1] == ' '; k--) p.flight[k - 1] = 0;   // the callsign is padded with spaces
    }
  }
};

bool due(unsigned long at) { return (long)(millis() - at) >= 0; }

float rounded(float degrees) {
  const float r = roundf(degrees * 10) / 10;
  return r == 0 ? 0 : r;   // no "-0.0"
}

}  // namespace

void Ticker::begin() {
  if (_started) return;
  _started = true;
  resume();
}

void Ticker::resume() {
  if (!_started || _task.load() || feedsHalted()) return;
  if (createFeedTask(task, "radar", kStackBytes, this, 1, &_task, 0) != pdPASS) _task = nullptr;
}

void Ticker::snapshot(Snapshot &out) {
  std::lock_guard<std::mutex> guard(_lock);
  out = _data;
}

bool Ticker::refresh() {
  const Settings &settings = *Settings::getInstance();
  const double lat0 = settings.latitude, lon0 = settings.longitude;
  if (lat0 == 0 && lon0 == 0) return false;   // no position yet
  const float limitKm = constrain((int)settings.radar.maxKm, kRangeLowKm, kRangeHighKm) + kMarginKm;   // the scope zooms by itself: read the widest range it can reach
  const int radiusNm = (int)ceilf((limitKm + kRoundingKm) / kKmPerDegree * 60.0f);   // nautical miles: 1 minute of latitude
  char url[96];
  snprintf(url, sizeof(url), "https://opendata.adsb.fi/api/v3/lat/%.1f/lon/%.1f/dist/%d", rounded((float)lat0), rounded((float)lon0), radiusNm);

  std::unique_ptr<Scan> scan(new Scan);
  std::unique_ptr<Snapshot> found(new Snapshot);
  scan->out = found.get();
  scan->lat0 = lat0; scan->lon0 = lon0;
  scan->kmPerDegLon = kKmPerDegree * cosf((float)lat0 * (float)M_PI / 180.0f);
  scan->limitKm = limitKm;

  bool ok;
  {
    std::lock_guard<std::mutex> download(networkBudget());
    if (firmwareUpdating) return false;
    std::unique_ptr<WiFiClientSecure> client(new (std::nothrow) WiFiClientSecure);
    std::unique_ptr<HTTPClient> http(new (std::nothrow) HTTPClient);
    if (!client || !http) return false;
    client->setInsecure();   // public aircraft data; the request holds a rounded position only
    http->setReuse(false);   // Connection: close
    const char *keys[] = {"Transfer-Encoding"};
    http->collectHeaders(keys, 1);
    http->setTimeout(10000);
    http->setUserAgent("Ultimatrix");
    if (!http->begin(*client, url)) return false;
    const int code = http->GET();
    if (code != HTTP_CODE_OK) {
      consoleLog("[RADAR] HTTP %d\n", code);
      http->end();
      return false;
    }
    YieldingReader reader(http->getStream(), 10000);
    Body body{reader, http->header("Transfer-Encoding").indexOf("chunked") >= 0};
    ok = JsonScan::read([](void *r) { return ((Body *)r)->read(); }, &body, Scan::leaf, scan.get());
    http->end();
    if (!ok) consoleLog("[RADAR] %s after %u bytes\n", reader.dry ? "the connection stopped sending" : "not valid JSON", (unsigned)reader.count);
  }
  if (!ok) return false;
  scan->finish();
  found->fetchedAt = millis();
  std::lock_guard<std::mutex> guard(_lock);
  _data = *found;
  _data.version = ++_version;
  return true;
}

void Ticker::task(void *self) {
  waitForFeedRegistration();
  Ticker *ticker = static_cast<Ticker *>(self);
  unsigned long at = 0;   // millis() of the next read
  for (;;) {
    if (feedsHalted()) {  // an update has the network and the heap to itself; resume() starts the task again
      ticker->_task = nullptr;
      stopFeedTask();
    }
    if (due(at)) {
      if (WiFi.status() != WL_CONNECTED) at = millis() + 2000;
      else if (heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < kMinFreeBlock) {
        memoryAllocationFailures.fetch_add(1, std::memory_order_relaxed);  // tells main's guard to shed telnet and mDNS
        consoleLog("[RADAR] heap too low, skipping a refresh\n");
        at = millis() + kRetryMs;
      } else {
        const unsigned long started = millis();
        try {
          const bool ok = ticker->refresh();
          ticker->_ok = ok;
          at = started + (ok ? kPollMs : kRetryMs);
        } catch (const std::exception &e) {  // std::bad_alloc: keep the last data
          consoleLog("[RADAR] out of memory in a refresh (%s)\n", e.what());
          at = millis() + kRetryMs;
        }
      }
    }
    for (int i = 0; i < 4 && !feedsHalted(); i++) vTaskDelay(pdMS_TO_TICKS(250));  // in slices, so an update is seen within a second
  }
}

}  // namespace radar
