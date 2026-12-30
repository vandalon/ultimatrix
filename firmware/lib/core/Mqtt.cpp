// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#include "Mqtt.h"
#include <cmath>
#include "Console.h"
#include "ScreenPng.h"
#include "PanelLayout.h"
#include "NetworkBudget.h"
#include <Preferences.h>
#include <WiFi.h>
#include <cJSON.h>
#include <mbedtls/base64.h>
#include <esp_mac.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <stdarg.h>
#include <memory>
#include <new>
#include "TimeService.h"
#ifdef UM_WLED_OVERLAY
#include <Wled.h>
#endif

namespace {
constexpr const char *kDiscovery = "homeassistant";
constexpr uint32_t kSaveDelayMs = 30000;   // commands from automations change settings often: store them once they settle
constexpr uint32_t kStateEveryMs = 60000;
constexpr uint32_t kLightEveryMs = 10000;  // the diagnostics move all the time, so state goes out at most this often
constexpr size_t kPayload = 1024;
constexpr uint32_t kReconnectMs = 15000;
constexpr uint32_t kLinkStack = 4096, kConnectWindowMs = 30000;
#if defined(CONFIG_MQTT_USE_CORE_0)
constexpr BaseType_t kLinkCore = 0;
#elif defined(CONFIG_MQTT_USE_CORE_1)
constexpr BaseType_t kLinkCore = 1;
#else
constexpr BaseType_t kLinkCore = tskNO_AFFINITY;
#endif
constexpr UBaseType_t kLinkPriority = 1, kMqttPriority = 2;

struct Color { const char *name; uint16_t rgb; };
constexpr Color kColors[] = {{"white", 0xFFFF}, {"red", 0xF800}, {"green", 0x07E0}, {"blue", 0x041F}, {"yellow", 0xFFE0},
                             {"orange", 0xFD20}, {"purple", 0xA01F}, {"cyan", 0x07FF}};

uint16_t parseColor(const char *text) {
  if (text[0] == '#' && strlen(text) == 7) {
    char *end = nullptr;
    unsigned long rgb = strtoul(text + 1, &end, 16);
    if (*end == 0) return ((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x001F);
  }
  for (const Color &c : kColors) if (strcasecmp(text, c.name) == 0) return c.rgb;
  return 0xFFFF;
}

// "ON"/"OFF" from Home Assistant: 1, 0, or -1 for anything else
int8_t onOff(const char *text) {
  if (strcasecmp(text, "ON") == 0) return 1;
  if (strcasecmp(text, "OFF") == 0) return 0;
  return -1;
}

// The entities Home Assistant gets. A key is the topic part (<base>/<key>/set) and the name of its value in the state message.
enum EntityId : uint8_t {
  E_BRIGHTNESS, E_AUTO_BRIGHTNESS, E_NIGHT_CLOCK, E_NOTIFY, E_MIN_BRIGHTNESS, E_NIGHT_MODE, E_NIGHT_SUN, E_NIGHT_START, E_NIGHT_END,
  E_ROTATION, E_TIME_24H, E_AUTO_TIMEZONE, E_TIMEZONE, E_NTP_SERVER, E_LDR_DARK, E_LDR_LIGHT, E_SWAP, E_AUTO_UPDATE, E_TELNET,
  E_RESTART, E_CHECK_UPDATE, E_UPDATE, E_LIGHT, E_LIGHT_2S, E_LIGHT_5S, E_LIGHT_10S, E_WIFI, E_MEMORY, E_SCREEN,
  E_CPU, E_DISPLAY_CPU, E_FACE, E_DISPLAY,
#ifdef UM_WLED_OVERLAY
  E_CANVAS,
#endif
  E_GATEWAY_PING, E_COUNT
};
enum Flag : uint8_t { STATE = 1, COMMAND = 2, CONFIG = 4, DIAGNOSTIC = 8, CUSTOM = 16 };  // CUSTOM: its extra part brings its own state topic
struct Entity { const char *component, *key, *name; uint8_t flags; const char *extra; };
#if defined(CONFIG_IDF_TARGET_ESP32S3)
constexpr const char *kRotationOptions = layout::height == 32 ? "\"options\":[\"0\",\"180\",\"auto\"]" : "\"options\":[\"0\",\"90\",\"180\",\"270\",\"auto\"]";  // 64x32: no quarter turns
static const char *rotationText(uint8_t r) { static const char *const t[] = {"0", "90", "180", "270", "auto"}; return t[r < 5 ? r : 0]; }
#else
constexpr const char *kRotationOptions = layout::height == 32 ? "\"options\":[\"0\",\"180\"]" : "\"options\":[\"0\",\"90\",\"180\",\"270\"]";
#endif
constexpr const char *kSlider = "\"min\":1,\"max\":255,\"step\":1,\"mode\":\"slider\"";
constexpr const char *kClock = "\"min\":5,\"max\":5,\"pattern\":\"^([01][0-9]|2[0-3]):[0-5][0-9]$\"";
constexpr const char *kLightAverage = "\"stat_cla\":\"measurement\",\"icon\":\"mdi:brightness-5\",\"unit_of_meas\":\"counts\",\"suggested_display_precision\":2";
const Entity kEntities[E_COUNT] = {
    {"number", "brightness", "Brightness", STATE | COMMAND, kSlider},
    {"switch", "auto_brightness", "Auto brightness", STATE | COMMAND, ""},
    {"switch", "night_clock", "Night clock", STATE | COMMAND, ""},
    {"notify", "notify", "Notification", COMMAND, ""},
    {"number", "min_brightness", "Minimum brightness", STATE | COMMAND | CONFIG, kSlider},
    {"switch", "night_mode", "Night mode", STATE | COMMAND | CONFIG, ""},
    {"switch", "night_sun", "Night from sunset to sunrise", STATE | COMMAND | CONFIG, ""},
    {"text", "night_start", "Night starts", STATE | COMMAND | CONFIG, kClock},
    {"text", "night_end", "Night ends", STATE | COMMAND | CONFIG, kClock},
    {"select", "rotation", "Display orientation", STATE | COMMAND | CONFIG, kRotationOptions},
    {"switch", "time_24h", "24-hour clock", STATE | COMMAND | CONFIG, ""},
    {"switch", "auto_timezone", "Automatic time zone", STATE | COMMAND | CONFIG, ""},
    {"text", "timezone", "Time zone", STATE | COMMAND | CONFIG, "\"min\":1,\"max\":47"},
    {"text", "ntp_server", "Time server", STATE | COMMAND | CONFIG, "\"min\":1,\"max\":47"},
    {"number", "ldr_dark", "Light sensor: dark level", STATE | COMMAND | CONFIG, "\"min\":0,\"max\":4094,\"step\":1,\"mode\":\"box\""},
    {"number", "ldr_light", "Light sensor: bright level", STATE | COMMAND | CONFIG, "\"min\":1,\"max\":4095,\"step\":1,\"mode\":\"box\""},
    {"switch", "swap_blue_green", "Swap blue and green (restarts)", STATE | COMMAND | CONFIG, ""},
    {"switch", "auto_update", "Automatic updates", STATE | COMMAND | CONFIG, ""},
    {"switch", "telnet", "Remote console", STATE | COMMAND | CONFIG, ""},
    {"button", "restart", "Restart", COMMAND | CONFIG, "\"dev_cla\":\"restart\""},
    {"button", "check_update", "Check for updates", COMMAND | CONFIG, ""},
    {"update", "update", "Firmware", COMMAND | CUSTOM, "\"stat_t\":\"~/update\",\"payload_install\":\"INSTALL\",\"dev_cla\":\"firmware\""},
    {"sensor", "light_level", "Light level", STATE, "\"stat_cla\":\"measurement\",\"icon\":\"mdi:brightness-5\",\"unit_of_meas\":\"counts\",\"suggested_display_precision\":0"},
    {"sensor", "light_level_2s", "Light level (2 s average)", STATE, kLightAverage},
    {"sensor", "light_level_5s", "Light level (5 s average)", STATE, kLightAverage},
    {"sensor", "light_level_10s", "Light level (10 s average)", STATE, kLightAverage},
    {"sensor", "wifi_signal", "Wi-Fi signal", STATE | DIAGNOSTIC, "\"dev_cla\":\"signal_strength\",\"unit_of_meas\":\"dBm\",\"stat_cla\":\"measurement\""},
    {"sensor", "free_memory", "Free memory", STATE | DIAGNOSTIC, "\"unit_of_meas\":\"kB\",\"stat_cla\":\"measurement\""},
    // The empty encoding (binary picture) also makes Home Assistant read the status as bytes, which never equal the text "online":
    // the template turns them into text again, or the camera stays unavailable
    {"camera", "screen", "Screen", CUSTOM, "\"topic\":\"~/screen\",\"encoding\":\"\",\"avty_tpl\":\"{{'online' if 'online' in value|string else 'offline'}}\""},
    {"sensor", "cpu_usage", "CPU usage", STATE | DIAGNOSTIC, "\"unit_of_meas\":\"%\",\"stat_cla\":\"measurement\",\"icon\":\"mdi:chip\""},
    {"sensor", "display_cpu", "Display refill CPU", STATE | DIAGNOSTIC, "\"unit_of_meas\":\"%\",\"stat_cla\":\"measurement\",\"icon\":\"mdi:led-on\""},
    {"select", "face", "Face", STATE | COMMAND | CONFIG, "\"options\":[\"Home\",\"Football\",\"F1\",\"MotoGP\",\"Tetris\",\"Words\",\"Mario\",\"Luigi\",\"Pac-Man\",\"Invaders\",\"Pong\",\"Binary\",\"Beat Time\",\"NBA\",\"MLB\",\"NFL\",\"Radar\"],\"icon\":\"mdi:swap-horizontal\""},
    {"sensor", "display", "Display", CUSTOM, "\"stat_t\":\"~/display\",\"icon\":\"mdi:led-on\""},
#ifdef UM_WLED_OVERLAY
    {"select", "canvas", "Saved picture", COMMAND | CUSTOM, "\"stat_t\":\"~/canvas\",\"icon\":\"mdi:image\""},
#endif
    {"sensor", "gateway_ping", "Gateway ping", CUSTOM | DIAGNOSTIC, "\"stat_t\":\"~/gateway_ping\",\"unit_of_meas\":\"ms\",\"stat_cla\":\"measurement\",\"expire_after\":75,\"icon\":\"mdi:lan-connect\""},
};

// Appends formatted text to a buffer, stopping quietly when it is full
struct Out {
  char *buf;
  size_t size, len = 0;
  void add(const char *format, ...) __attribute__((format(printf, 2, 3))) {
    if (len >= size) return;
    va_list args;
    va_start(args, format);
    int n = vsnprintf(buf + len, size - len, format, args);
    va_end(args);
    if (n > 0) len = min(len + (size_t)n, size - 1);
  }
};

uint32_t mix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }
uint32_t mixText(uint32_t h, const char *s) {
  for (; *s; s++) h = mix(h, (uint8_t)*s);
  return mix(h, 0xFF);
}
// A fingerprint of everything Home Assistant shows from the settings: a change is published at once
uint32_t signature(const Settings &s) {
  uint32_t h = 2166136261u;
  const uint32_t numbers[] = {s.brightness, s.autoBrightness, s.nightClock, s.minimumBrightness, s.nightEnabled, s.nightSun, s.nightStart,
                              s.nightEnd, s.rotation, s.use24h, s.manualTimezone, s.ldrPin, s.ldrDark, s.ldrLight, s.ldrAverageSeconds, s.swapBlueGreen, s.autoUpdate, s.telnet};
  for (uint32_t n : numbers) h = mix(h, n);
  h = mixText(h, s.timezone.c_str());
  return mixText(h, s.ntpServer.c_str());
}

bool clockMinutes(const char *text, uint16_t &minutes) {
  if (strlen(text) != 5 || text[2] != ':' || !isdigit((unsigned char)text[0]) || !isdigit((unsigned char)text[1]) ||
      !isdigit((unsigned char)text[3]) || !isdigit((unsigned char)text[4])) return false;
  const int hour = (text[0] - '0') * 10 + text[1] - '0', minute = (text[3] - '0') * 10 + text[4] - '0';
  if (hour > 23 || minute > 59) return false;
  minutes = hour * 60 + minute;
  return true;
}
}

