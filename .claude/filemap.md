# Ultimatrix file map
ESP32 HUB75 LED-matrix clock firmware (ESP-IDF + Arduino component), 17 clock faces (home, football, f1, motogp, tetris, word, mario, luigi, pacman, invaders, pong, binary, beat, nba, mlb, nfl, radar) plus a bridge image, web settings UI. Use this index to choose targeted reads. Skips dependency internals, build output, generated files and binary assets.

## Root
- AGENTS.md -> CLAUDE.md: shared Codex/Claude project rules (one source)
- .claude/filemap.md: this routing index; update affected entries when files change purpose
- HANDOFF.txt, WORKLOG.txt: current shared session handoff (read first); local work log (both gitignored)
- README.md: short landing page (what it is, parts, install, face list, HA highlights, links to docs/). LICENSE*, THIRD_PARTY_NOTICES.md, LICENSE_SCOPE.md: licensing
- .github/workflows/release.yml: release CI (every face for esp32 and esp32s3)
- .gitignore: local tooling, build output and handoff/log exclusions
- docs/openapi.yaml: OpenAPI 3.0 description of the clock's HTTP API (routes, parameters, access rules); .github/workflows/api-docs.yml builds it with Redoc and publishes it with GitHub Pages
- docs/: HARDWARE.md (wiring, boards, power, LDR, troubleshooting), ARCHITECTURE.md (runtime/design), UPDATES.md (signed OTA, plus the settings-page update flow), FACES.md (every face, sports auto-switch, playable games and controls), HOME_ASSISTANT.md (Home face setup and the MQTT link), INSTALL.md (hardware at a glance, browser install, build from source, host the flasher, first setup), SETTINGS.md (settings page options, admin PIN, birthdays, HTTP API pointer, display quality, remote console), DEVELOPMENT.md (previews, development status). README.md is a short landing page that links them
- docs/photos/: real-panel Home Assistant photos (connecting, home, energy, now playing; 1000 px) shown in a row at the top of README
- docs/previews/: README GIFs (quickstart.gif: flash/Wi-Fi/face-picker intro, built by firmware/tools/preview/quickstart.py) and welcome-preview.html (standalone welcome mockup)
- hardware/enclosure/: parametric OpenSCAD P3/P2.5 casing prototype, optical grid samples, STL exports and fit limitations
- web-flasher/index.html: ESP Web Tools installer with a panel-size choice (64x64 / 64x32); uses generated firmware/<mode>[-r32]/manifest.json payloads

## firmware/
- CMakeLists.txt, main/idf_component.yml: ESP-IDF project and Arduino dependency
- main/CMakeLists.txt: mode/source selection, generated timezone table, embedded web assets; MotoGP selects the F1 face
- components/clock-libraries/CMakeLists.txt: vendored display/Wi-Fi libraries and shared panel colour-depth setting; picks the panel bus per chip (I2S, or LCD_CAM on ESP32-S3)
- partitions.csv, sdkconfig.defaults, dependencies.lock: partition table, IDF config, deps
- partitions-esp32s3.csv, sdkconfig.defaults.esp32s3, dependencies.lock.esp32s3: ESP32-S3 overrides (Adafruit Matrix Portal S3: 8 MB flash, quad PSRAM) and its own component lock, used for that target
- src/main.cpp: app entry (setup/loop), service wiring, dim-colour options and the calibrated brightness floor (GET/POST /api/dim-colour, NVS blob dimColour; panelBrightness() spreads user brightness 1..255 over floor..255; night level for the red night clock via dimColour night=, preview POST /api/night-test), mDNS peer detection with MAC-suffixed hostnames for multiple clocks, boot/geo-IP/update flow and web/API routes, read-only /api/screen BMP preview
- HANDOFF.txt: older firmware-local notes; root HANDOFF.txt holds current state

