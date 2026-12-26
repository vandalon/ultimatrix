// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#include "Wled.h"
#include <LoopWebServer.h>
#include "GzipAsset.h"
#include "Console.h"
#include <DiskCache.h>
#include <NetworkBudget.h>
#include <NoticeImage.h>
#include <atomic>
#include <errno.h>
#include <unistd.h>
#include <esp_crt_bundle.h>
#include <esp_random.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>
#include <mbedtls/ssl.h>
#include <esp_heap_caps.h>
#include <mbedtls/base64.h>
#include <mbedtls/sha256.h>
#include <esp_mac.h>
#include <esp_chip_info.h>
#include <esp_rom_sys.h>
#include <esp_flash.h>
#include <Preferences.h>
#include "SearchVm.h"
#include <algorithm>
#include <memory>
#include <new>
#include <stdlib.h>
// GIF search goes through a Cloudflare Worker (repo ultimatrix-gifs-worker) that holds the KLIPY key; forks point this at their own Worker.
static const char kSearchHost[] = "ultimatrix-gifs.joris-05e.workers.dev";
void umSha256(const uint8_t *data, size_t len, uint8_t out[32]) { mbedtls_sha256(data, len, out, 0); }  // for SearchVm.h

// The canvas: a panel-sized RGB565 buffer that the drawing editor, WLED pixels and saved drawings write to,
// shown by the Paint effect. Its own small API (/api/canvas/...), independent of WLED's JSON protocol. Drawings are
// stored packed in the flash file system, up to 8 slots; a slot with several frames is an animation.
namespace wled {
namespace canvas {
UM_GZIP_ASSET(canvasHtmlGz, "canvas_html")

namespace {
#if CONFIG_IDF_TARGET_ESP32S3
constexpr int kMaxFrames = 128;  // imported frames live in PSRAM on the S3 (malloc over 4 KB goes there); the browser asks for this limit in GET /api/canvas
#else
constexpr int kMaxFrames = 64;
#endif
constexpr uint32_t kLegacyMagic = 0x31564357;  // "WCV1": 64x64
constexpr uint32_t kMagic = kRows == kHeight ? kLegacyMagic : 0x32564357;  // "WCV2": 64x32
constexpr int kFramePixels = kWidth * kRows;
constexpr int kFirstPixel = kWidth * kPaintTop;  // legacy editor coordinates
constexpr size_t kBufferBytes = kFramePixels * sizeof(uint16_t);
constexpr size_t kCanvasHeadroom = 8000;  // data heap that stays free after the canvas buffer itself
constexpr size_t kHeadroom = 28000;  // data heap (8-bit capable) that stays free after the canvas, a last-frame copy or an import frame is allocated; the clock normally runs with 15 to 50 KB

struct Header { uint32_t magic; uint8_t frames, reserved; uint16_t delay; char name[16]; };

LoopWebServer *srv = nullptr;
uint16_t *buf = nullptr;
// Indexed playback uses the first half of the canvas; the other half holds XOR deltas.
const uint8_t *rgbPalette = nullptr;
int paletteCount = 0;
bool indexedCanvas = false;
void materializeCanvas();
bool mounted = false, booted = false;
int shown = -1;  // saved drawing on show, unedited

// An imported animation lives in memory only: it goes when WLED lets go of the panel, so it never uses the flash
constexpr int kRamSlot = kDrawingSlots;
bool importingNow = false;  // an import is uploading: the panel shows a progress bar, not the half-built pictures
uint32_t importingAt = 0;
int importTotal = 0;
struct RamStore { uint8_t *frame[kMaxFrames]; uint16_t size[kMaxFrames]; int frames = 0; size_t bytes = 0; uint16_t delay = 100; } ram;

struct Animation { int slot = -1, frames = 0, index = 0; uint32_t nextAt = 0, delay = 100, offsets[kMaxFrames]; } anim;
uint32_t rateAt = 0, rateFrames = 0, lateMax = 0, lateCount = 0, decodeMaxUs = 0;
void resetRate() { rateAt = millis(); rateFrames = lateMax = lateCount = decodeMaxUs = 0; }
uint16_t *last = nullptr;  // the frame saved last, so the next one is stored as a difference; freed when the editor goes quiet
int lastSlot = -1, lastFrames = 0;
uint32_t lastAt = 0, cycleNext = 0;
int cycleLast = -1;

uint8_t *upload = nullptr;
size_t uploadSize = 0, uploadAt = 0;
void *allocateCanvasBytes(size_t bytes) {
#if CONFIG_IDF_TARGET_ESP32S3 && UM_PANEL_ROWS < 64
  return heap_caps_malloc_prefer(bytes, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_8BIT);
#else
  return malloc(bytes);
#endif
}

void freeUpload() { free(upload); upload = nullptr; uploadSize = uploadAt = 0; }

void freeLast() { free(last); last = nullptr; lastSlot = -1; }
void freeRam() {
  const size_t freed = ram.bytes + uploadSize;
  materializeCanvas();
  rgbPalette = nullptr; paletteCount = 0;
  freeUpload();
  for (int i = 0; i < ram.frames; ++i) {
    free(ram.frame[i]); ram.frame[i] = nullptr; ram.size[i] = 0;
  }
  ram.frames = 0; ram.bytes = 0;
  if (anim.slot == kRamSlot) { anim.slot = -1; anim.frames = 0; }
  if (shown == kRamSlot) shown = -1;
  if (lastSlot == kRamSlot) lastSlot = -1;
  if (freed) Serial.printf("[Canvas] freed %u frame bytes, free=%u block=%u\n", (unsigned)freed,
      (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
}
void trimLast(uint32_t now) { if (last && (int32_t)(now - lastAt - 15000) >= 0) freeLast(); }

bool mount() { if (!mounted) mounted = beginDiskCache(); return mounted; }
void path(int id, char *out) { snprintf(out, 16, "/cv%d.bin", id); }

bool readHeader(File &f, Header &h) {
  return f.read((uint8_t *)&h, sizeof(h)) == sizeof(h) && (h.magic == kMagic || h.magic == kLegacyMagic) && h.frames >= 1 && h.frames <= kMaxFrames;
}

// Legacy square animations on a short panel stay visible for deletion.
bool playable(const Header &h) { return h.magic == kMagic || h.frames == 1; }

// ---- Frames: u16 (byte count in the low 14 bits, mode in the top 2), then the payload ----
// RAM imports also use mode 3: one RGB888 palette, packed indexes or index runs/deltas.
// mode 0: runs of (count 1..255 u8, value u16). mode 1 (never the first frame): against the frame before it,
// either a run (count 1..127, value u16) or 128+n = "the next n pixels are unchanged". mode 2: the raw pixels.
constexpr uint16_t kLengthMask = 0x3FFF;

struct Sink {  // writes to a file, or only counts when there is none
  File *f; uint8_t *mem = nullptr; uint8_t chunk[96]; size_t used = 0, total = 0; bool ok = true;
  Sink() : f(nullptr) {}  // only counts
  explicit Sink(File *file) : f(file) {}
  explicit Sink(uint8_t *memory) : f(nullptr), mem(memory) {}
  void put(uint8_t b) { ++total; if (mem) { mem[total - 1] = b; return; } if (!f) return; chunk[used++] = b; if (used == sizeof(chunk)) flush(); }
  void flush() { if (f && used && f->write(chunk, used) != used) ok = false; used = 0; }
};

void encode(int mode, const uint16_t *pixels, const uint16_t *prev, Sink &out) {
  for (int i = 0; i < kFramePixels;) {
    if (mode == 2) { out.put(pixels[i] & 255); out.put(pixels[i] >> 8); ++i; continue; }
    const int limit = mode == 1 ? 127 : 255;
    int n = 1;
    if (mode == 1 && pixels[i] == prev[i]) {
      while (i + n < kFramePixels && n < limit && pixels[i + n] == prev[i + n]) ++n;
      out.put(128 + n);
    } else {
      while (i + n < kFramePixels && n < limit && pixels[i + n] == pixels[i]) ++n;
      out.put(n); out.put(pixels[i] & 255); out.put(pixels[i] >> 8);
    }
    i += n;
  }
}

// The smallest of the three codings; prev is the frame before this one, none for the first
size_t frameSize(const uint16_t *pixels, const uint16_t *prev, int &mode) {
  Sink a;
  encode(0, pixels, nullptr, a);
  size_t best = a.total;
  mode = 0;
  if (prev) { Sink d; encode(1, pixels, prev, d); if (d.total < best) { best = d.total; mode = 1; } }
  if (kBufferBytes < best) { best = kBufferBytes; mode = 2; }
  return best;
}

bool writeFrame(File &f, const uint16_t *pixels, const uint16_t *prev) {
  int mode;
  const size_t bytes = frameSize(pixels, prev, mode);
  const uint16_t head = (uint16_t)(bytes | mode << 14);
  if (f.write((const uint8_t *)&head, 2) != 2) return false;
  Sink out(&f);
  encode(mode, pixels, prev, out);
  out.flush();
  return out.ok;
}

struct Reader {
  File *f; const uint8_t *mem; size_t memAt = 0; uint8_t chunk[96]; size_t at = 0, have = 0; uint16_t left;
  Reader(File &file, uint16_t bytes) : f(&file), mem(nullptr), left(bytes) {}
  Reader(const uint8_t *memory, uint16_t bytes) : f(nullptr), mem(memory), left(bytes) {}
  int get() {
    if (mem) return left ? (--left, mem[memAt++]) : -1;
    if (at >= have) {
      const size_t want = left < sizeof(chunk) ? left : sizeof(chunk);
      if (!want || f->read(chunk, want) != want) return -1;
      have = want; at = 0; left -= want;
    }
    return chunk[at++];
  }
};

// out holds the frame before this one when the frame is a difference
bool decodeBody(Reader &in, int mode, uint16_t bytes, uint16_t *out, bool legacy = false) {
  const int first = legacy ? kFirstPixel : 0;
  const int pixels = legacy ? kPixels : kFramePixels;
  if (mode > 2 || (mode == 2 && bytes != pixels * 2) || (legacy && mode == 1)) return false;
  int at = 0;
  while (at < pixels) {
    const int n = mode == 2 ? 1 : in.get();
    if (n <= 0) return false;
    if (mode == 1 && n > 128) {
      at += n - 128;
      if (at > pixels) return false;
      continue;
    }
    const int lo = in.get(), hi = in.get();
    if (hi < 0 || at + n > pixels) return false;
    const int end = std::min(at + n, first + kFramePixels);
    for (int i = std::max(at, first); i < end; ++i) out[i - first] = lo | hi << 8;
    at += n;
  }
  return !in.left && in.at == in.have;
}

bool readFrame(File &f, uint16_t *out, bool legacy = false, bool first = false) {
  uint16_t head;
  if (f.read((uint8_t *)&head, 2) != 2 || (first && head >> 14 == 1)) return false;
  Reader in(f, head & kLengthMask);
  return decodeBody(in, head >> 14, head & kLengthMask, out, legacy);
}

// RAM-only mode 3: flags, optional u16 palette count + RGB888 palette, then indexes.
// Flag bit 2 makes LZ data XOR differences against the preceding frame.
// Flags bit 7 introduces the palette; low bits: 0 packed, 1 runs, 2 delta runs/skips, 3 LZ.
// Validate before touching the displayed frame, including indexes in skipped regions.
bool readIndexed(const uint8_t *blob, size_t size, bool apply) {
  if (!buf || size < 3) return false;
  size_t at = 2;
  const int flags = blob[at++], coding = flags & 3;
  const bool difference = flags & 4;
  if ((flags & ~0x87) || (difference && (coding != 3 || (flags & 128)))) return false;
  const uint8_t *palette = rgbPalette;
  int colors = paletteCount;
  if (flags & 128) {
    if (at + 2 > size || coding == 2) return false;
    colors = blob[at] | blob[at + 1] << 8; at += 2;
    if (colors < 1 || colors > 256 || at + colors * 3 > size) return false;
    palette = blob + at; at += colors * 3;
  } else if (!palette || !indexedCanvas) return false;
  auto *indexes = reinterpret_cast<uint8_t *>(buf);
  int pixel = 0;
  if (coding == 0) {
    int bits = 1;
    while ((1 << bits) < colors) ++bits;
    if (size - at != (kFramePixels * bits + 7) / 8) return false;
    uint32_t pending = 0; int available = 0;
    while (pixel < kFramePixels) {
      while (available < bits) { pending |= (uint32_t)blob[at++] << available; available += 8; }
      const int index = pending & ((1 << bits) - 1);
      pending >>= bits; available -= bits;
      if (index >= colors) return false;
      if (apply) indexes[pixel] = index;
      ++pixel;
    }
  } else if (coding == 3) {
    // XOR differences decode into the unused half of the canvas.
    // This preserves the previous indexes until the complete result has been validated.
    uint8_t *decoded = difference ? indexes + kFramePixels : indexes;
    while (pixel < kFramePixels && at < size) {
      const int token = blob[at++];
      if (token < 128) {
        const int count = token + 1;
        if (at + count > size || pixel + count > kFramePixels) return false;
        for (int i = 0; i < count; ++i) {
          const int index = blob[at++];
          if (!difference && index >= colors) return false;
          if (apply || difference) decoded[pixel] = index;
          ++pixel;
        }
      } else {
        const int count = token - 128 + 3;
        if (at + 2 > size || pixel + count > kFramePixels) return false;
        const int distance = blob[at] | blob[at + 1] << 8; at += 2;
        if (distance < 1 || distance > pixel) return false;
        for (int i = 0; i < count; ++i) {
          if (apply || difference) decoded[pixel] = decoded[pixel - distance];
          ++pixel;
        }
      }
    }
  } else {
    while (pixel < kFramePixels && at < size) {
      const int n = blob[at++];
      if (coding == 2 && n > 128) {
        const int count = n - 128;
        if (pixel + count > kFramePixels) return false;
        pixel += count;
      } else {
        if (!n || (coding == 2 && n > 127) || at >= size || pixel + n > kFramePixels) return false;
        const int index = blob[at++];
        if (index >= colors) return false;
        if (apply) memset(indexes + pixel, index, n);
        pixel += n;
      }
    }
  }
  if (pixel != kFramePixels || at != size) return false;
  if (difference) {
    const uint8_t *delta = indexes + kFramePixels;
    for (int i = 0; i < kFramePixels; ++i)
      if ((indexes[i] ^ delta[i]) >= colors) return false;
    if (apply)
      for (int i = 0; i < kFramePixels; ++i) indexes[i] ^= delta[i];
  }
  if (apply) { rgbPalette = palette; paletteCount = colors; indexedCanvas = true; }
  return true;
}

void materializeCanvas() {
  if (!indexedCanvas || !buf || !rgbPalette) return;
  const auto *indexes = reinterpret_cast<const uint8_t *>(buf);
  for (int i = kFramePixels - 1; i >= 0; --i) {
    const uint8_t *c = rgbPalette + indexes[i] * 3;
    buf[i] = (c[0] & 0xF8) << 8 | (c[1] & 0xFC) << 3 | c[2] >> 3;
  }
  indexedCanvas = false;
}

bool readMem(const uint8_t *blob, uint16_t *out) {
  const uint16_t head = blob[0] | blob[1] << 8;
  if (head >> 14 == 3) return out == buf && readIndexed(blob, (head & kLengthMask) + 2, true);
  indexedCanvas = false;
  Reader in(blob + 2, head & kLengthMask);
  return decodeBody(in, head >> 14, head & kLengthMask, out);
}

size_t slotBytes(int id) {  // the saved file's size, before the filesystem rounds it up to whole blocks
  char name[16];
  path(id, name);
  File f = LittleFS.open(name, "r");
  const size_t size = f ? f.size() : 0;
  if (f) f.close();
  return size;
}
bool slotInfo(int id, Header &h) {
  if (!mount()) return false;
  char name[16];
  path(id, name);
  File f = LittleFS.open(name, "r");
  if (!f) return false;
  const bool ok = readHeader(f, h);
  f.close();
  return ok;
}

// Opens a slot, notes where each frame starts and decodes the first one into out
bool openSlot(int id, uint16_t *out) {
  if (id < 0 || id >= kDrawingSlots || !mount()) return false;
  char name[16];
  path(id, name);
  File f = LittleFS.open(name, "r");
  Header h;
  if (!f || !readHeader(f, h) || !playable(h)) { if (f) f.close(); return false; }
  Animation next;
  next.slot = id; next.frames = h.frames; next.delay = h.delay < 20 ? 20 : h.delay;
  for (int i = 0; i < h.frames; ++i) {
    next.offsets[i] = f.position();
    uint16_t head;
    if (f.read((uint8_t *)&head, 2) != 2 || (head & kLengthMask) > f.size() - f.position() || !f.seek(f.position() + (head & kLengthMask))) { f.close(); return false; }
  }
  const bool ok = f.seek(next.offsets[0]) && readFrame(f, out, h.magic != kMagic, true);
  f.close();
  if (ok) { anim = next; resetRate(); }
  return ok;
}

bool showFrame(int index) {
  if (!buf || anim.slot < 0) return false;
  if (anim.slot == kRamSlot) return index < ram.frames && readMem(ram.frame[index], buf);
  char name[16];
  path(anim.slot, name);
  File f = LittleFS.open(name, "r");
  const bool ok = f && f.seek(anim.offsets[index]) && readFrame(f, buf);
  if (f) f.close();
  return ok;
}

void sanitize(const String &in, char *out) {
  size_t n = 0;
  for (size_t i = 0; i < in.length() && n < 15; ++i) {
    const char c = in[i];
    if (isalnum((unsigned char)c) || c == ' ' || c == '-' || c == '_' || c == '.') out[n++] = c;
  }
  out[n] = 0;
}

inline uint16_t pack(uint8_t r, uint8_t g, uint8_t b) { return (r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3; }

// ---- HTTP ----
void json(int status, const String &body) { srv->sendHeader("Cache-Control", "no-store"); srv->send(status, "application/json", body); }
void message(int status, const char *text) {
  if (status >= 400) consoleLog("[Canvas] %d: %s\n", status, text);
  json(status, String("{\"message\":\"") + text + "\"}");
}

// Who writes to the canvas: a line whenever the writer changes or after a quiet spell, plus every clear, save, load and delete (serial)
void noteWriter(const char *what) {
  static uint32_t lastIp = 0, lastAt = 0;
  const uint32_t ip = (uint32_t)srv->client().remoteIP();
  const uint32_t now = millis();
  if (ip != lastIp || (int32_t)(now - lastAt) > 3000 || what[0] == '!') {
    Serial.printf("[Canvas] %s from %u.%u.%u.%u (shown=%d frames=%d ram=%d free=%u block=%u)\n", what[0] == '!' ? what + 1 : what, (unsigned)(ip & 255), (unsigned)(ip >> 8 & 255), (unsigned)(ip >> 16 & 255), (unsigned)(ip >> 24), shown, anim.frames, ram.frames, (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    lastIp = ip;
  }
  lastAt = now;
}

// Nothing may draw over a playing animation: a page that still holds an older picture would put it back over the new one
bool playing() { return anim.slot == kRamSlot && anim.frames > 1 && shown == kRamSlot; }

// Short of memory: refuse the request that would allocate (its body, a frame blob) before it pushes the heap into allocation failures
bool lowMemory() {
  if (heap_caps_get_free_size(MALLOC_CAP_8BIT) >= 9000) return false;
  noteWriter("!refused, low memory");
  message(503, "The clock is short of memory right now: try again in a moment.");
  return true;
}

// Predict room before uploading: retain the runtime reserve plus a small allowance
// for request strings and allocator overhead. Every frame is checked again on arrival.
long importRoom() {
  long room = (long)heap_caps_get_free_size(MALLOC_CAP_8BIT) - (long)kHeadroom - (buf ? 0 : (long)kBufferBytes);
  room -= 2048;  // the status GET has a smaller request footprint than frame POSTs
  return room > 0 ? room : 0;
}

bool frameFits(size_t bytes) {
  return heap_caps_get_free_size(MALLOC_CAP_8BIT) >= bytes + kHeadroom &&
         heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) >= bytes + 256;
}

void info() {
  trimLast(millis());
  String out = String("{\"active\":") + (buf ? "true" : "false") + ",\"slot\":" + shown + ",\"cycle\":" + options().cycleSec + ",\"frames\":" + (anim.frames > 1 ? anim.frames : 1) + ",\"room\":" + importRoom() + ",\"maxFrames\":" + kMaxFrames + ",\"animations\":true,\"rows\":" + kRows +
               ",\"importBytes\":" + ram.bytes + ",\"headroom\":" + kHeadroom +
               ",\"free\":" + (mount() ? (int)(LittleFS.totalBytes() - LittleFS.usedBytes()) : 0) + ",\"total\":" + (mount() ? (int)LittleFS.totalBytes() : 0) + ",\"slots\":[";
  bool first = true;
  for (int id = 0; id < kDrawingSlots; ++id) {
    Header h;
    if (!slotInfo(id, h)) continue;
    char name[17];
    memcpy(name, h.name, 16); name[16] = 0;
    out += String(first ? "" : ",") + "{\"id\":" + id + ",\"name\":\"" + name + "\",\"frames\":" + h.frames + ",\"delay\":" + h.delay + ",\"bytes\":" + (unsigned)slotBytes(id) + (playable(h) ? "}" : ",\"playable\":false}");
    first = false;
  }
  if (ram.frames) out += String(first ? "" : ",") + "{\"id\":" + kRamSlot + ",\"name\":\"Import\",\"frames\":" + ram.frames + ",\"delay\":" + ram.delay + "}";
  json(200, out + "]}");
}

void open() {
  inputActivity();
  const bool fresh = !buf;
  State &s = state();
  s.on = true;
  s.fx = kPaintEffect;
  lookChanged();
  if (!buffer(true)) { message(503, "The clock is still busy with its data feeds or short of memory: try again in a moment."); return; }
  if (fresh) { memset(buf, 0, kBufferBytes); indexedCanvas = false; shown = -1; anim.frames = 0; }
  info();
}

// The whole buffer as base64 of little-endian RGB565, in chunks
void pixels() {
  Serial.printf("[Canvas] readback start: free=%u block=%u\n",
      (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  uint16_t *b = buffer(false);
  srv->setContentLength(CONTENT_LENGTH_UNKNOWN);
  srv->sendHeader("Cache-Control", "no-store");
  srv->send(200, "text/plain", "");
  char text[1100]; uint8_t raw[768];
  for (size_t at = 0; at < kPixels * 2; at += sizeof(raw)) {
    const size_t count = std::min(sizeof(raw), kPixels * 2 - at);
    for (size_t i = 0; i < count; i += 2) {
      const int pixel = (at + i) / 2 - kFirstPixel;
      uint16_t color = 0;
      if (b && (unsigned)pixel < kFramePixels) {
        if (indexedCanvas) {
          const uint8_t *c = rgbPalette + reinterpret_cast<uint8_t *>(b)[pixel] * 3;
          color = pack(c[0], c[1], c[2]);
        } else color = b[pixel];
      }
      raw[i] = color & 255; raw[i + 1] = color >> 8;
    }
    size_t written = 0;
    mbedtls_base64_encode((unsigned char *)text, sizeof(text), &written, raw, count);
    srv->sendContent(text, written);
  }
  srv->sendContent("");
  Serial.println("[Canvas] readback complete");
}

// Deltas: "index:rrggbb;index:rrggbb;..."
void deltas() {
  inputActivity();
  if (lowMemory()) return;
  if (playing()) { noteWriter("blocked pixels"); message(409, "An animation is playing: press Clear before drawing."); return; }
  noteWriter("pixels");
  if (!buffer(true)) { message(503, "Not enough memory for the canvas."); return; }
  const String &body = srv->arg("plain");  // a reference: a copy would double the heap this request needs
  const char *p = body.c_str();
  int count = 0;
  while (*p) {
    char *end;
    const long index = strtol(p, &end, 10);
    if (*end != ':') break;
    const unsigned long rgb = strtoul(end + 1, &end, 16);
    if (index >= 0 && index < kPixels) { setPixel(index, rgb >> 16, rgb >> 8, rgb); ++count; }
    p = *end == ';' ? end + 1 : end;
    if (end == p && *p) break;
  }
  json(200, String("{\"pixels\":") + count + "}");
}

// Whole rows: ?y=first row, body = base64 of the rows' RGB565 (up to 16 rows)
void rows() {
  inputActivity();
  if (lowMemory()) return;
  if (playing()) { noteWriter("blocked rows"); message(409, "An animation is playing: press Clear before drawing."); return; }
  noteWriter("rows");
  uint16_t *b = buffer(true);
  if (!b) { message(503, "Not enough memory for the canvas."); return; }
  const int y = srv->arg("y").toInt();
  const String &body = srv->arg("plain");
  uint8_t raw[16 * kWidth * 2 + 4];
  size_t written = 0;
  if (y < 0 || y >= kHeight || mbedtls_base64_decode(raw, sizeof(raw), &written, (const uint8_t *)body.c_str(), body.length()) != 0 || written == 0 || written % (kWidth * 2) || y + (int)(written / (kWidth * 2)) > kHeight) {
    message(400, "Send 1 to 16 whole rows.");
    return;
  }
  materializeCanvas();
  const int first = std::max(y, kPaintTop);
  const int end = std::min(y + (int)(written / (kWidth * 2)), kPaintTop + kRows);
  if (first < end) memcpy(b + (first - kPaintTop) * kWidth, raw + (first - y) * kWidth * 2, (end - first) * kWidth * 2);
  shown = -1; anim.frames = 0;
  json(200, "{}");
}

void clear() {
  inputActivity();
  noteWriter("!clear");
  uint16_t *b = buffer(true);
  if (!b) { message(503, "Not enough memory for the canvas."); return; }
  indexedCanvas = false;
  memset(b, 0, kBufferBytes);
  shown = -1; anim.frames = 0;
  json(200, "{}");
}

void saveRam();

// Stores the buffer: ?slot=N&name=..&delay=ms starts the drawing, &append=1 adds it as the next frame of the animation
void save() {
  if (indexedCanvas && playing()) { message(409, "Clear the imported animation before saving editor frames."); return; }
  if (kRows < kHeight && (srv->hasArg("ram") || srv->hasArg("append"))) { message(404, "Multi-frame drawing edits are unavailable on a 64x32 panel."); return; }
  materializeCanvas();
  if (srv->hasArg("ram")) { saveRam(); return; }
  const int id = srv->arg("slot").toInt();
  if (!buf || id < 0 || id >= kDrawingSlots) { message(400, "Choose a slot from 1 to 8."); return; }
  if (!mount()) { message(503, "The flash file system is not available."); return; }
  const bool append = srv->hasArg("append");
  char file[16];
  path(id, file);
  Header h{kMagic, 1, 0, (uint16_t)constrain(srv->arg("delay").toInt() ? srv->arg("delay").toInt() : 100, 20, 60000), {}};
  File f;
  const uint16_t *prev = nullptr;
  size_t oldSize = 0;  // append: where the new frame starts, so a failed write leaves the earlier frames intact
  if (append) {
    f = LittleFS.open(file, "r+");
    Header old;
    if (!f || !readHeader(f, old) || old.frames >= 24 || (old.frames + 1) * old.delay > 5000) { if (f) f.close(); message(400, "That drawing has no room for more frames."); return; }
    if (!(last && lastSlot == id && lastFrames == old.frames) && heap_caps_get_free_size(MALLOC_CAP_8BIT) >= kBufferBytes + kHeadroom) {
      if (!last) last = (uint16_t *)malloc(kBufferBytes);
      lastSlot = -1;
      if (last && f.seek(sizeof(Header))) {  // rebuild the last frame by replaying the stored ones
        bool whole = true;
        for (int i = 0; i < old.frames && whole; ++i) whole = readFrame(f, last);
        if (whole) { lastSlot = id; lastFrames = old.frames; }
      }
    }
    if (last && lastSlot == id && lastFrames == old.frames) prev = last;
    h = old; ++h.frames;
    oldSize = f.size();
    f.seek(oldSize);
  }
  int mode;
  const size_t need = frameSize(buf, prev, mode) + 4096;
  if (LittleFS.totalBytes() - LittleFS.usedBytes() + (append || !LittleFS.exists(file) ? 0 : 12288) < need) { if (f) f.close(); message(507, "Not enough storage left: remove a drawing first."); return; }
  if (!append) {
    char name[16];
    sanitize(srv->arg("name"), name);
    memcpy(h.name, name[0] ? name : "Drawing", 16);
    f = LittleFS.open(file, "w");
    if (f) f.write((const uint8_t *)&h, sizeof(h));
  }
  bool ok = f && writeFrame(f, buf, prev);
  bool headerTorn = false;
  if (ok && append) { f.seek(0); ok = f.write((const uint8_t *)&h, sizeof(h)) == sizeof(h); headerTorn = !ok; }
  if (f) f.close();
  // A failed new drawing is removed. A failed append is cut back to the frames it had; only when that is not possible (or the header itself was torn) is the drawing removed
  if (!ok) {
    const String full = String(LittleFS.mountpoint()) + file;
    if (!append || headerTorn || truncate(full.c_str(), oldSize) != 0) LittleFS.remove(file);
  }
  if (!ok) { message(500, "Could not store the drawing."); return; }
  if (!last && heap_caps_get_free_size(MALLOC_CAP_8BIT) >= kBufferBytes + kHeadroom) last = (uint16_t *)malloc(kBufferBytes);
  if (last) { memcpy(last, buf, kBufferBytes); lastSlot = id; lastFrames = h.frames; lastAt = millis(); }
  shown = id; options().paintSlot = id; touched();
  openSlot(id, buf);  // note the frame offsets for playback; the buffer already holds the first frame's look
  info();
}

bool loadRam();

// Explicitly keep the played import. Five seconds maximum; preflight before touching a saved slot.
void keep() {
  const int id = srv->arg("slot").toInt();
  if (id < 0 || id >= kDrawingSlots || !ram.frames || importingNow || shown != kRamSlot || !buf) { message(400, "Play an imported animation and choose a free slot first."); return; }
  Header existing;
  if (slotInfo(id, existing)) { message(409, "That slot is occupied. Choose an empty slot."); return; }
  if (!mount()) { message(503, "Storage is unavailable."); return; }
  LittleFS.remove("/canvas-save.tmp");  // recover an interrupted save; occupied slots are never touched
  if (heap_caps_get_free_size(MALLOC_CAP_8BIT) < kBufferBytes + kCanvasHeadroom) { message(507, "Not enough memory to save this animation."); return; }
  std::unique_ptr<uint16_t[]> pixels(new (std::nothrow) uint16_t[kFramePixels]);
  if (!pixels) { message(507, "Not enough memory to save this animation."); return; }
  const int frames = std::min(24, std::min(ram.frames, std::max(1, 5000 / (int)ram.delay)));
  Header h{kMagic, (uint8_t)frames, 0, (uint16_t)std::min(5000, (int)ram.delay), {}};
  sanitize(srv->arg("name"), h.name);
  if (!h.name[0]) strlcpy(h.name, "Saved GIF", sizeof(h.name));
  if (!strncmp(h.name, "Import", 6)) { message(400, "Choose a name that does not start with Import."); return; }
  std::unique_ptr<uint16_t[]> previous;
  if (heap_caps_get_free_size(MALLOC_CAP_8BIT) >= kBufferBytes + kCanvasHeadroom) previous.reset(new (std::nothrow) uint16_t[kFramePixels]);
  auto decode = [&](int i) {
    if (!readMem(ram.frame[i], buf)) return false;
    if (indexedCanvas && rgbPalette) {
      const uint8_t *indexes = reinterpret_cast<uint8_t *>(buf);
      for (int n = 0; n < kFramePixels; n++) {
        const uint8_t *c = rgbPalette + indexes[n] * 3;
        pixels[n] = pack(c[0], c[1], c[2]);
      }
    } else memcpy(pixels.get(), buf, kBufferBytes);
    return true;
  };
  size_t need = sizeof(h);
  bool ok = true;
  for (int i = 0; i < frames && ok; i++) {
    ok = decode(i);
    int mode; if (ok) need += 2 + frameSize(pixels.get(), i && previous ? previous.get() : nullptr, mode);
    if (ok && previous) memcpy(previous.get(), pixels.get(), kBufferBytes);
    delay(1);
  }
  const size_t free = LittleFS.totalBytes() - LittleFS.usedBytes();
  if (srv->hasArg("estimate")) {
    loadRam();
    if (!ok) { message(400, "Could not decode the played animation."); return; }
    json(200, String("{\"bytes\":") + need + ",\"free\":" + free + ",\"frames\":" + frames + ",\"fits\":" + (free >= need + 8192 ? "true" : "false") + "}");
    return;
  }
  if (!ok || free < need + 8192) {
    loadRam(); message(507, "Animation does not fit. Trim it or remove a saved item."); return;
  }
  File f = LittleFS.open("/canvas-save.tmp", "w");
  ok = f && f.write((const uint8_t *)&h, sizeof(h)) == sizeof(h);
  for (int i = 0; i < frames && ok; i++) {
    ok = decode(i) && writeFrame(f, pixels.get(), i && previous ? previous.get() : nullptr);
    if (ok && previous) memcpy(previous.get(), pixels.get(), kBufferBytes);
    delay(1);
  }
  if (f) f.close();
  char dest[16]; path(id, dest);
  if (ok) ok = LittleFS.rename("/canvas-save.tmp", dest);
  if (!ok) LittleFS.remove("/canvas-save.tmp");
  loadRam();
  if (!ok) { message(500, "Could not save the animation."); return; }
  consoleLog("[Canvas] Saved \"%s\" to slot %d (%d frames, about %u bytes)\n", h.name, id + 1, frames, (unsigned)need);
  info();
}

// ?ram=1: the buffer becomes the next frame of the imported animation in memory (&append=1), or its first; playback starts with slot 8
void saveRam() {
  if (ram.frames && (ram.frame[0][1] >> 6) == 3 && srv->hasArg("append")) {
    message(409, "Clear the imported animation before adding editor frames."); return;
  }
  materializeCanvas();
  if (lowMemory()) return;
  if (srv->hasArg("total")) importTotal = srv->arg("total").toInt();
  noteWriter(srv->hasArg("append") ? "save frame" : "!save first frame");
  if (!buf) { message(400, "Open the canvas first."); return; }
  const bool append = srv->hasArg("append");
  if (!append) freeRam();
  else if (!ram.frames || ram.frames >= kMaxFrames) { message(400, "That drawing has no room for more frames."); return; }
  const uint16_t delay = (uint16_t)constrain(srv->arg("delay").toInt() ? srv->arg("delay").toInt() : 100, 20, 60000);
  const uint16_t *prev = nullptr;
  if (append) {
    if (!(last && lastSlot == kRamSlot && lastFrames == ram.frames) && heap_caps_get_free_size(MALLOC_CAP_8BIT) >= kBufferBytes + kHeadroom) {
      if (!last) last = (uint16_t *)malloc(kBufferBytes);
      lastSlot = -1;
      if (last) {  // rebuild the last frame by replaying the stored ones
        bool whole = true;
        for (int i = 0; i < ram.frames && whole; ++i) whole = readMem(ram.frame[i], last);
        if (whole) { lastSlot = kRamSlot; lastFrames = ram.frames; }
      }
    }
    if (last && lastSlot == kRamSlot && lastFrames == ram.frames) prev = last;
  }
  int mode;
  const size_t bytes = frameSize(buf, prev, mode);
  if (!frameFits(bytes + 2)) { message(507, "Not enough memory for more frames."); return; }
  uint8_t *blob = (uint8_t *)malloc(bytes + 2);
  if (!blob) { message(507, "Not enough memory for more frames."); return; }
  const uint16_t head = (uint16_t)(bytes | mode << 14);
  blob[0] = head & 255; blob[1] = head >> 8;
  Sink out(blob + 2);
  encode(mode, buf, prev, out);
  ram.frame[ram.frames] = blob; ram.size[ram.frames] = bytes + 2; ++ram.frames; ram.bytes += bytes + 2; ram.delay = delay;
  if (!last && heap_caps_get_free_size(MALLOC_CAP_8BIT) >= kBufferBytes + kHeadroom) last = (uint16_t *)malloc(kBufferBytes);
  if (last) { memcpy(last, buf, kBufferBytes); lastSlot = kRamSlot; lastFrames = ram.frames; lastAt = millis(); }
  json(200, String("{\"frames\":") + ram.frames + ",\"bytes\":" + ram.bytes + "}");
}

// Browser-compressed frames arrive in small chunks to bound WebServer body allocations.
void frameChunk() {
  inputActivity();
  if (lowMemory()) return;
  if (playing() || !importingNow || !buf) { message(409, "Start an import first."); return; }
  const int offset = srv->arg("offset").toInt(), size = srv->arg("size").toInt();
  if (size < 3 || size > (int)kBufferBytes + 2 || offset < 0) { message(400, "Invalid frame size."); return; }
  const String &body = srv->arg("plain");
  uint8_t chunk[1536]; size_t count = 0;
  if (body.length() > 2048 || mbedtls_base64_decode(chunk, sizeof(chunk), &count, (const uint8_t *)body.c_str(), body.length()) != 0 || !count || offset + count > (size_t)size) {
    message(400, "Invalid frame chunk."); return;
  }
  if (!offset) {
    freeUpload(); freeLast();
    if (srv->hasArg("first")) freeRam();
    if (ram.frames >= kMaxFrames || !frameFits(size)) {
      message(507, "Not enough memory for more frames."); return;
    }
    upload = (uint8_t *)allocateCanvasBytes(size);
    if (!upload) { message(507, "Not enough memory for more frames."); return; }
    uploadSize = size;
  }
  if (!upload || uploadSize != (size_t)size || uploadAt != (size_t)offset) { message(409, "Restart the frame upload."); return; }
  memcpy(upload + uploadAt, chunk, count); uploadAt += count; importingAt = millis();
  if (uploadAt == uploadSize) {
    const uint16_t head = upload[0] | upload[1] << 8;
    const int mode = head >> 14;
    const bool mixed = ram.frames && ((mode == 3) != ((ram.frame[0][1] >> 6) == 3));
    if ((head & kLengthMask) != uploadSize - 2 || mixed || (!ram.frames && mode == 1) ||
        (mode == 3 && ((!ram.frames) != !!(upload[2] & 128)))) {
      freeUpload(); message(400, "Invalid frame encoding."); return;
    }
    Reader in(upload + 2, uploadSize - 2);
    const bool valid = mode == 3 ? readIndexed(upload, uploadSize, false) : decodeBody(in, mode, uploadSize - 2, buf);
    if (!valid) {
      freeUpload(); message(400, "Invalid frame pixels."); return;
    }
    if (mode == 3) readIndexed(upload, uploadSize, true);
    else indexedCanvas = false;
    ram.frame[ram.frames] = upload; ram.size[ram.frames] = uploadSize;
    ++ram.frames; ram.bytes += uploadSize;
    upload = nullptr; uploadSize = uploadAt = 0;
    ram.delay = (uint16_t)constrain(srv->arg("delay").toInt(), 20, 60000);
    importTotal = srv->arg("total").toInt();
  }
  json(200, "{}");
}

bool loadRam() {
  freeUpload();
  uint16_t *p = buffer(true);
  if (!p || !ram.frames || !readMem(ram.frame[0], p)) return false;
  anim.slot = kRamSlot; anim.frames = ram.frames; anim.index = 0; anim.delay = ram.delay < 20 ? 20 : ram.delay;
  anim.nextAt = millis() + anim.delay;
  shown = kRamSlot;
  resetRate();
  importingNow = false;
  Serial.printf("[Canvas] playback ready: %d frames, delay=%u ms\n", ram.frames, (unsigned)anim.delay);
  touched();
  return true;
}

void slot() {
  inputActivity();
  const int id = srv->arg("slot").toInt();
  noteWriter(srv->arg("op") == "delete" ? "!delete slot" : "!load slot");
  if (id == kRamSlot) {
    if (srv->arg("op") == "delete") { freeRam(); freeLast(); importingNow = srv->hasArg("import"); importingAt = millis(); importTotal = 0; info(); return; }  // the last-frame copy goes too: the memory is wanted back
    state().fx = kPaintEffect; state().on = true; lookChanged();
    if (!loadRam()) { message(404, "That slot is empty."); return; }
    info();
    return;
  }
  if (id < 0 || id >= kDrawingSlots) { message(400, "Choose a slot from 1 to 8."); return; }
  if (srv->arg("op") == "delete") {
    if (mount()) { char file[16]; path(id, file); LittleFS.remove(file); consoleLog("[Canvas] Slot %d deleted\n", id + 1); }
    if (shown == id) { shown = -1; anim.frames = 0; }
    if (options().paintSlot == id) { options().paintSlot = 255; touched(); }
    info();
    return;
  }
  Header stored;
  if (slotInfo(id, stored) && !playable(stored)) { message(404, "This saved 64x64 animation needs a 64x64 panel."); return; }
  state().fx = kPaintEffect; state().on = true; lookChanged();
  if (!loadSlot(id)) { message(404, "That slot is empty."); return; }
  info();
}

// A small TLS client for the GIF search. The Arduino one cannot ask the server for small records (max_fragment_length), which saves most of the
// 16 KB receive buffer; a server that ignores the request just sends full records, so nothing breaks.
struct Tls {
  int sock = -1;
  bool up = false;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config conf;
  Tls() { mbedtls_ssl_init(&ssl); mbedtls_ssl_config_init(&conf); }
  ~Tls() { if (up) mbedtls_ssl_close_notify(&ssl); if (sock >= 0) ::close(sock); mbedtls_ssl_free(&ssl); mbedtls_ssl_config_free(&conf); }
  static int sendBytes(void *ctx, const unsigned char *b, size_t n) {
    const int r = ::send(*(int *)ctx, b, n, 0);
    return r >= 0 ? r : (errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_INTERNAL_ERROR);
  }
  static int recvBytes(void *ctx, unsigned char *b, size_t n) {
    const int r = ::recv(*(int *)ctx, b, n, 0);
    return r >= 0 ? r : (errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_INTERNAL_ERROR);
  }
  static int random(void *, unsigned char *b, size_t n) { esp_fill_random(b, n); return 0; }
  // frag: MBEDTLS_SSL_MAX_FRAG_LEN_*: the record size asked of the server
  bool open(const char *host, uint16_t port, int frag, uint32_t timeoutMs) {
    addrinfo hints = {}, *res = nullptr;
    hints.ai_socktype = SOCK_STREAM;
    char portText[8];
    snprintf(portText, sizeof(portText), "%u", port);
    if (getaddrinfo(host, portText, &hints, &res) != 0 || !res) return false;
    sock = ::socket(res->ai_family, res->ai_socktype, 0);
    if (sock < 0) { freeaddrinfo(res); return false; }
    timeval tv = {(time_t)(timeoutMs / 1000), (suseconds_t)(timeoutMs % 1000 * 1000)};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    const bool connected = ::connect(sock, res->ai_addr, res->ai_addrlen) == 0;
    freeaddrinfo(res);
    if (!connected) return false;
    if (mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT)) return false;
    mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);  // the key travels in the request: the certificate must check out
    if (esp_crt_bundle_attach(&conf)) return false;
    mbedtls_ssl_conf_rng(&conf, random, nullptr);
    if (frag) mbedtls_ssl_conf_max_frag_len(&conf, (unsigned char)frag);
    if (mbedtls_ssl_setup(&ssl, &conf) || mbedtls_ssl_set_hostname(&ssl, host)) return false;
    mbedtls_ssl_set_bio(&ssl, &sock, sendBytes, recvBytes, nullptr);
    const uint32_t end = millis() + timeoutMs;
    int r;
    while ((r = mbedtls_ssl_handshake(&ssl)) != 0)
      if ((r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) || millis() > end) return false;
    return up = true;
  }
  bool write(const char *text) {
    size_t left = strlen(text);
    const uint32_t end = millis() + 8000;
    while (left) {
      const int r = mbedtls_ssl_write(&ssl, (const unsigned char *)text, left);
      if (r > 0) { text += r; left -= r; } else if ((r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) || millis() > end) return false;
    }
    return true;
  }
  int read(unsigned char *b, size_t n) {  // bytes, 0 = the server closed, -1 = error or nothing for 8 s
    const uint32_t end = millis() + 8000;
    for (;;) {
      const int r = mbedtls_ssl_read(&ssl, b, n);
      if (r >= 0) return r;
      if (r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) return 0;
      if ((r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) || millis() > end) return -1;
    }
  }
};

// GIF search is done by the browser, straight with the search Worker (repo ultimatrix-gifs-worker), which holds the KLIPY key. The Worker only answers clocks
// that have signed in: the clock makes a random id once, answers a challenge (a small program, run over facts about this clock, see SearchVm.h)
// and gets a token that lasts 5 to 10 hours. The page asks for it here, /api/canvas/auth, and signs every search with it.
struct SearchAuth {
  char id[33], token[65];
  uint32_t until = 0, lastTry = 0;  // millis: the token is good until, the last sign-in attempt
  bool have = false;
} searchAuth;

bool loadSearchId() {
  Preferences prefs;
  if (!prefs.begin("ultimatrix", false)) return false;
  String id = prefs.getString("searchId", "");
  if (id.length() != 32) {
    uint8_t raw[16];
    esp_fill_random(raw, sizeof(raw));
    id = "";
    for (uint8_t b : raw) { char hex[3]; snprintf(hex, sizeof(hex), "%02x", b); id += hex; }
    if (prefs.putString("searchId", id) == 0) { prefs.end(); return false; }
  }
  prefs.end();
  strlcpy(searchAuth.id, id.c_str(), sizeof(searchAuth.id));
  return true;
}

String base64url(const uint8_t *data, size_t len) {
  unsigned char out[160];
  size_t n = 0;
  if (mbedtls_base64_encode(out, sizeof(out), &n, data, len)) return String();
  String text;
  for (size_t i = 0; i < n && out[i] != '='; ++i) text += out[i] == '+' ? '-' : out[i] == '/' ? '_' : (char)out[i];
  return text;
}

size_t unbase64url(String text, uint8_t *out, size_t cap) {
  text.trim();
  text.replace('-', '+');
  text.replace('_', '/');
  while (text.length() % 4) text += '=';
  size_t n = 0;
  return mbedtls_base64_decode(out, cap, &n, (const unsigned char *)text.c_str(), text.length()) ? 0 : n;
}

// One HTTPS request to the search Worker. Returns the status (0 = no answer) and the start of the body.
// keep: a connection to reuse and, when the answer allows it, to keep for the next request (the handshake is the slow part, about 4 s).
int workerCall(const String &request, String &body, std::unique_ptr<Tls> *keep = nullptr) {
  const uint32_t t0 = millis();
  std::unique_ptr<Tls> own;
  std::unique_ptr<Tls> &tls = keep ? *keep : own;
  if (!tls) {
    tls.reset(new (std::nothrow) Tls);
    if (!tls || !tls->open(kSearchHost, 443, MBEDTLS_SSL_MAX_FRAG_LEN_4096, 8000)) { tls.reset(); return 0; }
    consoleLog("[GifAuth] connected after %u ms\n", (unsigned)(millis() - t0));
  }
  if (!tls->write(request.c_str())) { tls.reset(); return 0; }
  String raw;
  raw.reserve(512);
  unsigned char chunk[256];
  int split = -1;
  long want = -1;
  bool closing = false;
  for (int n; raw.length() < 1500 && (n = tls->read(chunk, sizeof(chunk))) > 0;) {
    raw.concat((const char *)chunk, (unsigned)n);
    if (split < 0 && (split = raw.indexOf("\r\n\r\n")) >= 0) {
      String head = raw.substring(0, split);
      head.toLowerCase();
      const int c = head.indexOf("content-length:");
      if (c >= 0) want = head.substring(c + 15).toInt();
      closing = head.indexOf("connection: close") >= 0;
    }
    if (split >= 0 && want >= 0 && (long)raw.length() >= split + 4 + want) break;  // all of it: do not wait for the server to hang up
  }
  consoleLog("[GifAuth] answer read, %u ms in total\n", (unsigned)(millis() - t0));
  body = split >= 0 ? raw.substring(split + 4) : String();
  if (!keep || want < 0 || closing || (long)body.length() < want) tls.reset();  // only a complete answer with a known length leaves a usable connection
  return raw.startsWith("HTTP/1.") ? raw.substring(9, 12).toInt() : 0;
}

// The token outlives a restart: it is kept with its expiry (seconds since 1970) so the first search after a restart needs no sign-in.
constexpr time_t kClockValid = 1700000000;  // the real time is known once it is later than this

void saveToken(uint32_t ttlSeconds) {
  const time_t now = time(nullptr);
  if (now < kClockValid || ttlSeconds < 60) return;
  Preferences prefs;
  if (!prefs.begin("ultimatrix", false)) return;
  prefs.putString("searchTok", String(searchAuth.token) + " " + (unsigned long)(now + ttlSeconds));
  prefs.end();
}

bool restoreToken() {
  const time_t now = time(nullptr);
  if (now < kClockValid || !loadSearchId()) return false;
  Preferences prefs;
  if (!prefs.begin("ultimatrix", true)) return false;
  const String saved = prefs.getString("searchTok", "");
  prefs.end();
  if (saved.length() < 66 || saved[64] != ' ') return false;
  for (int i = 0; i < 64; i++) if (!isxdigit(saved[i])) return false;
  const long left = (long)strtoul(saved.c_str() + 65, nullptr, 10) - (long)now;
  if (left < 300 || left > 12 * 3600) return false;  // nearly out, or not a value we wrote
  strlcpy(searchAuth.token, saved.substring(0, 64).c_str(), sizeof(searchAuth.token));
  searchAuth.until = millis() + (uint32_t)left * 1000UL;
  searchAuth.have = true;
  return true;
}

void forgetToken() {
  Preferences prefs;
  if (prefs.begin("ultimatrix", false)) { prefs.remove("searchTok"); prefs.end(); }
}

// Sign in with the Worker. Returns an error text, or nullptr when searchAuth holds a fresh token.
const char *signIn() {
  if (!loadSearchId()) return "Could not save the clock's search identity.";
  const uint32_t s0 = millis();
  struct FeedPark { ~FeedPark() { notice::holdFeeds(notice::HOLD_GIF_SEARCH, false); } } feedPark;  // the feeds resume when this is over
  notice::holdFeeds(notice::HOLD_GIF_SEARCH, true);  // their memory is what the secure connection needs
  for (int i = 0; i < 40 && heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < 24000; i++) vTaskDelay(pdMS_TO_TICKS(50));
  if (heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < 24000) return "Not enough memory to sign in right now.";
  consoleLog("[GifAuth] heap ready after %u ms (block %u)\n", (unsigned)(millis() - s0), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));

  String body;
  std::unique_ptr<Tls> link;  // the first request's connection, reused for the second
  if (workerCall(String("GET /c HTTP/1.1\r\nHost: ") + kSearchHost + "\r\nUser-Agent: ultimatrix\r\nConnection: keep-alive\r\n\r\n", body, &link) != 200) return "Could not reach the search service.";
  uint8_t challenge[300];
  const size_t cl = unbase64url(body, challenge, sizeof(challenge));
  if (cl < 31 || (cl - 28) % 3) return "The search service answered something unexpected.";

  uint32_t flashBytes = 0;
  esp_flash_get_size(nullptr, &flashBytes);
  uint8_t facts[25];
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  esp_chip_info_t chip;
  esp_chip_info(&chip);
  memcpy(facts, mac, 3);
  facts[3] = (uint8_t)chip.model;
  facts[4] = (uint8_t)std::min(255, (chip.revision / 100) * 16 + (chip.revision % 100 & 15));
  facts[5] = (uint8_t)std::min<uint32_t>(255, flashBytes >> 20);
  facts[6] = (uint8_t)std::min<uint32_t>(255, esp_rom_get_cpu_ticks_per_us() / 10);
  facts[7] = (uint8_t)std::min<uint32_t>(255, heap_caps_get_free_size(MALLOC_CAP_8BIT) >> 12);
  facts[8] = (uint8_t)std::min<uint32_t>(255, millis() / 60000 / 8);
  for (int i = 0; i < 16; i++) { unsigned v = 0; sscanf(searchAuth.id + 2 * i, "%2x", &v); facts[9 + i] = (uint8_t)v; }
  consoleLog("[GifAuth] challenge received after %u ms\n", (unsigned)(millis() - s0));
  uint8_t answer[32];
  if (!searchvm::run(challenge + 28, cl - 28, challenge, facts, sizeof(facts), answer)) return "The search service answered something unexpected.";

  uint8_t reply[28 + 32 + 25 + 8], mixed[32 + 16], mask[32];
  memcpy(reply, challenge, 28);
  memcpy(reply + 28, answer, 32);
  memcpy(mixed, answer, 32);
  memcpy(mixed + 32, challenge, 16);
  umSha256(mixed, sizeof(mixed), mask);
  for (int i = 0; i < 25; i++) reply[60 + i] = facts[i] ^ mask[i];
  const size_t filler = esp_random() % 8;
  esp_fill_random(reply + 85, filler);
  const String payload = base64url(reply, 85 + filler);
  if (payload.isEmpty()) return "Could not prepare the sign-in.";

  consoleLog("[GifAuth] answer computed after %u ms\n", (unsigned)(millis() - s0));
  const int status = workerCall(String("POST /r HTTP/1.1\r\nHost: ") + kSearchHost + "\r\nUser-Agent: ultimatrix\r\nContent-Type: text/plain\r\nContent-Length: " +
                                payload.length() + "\r\nConnection: close\r\n\r\n" + payload, body, &link);
  if (status == 403) return "Too many new devices from this network, try again later.";
  if (status == 429) return "Too many sign-ins, try again later.";
  const int space = body.indexOf(' ');
  const long ttl = space == 64 ? body.substring(space + 1).toInt() : 0;
  if (status != 200 || ttl <= 120) return "Could not sign in to the search service.";
  for (int i = 0; i < 64; i++) if (!isxdigit(body[i])) return "Could not sign in to the search service.";  // the token goes into JSON as it is
  strlcpy(searchAuth.token, body.substring(0, 64).c_str(), sizeof(searchAuth.token));
  searchAuth.until = millis() + (uint32_t)(ttl - 120) * 1000;
  searchAuth.have = true;
  saveToken((uint32_t)(ttl - 120));
  consoleLog("[GifAuth] signed in after %u ms\n", (unsigned)(millis() - s0));
  return nullptr;
}

// The sign-in takes several seconds (two secure connections), so it runs in its own task: the panel and the web server keep going
// while the page asks again until the answer is 200 (token) or an error. 202 = still working.
std::atomic<int> authState{0};  // 0 idle, 1 running, 2 signed in, 3 failed
const char *authError = nullptr;

void authTask(void *) {
  authError = signIn();
  authState = authError ? 3 : 2;
  vTaskDelete(nullptr);
}

// POST /api/canvas/auth[?force=1] -> {"id", "token", "ttl"}: the page's key for the search Worker. force: the Worker did not accept the token.
void auth() {
  if (authState == 1) { json(202, "{\"pending\":true}"); return; }
  if (authState == 3) { authState = 0; message(authError[0] == 'N' ? 503 : 502, authError); return; }
  if (srv->hasArg("force")) forgetToken();  // the Worker did not accept it: do not bring it back after a restart
  else if (!searchAuth.have && restoreToken()) consoleLog("[GifAuth] token restored from storage\n");
  if (authState == 2) authState = 0;  // the token is in searchAuth
  else if (!searchAuth.have || srv->hasArg("force") || (int32_t)(millis() - searchAuth.until) >= 0) {
    if (searchAuth.lastTry && millis() - searchAuth.lastTry < 60000) { message(429, "Try again in a minute."); return; }
    searchAuth.lastTry = millis() | 1;
    searchAuth.have = false;
    authState = 1;
    if (xTaskCreatePinnedToCore(authTask, "gifauth", 10240, nullptr, 1, nullptr, 0) != pdPASS) { authState = 0; message(503, "Not enough memory to sign in right now."); return; }
    json(202, "{\"pending\":true}");
    return;
  }
  json(200, String("{\"id\":\"") + searchAuth.id + "\",\"token\":\"" + searchAuth.token + "\",\"ttl\":" + (searchAuth.until - millis()) / 1000 + "}");
}


void cycle() {
  const int seconds = constrain(srv->arg("sec").toInt(), 0, 3600);
  options().cycleSec = seconds;
  cycleNext = millis() + seconds * 1000UL;
  touched();
  info();
}
}  // namespace

uint16_t *buffer(bool create) {
  if (buf || !create) return buf;
  if (!feedsQuiet()) return nullptr;  // a feed that is still downloading needs the heap more than the canvas does: Paint stays black until the feeds are gone
  if (heap_caps_get_free_size(MALLOC_CAP_8BIT) < kBufferBytes + kCanvasHeadroom) return nullptr;  // the canvas is what WLED needs: the feeds are parked while it is on, so it can take more of the heap than the optional import
  buf = (uint16_t *)allocateCanvasBytes(kBufferBytes);
  if (buf) memset(buf, 0, kBufferBytes);
  if (buf && !booted) {  // the first time after a restart: the drawing that was on show
    booted = true;
    if (options().paintSlot < kDrawingSlots && openSlot(options().paintSlot, buf)) shown = options().paintSlot;
    else memset(buf, 0, kBufferBytes);
  }
  return buf;
}

void shrink() {
  if (last) { freeLast(); return; }
  if (ram.frames) Serial.printf("[Wled] import freed: data heap is short (%u)\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT));
  freeRam();
}

void clearImports() {
  freeRam();
  if (!mount()) return;
  for (int id = 0; id < kDrawingSlots; ++id) {
    Header h;
    if (!slotInfo(id, h) || strncmp(h.name, "Import", 16) != 0) continue;
    char file[16];
    path(id, file);
    LittleFS.remove(file);
    consoleLog("[Canvas] Removed temporary import in slot %d\n", id + 1);
    if (shown == id) { shown = -1; anim.frames = 0; }
    if (options().paintSlot == id) { options().paintSlot = 255; touched(); }
  }
  freeLast();
}

void release() {
  freeRam();
  freeLast();
  free(buf);
  buf = nullptr;
  anim.frames = 0;
}

void setPixel(int index, uint8_t r, uint8_t g, uint8_t b) {
  uint16_t *p = buffer(true);
  index -= kFirstPixel;
  if (!p || (unsigned)index >= kFramePixels) return;
  materializeCanvas();
  p[index] = pack(r, g, b);
  shown = -1;
  anim.frames = 0;
  if (options().cycleSec) cycleNext = millis() + (options().cycleSec < 30 ? 30 : options().cycleSec) * 1000UL;  // hands off while someone draws
}

bool indexedFrame(const uint8_t *&indexes, const uint8_t *&palette) {
  if (!indexedCanvas || !rgbPalette || !buf) return false;
  indexes = reinterpret_cast<const uint8_t *>(buf); palette = rgbPalette;
  return true;
}

bool slotName(int id, char *out, size_t size) {
  Header h;
  if (id < 0 || id >= kDrawingSlots || !slotInfo(id, h) || !playable(h)) return false;  // Home Assistant does not see what cannot play
  char name[17]; memcpy(name, h.name, 16); name[16] = 0;
  strlcpy(out, name, size);
  return true;
}

int currentSlot() { return shown; }

bool loadSlot(int id) {
  uint16_t *p = buffer(true);
  const bool wasIndexed = indexedCanvas;
  materializeCanvas();
  if (!p || !openSlot(id, p)) {
    if (wasIndexed) loadRam();
    return false;
  }
  shown = id;
  anim.index = 0;
  anim.nextAt = millis() + anim.delay;
  options().paintSlot = id;
  touched();
  return true;
}

void maintain(uint32_t now) {
  trimLast(now);
  if (importingNow && now - importingAt > 120000) {
    freeRam(); freeLast(); importingNow = false; importTotal = 0;
  }
}

// While an import uploads over the Paint effect the panel keeps its last picture: the import reuses the canvas buffer, so it cannot be drawn
bool holdsPanel() { return importingNow && state().fx == kPaintEffect; }

bool importing(int &have, int &total) {
  have = ram.frames; total = importTotal;
  return importingNow;
}

void tick(uint32_t now) {
  if (options().cycleSec && (int32_t)(now - cycleNext) >= 0) {
    cycleNext = now + options().cycleSec * 1000UL;
    for (int step = 1; step <= kDrawingSlots; ++step) {
      const int id = (cycleLast + step) % kDrawingSlots;
      Header h;
      if (slotInfo(id, h) && playable(h)) { cycleLast = id; loadSlot(id); break; }
    }
  }
  if (anim.frames > 1 && shown >= 0 && (int32_t)(now - anim.nextAt) >= 0) {
    const uint32_t late = now - anim.nextAt;
    if (late > lateMax) lateMax = late;
    if (late >= 40) ++lateCount;
    anim.index = (anim.index + 1) % anim.frames;
    anim.nextAt += anim.delay;  // from the planned time, not from now: the average pace stays the delay however long a main-loop pass takes
    if ((int32_t)(now - anim.nextAt) >= 0) anim.nextAt = now + anim.delay;  // after a stall there is no burst of catch-up frames
    const uint32_t started = micros();
    showFrame(anim.index);
    const uint32_t decodeUs = micros() - started;
    if (decodeUs > decodeMaxUs) decodeMaxUs = decodeUs;
    ++rateFrames;
  }
  if (anim.frames > 1 && shown >= 0 && (int32_t)(now - rateAt) >= 10000) {  // serial: how fast it really plays
    Serial.printf("[Canvas] playing %u frames in %u ms (planned delay %u ms, %d frames, late>=40ms %u, max late %u ms, max decode %u us)\n",
        (unsigned)rateFrames, (unsigned)(now - rateAt), (unsigned)anim.delay, anim.frames,
        (unsigned)lateCount, (unsigned)lateMax, (unsigned)decodeMaxUs);
    rateAt = now; rateFrames = lateMax = lateCount = decodeMaxUs = 0;
  }
}

void attach(LoopWebServer &server, void (*postRoute)(const char *, WebServer::THandlerFunction)) {
  srv = &server;
  clearImports();  // an import lasts until WLED lets go of the panel or the clock restarts
  server.on("/gifs", HTTP_GET, []() { sendGzip(*srv, "text/html; charset=utf-8", canvasHtmlGz, canvasHtmlGzEnd); });
  server.on("/canvas", HTTP_GET, []() { sendGzip(*srv, "text/html; charset=utf-8", canvasHtmlGz, canvasHtmlGzEnd); });
  server.on("/api/canvas", HTTP_GET, info);
  server.on("/api/canvas/pixels", HTTP_GET, pixels);
  postRoute("/api/canvas/open", open);
  postRoute("/api/canvas/pixels", deltas);
  postRoute("/api/canvas/rows", rows);
  postRoute("/api/canvas/clear", clear);
  postRoute("/api/canvas/save", save);
  postRoute("/api/canvas/keep", keep);
  postRoute("/api/canvas/frame", frameChunk);
  postRoute("/api/canvas/slot", slot);
  postRoute("/api/canvas/auth", auth);
  postRoute("/api/canvas/cycle", cycle);
}

}  // namespace canvas
}  // namespace wled