// On the heap: the faces have little static RAM to spare
Mqtt &Mqtt::instance() { static Mqtt *value = new Mqtt; return *value; }

bool Mqtt::validHost(const char *host) {
  size_t n = strlen(host);
  if (n == 0 || n >= sizeof(Config::host)) return false;
  for (size_t i = 0; i < n; i++) {
    char c = host[i];
    if (!(isalnum((unsigned char)c) || c == '.' || c == '-' || c == '_')) return false;
  }
  return true;
}

void Mqtt::begin(const char *version, const Hooks &hooks) {
  _hooks = hooks;
  strlcpy(_version, version, sizeof(_version));
  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(_id, sizeof(_id), "%02x%02x%02x", mac[3], mac[4], mac[5]);
  snprintf(_base, sizeof(_base), "ultimatrix/%s", _id);
  Preferences p;
  if (!p.begin("ultimatrix", true)) return;
  _cfg.enabled = p.getBool("mqOn", false);
  _cfg.screenCamera = p.getBool("mqCam", false);
  p.getString("mqHost", _cfg.host, sizeof(_cfg.host));
  _cfg.port = p.getUShort("mqPort", 1883);
  p.getString("mqUser", _cfg.user, sizeof(_cfg.user));
  p.getString("mqPass", _cfg.pass, sizeof(_cfg.pass));
  p.end();
  if (!validHost(_cfg.host)) _cfg.host[0] = 0;
  if (_cfg.port == 0) _cfg.port = 1883;
}

bool Mqtt::save(const Config &next) {
  Preferences p;
  if (!p.begin("ultimatrix", false)) return false;
  bool ok = p.putBool("mqOn", next.enabled) && p.putUShort("mqPort", next.port);  // an empty string stores 0 bytes, so only these count
  p.putBool("mqCam", next.screenCamera);
  p.putString("mqHost", next.host);
  p.putString("mqUser", next.user);
  p.putString("mqPass", next.pass);
  p.end();
  if (!ok) return false;
  _cfg = next;
  _taskRetryAt = 0;
  _restart = true;
  _error = Error::None;
  return true;
}

bool Mqtt::connected() const {
  return _linkWanted && !_restart && _activeRequest.load() == _request.load() && _connected.load();
}