### clockfaces/<name>/ (each: Clockface.cpp/.h, library.json)
- scanner/: standalone moving white bar, no WLED; drawing benchmark + refill telemetry, normal quality and 8-row ring
- bridge/: migration image showing where to choose a face, rather than a time display
- mario/, luigi/: scrolling worlds, pipe/plant jumps, separate minute/hour hits, exit/swipe/entry; shared sprites/course in lib/faces/; play yourself (steer(): 1 walk right, 5 run, 3 walk left, 2 stand, 0/4 jump; Mode::Player hands step() to lib/faces/PlumberPlay.h, score/lives replace the date strip, touch controller: drag = walk/run, tap or flick up or second finger = jump)
- pacman/: (web 'Play yourself' pad in settings.html/js steers it via POST /api/pacman/steer) Pac-Man face (UM_PACMAN, shares the Pac-Man colour settings): fixed 8x7 lane lattice (3 px walls, dots exactly 4 px apart) with a clock box in the middle (level top left, score bottom left, spare lives bottom right (used ones dimmed), time right; score gives an extra life every 2000), 4 ghosts waiting in the box (it dims), ghosts follow the Dossier (scatter/chase schedule, per-ghost targets, level speeds, fright times, Elroy, dot-counter house release), a maze generator that makes each new maze as different from the last as it can, Pac-Man that plans around the ghosts' arrival times
- word/: word clock; WordFont draws glyphs, WordLanguages defines language layouts
- tetris/: falling-digit clock; TetrisRenderer draws, TetrisScreens controls timing/frame state. Game style (Settings tetrisStyle/tetrisLevel, NVS tetSt/tetLv): TetrisGame.h (pure 10x21 board, seven-bag, scoring, computer player), TetrisGameView.cpp (board + time/date/next/score column), steer(): 0 turn, 1 right, 2 down, 3 left, 4 drop; plays over the /play WebSocket like Pong
- home/: Home Assistant face; Clockface.cpp fills a Frame (pages, alerts, hourly bars) from HaClient, HomeRenderer.cpp draws the configurable tiles (including weather and the EV car with its bolt/plug badge), the dimmed album-art backdrop and the Now playing page, configurable status counts, plain background and breathing colon (shared with the native preview)
- invaders/: self-playing Space Invaders (5x4 formation, shields, bombs, mystery ship at each minute, levels, lives); the time is in a top band time left and score/lives stacked right, the level is a dim background "L2"; steer(): left/right/up=auto-fire/down=stop
- nba/: NBA face (UM_NBA, UM_SIMPLE_FACE; settings in Settings: nbaTeams favourites, nbaTables, nbaLiveOnly, nbaExtra, nbaIdle = what to show while no game is live): Clockface.cpp builds the page round (live game pages, quarters, today, upcoming, East/West tables, big clock), slides pages, plays the basket animation and builds the big clock's next-game line; NbaRenderer.cpp draws every page (thin 5x9 capitals textThin, alternative number font for clocks/scores, 4-wide Q qText, stands background, scoreboard grid on the quarters page, sub-pixel ball with 13 plays on the big clock, basket animation with the score rolling to the new one) and is shared with tools/preview/nba.py; feed: lib/nba-feed
- mlb/: MLB face (UM_MLB, UM_SIMPLE_FACE), the NBA face for baseball: same page round (live games, line score, today, next up, AL/NL tables, big clock) in Clockface.cpp, MlbRenderer.cpp draws it (ball-park stands background, bases/count/outs, ball into a catcher's mitt on the clock page, ball over the fence on a run; shared with tools/preview/mlb.py); settings mlbTeams, mlbTables, mlbLiveOnly, mlbExtra, mlbIdle (NVS mlbTeams/mlbTab/mlbLive/mlbExtra/mlbIdle); feed: lib/mlb-feed
- nfl/: NFL face (UM_NFL, UM_SIMPLE_FACE): Clockface.cpp page round (live games, line score, next-up + AFC/NFC seeds, tables, big clock), score text flash (TOUCHDOWN/FIELD GOAL); NflRenderer.cpp draws everything (field strip, 9x5 analytic football, 4x6/5x6 title fonts, stands with ad boards)
- radar/: Radar face (UM_RADAR, UM_SIMPLE_FACE): Clockface.cpp (glue: snapshot copy, auto zoom between the settings radarMin and radarMax (5-250 km) (smallest range holding the 3 nearest planes), nearest-first choice of the plane in the card every 4 s, airport markers from Airports.h + the user's own, kept in a hash-keyed list), RadarRenderer.cpp/.h (scope, sweep trail from a 255-step angle table, smooth rings (per-pixel tone table), altitude colours, solid dart planes (16 headings) with tails, diamond, bottom card, text; shared with tools/preview/radar.py); 64x32: smaller scope (kScopePx 15, centred at y 16), text in the corners beside it, darts small above 5 planes (kShort); tools/preview/radar.py honours UM_PANEL_ROWS=32
- binary/: binary clock (UM_BINARY, UM_SIMPLE_FACE): six BCD columns of rounded 7 px dots (hours/minutes/seconds, rows 8-4-2-1) with slow light-up/dim bit changes, day (5 bits) top left and month (4 bits) top right, standard night clock (no own night variant); settings Settings::binary (NVS blob binCfg (binOpt = older layout, read once): 5 colours, a shape each for hours/minutes/seconds, columns, rows or automatic layout (default: rows on 32 rows, columns on 64), unlit brightness, seconds/date on/off; settings.html data-binary block); 32-row layout chosen from display height
- beat/: Beat Time face (UM_BEAT, UM_SIMPLE_FACE; Internet Time): "@512" (own 5x7 glyphs, scaled), hundredths of the beat, day gauge, local time; beats from ultime::now() + 1 h (UTC+1, no summer time); three styles by Settings::beatStyle (NVS beatSt; settings.html data-beat block): 0 bar, 1 ring (64 rows) / frame (32 rows) with a dot that goes round once per beat, 2 ten blocks; dark red when setNight(true) (night hours with the night clock off); preview: tools/preview/faces.py --face beat (web-flasher/img/beat.gif at --size 256, web/faces/beat.png is one frame)
- pong/: big dim time backdrop, score on top (the left player misses at the minute, the right one at the hour, which changes the clock; points reset at 10); backdrop brightness = Settings::pongBackdrop (NVS key pongBg); playable left paddle, match to 7; steer(): up/down/stop
- f1/: shared F1/MotoGP face; F1Renderer draws, F1Screens controls pages/timing, LoadingTyre.h holds the loading tyre bitmap
- football/: sports face; FootballRenderer draws, FootballScreens controls pages/timing; releases display snapshot during WLED and restores it on return (feed: lib/football-feed)
- MotoGP has no separate clockface directory: reuses f1/ with UM_MOTOGP and lib/motogp-feed

### lib/core/ (shared services)
- IClockface.h: face interface. Locator.h: service locator
- Settings.cpp/.h: persisted settings (NVS), including the shared clock name used by MQTT/WLED/mDNS and an optional name-derived mDNS hostname (default off). JsonScan: lightweight JSON scanning
- Birthdays.h: birthday setting parse/clean/lookup. BirthdayCanvas.h: 3 KB band renderer + fonts; BirthdayParty.h: the birthday screen (24 s story loop)
- FirmwareUpdate.cpp/.h, UpdateTrust.h: OTA update + trust/verification
- SerialControl.h: USB serial console in every image (header-only, state on the heap): one command per line, `api GET|POST <path> [body]` calls the own web server over 127.0.0.1 (answer "< status" + body), `pin`, `reboot`, the telnet mode commands; classic = Serial (UART0), S3 = IDF usb_serial_jtag driver; polled next to telnet.poll() in main.cpp. tools/serial-console.py sends one command (pyserial)
- FaceSwap.h: ESP32-S3 only (header-only): the Matrix Portal S3 buttons UP (GPIO 6) / DOWN (GPIO 7) choose another face: step through the other faces (name on the panel, 64- and 32-row layouts; the running face is left out), ask screen after 3 s (UP install, DOWN back), closes after 15 s without a press; main.cpp polls and draws it above every other screen (display mode `face-swap`) and installs through switchFace()
- AutoRotate.h: ESP32-S3 only (header-only, not compiled into classic images): LIS3DH accelerometer (I2C SDA 16, SCL 17, 0x19) read 20x a second, smoothed, 60 degree keep zone, 0.3 s hold; calibrate() stores "this is upright" as an offset (NVS rotCal, POST /api/rotate-calibrate, Calibrate button in settings.js); Settings rotation 4 = Automatic (main.cpp shownRotation()/loop, MQTT option `auto`, settings JSON rotationSensor); automatic is the default when the sensor is found and the user never chose (NVS rotSet, Settings::rotationChosen/rotationBaseline, applied in main.cpp after autorot::begin()); 64x32 builds use only 0/180 (kTurns, validator, HA options, settings.js)
- TimeService, ClockTime, NightClock, SunTimes: time, timezone, night mode, sunrise/sunset; NightClock also draws a binary variant (Settings::nightBinary, NVS nightBin)
- PanelTier.h: the panel colour quality (8 bit, 20 MHz, 100 Hz; a light one for the update-only boot); no levels or fall-back
- CompactClock.h: 32-row big clock (thin seven-stroke digits) + date: the idle page of the sports faces on 32 rows (UM_PANEL_ROWS=32, set by ULTIMATRIX_PANEL_ROWS in CMake / UM_PANEL_ROWS=32 for tools/idf.sh, build/<mode>-r32); every face has a 32-row layout of its own (kShort / layout::height branches; f1 uses its older shortPanel() pages, pacman a camera window on its maze beside the clock); WLED effects fill layout::height rows (wled::kRows). PanelLayout.h holds width/height/imageTop
- CompactBoard.h: the 32-row pages of the NBA, MLB, NFL (and Football) faces: TramDot title row (y 1), two team rows, three mini-font list rows (1 px clear top and bottom), progress bar
- CompactDigit.h: the 32-row big digits (seven strokes of one thickness, outer corners cut) and colon; used by CompactClock.h and the 32-row Pac-Man clock
- DisplayControl, PanelLayout, BootScreen, ScreenTimer, FlipDigits, NumericFont, LapFonts: display/panel helpers, fonts
- TelnetConsole.cpp/.h, Console.h: remote logging console
- ScreenPng.h: bounded 192x192 indexed PNG encoder (kScale 3) from 64x64 display rows; square LED gaps, fixed DEFLATE runs/repeated cells/rows, no large framebuffer or zlib window
- MqttPixels.cpp/.h: bounded fragmented MQTT pixel uploads, validated coordinate/RGB565 commands and temporary frame overlay. docs/MQTT_PIXELS.md documents HA drawing with coordinates or base64 images.
- Mqtt.cpp/.h: optional MQTT link to Home Assistant (default off): config in NVS, discovery entities, commands queued by the esp-mqtt task and applied by poll(), state publishing, 10-second CPU task/refill diagnostics, changed-screen MQTT camera snapshots, a dynamic Saved picture dropdown for Canvas slots, a Face select (signed face install), Display mode sensor
- DlnaRenderer.cpp/.h, DlnaDescriptions.h: DLNA media renderer (HA Browse media/Play/Stop of pictures; SSDP + SOAP, polling only) and UPnP service descriptions; wired in main.cpp, untested on device
- WifiNetworks.h: up to five known Wi-Fi networks (NVS blob wifiNets, oldest connection forgotten first); main.cpp connectKnownNetworks() tries the last-used one (10/10/20 s), then the others by signal
- AdminPin.cpp/.h: optional admin PIN (salted hash in NVS key adminPin), login tokens in RAM and the lock-out; the guard is in main.cpp BoundedPost, the page side in web/auth.js
- SportsPlan.h: pure auto-switch decision (priority order, lead, hold, daily cap, min gap, return home). SportsWatch.cpp/.h: heap task reading F1/MotoGP/Football/NBA/MLB schedules; main.cpp sportsSwitch() installs the sport's face; Settings > Sports card (all faces but bridge/scanner)
- faces/BoldFont.h: arcade fonts (Invaders): bold 7 px capitals, block digits at any size, thick 12x22 level digits (Pong keeps its own copy of the capitals in its Clockface.cpp)
- faces/TramDot.h: TramDot 7-row dot-matrix font (2-dot strokes, 1-dot gap; capitals, digits, space : - . / & ' !), tramText/tramWidth; used for team and session names on the Football, F1/MotoGP, NBA, MLB and NFL faces; generated by tools/gen_tramdot.py from ~/scripts/tram_font/dist/build_font.py
- Gamepad.cpp/.h, HidReport.h: Pac-Man only (UM_GAMEPAD, -DULTIMATRIX_BLUETOOTH, extra config in firmware/sdkconfig.bt): BLE HID game controller (NimBLE central: pair/forget/enable, GATT discovery, report-map parser for d-pad/stick); off by default (NVS btPad), uses ~90 KB heap when on
- PlaySocket.cpp/.h: Pong/Invaders only: the game controller WebSocket (GET /play on port 80, text frames "230"/"4"/"-1", first frame "t<token>" with a PIN set), same handshake as lib/wled/WledWs.cpp; read in the main loop, calls main.cpp playSteer
- Tlds.h: generated list of IANA top-level domains (tools/gen_tlds.py) used by main.cpp HostGuard (DNS-rebinding guard; also the accessScope client filter)
- Storage.cpp/.h: lists the flash disk (saved drawings vs cached data: LittleFS files such as Football's, and the F1/MotoGP cache in NVS namespace um-f1cache) and clears the cached data; GET /api/storage, POST /api/storage/clear, Advanced → Storage in settings; drawings are never removed
- Notice.cpp/.h: full-panel text/image notifications from Home Assistant, drawn over any face by main.cpp. NoticeImage.cpp/.h: bounded asynchronous HTTP(S) UMIMG/JPEG/PNG downloads and 64x64 fit/fill; NoticePng.cpp/.h decodes PNG with image-sized history and alpha over black; normal-priority images alternate with optional text
- DiskCache.h: mounts LittleFS; formats only genuinely erased cache flash
- CacheBlob.h: versioned NVS POD blobs with size/CRC validation
- NetworkBudget.h, MemoryLimits.h: shared download/update gates, feed-task coordination (feedsHeld parks feeds while a notice/DLNA picture loads or shows) and collection limits
- GzipAsset.h: UM_GZIP_ASSET symbol macro and sendGzip() for the embedded compressed web pages
- BackgroundWait.h: waits while servicing the background callback registered by main.cpp
- EspnFeed.h: yielding HTTP/JSON stream reader and ESPN timestamp parsing
- FootballCatalog.h, F1Drivers.h, PacmanColors.h: competition/team catalog, driver metadata and Pac-Man palettes
- qrcodegen.c/.h: QR code (Nayuki)

- WledCanvas.cpp and web/canvas.html: canvas editor (/canvas) and dedicated GIF loader (/gifs; same embedded asset, separate views); GIF search runs in the browser straight against the Cloudflare Worker (own private repo vandalon/ultimatrix-gifs-worker, kept at ~/ultimatrix-gifs-worker: worker.js, registry.js Durable Object, vm.js, rules.js; holds the KLIPY key); the clock only signs the page in: POST /api/canvas/auth (WledCanvas.cpp, bytecode interpreter lib/wled/SearchVm.h), with RAM animations and copyable slugs; explicit Save played GIF keeps up to 24 frames / 5 seconds in a vacant flash slot for HA playback; GIF imports use a shared 32-colour RGB888 palette (no dithering), adjustable import contrast and packed/RLE/delta/LZ/XOR-LZ indexes and bounded upload chunks; playback reuses the canvas buffer; import budget follows available data heap with reserved headroom; abandoned imports are reaped independently of the visible effect. On the ESP32-S3 PSRAM is part of the heap (SPIRAM_USE_MALLOC: malloc over 4 KB, Wi-Fi/lwIP buffers; MALLOC_CAP_8BIT counts it, panel buffers stay internal), so imports hold up to 128 frames (kMaxFrames; GET /api/canvas maxFrames tells the page) and /api/status shows freeInternalHeap/freePsram.

### lib/wled/ (optional WLED overlay, compiled into every face but the bridge; main.cpp UM_WLED_OVERLAY blocks)
- Wled.h: API (state, options, effects, overlay poll/wanted/draw/hidden, realtime, JSON API). WledState.cpp: state, presets/playlists, timers, nightlight, fades (NVS wledS/P/T). WledEffects.cpp: 39 effects + palettes (draw into the back buffer). WledRealtime.cpp: DDP/WLED UDP/Art-Net/E1.31 listeners (non-blocking, drop when not on the panel), panel lock, overlay glue. WledApi.cpp: WLED JSON API, /win, /api/wled options, mDNS _wled._tcp. WledPaint.cpp: 8 KB Paint buffer for the "i" pixel array

### lib/ feeds and face kits
- f1-feed/: F1Live (SignalR/WebSocket live timing), F1LiveState (message/state parser), F1Ticker (calendar/results/snapshots)
- football-feed/: FootballTicker collects ESPN data; EspnParse parses it; FootballSnapshot.h defines display snapshots; staging is allocated on demand and trimmed with disposable caches during WLED; GoalAnimation, TeamColors, TeamKit.h handle goal visuals and kits
- motogp-feed/: MotoGpTicker.cpp collects results/live timing into F1Ticker snapshots; MotoGpScan.h parses streams; MotoGpRiders.h maps riders/bikes
- nba-feed/: NbaTypes.h (fixed-size Snapshot: games with quarter scores, coming fixtures, two tables), NbaTicker (one feed task: ESPN basketball/nba scoreboard 20 s live / 5 min, next 3 days one request per day, standings every 30 min; JsonScan; snapshot copied under a lock)
- mlb-feed/: MlbTypes.h (Snapshot: games with runs per inning, bases/count/outs, hits/errors; fixtures of today and 3 days; AL and NL tables ordered by ESPN's playoff seed), MlbTicker (one feed task like NbaTicker: ESPN baseball/mlb scoreboard 20 s live / 5 min, standings every 30 min)
- nfl-feed/: NflTypes.h (Snapshot: week's games with quarters/down/spot/timeouts, fixtures, AFC and NFC tables), NflTicker (one feed task: scoreboard of the whole week 15 s live / 5 min idle, next week's schedule when this one is over, standings every 30 min)
- radar-feed/: RadarTicker (one feed task, HTTPS GET opendata.adsb.fi/api/v3/lat/<lat 0.1°>/lon/<lon 0.1°>/dist/<nm> every 10 s through JsonScan, keeps the nearest 128 planes in km from the clock), RadarTypes.h (Plane/Snapshot), Airlines.h (ICAO->IATA table, iataFlight), Airports.h (generated by tools/gen_airports.py from OurAirports: large airports with service)
- tetris/: TetrisDigits, TetrisLayout, TetrisShapes (digit animation, layout and block shapes)
- ha-feed/: HaConfig (slot settings in one NVS blob, separate fourth-tile/legacy-weather/washer-alert keys, token write-only), HaDefaults (defaults and entity rules), HaTemplate (builds the Jinja template, parses the result line), HaClient (WebSocket task: auth, render_template subscriptions, reconnect), HaMedia (Now playing: players template/parser, album-art fetch + ROM JPEG decode to 36x36), HaPrices (today + tomorrow hourly prices template/parser for the Energy price strip)
- firmware/lib/ha-feed/HaDevices.cpp/.h — Devices page: names of low-battery and offline devices (own HA template + parser)
- faces/: FaceKit.h, MiniFont.h, PlumberSprites.h (drawing helpers, small font and walking poses); PlumberWorld.h defines courses, mushroom drops, items and Piranha pipes; PlumberPlay.h: Mario/Luigi play yourself (player physics, obstacle floors, up to 3 creatures with combos/shells, ? blocks, coin trails, power-ups, flagpole levels)

### web/ (settings UI served by device)
- auth.js (fetch wrapper: adds X-Token to POSTs and asks for the PIN on a 401; loaded by settings.html and canvas.html), settings.html, settings.js, theme.css, manifest.webmanifest, icons/, faces/ (face thumbnails .png). The text pages (settings, js, css, wled, canvas) are gzip-compressed at build time by tools/gzip_asset.py (main/CMakeLists.txt) and served with Content-Encoding: gzip via lib/core/GzipAsset.h
- wled.html: effects/presets controls and navigation; canvas.html: canvas and GIF views, visible-only live screen in the drawing editor, LED dot styling and pause-on-edit; static panel-ready UMIMG download from the editor; opening a page does not take over the panel

### tools/
- idf.sh, setup-idf.sh: per-mode IDF command wrapper and SDK setup; UM_TARGET=esp32s3 builds into build/<mode>-s3; UM_PANEL_ROWS=32 adds -r32 (build/<mode>[-s3]-r32)
- build-bridge.sh: builds/packages the migration bridge image
- build-webflasher.sh: copies the flash parts per mode, chip and panel size (kept separate so NVS settings survive; build/<mode>[-s3][-r32] -> web-flasher/firmware/<mode>[-r32]/) and writes ESP Web Tools manifests (generated)
- release-notes.py: release notes for a tag from the commit messages since the previous tag (stable: previous stable); CI puts them on the GitHub release (beta tags get a file-less pre-release); the settings update banner links to it
- package-firmware.py: packages application images and signed OTA manifests into dist/ (generated); 64x32 images are published as <mode>-r32 with a signed "rows":32 that FirmwareUpdate.cpp checks
- check-nvs-keys.py: fails when a key stored in the "ultimatrix" NVS namespace is missing from kKnownKeys (main.cpp) or the Home cleanup list; runs in CI
- check-static-ram.py: post-build check that fails a face above the 62 KB static RAM budget (hooked in firmware/CMakeLists.txt)
- hue-test.sh: steps the clock through panel brightness levels with the POST /api/hue-test swatch grid (8 hues x 8 values); WG/WB env set the low-light channel weights
- colour-calibrate.py: finds the lowest panel brightness with right colours (test grid at rising levels, stores it as the floor via POST /api/dim-colour floor=); --tune also tries the optional hue guard, search and per-LED weights (Ctrl-C restores)

- img2base64.py: JPEG/PNG -> 64x64 rgb565_base64 JSON payload for MQTT pixels/set (Pillow)
- football-catalog/generate.py: adds leagues (+ ESPN club lists) to lib/core/FootballCatalog.h and regroups the picker by continent; re-runnable
- gzip_asset.py: gzip -9 (fixed timestamp) of one web asset for embedding
- gen_airports.py: writes lib/radar-feed/Airports.h from OurAirports airports.csv (public domain)
- preview/radar.cpp, preview/radar.py: Radar face with the real RadarRenderer and made-up aircraft, contact sheet via ffmpeg; --gif, --thumb (web/faces/radar.png), --web-gif (LED-dot GIF; web-flasher/img/radar.gif is that GIF shrunk with ffmpeg to 10 fps, 96 colours); the Binary web-flasher GIF comes from faces.py --face binary --size 256
- gen_icons.py: renders BootScreen's U logo into web app icons
- gen_tzdb.py, zones.csv: generate the build-time timezone table from zone rules
- preview/compact.cpp: the 32-row stand-in clock as a contact sheet; UM_PANEL_ROWS=32 also works for faces.py/showcase.py/nba.py/mlb.py (shim height follows it; nba/mlb render the drawGameShort etc. pages)
- preview/faces.cpp, preview/faces.py, preview/faces-scenarios.h: native pixel-art face runner, GIF generation and scenarios
- preview/boot.cpp, preview/showcase.cpp, preview/showcase.py, preview/showcase-data.json: native boot/sports/Tetris previews and sample snapshots
- preview/birthday.cpp, preview/birthday.py: native birthday-screen render to GIF
- preview/nba.cpp, preview/nba.py: NBA pages with the real NbaRenderer and made-up games, contact sheet via ffmpeg; `nba-preview <dir> ball <ms...>` renders the big clock at moments (PREVIEW_TIME="YYYY-MM-DD HH:MM" sets the time)
- preview/nfl.cpp, preview/nfl.py: NFL pages with the real NflRenderer and made-up games (64 rows or, with UM_PANEL_ROWS=32, the 32-row pages), contact sheet via ffmpeg
- preview/mlb.cpp, preview/mlb.py: MLB pages with the real MlbRenderer and made-up games, contact sheet via ffmpeg; `mlb-preview <dir> ball <ms...>` renders only the clock page
- preview/home.cpp, preview/home.py: native Home Assistant face scenes (home, energy, alerts, status) with made-up values, contact sheet via ffmpeg
- preview/refresh.py: exports README GIFs, stills/contact sheets and web face thumbnails from native renders
- preview/motogp-snapshot.py: fetches real MotoGP API data for preview snapshots; preview/motogp-scan-test.cpp checks scanners against saved downloads
- preview/shim/: Arduino/ESP/display/service stubs for native previews

### vendor/
- uzlib/: vendored inflate/checksums for PNG notifications; size-checked output buffer supplies history, no fixed dictionary; local input validation enabled
- gfx/, busio/, hub75/, wifi-manager/: vendored graphics, bus I/O, HUB75 driver and Wi-Fi provisioning dependencies; inspect only when the task needs them
- hub75/src/ESP32-HUB75-MatrixPanel-I2S-DMA.cpp: row streaming from packed six-bit lanes; full-precision color buffers allocated per frame, optimized 7/8-bit refill and aligned pixel writes; dense 6-byte column buffers and allocation-free displayed-row readback; lower panel half switches one sweep after the upper (seam fix, setRingMode) with the draw side waiting once per flip (RingStats flips/waits). Published as vandalon/ESP32-HUB75-DMA-Memory-Optimized (MIT): keep both copies in step
