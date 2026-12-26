# Ultimatrix architecture

Each firmware image runs one face on a shared ESP32 runtime. It can install another face over Wi-Fi. The classic ESP32 and Matrix Portal S3 builds each support 64×64 and 64×32 HUB75 panels.

## Runtime and faces

- A new runtime owns display setup, Wi-Fi provisioning, time synchronisation,
  local settings, and frame scheduling.
- Football and F1 have separate build environments and data modules. Only the
  selected sport is linked into each image.
- Feed requests and parsing run in the existing background sport tasks. A shared
  network gate serialises short-lived downloads and F1 TLS handshakes. Foreground operations such as firmware downloads pause background fetches when they need memory or network access. The sports watcher rotates through enabled sports and keeps usable Football results when one schedule request fails.
- MotoGP is the F1 face with another data service: `lib/motogp-feed/MotoGpTicker.cpp` implements `F1Ticker` (the same
  snapshot) from the MotoGP results API and live timing, instead of ESPN, Jolpica and OpenF1. `main/CMakeLists.txt` builds
  the F1 face, renderer and screens unchanged with it (`UM_MOTOGP`); riders, codes and bike colours are in
  `MotoGpRiders.h`, the standings carry the rider's name (`F1Ticker::Standing::name`).
- Radar (`clockfaces/radar`, `lib/radar-feed`, `UM_RADAR`) has one feed task (`RadarTicker`): every 10 s an HTTPS request to
  opendata.adsb.fi with the clock's position rounded to 0.1 degree, parsed with `JsonScan` into at most 128 planes (the nearest
  ones) in km from the exact position. The face copies the snapshot, moves every plane on from its speed and track between answers
  (and drops them after 60 s without one), and `RadarRenderer` draws everything from a 4 KB angle table. The airport list is
  generated from OurAirports (`tools/gen_airports.py`).
- Words, Mario, Luigi, Pac-Man, Space Invaders and Pong are feedless faces (`UM_SIMPLE_FACE`): each is one `Clockface.cpp` that draws the whole
  panel every update from the wall clock and its own small state, with shared helpers in `lib/faces` (colours, sprites from
  text rows, a 3x5 font). Words keeps its language in the settings' `numberFont` byte (the Football "alternative digits"
  setting), so the stored settings record did not change. Mario takes the night over from the red night clock
  (`IClockface::handlesNight/setNight`, driven by the sun) and shows World 1-2 underground. The schedule dims it with automatic brightness off, and limits the dark-room night clock with automatic brightness on.
- Pac-Man (`clockfaces/pacman`) is a feedless face whose maze is a random 8 x 7 lattice of lanes (3 px walls, dots 4 px apart)
  with the clock box in the middle; the ghosts follow the Pac-Man Dossier rules (arcade scatter/chase schedule per level, Blinky/Pinky/Inky/Clyde targets measured in 8 px lane steps, no turning back, random turns when frightened, per-level speeds and power-pellet times, Cruise Elroy, dot-counter ghost-house release); Pac-Man steps by elapsed time, so he keeps his speed on late frames; it replaced an older arcade-style Pac-Man, and the old `pacmanclassic` mode no longer exists.
  The computer player plays at a skill picked for each game (novice to expert). `Clockface::steer(dir)` (0 up, 1 right, 2 down, 3 left, -1 back
  to the computer) takes a human move from `POST /api/pacman/steer`, the keys and the touch controller on the settings page.
- Space Invaders (`clockfaces/invaders`) and Pong (`clockfaces/pong`) are feedless faces that play themselves; `steer(dir)` takes a human
  move (Invaders: left/right/up for fire/down for stop; Pong: up/down/stop). Moves arrive over `POST /api/play/steer` or the `/play`
  WebSocket (`lib/core/PlaySocket`, text frames, first frame `t<token>` when an admin PIN is set). While someone steers, `main.cpp`
  holds back notices, update checks, MQTT state/camera and the live preview until 20 s after the last move, and the display loop
  runs at a 16 ms frame pace. Shared drawing: `lib/faces/BoldFont.h`, `FaceKit` View.fade.
