// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once
#include <Arduino.h>

namespace loopstall {
enum class Stage : uint8_t { Idle, Background, Http, Network, Mqtt, Render, Loop };
enum class Station : uint8_t { Unknown, GotIp, LostIp, Disconnected };
}

#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include <Preferences.h>
#include <atomic>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs.h>
#include "NetworkBudget.h"

namespace loopstall {
constexpr uint32_t kStageMask = 7;
constexpr uint32_t kPassStep = 1u << 8;
constexpr uint32_t kPollMs = 1000;
constexpr uint32_t kStallMs = 8000;
constexpr uint32_t kWriteIntervalMs = 60000;
constexpr uint16_t kVersion = 1;

struct Report {
  uint32_t uptimeMs;
  uint32_t elapsedMs;
  uint16_t version;
  Stage stage;
  Station station;
  uint16_t disconnectReason;
  uint16_t reserved;
};

inline std::atomic<uint32_t> marker{0};  // Loop pass, transition count and stage in one snapshot. Zero pauses monitoring.
inline std::atomic<uint32_t> stationEvent{0};
inline uint32_t pass = 0;  // Written by the clock task only.
inline uint8_t transition = 0;
inline bool monitoring = false;
inline portMUX_TYPE reportLock = portMUX_INITIALIZER_UNLOCKED;
inline Report savedReport{};

inline void wifiEvent(Station event, uint16_t reason = 0) {
  stationEvent.store((uint32_t(event) << 16) | reason, std::memory_order_relaxed);
}

inline void load() {
  Preferences prefs;
  Report report{};
  if (prefs.begin("ultimatrix", true) && prefs.isKey("loopStall") &&
      prefs.getBytes("loopStall", &report, sizeof(report)) == sizeof(report) &&
      report.version == kVersion && report.stage > Stage::Idle && report.stage <= Stage::Loop &&
      report.station <= Station::Disconnected && report.elapsedMs >= kStallMs)
    savedReport = report;
}

inline void save(const Report &report, uint32_t observed) {
  nvs_stats_t stats{};
  // Keep the 126-entry spare page and room for the blob; diagnostics are optional when NVS is crowded.
  if (nvs_get_stats(nullptr, &stats) != ESP_OK || stats.free_entries < 126 + 4) return;
  Preferences prefs;
  if (!prefs.begin("ultimatrix", false) || firmwareUpdating.load() || marker.load() != observed ||
      prefs.putBytes("loopStall", &report, sizeof(report)) != sizeof(report)) return;
  portENTER_CRITICAL(&reportLock);
  savedReport = report;
  portEXIT_CRITICAL(&reportLock);
}

inline void monitor(void *) {
  uint32_t observed = 0, observedAt = 0, lastAttemptAt = 0;
  bool attempted = false, recordedPass = false;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(kPollMs));
    const uint32_t reading = firmwareUpdating.load() ? 0 : marker.load();
    const uint32_t now = millis();
    if (reading != observed) {
      if ((reading & ~(kPassStep - 1)) != (observed & ~(kPassStep - 1))) recordedPass = false;
      observed = reading;
      observedAt = now;
      continue;
    }
    const uint32_t elapsed = now - observedAt;
    if (!reading || recordedPass || elapsed < kStallMs || (attempted && now - lastAttemptAt < kWriteIntervalMs)) continue;
    recordedPass = attempted = true;
    lastAttemptAt = now;
    const uint32_t station = stationEvent.load(std::memory_order_relaxed);
    const Report report{now, elapsed, kVersion, Stage(reading & kStageMask), Station(station >> 16), uint16_t(station), 0};
    save(report, reading);
  }
}

inline void pause() { marker.store(0); }

inline void enter(Stage stage) {
  if (!marker.load(std::memory_order_relaxed)) return;
  transition += kStageMask + 1;
  marker.store(pass | transition | uint32_t(stage), std::memory_order_relaxed);
}

inline void beginPass(bool eligible) {
  if (!eligible) { pause(); return; }
  static const bool started = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >= 16 * 1024 &&
      xTaskCreate(monitor, "loop-stall", 4096, nullptr, 1, nullptr) == pdPASS;
  monitoring = started;
  if (!started) return;
  pass += kPassStep;
  transition = 0;
  marker.store(pass | uint32_t(Stage::Background), std::memory_order_relaxed);
}

inline const char *stageName(Stage stage) {
  switch (stage) {
    case Stage::Background: return "background";
    case Stage::Http: return "http";
    case Stage::Network: return "network";
    case Stage::Mqtt: return "mqtt";
    case Stage::Render: return "render";
    case Stage::Loop: return "loop";
    default: return "unknown";
  }
}

inline const char *stationName(Station station) {
  switch (station) {
    case Station::GotIp: return "got_ip";
    case Station::LostIp: return "lost_ip";
    case Station::Disconnected: return "disconnected";
    default: return "unknown";
  }
}

inline void appendStatus(String &json) {
  portENTER_CRITICAL(&reportLock);
  const Report report = savedReport;
  portEXIT_CRITICAL(&reportLock);
  json += ",\"loopStall\":{\"monitoring\":";
  json += monitoring ? "true" : "false";
  json += ",\"last\":";
  if (report.version == kVersion) {
    json += String("{\"stage\":\"") + stageName(report.stage) + "\",\"elapsedMs\":" + report.elapsedMs +
            ",\"uptimeMs\":" + report.uptimeMs + ",\"stationEvent\":\"" + stationName(report.station) + "\"";
    if (report.station == Station::Disconnected) json += ",\"disconnectReason\":" + String(report.disconnectReason);
    json += '}';
  } else json += "null";
  json += '}';
}
}  // namespace loopstall
#else
namespace loopstall {
inline void wifiEvent(Station, uint16_t = 0) {}
inline void load() {}
inline void pause() {}
inline void enter(Stage) {}
inline void beginPass(bool) {}
inline void appendStatus(String &) {}
}  // namespace loopstall
#endif
