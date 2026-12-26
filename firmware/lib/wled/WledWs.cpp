// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#include "Wled.h"
#include <SocketWrite.h>
#include <WiFi.h>
#include <mbedtls/base64.h>
#include <mbedtls/sha1.h>
#include <memory>
#include <new>
#include <utility>

// The WLED app only works over a WebSocket at /ws. One client at a time, text frames only, taken over from the
// web server's connection (the server drops its own reference when the handler returns). The buffer exists while
// a client is connected. Everything runs in the main loop; nothing waits.
namespace wled {
namespace {
constexpr size_t kBuffer = 1024;      // the largest frame accepted (commands are small)
constexpr uint32_t kSendMinMs = 100;  // state changes are sent at most this often
constexpr uint32_t kSendIdleMs = 15000;
WebServer *srv = nullptr;
WiFiClient client;
bool open = false;
std::unique_ptr<uint8_t[]> buf;
size_t have = 0;
uint32_t sentStamp = 0, sentAt = 0;

struct Output {
  String body;
  uint8_t header[4] = {};
  size_t headerSize = 0, sent = 0;
  uint32_t progressAt = 0;
  bool closing = false;
};
std::unique_ptr<Output> output;

void queueFrame(uint8_t opcode, String &&body) {
  const size_t length = body.length();
  if (length > UINT16_MAX) { wsClose(); return; }
  output->header[0] = 0x80 | opcode;
  output->header[1] = length < 126 ? length : 126;
  output->header[2] = length >> 8;
  output->header[3] = length & 0xFF;
  output->headerSize = length < 126 ? 2 : 4;
  output->body = std::move(body);
  output->progressAt = millis();
  output->closing = opcode == 8;
}

bool flushOutput(uint32_t now) {
  const size_t total = output->headerSize + output->body.length();
  if (!total) return true;
  if (now - output->progressAt >= kSendIdleMs) { wsClose(); return false; }
  const bool header = output->sent < output->headerSize;
  const void *data = header ? output->header + output->sent
                            : reinterpret_cast<const uint8_t *>(output->body.c_str()) + output->sent - output->headerSize;
  const size_t left = (header ? output->headerSize : total) - output->sent;
  const int written = trySocketWrite(client.fd(), data, left);
  if (written < 0) { wsClose(); return false; }
  if (written) { output->sent += written; output->progressAt = now; }
  if (output->sent != total) return false;
  if (output->closing) { wsClose(); return false; }
  *output = Output{};
  return true;
}

void handshake() {
  const String key = srv->header("Sec-WebSocket-Key");
  if (key.isEmpty()) { srv->send(400, "text/plain", "WebSocket only"); return; }
  const String origin = srv->header("Origin");   // a page on another site must not control the effects (an app sends no Origin)
  if (origin.length()) {
    const int scheme = origin.indexOf("://");
    if (scheme < 0 || !origin.substring(scheme + 3).equalsIgnoreCase(srv->hostHeader())) { srv->send(403, "text/plain", "Cross-site request refused."); return; }
  }
  const String text = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
  uint8_t digest[20];
  mbedtls_sha1((const uint8_t *)text.c_str(), text.length(), digest);
  unsigned char accept[32];
  size_t length = 0;
  mbedtls_base64_encode(accept, sizeof(accept), &length, digest, sizeof(digest));
  wsClose();
  buf.reset(new (std::nothrow) uint8_t[kBuffer]);
  output.reset(new (std::nothrow) Output);
  constexpr char response[] = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ";
  if (!buf || !output || !output->body.reserve(sizeof(response) + length + 4)) {
    wsClose(); srv->send(503, "text/plain", "No memory"); return;
  }
  output->body = response;
  output->body.concat(reinterpret_cast<const char *>(accept), length);
  output->body += "\r\n\r\n";
  output->progressAt = millis();
  client = srv->client();
  client.setNoDelay(true);
  open = true;
  have = 0;
  sentStamp = 0;  // the state goes out on the next service()
}

void sendState() {
  String json;
  json.reserve(1400);
  apiStateInfo(json);
  queueFrame(1, std::move(json));
  sentStamp = changeStamp();
  sentAt = millis();
}

// Reads whatever has arrived and handles complete frames
void readFrames() {
  int n = client.available();
  if (n > 0) {
    if ((size_t)n > kBuffer - have) n = kBuffer - have;
    if (n > 0) { const int got = client.read(buf.get() + have, n); if (got > 0) have += got; }  // a read error returns -1
  }
  for (;;) {
    if (have < 2) return;
    const uint8_t opcode = buf[0] & 0x0F;
    const bool masked = buf[1] & 0x80;
    size_t length = buf[1] & 0x7F, at = 2;
    if (length == 126) { if (have < 4) return; length = (size_t)buf[2] << 8 | buf[3]; at = 4; }
    else if (length == 127) { wsClose(); return; }
    if (!masked || length + at + 4 >= kBuffer) { wsClose(); return; }  // browsers and the app always mask; bigger frames are not ours
    if (have < at + 4 + length) return;
    uint8_t *mask = buf.get() + at, *payload = mask + 4;
    for (size_t i = 0; i < length; ++i) payload[i] ^= mask[i & 3];
    if (opcode == 1) {
      const uint8_t after = payload[length];  // the end of the text goes where the next frame may start: put that byte back afterwards
      payload[length] = 0;
      apiApplyText((const char *)payload);
      payload[length] = after;
      sentStamp = 0;  // answer with the state
    } else if (opcode == 8) { queueFrame(8, String()); return; }
    else if (opcode == 9) {
      String pong;
      if (length && !pong.concat(reinterpret_cast<const char *>(payload), length)) { wsClose(); return; }
      queueFrame(10, std::move(pong));
    }
    const size_t used = at + 4 + length;
    memmove(buf.get(), buf.get() + used, have - used);
    have -= used;
    if (opcode == 9) return;
  }
}
}  // namespace

void wsAttach(WebServer &server) {
  srv = &server;
  static const char *keys[] = {"Sec-WebSocket-Key", "User-Agent", "Origin", "Sec-Fetch-Site", "X-Token"};  // the list main.cpp set is replaced by this one: keep both in step
  server.collectHeaders(keys, 5);
  server.on("/ws", HTTP_GET, handshake);
}

void wsClose() {
  if (open) client.stop();
  open = false;
  buf.reset();
  output.reset();
  have = 0;
}

void wsService(uint32_t now) {
  if (!open) return;
  if (!flushOutput(now)) return;
  if (!client.connected()) { wsClose(); return; }
  readFrames();
  if (open && !output->headerSize && (sentStamp != changeStamp() || (int32_t)(now - sentAt) > 20000) && (int32_t)(now - sentAt) >= (int32_t)kSendMinMs) sendState();
}

}  // namespace wled
