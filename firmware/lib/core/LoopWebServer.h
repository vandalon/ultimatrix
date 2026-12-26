// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once
#include <WebServer.h>
#include <algorithm>
#include <memory>
#include <new>
#include <utility>
#include "SocketWrite.h"

// Request handlers still run on the clock task. Transfer fixed responses across loop passes,
// keeping only a socket, headers, and either a flash pointer or the handler's existing String.
class LoopWebServer : public WebServer {
 public:
  using WebServer::WebServer;
  using WebServer::send_P;

  void send_P(int code, PGM_P type, PGM_P data, size_t size) {
    Reply *reply = reserveReply(code, type, size);
    if (!reply) { WebServer::send_P(code, type, data, size); return; }
    reply->asset = data;
  }

  void sendJson(String &&body) {
    Reply *reply = reserveReply(200, "application/json", body.length());
    if (!reply) { send(200, "application/json", body); return; }
    reply->body = std::move(body);
  }

  template <size_t N>
  void sendJsonParts(const char *const (&parts)[N]) {
    size_t size = 0;
    for (const char *part : parts) size += strlen(part);
    Reply *reply = reserveReply(200, "application/json", size);
    if (!reply) {
      setContentLength(size);
      send(200, "application/json", "");
      for (const char *part : parts) sendContent_P(part);
      return;
    }
    reply->parts = parts;
    reply->partSize = strlen(parts[0]);
  }

  void handleClient() override {
    bool hasRoom = !_replies;
    if (_replies) {
      const uint32_t now = millis();
      for (size_t i = 0; i < kSlots; ++i) {
        Reply &reply = _replies[i];
        if (reply.client.fd() >= 0) pump(reply, now);
        if (reply.client.fd() < 0) hasRoom = true;
      }
    }
    if (hasRoom) WebServer::handleClient();
  }

 private:
  static constexpr size_t kSlots = 3;
  static constexpr size_t kSendBytes = 1440;
  static constexpr uint32_t kIdleMs = 15000;

  struct Reply {
    NetworkClient client;
    String header, body;
    const char *asset = nullptr;
    const char *const *parts = nullptr;
    size_t partSize = 0, partOffset = 0;
    size_t size = 0, sent = 0;
    uint32_t progressAt = 0;
  };

  std::unique_ptr<Reply[]> _replies;

  Reply *reserveReply(int code, const char *type, size_t size) {
    if (!_replies) _replies.reset(new (std::nothrow) Reply[kSlots]);
    if (!_replies) return nullptr;
    for (size_t i = 0; i < kSlots; ++i) {
      Reply &reply = _replies[i];
      if (reply.client.fd() >= 0) continue;
      setContentLength(size);
      _prepareHeader(reply.header, code, type, size);
      reply.client = client();
      reply.size = size;
      reply.progressAt = millis();
      return &reply;
    }
    return nullptr;
  }

  static void finish(Reply &reply) {
    reply.client.stop();
    reply = Reply{};
  }

  static void pump(Reply &reply, uint32_t now) {
    const size_t headerSize = reply.header.length();
    const size_t total = headerSize + reply.size;
    if (now - reply.progressAt >= kIdleMs || reply.sent == total) { finish(reply); return; }
    const bool header = reply.sent < headerSize;
    const char *data;
    size_t remaining;
    if (header) {
      data = reply.header.c_str() + reply.sent;
      remaining = headerSize - reply.sent;
    } else if (reply.parts) {
      data = *reply.parts + reply.partOffset;
      remaining = reply.partSize - reply.partOffset;
    } else {
      data = (reply.asset ? reply.asset : reply.body.c_str()) + reply.sent - headerSize;
      remaining = total - reply.sent;
    }
    const int written = trySocketWrite(reply.client.fd(), data, std::min(kSendBytes, remaining));
    if (written < 0) { finish(reply); return; }
    if (!written) return;
    reply.sent += written;
    reply.progressAt = now;
    if (reply.sent == total) { finish(reply); return; }
    if (!header && reply.parts) {
      reply.partOffset += written;
      if (reply.partOffset == reply.partSize) { reply.partOffset = 0; reply.partSize = strlen(*++reply.parts); }
    }
  }
};