void Mqtt::status(char *out, size_t size) const {
  if (!_cfg.enabled) { snprintf(out, size, "Off."); return; }
  if (!_cfg.host[0]) { snprintf(out, size, "Enter the broker address."); return; }
  if (connected()) { snprintf(out, size, "Connected to %s.", _cfg.host); return; }
  if (!_restart && _activeRequest.load() == _request.load()) {
    const char *error = nullptr;
    switch (_error.load()) {
      case Error::Memory: error = "Not enough memory to connect."; break;
      case Error::Start: error = "Could not start the MQTT client."; break;
      case Error::Credentials: error = "The broker refused the username or password."; break;
      case Error::Refused: error = "The broker refused the connection."; break;
      case Error::Transport: error = "Cannot reach the broker. Check the address and port."; break;
      case Error::None: break;
    }
    if (error) { snprintf(out, size, "%s", error); return; }
  }
  snprintf(out, size, "Connecting to %s…", _cfg.host);
}

void Mqtt::onEvent(void *self, esp_event_base_t, int32_t id, void *data) {
  static_cast<Mqtt *>(self)->handle(id, static_cast<esp_mqtt_event_handle_t>(data));
}

// ESP-MQTT holds its API lock during callbacks. A failed write can also call this from the link task.
void Mqtt::handle(int32_t id, esp_mqtt_event_handle_t event) {
  switch (id) {
    case MQTT_EVENT_CONNECTED: {
      if (_activeRequest.load() != _request.load()) break;
      char filter[40];
      snprintf(filter, sizeof(filter), "%s/+/set", _base);
      if (esp_mqtt_client_subscribe_single(event->client, filter, 0) < 0) {
        _error = Error::Start;
        _disconnected = true;
        break;
      }
      _error = Error::None;
      _screenSent = false;
      _session.fetch_add(1);
      _connected = true;
      break;
    }
    case MQTT_EVENT_DISCONNECTED:
      _connected = false;
      _disconnected = true;
      break;
    case MQTT_EVENT_ERROR:
      if (event->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
        const int code = event->error_handle->connect_return_code;
        _error = code == MQTT_CONNECTION_REFUSE_BAD_USERNAME || code == MQTT_CONNECTION_REFUSE_NOT_AUTHORIZED
                     ? Error::Credentials : Error::Refused;
      } else if (event->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
        _error = Error::Transport;
      }
      break;
    case MQTT_EVENT_DATA: {
      if (!_connected.load() || _activeRequest.load() != _request.load()) break;
      if (event->current_data_offset != 0) {
        if (_bigIncoming) receiveBigNotice(event, false); else _pixels.receive(event, false);
        break;
      }
      if (!event->topic) break;
      char pixelTopic[48]; snprintf(pixelTopic, sizeof(pixelTopic), "%s/pixels/set", _base);
      if (event->topic_len == (int)strlen(pixelTopic) && !memcmp(event->topic, pixelTopic, event->topic_len)) {
        _pixels.receive(event, true); break;
      }
      _pixels.cancelReceive();
      {
        std::lock_guard<std::mutex> guard(_lock);
        _bigIncoming.reset();
        _bigImage.reset();
      }
      char noticeTopic[48]; snprintf(noticeTopic, sizeof(noticeTopic), "%s/notify/set", _base);
      if (event->topic_len == (int)strlen(noticeTopic) && !memcmp(event->topic, noticeTopic, event->topic_len) &&
          event->total_data_len >= (int)sizeof(_noticeText)) {
        receiveBigNotice(event, true); break;
      }
      if (event->data_len != event->total_data_len) break;  // small settings commands must fit in one piece
      const size_t baseLen = strlen(_base);
      if (event->topic_len <= (int)baseLen + 1 || strncmp(event->topic, _base, baseLen) != 0 || event->topic[baseLen] != '/') break;
      const char *key = event->topic + baseLen + 1;
      const int keyLen = event->topic_len - (int)baseLen - 1;
      if (keyLen < 5 || strncmp(key + keyLen - 4, "/set", 4) != 0) break;
      const int nameLen = keyLen - 4;
      if (nameLen == 6 && strncmp(key, "screen", 6) == 0) {
        _screenSent = false;  // a viewer requests the current frame, even if unchanged
        break;
      }
      int entity = -1;
      for (int i = 0; i < E_COUNT; i++)
        if ((kEntities[i].flags & COMMAND) && (int)strlen(kEntities[i].key) == nameLen && strncmp(kEntities[i].key, key, nameLen) == 0) { entity = i; break; }
      if (entity < 0) break;
      // A retained message is replayed at every reconnect: never let it restart, update or switch the clock
      if (event->retain && (entity == E_RESTART || entity == E_CHECK_UPDATE || entity == E_UPDATE || entity == E_FACE)) break;
      char value[sizeof(_noticeText)];
      if (entity == E_NOTIFY && event->data_len >= (int)sizeof(value)) break;  // never treat truncated JSON as a text notice
      const int n = min(event->data_len, (int)sizeof(value) - 1);
      memcpy(value, event->data, n);
      value[n] = 0;
      std::lock_guard<std::mutex> guard(_lock);
      if (entity == E_NOTIFY) { strlcpy(_noticeText, value, sizeof(_noticeText)); _hasNotice = true; }
      else if (_queued < kQueue && strlen(value) < sizeof(_queue[0].value)) {  // a longer value would be cut short and still applied (a wrong host name)
        _queue[_queued].entity = entity;
        strlcpy(_queue[_queued].value, value, sizeof(_queue[_queued].value));
        _queued++;
      }
      break;
    }
    default: break;
  }
}

bool Mqtt::requestLink(bool wanted, uint32_t now) {
  if (_linkWanted && !wanted) _restart = true;  // remember a Wi-Fi loss even if the mailbox is busy
  if (wanted == _linkWanted && !_restart) return true;
  if (wanted && _taskRetryAt && (int32_t)(now - _taskRetryAt) < 0) return false;
  std::unique_lock<std::mutex> guard(_wireLock, std::try_to_lock);
  if (!guard.owns_lock()) return false;
  if (wanted && !_wireTask &&
      xTaskCreatePinnedToCore(wireTask, "mqttLink", kLinkStack, this, kLinkPriority, &_wireTask, kLinkCore) != pdPASS) {
    _error = Error::Memory;
    _taskRetryAt = (now + kReconnectMs) | 1;
    _restart = false;
    return false;
  }
  _wantedConfig = wanted ? _cfg : Config{};
  _linkWanted = wanted;
  _request.fetch_add(1);
  _error = Error::None;
  _restart = false;
  _taskRetryAt = 0;
  if (_wireTask) xTaskNotifyGive(_wireTask);
  return true;
}

void Mqtt::wireTask(void *self) {
  static_cast<Mqtt *>(self)->runLink();
  vTaskDelete(nullptr);
}

