// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once
// A small line console on the USB cable, for a clock you cannot reach over the network. One command per line, the answer ends
// with a "> " prompt. Nothing is echoed.
//
//   help                        the commands
//   pin <pin>                   with an admin PIN set: unlocks the commands and gives the api calls their login token
//   api GET <path>              calls a route of the clock's own web server, for example: api GET /api/settings
//   api POST <path> [body]      the body is a form body (a=1&b=2), 500 characters at most
//   reboot, wifi <name> <password>, and the face's telnet commands (the handler in main.cpp)
//
// An api answer is "< <status>" on a line of its own, then the body as it came, then the prompt. The call goes over the
// loopback address to the same web server, so every rule of the network side holds (PIN, body limit, routes). The web server
// starts when the clock is on Wi-Fi; before that an api call says so.
//
// Classic ESP32: UART0 behind the USB bridge (Serial, 115200). ESP32-S3: the chip's own USB serial port, read with the IDF
// driver, because Arduino's Serial is UART0 there and the USB port only carries the log.
// All state is on the heap and is made at the first byte that comes in: no static RAM, nothing on the drawing path.
#include <Arduino.h>
#include <WiFi.h>
#include <new>
#include "AdminPin.h"
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include "driver/usb_serial_jtag.h"
#endif

namespace serialctl {
using Handler = bool (*)(const char *command, Print &out);
constexpr uint32_t kAnswerMs = 15000;

class Port : public Print {
 public:
  using Print::write;
#if defined(CONFIG_IDF_TARGET_ESP32S3)
  void begin() { usb_serial_jtag_driver_config_t config = {.tx_buffer_size = 1024, .rx_buffer_size = 1024}; usb_serial_jtag_driver_install(&config); }
  int read(uint8_t *data, size_t size) { return usb_serial_jtag_read_bytes(data, size, 0); }
  size_t write(const uint8_t *data, size_t size) override { usb_serial_jtag_write_bytes(data, size, pdMS_TO_TICKS(20)); return size; }  // nobody reads: dropped
#else
  void begin() {}
  int read(uint8_t *data, size_t size) { size_t n = 0; while (n < size && Serial.available()) data[n++] = (uint8_t)Serial.read(); return (int)n; }
  size_t write(const uint8_t *data, size_t size) override { return Serial.write(data, size); }
#endif
  size_t write(uint8_t c) override { return write(&c, 1); }
};

struct State {
  char line[560];
  uint16_t length = 0;
  bool tooLong = false, unlocked = false, busy = false, body = false;
  char token[33] = "";
  WiFiClient client;
  char status[16];
  uint8_t statusLength = 0, match = 0;
  uint32_t started = 0;
};

inline void startApi(State &s, Port &port, char *request) {
  char *path = strchr(request, ' ');
  if (!path) { port.print("! api GET <path> or api POST <path> [body]\r\n> "); return; }
  *path++ = 0;
  char *body = strchr(path, ' ');
  if (body) *body++ = 0;
  const bool post = !strcasecmp(request, "POST");
  if ((!post && strcasecmp(request, "GET")) || path[0] != '/') { port.print("! api GET <path> or api POST <path> [body]\r\n> "); return; }
  if (!s.client.connect(IPAddress(127, 0, 0, 1), 80, 2000)) { port.print("! no web server yet (it starts when the clock is on Wi-Fi)\r\n> "); return; }
  s.client.printf("%s %s HTTP/1.0\r\nHost: 127.0.0.1\r\nConnection: close\r\n", post ? "POST" : "GET", path);
  if (s.token[0]) s.client.printf("X-Token: %s\r\n", s.token);
  if (post) s.client.printf("Content-Type: application/x-www-form-urlencoded\r\nContent-Length: %u\r\n", (unsigned)(body ? strlen(body) : 0));
  s.client.print("\r\n");
  if (post && body) s.client.print(body);
  s.busy = true; s.body = false; s.statusLength = s.match = 0; s.started = millis();
}

// The answer of the running api call: the status line becomes "< 200", the other headers are dropped, the body goes out as it is
inline void pump(State &s, Port &port) {
  uint8_t data[256];
  for (int rounds = 4; rounds > 0 && s.client.available(); --rounds) {
    const int n = s.client.read(data, sizeof(data));
    if (n <= 0) break;
    int from = 0;
    if (!s.body) {
      for (; from < n && !s.body; from++) {
        const char c = (char)data[from];
        if (s.statusLength < sizeof(s.status) - 1 && s.match == 0 && c != '\r' && c != '\n' && s.statusLength != 255) s.status[s.statusLength++] = c;
        if (c == '\n' && s.statusLength != 255) { s.status[s.statusLength] = 0; port.printf("< %.3s\r\n", s.statusLength > 9 ? s.status + 9 : "?"); s.statusLength = 255; }
        s.match = (c == '\r' || c == '\n') ? s.match + 1 : 0;  // \r\n\r\n ends the headers
        if (s.match >= 4 || (s.match == 2 && c == '\n' && from > 0 && data[from - 1] == '\n')) s.body = true;
      }
    }
    if (s.body && from < n) port.write(data + from, n - from);
  }
  if ((!s.client.connected() && !s.client.available()) || millis() - s.started > kAnswerMs) {
    if (s.client.connected()) port.print("\r\n! no full answer in time");
    s.client.stop();
    s.busy = false;
    port.print("\r\n> ");
  }
}

inline void run(State &s, Port &port, Handler handler, const char *help) {
  char *line = s.line;
  while (*line == ' ') ++line;
  for (size_t n = strlen(line); n && line[n - 1] == ' ';) line[--n] = 0;
  if (!*line) { port.print("> "); return; }
  if (!strncasecmp(line, "pin ", 4)) {
    uint32_t wait = 0;
    const int result = adminpin::login(line + 4, s.token, wait);
    if (result == 0) { s.unlocked = true; port.print("OK\r\n> "); }
    else if (result == 2) port.printf("! too many wrong PINs, try again in %u seconds\r\n> ", (unsigned)wait);
    else { s.token[0] = 0; port.print("! wrong PIN\r\n> "); }
    return;
  }
  if (!strncasecmp(line, "api ", 4)) { startApi(s, port, line + 4); return; }  // the web server applies the PIN rule itself
  if (adminpin::isSet() && !s.unlocked) { port.print("! this clock has a PIN: pin <pin>\r\n> "); return; }
  if (!strcasecmp(line, "help") || !strcmp(line, "?")) {
    port.print("  api GET <path>          call a route of the web server, e.g. api GET /api/settings\r\n"
               "  api POST <path> [body]  the same with a form body (a=1&b=2)\r\n"
               "  pin <pin>               log in when the clock has a PIN\r\n  reboot                  restart the clock\r\n"
               "  wifi <name> <password>  join a Wi-Fi network (restarts the clock)\r\n");
    port.print(help);
    port.print("> ");
    return;
  }
  if (!handler || !handler(line, port)) port.print("! unknown command, type help\r\n");
  port.print("> ");
}

// Call from the main loop's background work
inline void poll(Handler handler, const char *help) {
  static Port port;
  static State *state = nullptr;
  static bool begun = false;
  if (!begun) { begun = true; port.begin(); }
  if (state && state->busy) { pump(*state, port); return; }  // one thing at a time: what is typed meanwhile waits in the driver
  uint8_t data[64];
  const int n = port.read(data, sizeof(data));
  if (n <= 0) return;
  if (!state && !(state = new (std::nothrow) State())) return;
  State &s = *state;
  for (int i = 0; i < n && !s.busy; i++) {
    const char c = (char)data[i];
    if (c == '\r' || c == '\n') {
      if (s.tooLong) port.print("! line too long\r\n> ");
      else if (s.length) { s.line[s.length] = 0; run(s, port, handler, help); }
      s.length = 0; s.tooLong = false;
    } else if (s.length < sizeof(s.line) - 1) s.line[s.length++] = c;
    else s.tooLong = true;
  }
}
}  // namespace serialctl