- Mario and Luigi can be played: `lib/faces/PlumberPlay.h` holds the player's physics and the rules (up to three creatures that turn round at obstacles, stomp combos, kicked shells, ? blocks, coin trails, red mushroom and star power-ups, flagpole levels, the best score in RAM), and each face's `step()` hands over to it while a game runs (`Mode::Player`); the clock's own scripted movement and drawing are untouched when nobody plays. Moves arrive on the same `/play` WebSocket and `/api/play/steer` as the arcade faces.
- Tetris is a build with no feeds: the falling-piece clock (time and date), or in the Game style a playable board (`TetrisGame.h` is pure logic with a computer player, `TetrisGameView.cpp` paints it, moves arrive over the `/play` WebSocket), with the same runtime, settings page
  and previews. It is built the way Football and F1 were reshaped: `lib/tetris` holds const data and layout functions,
  `TetrisScreens` decides what falls when and fills a fixed-size `Frame`, `TetrisRenderer` paints a `Frame`, and the
  face redraws only when the frame changes. The default random digit layouts live in const data. Changing that option resets the screen controller. No heap use after boot.
- Home is the clock with Home Assistant on the side (`lib/ha-feed`): `HaClient` keeps one WebSocket open to
  `/api/websocket`, authenticates with a long-lived token and subscribes to a single server-rendered template, so
  it only receives a short line of values whenever they change. `HaTemplate` builds that Jinja template from the
  configured entities and parses Home Assistant's responses (including `energy/get_prefs` for Auto mode and
  `recorder/statistics_during_period` for the hourly history). `clockfaces/home/Clockface.cpp` fills a fixed-size
  `Frame` from the latest snapshot, deriving house usage from grid/solar/battery when no direct sensor is set;
  `HomeRenderer` paints it, same change-detection pattern as Football and F1. A tile or icon with an empty entity
  field is an Auto slot: Home Assistant's own device classes pick its entities (the settings page shows what they
  are as grey tags, from `/api/ha/suggest`). The EV tile stores three entities (`charge,charging,plugged`, `-` for
  one left to detection, `off` for one not used) and returns one number, the charge plus 1000 when plugged in and
  2000 when charging, so the settings layout did not change. The album-art backdrop is bit 16 of the saved page
  flags; it is not a page.
- Time, feed reading, JSON parsing, layout, digit assets, and cache mount policy
  live in shared core modules.
- Download readers stop at 512 KiB. Football scoreboards retain at most 32 games
  per response, two competitors per game, and the first 64 match detail records.
  Standings are capped at 32 groups of 32 teams.
  These limits bound those collections; they do not yet bound every allocation.
- F1 and Football select explicit screen types. F1 results and between-session
  page rotation starts on screen entry instead of using boot uptime.
- Native previews compile the real Clockface.cpp files and goal animations,
  with fake hardware and recorded feed snapshots. They do not fetch live data.
- Preferences use an independent `ultimatrix` namespace. Sport caches also use
  separate names, preserving previous firmware caches. Cache mount failures
  preserve existing data; only an entirely erased cache partition is initialised.

## Completed presentation migrations

Football publishes a bounded `football::Snapshot`: up to eight live matches
(favourites first), twelve results, sixteen fixtures, and bounded standings.
The snapshot is copied under a short service lock; table files and other cache
I/O stay on the data task. The display no longer reads disk pages. Screen timing
and drawing live in `FootballScreens` and `FootballRenderer`. Goal and incident
animations advance one frame per update instead of blocking the display loop.

F1 uses its existing fixed-size snapshot, with drawing extracted into
`F1Renderer` and presentation timing into `F1Screens`. Boot cache reads no longer
hold the snapshot lock during flash I/O. Its existing animations already advance
per frame. Football and F1 compare fixed-size frame values to decide when to redraw.

Tetris renders directly from its screen controller's bounded frame. Football
and F1 still share some presentation state through extern globals: their frame
objects are change detectors, not yet complete renderer inputs. Football drawing
also still creates some short-lived `String` values.

## Remaining work

1. Make Football/F1 renderer inputs self-contained and remove shared mutable
   presentation globals. Keep output identical through recorded-feed previews.
2. Remove remaining short-lived allocations from Football drawing, then measure
   heap fragmentation during live matches and animations on the device.
3. Unify cache versioning and recovery. Sport-specific persistence remains;
   Football's legacy cache metadata still contains unused fields.
4. Extend recorded previews around screen boundaries and cache recovery.
5. Finish device checks: panel/QR appearance, AP setup, live match cap, F1/Tetris,
   reconnects, and longer peak-heap/stack measurement under active feeds.

## Hardware baseline