void Mqtt::runLink() {
  Config config;
  uint32_t request = _activeRequest.load(), retryAt = 0, connectBy = 0;
  for (;;) {
    Publication message;
    bool changed = false;
    {
      std::lock_guard<std::mutex> guard(_wireLock);
      const uint32_t desired = _request.load();
      if (desired != request) {
        config = _wantedConfig;
        request = desired;
        changed = true;
      }
      if (!config.enabled && !_client) {
        _outgoing = Publication{};
        _txBusy = false;
        _activeRequest = request;
        _wireTask = nullptr;
        return;
      }
      if (_outgoing.topic[0]) {
        message = std::move(_outgoing);
        _outgoing.topic[0] = 0;
      }
    }
    if (changed) {
      stop();
      _activeRequest = request;
      retryAt = connectBy = 0;
    }
    if (_connected.load()) connectBy = 0;
    const bool lost = _disconnected.exchange(false);
    if (lost || (connectBy && (int32_t)(millis() - connectBy) >= 0)) {
      // The SDK can exit before the first event if setting up the transport runs out of memory.
      if (!lost && _error.load() == Error::None) _error = Error::Transport;
      stop();
      connectBy = 0;
      retryAt = (millis() + kReconnectMs) | 1;
    }
    if (message.topic[0]) {
      if (!changed && _client && _connected.load() && request == _request.load() &&
          message.session == _session.load()) {
        // QoS 0, as before. A synchronous write here leaves no application messages in the SDK outbox.
        if (esp_mqtt_client_publish(_client, message.topic, message.payload ? message.payload.get() : "",
                                    message.size, 0, message.retain) < 0) {
          if (_connected.load()) _error = Error::Transport;
          _disconnected = true;
        }
      }
      message.payload.reset();
      _txBusy = false;
    }
    if (!config.enabled || request != _request.load()) continue;
    if (!_client && (!retryAt || (int32_t)(millis() - retryAt) >= 0)) {
      start(config);
      if (_client) connectBy = (millis() + kConnectWindowMs) | 1;
      else retryAt = (millis() + kReconnectMs) | 1;
    }
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));
  }
}

void Mqtt::start(const Config &config) {
  char status[40], clientId[24];
  snprintf(status, sizeof(status), "%s/status", _base);
  snprintf(clientId, sizeof(clientId), "ultimatrix-%s", _id);
  esp_mqtt_client_config_t cfg = {};
  cfg.broker.address.hostname = config.host;
  cfg.broker.address.port = config.port;
  cfg.broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
  if (config.user[0]) {
    cfg.credentials.username = config.user;
    cfg.credentials.authentication.password = config.pass;
  }
  cfg.credentials.client_id = clientId;
  cfg.session.last_will.topic = status;
  cfg.session.last_will.msg = "offline";
  cfg.session.last_will.retain = true;
  cfg.session.keepalive = 60;
  // The link task starts a fresh client after loss. A write waiting for the old client's API lock
  // cannot spill into a reconnected session.
  cfg.network.disable_auto_reconnect = true;
  cfg.network.timeout_ms = 5000;
  cfg.task.stack_size = 4096;
  // In IDF 5.5.5 the MQTT task sets run before taking the API lock. Run it at a higher
  // priority on a compatible core so it enters before the link task can destroy it.
  cfg.task.priority = kMqttPriority;
  cfg.buffer.size = 1024;
  cfg.buffer.out_size = 1024;
  _client = esp_mqtt_client_init(&cfg);  // copies the strings it is given
  if (!_client) { _error = Error::Memory; return; }
  if (esp_mqtt_client_register_event(_client, MQTT_EVENT_ANY, onEvent, this) != ESP_OK ||
      esp_mqtt_client_start(_client) != ESP_OK) {
    esp_mqtt_client_destroy(_client);
    _client = nullptr;
    _error = Error::Start;
  }
}

void Mqtt::discardIncoming() {
  _pixels.cancelReceive(true);
  std::lock_guard<std::mutex> guard(_lock);
  _queued = 0;
  _hasNotice = false;
  _bigIncoming.reset();
  _bigImage.reset();
  _bigPending.reset();
  _bigImagePending.reset();
  _holdNoticeUntil = 0;
}

void Mqtt::stop() {
  if (!_client) return;
  if (_connected.exchange(false)) {  // a clean goodbye does not trigger the last will, so say it
    char status[40];
    snprintf(status, sizeof(status), "%s/status", _base);
    esp_mqtt_client_publish(_client, status, "offline", 0, 0, 1);
  }
  esp_mqtt_client_destroy(_client);
  _client = nullptr;
  _disconnected = false;
  discardIncoming();
}

bool Mqtt::canPublish() const {
  return connected() && _renderSession == _session.load() && !_txBusy.load() && !_disconnected.load();
}

bool Mqtt::publish(const char *topic, const char *payload, bool retain) {
  if (!canPublish()) return false;
  const size_t size = strlen(payload);
  std::unique_ptr<char[]> copy(size ? new (std::nothrow) char[size + 1] : nullptr);
  if (size && !copy) return false;
  if (size) memcpy(copy.get(), payload, size + 1);
  return publish(topic, std::move(copy), size, retain);
}

bool Mqtt::publish(const char *topic, std::unique_ptr<char[]> payload, size_t size, bool retain) {
  std::unique_lock<std::mutex> guard(_wireLock, std::try_to_lock);
  if (!guard.owns_lock() || !_wireTask || !canPublish()) return false;
  strlcpy(_outgoing.topic, topic, sizeof(_outgoing.topic));
  _outgoing.payload = std::move(payload);
  _outgoing.size = size;
  _outgoing.session = _renderSession;
  _outgoing.retain = retain;
  _txBusy = true;  // stays occupied until the write returns
  xTaskNotifyGive(_wireTask);
  return true;
}

// The Face select: the label Home Assistant shows and the mode name the updater knows
struct FaceChoice { const char *label, *mode; };
constexpr FaceChoice kFaces[] = {{"Home", "home"}, {"Football", "football"}, {"F1", "f1"}, {"MotoGP", "motogp"}, {"Tetris", "tetris"},
                                 {"Words", "word"}, {"Mario", "mario"}, {"Luigi", "luigi"}, {"Pac-Man", "pacman"}, {"Invaders", "invaders"}, {"Pong", "pong"}, {"Binary", "binary"}, {"Beat Time", "beat"}, {"NBA", "nba"}, {"MLB", "mlb"}, {"NFL", "nfl"}, {"Flight Radar", "radar"}};

