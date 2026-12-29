// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#include "HaDevices.h"

#include <Arduino.h>
#include <atomic>
#include <mutex>
#include <memory>
#include <new>
#include <stdlib.h>
#include <string.h>

namespace ha {
namespace devices {

namespace {
std::mutex lock;
Snapshot current{};
bool haveSnapshot = false;
std::atomic<uint32_t> changes{0};

// "a;b;c" into names[], counting every one; returns the total
uint8_t split(const char *at, const char *end, char *pool, size_t poolSize, uint8_t &shown) {
  uint8_t total = 0;
  size_t used = 0;
  bool full = false;
  shown = 0;
  while (at < end) {
    const char *stop = (const char *)memchr(at, ';', end - at);
    if (!stop) stop = end;
    if (stop > at) {
      const size_t n = std::min<size_t>(stop - at, kName - 1);
      if (!full && used + (used ? 1 : 0) + n + 1 <= poolSize) {
        if (used) pool[used++] = ';';
        memcpy(pool + used, at, n);
        used += n;
        pool[used] = 0;
        shown++;
      } else full = true;
      if (total < 255) total++;
    }
    at = stop + 1;
  }
  return total;
}
}  // namespace

bool nameAt(const char *pool, int k, char *out, size_t size) {
  for (; k > 0 && *pool; k--) {
    const char *stop = strchr(pool, ';');
    if (!stop) return false;
    pool = stop + 1;
  }
  if (!*pool || !size) return false;
  const char *stop = strchr(pool, ';');
  const size_t n = std::min<size_t>(stop ? stop - pool : strlen(pool), size - 1);
  memcpy(out, pool, n);
  out[n] = 0;
  return true;
}

bool needsAutoOffline(const Config &config) {
  for (const auto &icon : config.icons)
    if (icon.type == ICON_OFFLINE && icon.autoMode) return true;
  return false;
}

size_t buildTemplate(const Config &c, char *out, size_t capacity) {
  // Use device IDs so different devices with the same display name each count.
  static const char kTemplate[] =
      "{% set ns = namespace(l=[], o=[], ids=[], seen=[]) %}"
      "{% for s in states.sensor|selectattr('attributes.device_class','eq','battery')|list + states.binary_sensor|selectattr('attributes.device_class','eq','battery')|list %}"
      "{% if (s.domain == 'binary_sensor' and s.state == 'on') or (is_number(s.state) and s.attributes.unit_of_measurement == '%' and s.state|float <= 20) %}"
      "{% set d = (device_attr(s.entity_id,'name_by_user') or device_attr(s.entity_id,'name') or s.name)|string|replace(';',' ')|replace('~',' ')|truncate(24,true,'') %}"
      "{% if d not in ns.l %}{% set ns.l = ns.l + [d] %}{% endif %}{% endif %}{% endfor %}"
      // Like YADASH's default scan, a media player or remote can be unavailable simply because it is off.
      "{% set domains = ['light','switch','sensor','binary_sensor','cover','climate','lock','fan','vacuum','camera','humidifier','water_heater','siren','alarm_control_panel','device_tracker','valve','lawn_mower'] %}"
      "{% set unavailable = states|selectattr('state','eq','unavailable')|selectattr('domain','in',domains)|list %}"
      "{% set disconnected = states.binary_sensor|selectattr('attributes.device_class','eq','connectivity')|selectattr('state','eq','off')|list %}"
      "{% if unavailable or disconnected %}"
      "{% set cutoff = now() - timedelta(minutes=10) %}"
      "{% set ignored_devices = label_devices('offline_ignore') if label_devices is defined else [] %}"
      "{% set ignored_entities = (label_entities('offline_ignore')|list if label_entities is defined else [])"
      " + integration_entities('mobile_app')|list + integration_entities('private_ble_device')|list %}"
      "{% for s in unavailable + disconnected if s.last_changed < cutoff and s.attributes.restored is not sameas true and s.entity_id not in ignored_entities %}"
      "{% set id = device_id(s.entity_id) %}"
      "{% if id and id not in ns.seen and id not in ignored_devices and not device_attr(id,'disabled_by') %}"
      "{% set ns.seen = ns.seen + [id] %}"
      "{% set dev = namespace(connections=[], relevant=0, down=0) %}"
      "{% for e in device_entities(id) if e not in ignored_entities and e.split('.')[0] in domains %}"
      "{% set item = states[e] %}"
      // An enabled entity that has no state yet is not evidence that the device is offline.
      "{% if item is none or item.attributes.restored is not sameas true %}"
      "{% set dev.relevant = dev.relevant + 1 %}"
      "{% if item and item.domain == 'binary_sensor' and item.attributes.device_class == 'connectivity' %}"
      "{% set dev.connections = dev.connections + [item] %}{% endif %}"
      "{% if item and item.state == 'unavailable' and item.last_changed < cutoff %}{% set dev.down = dev.down + 1 %}{% endif %}"
      "{% endif %}{% endfor %}"
      "{% set conn = dev.connections[0] if dev.connections|count == 1 else none %}"
      "{% if (conn and conn.state in ['off','unavailable'] and conn.last_changed < cutoff) or "
      "(not conn and dev.relevant > 0 and dev.down == dev.relevant) %}"
      "{% set name = device_attr(id,'name_by_user') or device_attr(id,'name') or 'Unnamed device' %}"
      "{% set ns.o = ns.o + [name|string|replace(';',' ')|replace('~',' ')|truncate(24,true,'',0)] %}{% set ns.ids = ns.ids + [id] %}"
      "{% endif %}{% endif %}{% endfor %}{% endif %}"
      ;
  size_t used = 0;
  auto add = [&](const char *text) {
    const size_t n = strlen(text);
    if (used + n >= capacity) return false;
    memcpy(out + used, text, n);
    used += n;
    out[used] = 0;
    return true;
  };
  if (!capacity || !add(kTemplate)) return 0;
  std::unique_ptr<char[]> list(new (std::nothrow) char[kIconEntity]);
  if (!list) return 0;
  // Excluding any entity excludes its whole device from this icon, after status is decided.
  for (int i = 0; i < kIcons; ++i) {
    if (!add("{% set count = namespace(n=0) %}{% set skip = [")) return 0;
    iconEntityCopy(i, list.get(), kIconEntity);
    if (c.icons[i].type == ICON_OFFLINE && c.icons[i].autoMode) {
      bool first = true;
      char id[kEntity];
      for (const char *at = list.get(); nextListed(at, id, sizeof(id));) {
        if (id[0] != '-' || !id[1]) continue;
        if ((!first && !add(",")) || !add("'") || !add(id + 1) || !add("'")) return 0;
        first = false;
      }
    }
    if (!add("] %}{% for id in ns.ids %}{% if not (device_entities(id)|select('in',skip)|list) %}"
             "{% set count.n = count.n + 1 %}{% endif %}{% endfor %}{{ count.n }},")) return 0;
  }
  if (!add("{{ '|' ~ ns.l|join(';') ~ '~' ~ ns.o|join(';') }}")) return 0;
  return used;
}

bool parseResult(const char *text, Snapshot &out) {
  memset(&out, 0, sizeof(out));
  const char *counts = text;
  for (int i = 0; i < kIcons; ++i) {
    char *end;
    unsigned long n = strtoul(counts, &end, 10);
    if (end == counts || *end != ',') return false;
    out.autoOffline[i] = n > 255 ? 255 : n;
    counts = end + 1;
  }
  if (*counts != '|') return false;
  text = counts + 1;
  const char *split_ = strchr(text, '~');
  if (!split_) return false;
  out.lowTotal = split(text, split_, out.low, sizeof(out.low), out.lowShown);
  out.offlineTotal = split(split_ + 1, text + strlen(text), out.offline, sizeof(out.offline), out.offlineShown);
  return true;
}

void clear() {
  std::lock_guard<std::mutex> guard(lock);
  current = {};
  haveSnapshot = false;
  changes++;
}

void publish(const Snapshot &snapshot) {
  std::lock_guard<std::mutex> guard(lock);
  current = snapshot;
  haveSnapshot = true;
  changes++;
}

bool snapshot(Snapshot &out) {
  std::lock_guard<std::mutex> guard(lock);
  out = current;
  return haveSnapshot;
}

uint32_t version() { return changes; }

}  // namespace devices
}  // namespace ha
