// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once
#include <Arduino.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <mqtt_client.h>
#include <freertos/task.h>
#include "Notice.h"
#include "Settings.h"
#include "MqttPixels.h"

// Optional link to Home Assistant over MQTT, off until it is switched on. Home Assistant finds the clock by its
// discovery messages: the standard settings (brightness, night mode, display, time, light sensor, updates), a
// notification, restart and update buttons, an update entity for installing new firmware, diagnostic sensors, and a screen camera.
// The MQTT tasks handle the broker link. poll() applies incoming commands and reads settings on the clock task.
class Mqtt {
public:
  struct Config {
    bool enabled = false;
    bool screenCamera = false;  // the changed-screen camera snapshot; off by default because preparing it can cost animation smoothness
    char host[64] = "";
    uint16_t port = 1883;
    char user[33] = "";
    char pass[65] = "";
  };
  struct UpdateInfo { char installed[32], latest[32]; bool busy; int percent; };  // percent < 0: not known
  struct CpuInfo { int load = -1, display = -1; };  // percentages; -1 until a sampling interval is available
  struct LightAverages { float two = -1, five = -1, ten = -1; };  // ADC counts
  // What the clock does for Home Assistant, supplied by main.cpp (it owns the display, the time and the updater)
  struct Hooks {
    void (*changed)(const Settings &previous);  // settings were changed from outside the settings page: apply the follow-ups
    void (*restart)();
    void (*checkUpdate)();
    void (*installUpdate)();
    void (*updateInfo)(UpdateInfo &out);
    bool (*screenRow)(int16_t y, uint8_t *rgb);  // optional RGB888 readback, called between frames
    void (*cpuUsage)(CpuInfo &out);  // average task load across both cores, display refill separately
    int (*lightLevel)();  // the rounded light sensor reading, or -1 while the sensor is not read
    LightAverages (*lightAverages)();
    void (*switchFace)(const char *mode);  // installs another face's signed image (a mode name such as "football")
  };
  static Mqtt &instance();
  static bool validHost(const char *host);
  void begin(const char *version, const Hooks &hooks);  // loads the saved setup
  const Config &config() const { return _cfg; }
  bool save(const Config &next);  // stores it and reconnects; the clock task only
  // Call every frame to request changes to the link, apply commands and stage publications.
  void poll(uint32_t now, bool online);
  void gatewayPing(int ms) { _gatewayPing = ms; _gatewayPingDue = true; }  // -1 when no current reply
  void setBusy(bool busy) { _busy = busy; }   // a game is being played: the link and the commands stay up, the state and camera messages wait
  void status(char *out, size_t size) const;  // for the settings page
  bool drawPixels(MatrixPanel_I2S_DMA &display) { return _pixels.draw(display); }
  bool pixelsActive() const { return _pixels.active(); }
  void afterFrame(const char *mode, uint32_t now);  // record the latest visible display mode
  bool connected() const;
private:
  struct Command { uint8_t entity; char value[48]; };
  static constexpr uint8_t kQueue = 8;
  Mqtt() = default;
  enum class Error : uint8_t { None, Memory, Start, Credentials, Refused, Transport };
  struct Publication {
    char topic[96] = "";
    std::unique_ptr<char[]> payload;
    size_t size = 0;
    uint32_t session = 0;
    bool retain = false;
  };
  bool requestLink(bool wanted, uint32_t now);
  static void wireTask(void *self);
  void runLink();
  void start(const Config &config);
  void stop();
  void discardIncoming();
  bool canPublish() const;
  void handle(int32_t id, esp_mqtt_event_handle_t event);
  static void onEvent(void *self, esp_event_base_t, int32_t id, void *data);
  void applyCommands(uint32_t now);
  void applyCommand(const Command &command, Settings &s);
  void publishNext(uint32_t now);
  void publishState(uint32_t now);
  void publishScreen(uint32_t now);
  bool publish(const char *topic, const char *payload, bool retain);
  bool publish(const char *topic, std::unique_ptr<char[]> payload, size_t size, bool retain);
  MqttPixels _pixels;
  char _displayMode[16] = "boot";
  bool _displayDue = true;
  Config _cfg;
  Hooks _hooks = {};
  char _discoveryName[49] = "", _pixelReport[96] = "";
  char _id[8] = "", _base[24] = "", _version[32] = "";
  // Only the link task owns the client. The clock task tries the mailbox lock once and never waits on MQTT.
  std::mutex _wireLock;
  TaskHandle_t _wireTask = nullptr;
  Config _wantedConfig;
  Publication _outgoing;
  bool _linkWanted = false;
  std::atomic<uint32_t> _request{0}, _activeRequest{0}, _session{0};
  uint32_t _renderSession = 0, _taskRetryAt = 0;
  esp_mqtt_client_handle_t _client = nullptr;
  std::atomic<Error> _error{Error::None};
  std::atomic<bool> _connected{false}, _disconnected{false}, _txBusy{false};
  uint8_t _step = 0;  // next discovery publication, owned by the clock task
  std::mutex _lock;
  Command _queue[kQueue];  // commands waiting for poll()
  uint8_t _queued = 0;
  // Notifications with a picture are bigger than one command: assembled here, handled by applyCommands()
  std::unique_ptr<char[]> _bigIncoming, _bigPending;
  std::shared_ptr<notice::Image> _bigImage, _bigImagePending;  // reserved with the buffer, so decoding cannot run out of memory
  size_t _bigSize = 0, _bigGot = 0;
  std::atomic<bool> _busy{false};
  std::atomic<uint32_t> _holdNoticeUntil{0};  // feeds stay parked until then after a picture was refused for memory
  void receiveBigNotice(esp_mqtt_event_handle_t event, bool first);
  bool _hasNotice = false;
  char _noticeText[notice::kPayloadMax] = "";
  int _gatewayPing = -1;
  bool _gatewayPingDue = true;
  bool _restart = false, _stateDue = true, _updateDue = true;
  uint32_t _screenAt = 0, _screenSignature = 0, _snapHash = 0;
  std::unique_ptr<uint8_t[]> _snap;  // the screen as RGB332 indices while a snapshot is cut into three passes
  size_t _snapPng = 0;
  uint8_t _snapPhase = 0;
  int8_t _snapRow = 0;
  std::atomic<bool> _screenSent{false};
  int _canvasWanted = -1;
  uint32_t _canvasUntil = 0, _canvasAt = 0, _canvasHash = 0;
  uint32_t _saveAt = 0, _stateAt = 0, _updateAt = 0, _stateSignature = 0, _updateSignature = 0;
};