// One command from Home Assistant: validated like the settings page does, then applied to the settings (the caller
// notices the change and runs the follow-ups). Bad values are ignored.
void Mqtt::applyCommand(const Command &command, Settings &s) {
  const char *value = command.value;
  const int8_t on = onOff(value);
  // A whole number (Home Assistant may send 128.0); anything else is no number and the command is ignored
  char *end = nullptr;
  const float parsed = strtof(value, &end);
  const bool numeric = end != value && !*end && isfinite(parsed) && fabsf(parsed) < 100000;
  const int number = numeric ? (int)lroundf(parsed) : 0;
  uint16_t minutes;
  switch (command.entity) {
#ifdef UM_WLED_OVERLAY
    case E_CANVAS: {
      if (!strcmp(value, "Off")) { _canvasWanted = -1; wled::state().on = false; wled::realtimeStop(); wled::lookChanged(); return; }
      const int slot = value[0] - '1';
      char name[17], label[24];
      if (!wled::enabled() || slot < 0 || slot >= wled::kDrawingSlots || !wled::canvas::slotName(slot, name, sizeof(name))) return;
      snprintf(label, sizeof(label), "%d. %s", slot + 1, name);
      if (strcmp(value, label)) return;
      _canvasWanted = slot; _canvasUntil = millis() + 10000;
      wled::state().fx = wled::kPaintEffect; wled::state().on = true;
      wled::options().cycleSec = 0;
      wled::inputActivity(); wled::lookChanged();
      return;
    }
#endif
    case E_FACE:
      for (const FaceChoice &face : kFaces) if (!strcmp(value, face.label)) {
        if (strcmp(face.mode, UM_MODE_ID) && _hooks.switchFace) _hooks.switchFace(face.mode);
        return;
      }
      return;
    case E_BRIGHTNESS: if (numeric) s.brightness = constrain(number, 1, 255); break;
    case E_MIN_BRIGHTNESS: if (numeric) s.minimumBrightness = constrain(number, 1, 255); break;
    case E_AUTO_BRIGHTNESS: if (on >= 0) s.autoBrightness = on; break;
    case E_NIGHT_CLOCK: if (on >= 0) s.nightClock = on; break;
    case E_NIGHT_MODE: if (on >= 0) s.nightEnabled = on; break;
    case E_NIGHT_SUN: if (on >= 0) s.nightSun = on; break;
    case E_NIGHT_START: if (clockMinutes(value, minutes)) s.nightStart = minutes; break;
    case E_NIGHT_END: if (clockMinutes(value, minutes)) s.nightEnd = minutes; break;
    case E_ROTATION:
#if defined(CONFIG_IDF_TARGET_ESP32S3)
      if (!strcmp(value, "auto")) { s.rotation = 4; break; }
#endif
      if (numeric && number >= 0 && number <= 270 && number % 90 == 0 && (layout::height != 32 || number % 180 == 0)) s.rotation = number / 90;
      break;
    case E_TIME_24H: if (on >= 0) s.use24h = on; break;
    case E_AUTO_TIMEZONE: if (on >= 0) s.manualTimezone = !on; break;
    case E_TIMEZONE:
      if (ultime::posixForZone(value)) { s.timezone = value; s.manualTimezone = true; }
      break;
    case E_NTP_SERVER: {
      bool valid = value[0] != 0;
      for (const char *c = value; *c; c++) valid &= isalnum((unsigned char)*c) || *c == '.' || *c == '-' || *c == ':';
      if (valid) s.ntpServer = value;
      break;
    }
    case E_LDR_DARK: if (numeric && number >= 0 && number <= 4094 && number < s.ldrLight) s.ldrDark = number; break;
    case E_LDR_LIGHT: if (numeric && number >= 1 && number <= 4095 && number > s.ldrDark) s.ldrLight = number; break;
    case E_SWAP: if (on >= 0) s.swapBlueGreen = on; break;
    case E_AUTO_UPDATE: if (on >= 0) s.autoUpdate = on; break;
    case E_TELNET: if (on >= 0) s.telnet = on; break;
    case E_RESTART: if (_hooks.restart) _hooks.restart(); break;
    case E_CHECK_UPDATE: if (_hooks.checkUpdate) _hooks.checkUpdate(); break;
    case E_UPDATE: if (strcasecmp(value, "INSTALL") == 0 && _hooks.installUpdate) _hooks.installUpdate(); break;
    default: break;
  }
}