The Adafruit Matrix Portal S3 is a second target with its own images (8 MiB flash,
quad PSRAM, fixed HUB75 pins, `sdkconfig.defaults.esp32s3`, `partitions-esp32s3.csv`, a separate
`dependencies.lock.esp32s3`).

On the S3, PSRAM is part of the heap (`CONFIG_SPIRAM_USE_MALLOC`): `malloc` calls over 4 KB, Wi-Fi and
lwIP buffers go to PSRAM, and `heap_caps_get_free_size(MALLOC_CAP_8BIT)` counts it, so the memory gates
see it. The panel buffers and DMA descriptors stay in internal RAM (explicit `MALLOC_CAP_INTERNAL` or
`MALLOC_CAP_DMA`) so the display does not flicker. On 64-row builds, imported GIF animations can hold up to 128 frames on S3 and 64 on classic ESP32, subject to free memory. Status and the `[Memory]` log line show internal and PSRAM free memory separately.

The classic ESP32 build uses 4 MiB flash and the [classic wiring map](HARDWARE.md#default-wiring). Both chips build separately for each panel height. The display targets 8-bit colour, a 20 MHz panel clock and at least 100 Hz refresh. The settings page
supports blue/green swapping and rotation. Static build RAM is not peak runtime
RAM: panel buffers, TLS, HTTP, task stacks, and snapshots allocate from the heap.

## Memory configuration

ESP-IDF builds the SDK components from source using the selected mode's
`build/<mode>/sdkconfig`. TLS input buffers allow 16 KiB records, output buffers
are 4 KiB, dynamic buffers/config cleanup are enabled, and peer certificates are
not retained after the handshake. CA-certificate cleanup is explicitly enabled.
Wi-Fi uses five static RX buffers and the TCP/IP task has a 3072-byte stack.
Runtime logs report free heap, minimum free heap, largest free block, DMA-capable
heap, task stack headroom, and failed allocations. These values need measuring
under actual live feeds; static image size alone does not prove a memory gain.

## Identity

Product UI, access point, hostname, settings, source names, and build environments
use Ultimatrix. Required copyright notices preserve their original URLs.

## Boot screens, QR, mDNS and telnet

`lib/core/BootScreen` draws the shared boot states from a POD `Frame` (kind, brightness step, page, text) and
redraws only when it changes. Pulses use a 64-step raised-cosine table; no `String`, no waiting. `src/main.cpp`
picks the state (`bootTick`) and keeps it going during the blocking Wi-Fi connect through the WiFiManager wait
callback (a small vendored hook). The access-point QR code is made by the unmodified Nayuki generator
(`lib/core/qrcodegen.*`, MIT). mDNS is set up again after every `GOT_IP`. `TelnetConsole` is polled from
`background()` with a fixed line buffer. It is off by default and prompts for the admin PIN when one is set.

`LoopWebServer` sends fixed web assets, Settings and firmware status, and Football catalogs in small writes across loop passes. The HTTP parser and other API handlers still run on the clock task. WLED streams its WebSocket replies the same way, and listener changes are queued to the network task. On the ESP32-S3, `LoopStall` can save the loop stage and last Wi-Fi station event if a normal clock stage stays stalled for at least eight seconds.

## Notification images

The existing MQTT Notification entity accepts either plain text or JSON. JSON can include an `image` URL alongside the title, text, duration and priority. `NoticeImage` fetches a baseline JPEG or non-interlaced PNG in a separate task, using the shared network budget and memory gates. Downloads have byte, dimension and time limits. The JPEG and PNG decoders sample into the active rows of a 64×64 RGB565 buffer. The default `scale: fit` preserves the whole picture with black bars. With `scale: fill`, the centre is cropped to the panel aspect ratio.

The display loop draws only completed images. At normal priority, optional text alternates with the image. High-priority images stay on the full panel at full brightness, including at night, with no border, blinking or text. Loading does not consume the display duration. Normal notifications keep the existing night and priority rules. Failed image loads fall back to text, or leave the face visible for image-only messages. Images stay in RAM and are released when dismissed, replaced or finished. PNG decompression uses uzlib with its dimension-checked filtered output as LZ history, rather than a fixed dictionary. Grayscale/palette at 1/2/4/8 bits and 8-bit RGB/alpha are supported; transparent pixels are composited onto black. CRC and zlib checksums are checked. Interlaced/16-bit/animated PNG, GIF and video notification URLs are not supported. See the [Home Assistant guide](HOME_ASSISTANT.md#control-from-home-assistant-mqtt-optional) for action examples.

## Saved Canvas playback from Home Assistant

The MQTT Saved picture select lists saved flash slots by number and name, with Off to release the WLED overlay. Discovery options refresh after catalog changes, and playback waits for the feed tasks to park before loading a slot. The bridge omits this entity. A 64×32 build lists only still drawings in MQTT discovery and skips multi-frame slots during playback and cycling. Canvas keeps those slots visible for deletion.

On 64×64 builds, the browser converts KLIPY imports. An explicit Save played GIF operation converts the loaded frames to the existing RGB565 saved-animation format (using frame differences when memory permits), limits new saves to 24 frames / 5 seconds, checks storage and writes a temporary file before renaming it into a vacant slot. Saved items share eight slots and the 128 KiB filesystem; temporary imports remain RAM-only. GIF search does not pass through the clock: the page calls the Cloudflare Worker (the ultimatrix-gifs-worker repo, which holds the KLIPY key) with a signed request, and the clock only registers itself on first use and returns a sign-in token through POST /api/canvas/auth (Home feeds are parked meanwhile). Search responses include URL/slug pairs, and the browser displays selectable slugs. No GIF conversion runs in HA and no direct slug notification playback is implemented.

Static picture export: Canvas downloads the current editor pixels as an uncompressed 24-bit 64×64 `.bmp` (12,342 bytes; Home Assistant's media uploader accepts it). NoticeImage streams it row by row (also still reads the older `UMIMG001` RGB565 format). DLNA (`DlnaRenderer`): the clock announces itself over SSDP as a media renderer; HA's DLNA Digital Media Renderer integration lists it as a media player, where Browse media/Play shows a BMP/PNG/JPEG until Stop. Eligible notices, the explicit night clock preview and MQTT pixels take priority. DLNA playback sits above WLED and the clock face. Both DLNA and WLED playback take priority over the automatic night clock. Event subscriptions answer 412 (HA polls). DLNA supports still images. BMP playback from Home Assistant has been checked on a device.

## Security notes
The clock is built for a trusted home network. The network and host name rules apply to the settings page and APIs even when the optional admin PIN is off. See [Settings](SETTINGS.md) for the network scope options.

- **Stored secrets.** The Wi-Fi password, the Home Assistant token and the MQTT password are kept in settings flash (NVS) without flash encryption. Anyone with physical access can read them. The settings page never sends a stored token or password back. Changing the Home Assistant address or port, or the MQTT broker, clears the saved secret unless a new one is entered in the same save.
- **Cleartext.** The settings page and the WLED API use plain HTTP. MQTT uses plain TCP. The remote console (telnet) is cleartext and off by default. Home Assistant can use `wss`, but the certificate is not verified, as for the sports feeds, so treat `wss` as protection against listening only.
- **Cross-site requests.** POST routes and the WLED and game WebSockets reject an `Origin` header for another host. `GET /win` also rejects requests the browser marks cross-site. Direct clients with no `Origin` still have to pass the network and host rules.
- **Admin PIN.** Optional, asked during the first Wi-Fi setup and changeable under Advanced → Admin PIN. It is stored as a salted SHA-256 hash (`adminPin`), 4 to 8 digits. `POST /api/auth` trades it for a random token (RAM only, 12 hours, four at a time) that the page sends as `X-Token` with every POST. Five wrong PINs lock logins for 30 s, doubling up to an hour. With a PIN set, every POST except `/api/auth`, `/api/ha/detect`, `/json`, `/json/state`, `/dlna/*`, `/api/wled*` and `/api/canvas/*` needs the token, so the WLED apps, Home Assistant's WLED integration and the drawing editor (including saving) need no login. The telnet console asks for the PIN too (three tries). Ordinary GET requests, WLED WebSocket and realtime inputs are outside the PIN guard. The game WebSocket requires the token in its first frame. The PIN travels over plain HTTP. Clearing saved settings during a USB reinstall also clears the PIN.
- **Updates.** Firmware is only installed when its manifest carries a valid ECDSA signature. The updater normally rejects releases below the running firmware’s compiled release floor, including after factory reset. See [Updates](UPDATES.md#forcing-a-used-or-superseded-release) for the force option and boot checks. The download does not verify TLS certificates.
- **Advice.** Give the clock a dedicated Home Assistant user and a long-lived token with only the access it needs, and a dedicated MQTT user. Keep the clock off networks you do not trust and do not expose it to the internet.