// A notification with a 64x64 picture ("image_rgb565", the pixels/set base64 format) arrives in several pieces
void Mqtt::receiveBigNotice(esp_mqtt_event_handle_t event, bool first) {
  constexpr size_t kBigMax = 12288;
  if (first) {
    bool pending;
    { std::lock_guard<std::mutex> guard(_lock); pending = bool(_bigPending); }
    if (event->retain || event->total_data_len > (int)kBigMax || pending) {
      consoleLog("[Notice] Notification with picture refused: retained, busy or too large\n"); return;
    }
    // Reserve the picture and the receive buffer together. If the heap is too full, park the feeds (poll() does it) and
    // retry for up to 10 s; the rest of the message waits in the socket meanwhile.
    const uint32_t started = millis();
    std::unique_ptr<char[]> buffer;
    std::shared_ptr<notice::Image> image;
    // Always park the feeds for a picture: they hold the memory the decoding and the notice need. Give them up to 2 s.
    _holdNoticeUntil = (millis() + 30000) | 1;
    notice::holdFeeds(notice::HOLD_MQTT_NOTICE, true);
    for (int i = 0; i < 40 && !reapFeedTasks(); i++) {
      if (_activeRequest.load() != _request.load()) return;
      vTaskDelay(pdMS_TO_TICKS(50));
    }
    for (int i = 0; i < 200; i++) {
      if (_activeRequest.load() != _request.load()) return;
      image.reset(new (std::nothrow) notice::Image);
      buffer.reset(image ? new (std::nothrow) char[event->total_data_len + 1] : nullptr);
      if (buffer) break;
      image.reset();
      _holdNoticeUntil = (millis() + 30000) | 1;
      notice::holdFeeds(notice::HOLD_MQTT_NOTICE, true);
      vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (buffer) consoleLog("[Notice] Picture notification received, memory ready after %u ms\n", (unsigned)(millis() - started));
    if (!buffer) {
      consoleLog("[Notice] Not enough memory for the picture even with the feeds paused (heap %u, largest block %u)\n",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
      return;
    }
    std::lock_guard<std::mutex> guard(_lock);
    _bigSize = event->total_data_len; _bigGot = 0;
    _bigIncoming = std::move(buffer);
    _bigImage = std::move(image);
  }
  std::lock_guard<std::mutex> guard(_lock);
  if (!_bigIncoming) return;
  if (event->current_data_offset != (int)_bigGot || event->total_data_len != (int)_bigSize ||
      event->data_len < 0 || size_t(event->data_len) > _bigSize - _bigGot) { _bigIncoming.reset(); _bigImage.reset(); return; }
  memcpy(_bigIncoming.get() + _bigGot, event->data, event->data_len);
  _bigGot += event->data_len;
  if (_bigGot == _bigSize) { _bigIncoming[_bigSize] = 0; _bigPending = std::move(_bigIncoming); _bigImagePending = std::move(_bigImage); }
}

void Mqtt::applyCommands(uint32_t now) {
  Command batch[kQueue];
  uint8_t count;
  bool notice;
  std::unique_ptr<char[]> big;
  std::shared_ptr<notice::Image> picture;
  char text[sizeof(_noticeText)];
  {
    std::unique_lock<std::mutex> guard(_lock, std::try_to_lock);
    if (!guard.owns_lock() || !_connected.load()) return;
    count = _queued;
    memcpy(batch, _queue, sizeof(Command) * count);
    notice = _hasNotice;
    if (notice) memcpy(text, _noticeText, sizeof(text));
    _queued = 0;
    _hasNotice = false;
    big = std::move(_bigPending);
    picture = std::move(_bigImagePending);
  }
  if (big) _holdNoticeUntil = 0;
  if (big) {  // JSON with "image_rgb565":"<10924 base64 characters>": decode the picture, keep the rest as a normal notification
    char *key = strstr(big.get(), "\"image_rgb565\"");
    char *value = key ? key + 14 : nullptr;
    while (value && (*value == ' ' || *value == ':')) value++;
    char *end = value && *value == '"' ? strchr(++value, '"') : nullptr;
    size_t written = 0;
    const char *problem = nullptr;
    if (!end) problem = "image_rgb565 key or string not found";
    else if (end - value != 10924) problem = "image_rgb565 is not 10924 characters";
    else if (strlen(end) + (value - big.get()) >= sizeof(text)) problem = "the rest of the message is too long";
    else if (!picture) problem = "no picture buffer";
    else {
      if (mbedtls_base64_decode(reinterpret_cast<unsigned char *>(picture->pixels), sizeof(picture->pixels), &written,
                                     reinterpret_cast<const unsigned char *>(value), 10924) || written != sizeof(picture->pixels))
        problem = "image_rgb565 is not valid base64";
    }
    if (problem) {
      picture.reset();
      consoleLog("[Notice] Notification picture rejected: %s (heap %u, largest block %u, %u bytes, starts %.40s)\n", problem,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                 (unsigned)strlen(big.get()), big.get());
    } else {
      picture->status = notice::Image::READY;
      memmove(value, end, strlen(end) + 1);  // leaves "image_rgb565":""
      strlcpy(text, big.get(), sizeof(text));
      notice = true;
    }
    big.reset();
  }
  if (count) {
    auto &s = *Settings::getInstance();
    const Settings previous = s;
    const uint32_t before = signature(s);
    for (uint8_t i = 0; i < count; i++) applyCommand(batch[i], s);
    if (signature(s) != before) {
      if (_hooks.changed) _hooks.changed(previous);
      _saveAt = (now + kSaveDelayMs) | 1;
      _stateDue = true;
    }
  }
  if (notice) {
    notice::Message message;
    const char *plain = text;
    bool invalidImage = false;
    cJSON *json = text[0] == '{' ? cJSON_Parse(text) : nullptr;
    if (json) {
      auto string = [&](const char *key) -> const char * {
        const cJSON *item = cJSON_GetObjectItem(json, key);
        return cJSON_IsString(item) ? item->valuestring : nullptr;
      };
      const char *body = string("message");
      if (!body) body = string("text");
      plain = body ? body : "";
      if (const char *image = string("image")) {
        if (strlen(image) < sizeof(message.image) && (!strncmp(image, "http://", 7) || !strncmp(image, "https://", 8)))
          strlcpy(message.image, image, sizeof(message.image));
        else { invalidImage = true; consoleLog("[Notice] Image URL must be HTTP(S), at most 256 characters\n"); }
      }
      if (const char *scale = string("scale")) message.imageFill = !strcasecmp(scale, "fill");
      if (const char *title = string("title")) strlcpy(message.title, title, sizeof(message.title));
      if (const char *color = string("color")) message.color = parseColor(color);
      if (const char *priority = string("priority")) message.priority = strcasecmp(priority, "high") == 0 ? notice::PRIORITY_HIGH : notice::PRIORITY_NORMAL;
      const cJSON *seconds = cJSON_GetObjectItem(json, "seconds");
      if (cJSON_IsNumber(seconds)) message.seconds = (uint16_t)constrain((int)seconds->valuedouble, 2, 300);
    } else {  // plain text: "!" first means high priority, "Title|message" splits off a title
      while (*plain == ' ') plain++;
      if (*plain == '!') {
        message.priority = notice::PRIORITY_HIGH;
        plain++;
        while (*plain == ' ') plain++;
      }
      if (const char *bar = strchr(plain, '|')) {
        strlcpy(message.title, plain, min((size_t)(bar - plain) + 1, sizeof(message.title)));
        for (size_t n = strlen(message.title); n > 0 && message.title[n - 1] == ' '; n--) message.title[n - 1] = 0;
        plain = bar + 1;
        while (*plain == ' ') plain++;
      }
    }
    strlcpy(message.text, plain, sizeof(message.text));
    message.picture = picture;
    if (!invalidImage || message.title[0] || message.text[0] || picture) notice::show(message, now);
    if (json) cJSON_Delete(json);
  }
}

// Legacy retained topics, then discovery, then availability and the normal state updates.
constexpr uint8_t kLegacyTopics = 5, kAvailabilityStep = kLegacyTopics + E_COUNT + 1;

void Mqtt::publishNext(uint32_t now) {
  if (!canPublish()) return;
  const uint8_t step = _step;
  if (step > kAvailabilityStep) { if (!_busy.load()) publishState(now); return; }
  char topic[96];
  if (step <= kLegacyTopics) {
    switch (step) {
      case 1: snprintf(topic, sizeof(topic), "%s/light/%s/power/config", kDiscovery, _id); break;
      case 2: snprintf(topic, sizeof(topic), "%s/light", _base); break;
      case 3: snprintf(topic, sizeof(topic), "%s/button/%s/snapshot/config", kDiscovery, _id); break;
      case 4: snprintf(topic, sizeof(topic), "%s/display/image", _base); break;
      case 5: snprintf(topic, sizeof(topic), "%s/text/%s/notify/config", kDiscovery, _id); break;
    }
    if (publish(topic, "", true)) ++_step;
    return;
  }
  if (step == kAvailabilityStep) {
    snprintf(topic, sizeof(topic), "%s/status", _base);
    if (publish(topic, "online", true)) { ++_step; _stateDue = _updateDue = true; }
    return;
  }
  std::unique_ptr<char[]> payload(new (std::nothrow) char[kPayload]);
  if (!payload) return;
  const uint8_t entity = step - kLegacyTopics - 1;
  const Entity &e = kEntities[entity];
  const IPAddress ip = WiFi.localIP();
  Out out{payload.get(), kPayload};
  out.add("{\"name\":\"%s\"", e.name);
  if ((e.flags & STATE) && !(e.flags & CUSTOM)) out.add(",\"stat_t\":\"~/state\",\"val_tpl\":\"{{value_json.%s}}\"", e.key);
  if (e.flags & COMMAND) out.add(",\"cmd_t\":\"~/%s/set\"", e.key);
#ifdef UM_WLED_OVERLAY
  uint32_t canvasHash = 2166136261u;
  if (entity == E_CANVAS) {
    out.add(",\"options\":[\"Off\"");
    for (int i = 0; i < wled::kDrawingSlots; i++) {
      char name[17];
      if (wled::canvas::slotName(i, name, sizeof(name))) {
        out.add(",\"%d. %s\"", i + 1, name);
        canvasHash = mixText(mix(canvasHash, i), name);
      }
    }
    out.add("]");
  }
#endif
  if (e.extra[0]) out.add(",%s", e.extra);
  if (e.flags & CONFIG) out.add(",\"ent_cat\":\"config\"");
  if (e.flags & DIAGNOSTIC) out.add(",\"ent_cat\":\"diagnostic\"");
  out.add(",\"~\":\"%s\",\"avty_t\":\"~/status\",\"uniq_id\":\"ultimatrix_%s_%s\",", _base, _id, e.key);
  out.add("\"dev\":{\"ids\":[\"ultimatrix_%s\"],\"name\":", _id);
  out.add("\"");
  for (const char *c = Settings::getInstance()->clockName.c_str(); *c; ++c) {
    if (*c == '"' || *c == '\\') out.add("\\%c", *c);
    else out.add("%c", *c);
  }
  out.add("\",\"mf\":\"Ultimatrix\",\"mdl\":\"%s\",\"sw\":\"%s\",", UM_MODE_NAME, _version);
  out.add("\"cu\":\"http://%u.%u.%u.%u/\"}}", ip[0], ip[1], ip[2], ip[3]);
  snprintf(topic, sizeof(topic), "%s/%s/%s/%s/config", kDiscovery, e.component, _id, e.key);
  if (publish(topic, std::move(payload), out.len, true)) {
    ++_step;
#ifdef UM_WLED_OVERLAY
    if (entity == E_CANVAS) _canvasHash = canvasHash;
#endif
  }
}

// The settings go out as one retained message whenever one changes and once a minute (the diagnostics move); the update
// entity has its own message: when the versions or progress change, and once a minute.
void Mqtt::publishState(uint32_t now) {
  const auto &s = *Settings::getInstance();
  char topic[96];
  const uint32_t sig = signature(s);
  const int light = _hooks.lightLevel ? _hooks.lightLevel() : -1;
  // A moving light reading goes out every 10 s, so the sensor levels can be tuned from Home Assistant
  const uint32_t every = light >= 0 || _hooks.cpuUsage ? kLightEveryMs : kStateEveryMs;
  if (_stateDue || sig != _stateSignature || (int32_t)(now - _stateAt) >= (int32_t)every) {
    std::unique_ptr<char[]> json(new (std::nothrow) char[kPayload]);
    if (!json) return;
    Out out{json.get(), kPayload};
    auto onoff = [](bool value) { return value ? "ON" : "OFF"; };
    out.add("{\"brightness\":%u,\"auto_brightness\":\"%s\",\"night_clock\":\"%s\",\"min_brightness\":%u,", (unsigned)s.brightness,
            onoff(s.autoBrightness), onoff(s.nightClock), (unsigned)s.minimumBrightness);
    out.add("\"night_mode\":\"%s\",\"night_sun\":\"%s\",\"night_start\":\"%02u:%02u\",\"night_end\":\"%02u:%02u\",", onoff(s.nightEnabled),
            onoff(s.nightSun), s.nightStart / 60u, s.nightStart % 60u, s.nightEnd / 60u, s.nightEnd % 60u);
#if defined(CONFIG_IDF_TARGET_ESP32S3)
    out.add("\"rotation\":\"%s\",", rotationText(s.rotation));
    out.add("\"time_24h\":\"%s\",\"auto_timezone\":\"%s\",\"timezone\":\"%s\",\"ntp_server\":\"%s\",",
#else
    out.add("\"rotation\":\"%u\",\"time_24h\":\"%s\",\"auto_timezone\":\"%s\",\"timezone\":\"%s\",\"ntp_server\":\"%s\",", (unsigned)s.rotation * 90,
#endif
            onoff(s.use24h), onoff(!s.manualTimezone), s.timezone.c_str(), s.ntpServer.c_str());
    out.add("\"ldr_dark\":%u,\"ldr_light\":%u,\"swap_blue_green\":\"%s\",\"auto_update\":\"%s\",\"telnet\":\"%s\",", (unsigned)s.ldrDark,
            (unsigned)s.ldrLight, onoff(s.swapBlueGreen), onoff(s.autoUpdate), onoff(s.telnet));
    if (light >= 0) out.add("\"light_level\":%d,", light);
    else out.add("\"light_level\":null,");
    const LightAverages averages = _hooks.lightAverages ? _hooks.lightAverages() : LightAverages{};
    auto addAverage = [&](const char *key, float value) {
      if (value >= 0) out.add("\"%s\":%.2f,", key, value);
      else out.add("\"%s\":null,", key);
    };
    addAverage("light_level_2s", averages.two);
    addAverage("light_level_5s", averages.five);
    addAverage("light_level_10s", averages.ten);
    CpuInfo cpu;
    if (_hooks.cpuUsage) _hooks.cpuUsage(cpu);
    if (cpu.load >= 0) out.add("\"cpu_usage\":%d,", cpu.load);
    else out.add("\"cpu_usage\":null,");
    if (cpu.display >= 0) out.add("\"display_cpu\":%d,", cpu.display);
    else out.add("\"display_cpu\":null,");
    const char *effect = UM_MODE_NAME;
    for (const FaceChoice &face : kFaces) if (!strcmp(face.mode, UM_MODE_ID)) { effect = face.label; break; }
    out.add("\"face\":\"%s\",\"wifi_signal\":%d,\"free_memory\":%u}", effect, (int)WiFi.RSSI(), (unsigned)(ESP.getFreeHeap() / 1024));
    snprintf(topic, sizeof(topic), "%s/state", _base);
    if (publish(topic, std::move(json), out.len, true)) { _stateDue = false; _stateAt = now; _stateSignature = sig; }
    return;
  }
  UpdateInfo info = {};
  if (!_hooks.updateInfo) return;
  _hooks.updateInfo(info);
  uint32_t updateSig = mixText(mixText(2166136261u, info.installed), info.latest);
  updateSig = mix(mix(updateSig, info.busy), (uint32_t)info.percent);
  if (_updateDue || updateSig != _updateSignature || (int32_t)(now - _updateAt) >= (int32_t)kStateEveryMs) {
    char json[240], percent[12] = "null";
    if (info.busy && info.percent >= 0) snprintf(percent, sizeof(percent), "%d", info.percent);
    snprintf(json, sizeof(json), "{\"installed_version\":\"%s\",\"latest_version\":\"%s\",\"title\":\"Ultimatrix %s\",\"in_progress\":%s,\"update_percentage\":%s}",
             info.installed, info.latest, UM_MODE_NAME, info.busy ? "true" : "false", percent);
    snprintf(topic, sizeof(topic), "%s/update", _base);
    if (publish(topic, json, true)) { _updateDue = false; _updateAt = now; _updateSignature = updateSig; }
  }
}

// The screen is read back once into RGB332 indices (4 KiB, freed after the snapshot); the hash, the size pass and the encoder
// read rows from that copy instead of the display, which costs about 14 ms per full readback.
static const uint8_t *g_snapIndex = nullptr;
static bool snapRow(int16_t y, uint8_t *rgb) {
  if (!g_snapIndex || y < 0 || y >= layout::height) return false;
  const uint8_t *src = g_snapIndex + y * layout::width;
  for (int x = 0; x < layout::width; ++x) {
    const uint8_t i = src[x];
    *rgb++ = i & 0xE0; *rgb++ = (i & 0x1C) << 3; *rgb++ = (i & 3) << 6;
  }
  return true;
}

// One indexed RGB332 image per MQTT message (192x192 PNG, bounded BMP fallback).
// No permanent framebuffer, no retained image,
// and no image backlog: leave space for commands, notices and GIF uploads.
void Mqtt::publishScreen(uint32_t now) {
  if (!_hooks.screenRow) return;
  if (!_cfg.screenCamera) { if (_snapPhase) { _snap.reset(); _snapPhase = 0; } return; }
  if (!_snapPhase && now - _screenAt < 1000) return;
  constexpr size_t headerSize = 54 + 256 * 4;  // header plus BGR0 palette
  constexpr size_t rowSize = 64;  // already aligned to four bytes
  constexpr size_t size = headerSize + layout::height * rowSize;
  const auto drop = [&]() { _snap.reset(); _snapPhase = 0; };
  if (!canPublish()) return;
  // The work is cut into loop passes (read the screen in 16-row slices and hash it, count the PNG, encode and send) so that none of
  // them holds up the frame loop for long: together they take about 40 ms, and the animations stuttered once a second.
  if (_snapPhase == 0) {
    _screenAt = now;
    const size_t free = heap_caps_get_free_size(MALLOC_CAP_8BIT);
    const size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    // Keep the existing memory headroom for camera work and the rest of the clock.
    static uint32_t memoryLogAt = 0;
    if (free < 2 * size + 16384 || largest < size + 1024) {
      if (!memoryLogAt || now - memoryLogAt >= 30000) {
        ESP_LOGW("MQTT camera", "Waiting for memory: free=%u largest=%u", (unsigned)free, (unsigned)largest);
        memoryLogAt = now;
      }
      return;
    }
    memoryLogAt = 0;
    _snap.reset(new (std::nothrow) uint8_t[layout::width * layout::height]);  // RGB332 index of every pixel, kept for the passes
    if (!_snap) return;
    _snapRow = layout::height - 1;
    _snapHash = 2166136261u;
    _snapPhase = 1;
    return;
  }
  if (!_snap) { _snapPhase = 0; return; }
  if (_snapPhase == 1) {
    // Read the screen back 16 rows per pass (about 4 ms each)
    uint8_t row[layout::width * 3];
    for (int n = 0; n < 16 && _snapRow >= 0; ++n, --_snapRow) {
      if (!_hooks.screenRow(_snapRow, row)) { drop(); return; }
      for (int x = 0; x < layout::width; ++x) {
        const uint8_t i = (row[x * 3] & 0xE0) | ((row[x * 3 + 1] >> 3) & 0x1C) | (row[x * 3 + 2] >> 6);
        _snap[_snapRow * layout::width + x] = i;
        _snapHash = mix(_snapHash, i);
      }
    }
    if (_snapRow >= 0) return;
    if (_screenSent && _snapHash == _screenSignature) { drop(); return; }
    _snapPhase = 2;
    return;
  }
  g_snapIndex = _snap.get();
  const auto release = [&]() { g_snapIndex = nullptr; };
  if (_snapPhase == 2) {
    // Count compressed output first, so the only allocation is its exact size.
    _snapPng = screenpng::encode(snapRow, nullptr, 0);
    release();
    _snapPhase = 3;
    return;
  }
  // Phase 3. Cap PNG at 8 KiB; detailed frames or a tight heap keep the 64x64 BMP path.
  const size_t free = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  const size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  const size_t pngSize = _snapPng;
  const bool png = pngSize && pngSize <= 8192 && free >= 2 * pngSize + 16384 && largest >= pngSize + 1024;
  size_t imageSize = png ? pngSize : size;
  std::unique_ptr<char[]> image(new (std::nothrow) char[imageSize]);
  if (!image) { release(); drop(); return; }
  auto *bytes = reinterpret_cast<uint8_t *>(image.get());
  if (png) {
    imageSize = screenpng::encode(snapRow, bytes, imageSize);
    if (!imageSize) { release(); drop(); return; }
  } else {
    memset(bytes, 0, headerSize);
    bytes[0] = 'B'; bytes[1] = 'M';
    auto put32 = [&](int at, uint32_t value) {
      for (int i = 0; i < 4; ++i) bytes[at + i] = value >> (i * 8);
    };
    put32(2, size); put32(10, headerSize); put32(14, 40);
    put32(18, layout::width); put32(22, layout::height); bytes[26] = 1; bytes[28] = 8;
    put32(34, layout::height * rowSize);
    put32(46, 256);
    for (unsigned i = 0; i < 256; ++i) {
      bytes[54 + i * 4] = (i & 3) * 255 / 3;
      bytes[54 + i * 4 + 1] = ((i >> 2) & 7) * 255 / 7;
      bytes[54 + i * 4 + 2] = (i >> 5) * 255 / 7;
    }
    for (int y = layout::height - 1; y >= 0; --y) memcpy(bytes + headerSize + (layout::height - 1 - y) * rowSize, _snap.get() + y * layout::width, layout::width);
  }
  release();
  char topic[40];
  snprintf(topic, sizeof(topic), "%s/screen", _base);
  if (publish(topic, std::move(image), imageSize, false)) {
    _screenSignature = _snapHash;
    _screenSent = true;
  }
  drop();
}

void Mqtt::afterFrame(const char *mode, uint32_t) {
  if (strcmp(_displayMode, mode)) { strlcpy(_displayMode, mode, sizeof(_displayMode)); _displayDue = true; }
}

void Mqtt::poll(uint32_t now, bool online) {
  const bool wanted = _cfg.enabled && online && _cfg.host[0];
  const bool linkRequested = requestLink(wanted, now);
  const bool linked = wanted && linkRequested && connected();
  _pixels.poll(now, _cfg.enabled, linked);
  uint32_t holdUntil = _holdNoticeUntil.load();
  if (holdUntil && (int32_t)(holdUntil - now) <= 0) _holdNoticeUntil.compare_exchange_strong(holdUntil, 0);
  notice::holdFeeds(notice::HOLD_MQTT_NOTICE, wanted && _holdNoticeUntil.load());
  if (_saveAt && (int32_t)(now - _saveAt) >= 0) { _saveAt = 0; Settings::getInstance()->save(); }
  if (!linked) {
    _pixelReport[0] = 0;
    _snap.reset();
    _snapPhase = 0;
  } else {
    const uint32_t session = _session.load();
    if (session != _renderSession) {
      _renderSession = session;
      _pixelReport[0] = 0;
      _step = 1;
      _displayDue = true;
      _gatewayPingDue = true;
      _screenSent = false;
      _snap.reset();
      _snapPhase = 0;
      _canvasAt = _canvasHash = 0;
    }
    applyCommands(now);
  }
#ifdef UM_WLED_OVERLAY
  if (_canvasWanted >= 0) {
    if (!wled::state().on || !wled::enabled()) _canvasWanted = -1;
    else if (wled::feedsQuiet() && wled::canvas::loadSlot(_canvasWanted)) { _canvasWanted = -1; wled::lookChanged(); }
    else if ((int32_t)(now - _canvasUntil) >= 0) { _canvasWanted = -1; wled::state().on = false; wled::lookChanged(); consoleLog("[MQTT] Could not load saved picture\n"); }
  }
#endif
  if (!linked || !canPublish()) return;
  const char *name = Settings::getInstance()->clockName.c_str();
  if (strcmp(_discoveryName, name)) {
    strlcpy(_discoveryName, name, sizeof(_discoveryName));
    _step = 1;  // replace retained discovery with the new name; keep IDs and topics stable
  }
  if (_step <= kAvailabilityStep) { publishNext(now); return; }
  if (_displayDue) {
    char topic[48]; snprintf(topic, sizeof(topic), "%s/display", _base);
    if (publish(topic, _displayMode, true)) _displayDue = false;
    return;
  }
  if (_gatewayPingDue) {
    char topic[48], value[16];
    snprintf(topic, sizeof(topic), "%s/gateway_ping", _base);
    if (_gatewayPing < 0) strlcpy(value, "None", sizeof(value));
    else snprintf(value, sizeof(value), "%d", _gatewayPing);
    if (publish(topic, value, false)) _gatewayPingDue = false;  // never retain stale latency
    return;
  }
  if (_pixelReport[0] || _pixels.takeStatus(_pixelReport, sizeof(_pixelReport))) {
    char topic[48]; snprintf(topic, sizeof(topic), "%s/pixels/status", _base);
    if (publish(topic, _pixelReport, false)) _pixelReport[0] = 0;
    return;
  }
#ifdef UM_WLED_OVERLAY
  if (!_canvasAt || now - _canvasAt >= 5000) {
    uint32_t hash = 2166136261u;
    char selected[24] = "Off";
    for (int i = 0; i < wled::kDrawingSlots; i++) {
      char name[17];
      if (!wled::canvas::slotName(i, name, sizeof(name))) continue;
      hash = mixText(mix(hash, i), name);
      if (wled::state().on && wled::state().fx == wled::kPaintEffect && wled::canvas::currentSlot() == i)
        snprintf(selected, sizeof(selected), "%d. %s", i + 1, name);
    }
    char topic[40]; snprintf(topic, sizeof(topic), "%s/canvas", _base);
    if (publish(topic, selected, true)) {
      _canvasAt = now | 1;
      if (hash != _canvasHash) { _step = kLegacyTopics + E_CANVAS + 1; _canvasHash = hash; }
    }
    return;
  }
#endif
  if (!_busy.load()) {
    publishState(now);
    publishScreen(now);
  }
}
