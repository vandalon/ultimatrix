# Home Assistant

Two links to Home Assistant exist. The Home face reads your data over the WebSocket API. The optional MQTT link lets Home Assistant control the clock.

## Connect the Home face

The `home` face needs Home Assistant on the same network. It connects over the WebSocket API (HTTP or HTTPS; the certificate is not verified) and subscribes to one template that Home Assistant renders, so it only receives a short line of values when they change.

1. In Home Assistant, open your profile, Security, and create a long-lived access token.
2. Switch the clock to the Home face, open its settings page and fill in the Home Assistant card: the address (for example `homeassistant.local:8123`) and the token. The clock keeps the token and never shows it again.
3. Choose the pages and what each tile shows. Empty entity fields detect their entities automatically (shown as grey tags); remove a tag or type an entity or group to use your own list.

**Pages**
- **Energy** (first, when sources are available): house, solar or battery and grid, now and today, with the last 20 hours. **Auto** reads the Energy dashboard when the clock connects. **Fill from Home Assistant** fills empty fields or completes lists of meters. The clock saves those changes automatically.
- **Home**: up to six tiles (temperature, humidity, people home, power, custom number, CO₂, rain, EV charge, energy price, outdoor humidity, weather or nothing), state icons for doors, windows, garage, washer, lights and the alarm, and a bottom bar of counts (low batteries, offline devices, water leaks, open blinds, media playing, heating). Choose an entity or group to limit a count. The Power tile shows W or kW. Long readings can put the unit under the number. If you choose sensors for the tile, it adds them up. Leave the field empty to use **House power now** from the clock's Energy settings. If that field has no sensor, the tile uses the Energy dashboard's whole-home power sensor if it has a valid W or kW reading. Otherwise it can estimate house power from net grid import plus solar production plus net battery discharge. It uses the first grid entry in the Energy dashboard with a live power sensor. Grid entries with only kWh meters are skipped, including separate tariff entries. If several grid entries have live sensors, only the first counts. This estimate needs at least one solar or battery source. The chosen grid sensor and every configured solar or battery source must give a valid W or kW reading. A dash means no usable reading. A grid meter on its own and cumulative kWh meters cannot fill the tile automatically.
- **Now playing** (optional) shows the title and artist from the first playing player in your list of up to four. JPEG covers can also appear dimmed behind other pages.
  - Long lines scroll one pixel at a time, about every 60 ms, and pause for about 1.4 seconds at each end. The scroll step uses a whole number of panel refreshes. Each new track starts at the left.
  - For Music Assistant radio, choose the Music Assistant player for the most complete track information. If a speaker on a Music Assistant playlist, or a Music Assistant radio player, only reports the station, the clock checks other playing Music Assistant radio players. It fills in the song only when the station matches exactly and the reported tracks agree. An explicit different song is left alone.
  - For online radio covers, turn on both **Radio stations: show the song's album art when there is one** and **Find missing album art online**. Both default to off. Together they search Deezer and then iTunes by artist and title before using the player picture, which can be a fixed station logo. The online option sends those two fields to the search services and allows external pictures. For ordinary music the player picture still comes first.
  - Radio defaults to the station logo. The clock uses the player picture for stations inferred from Music Assistant. For other stations the logo search sends the station name and country to radio-browser.info and uses wsrv.nl for resizing.

On 64×32, the Home face uses compact pages. The Energy graph, Now playing and album art options are hidden. [See the 32-row layouts.](HARDWARE.md#chaining-and-other-sizes)

**Alerts** for the alarm, doorbell, a finished washer and a door left open each have their own options: also at night, full brightness, and flashing the panel.

The automatic **Offline** status icon uses the same device check, even when the Device problems page is off. Excluding an entity from this automatic icon excludes its whole device from the icon count. The page keeps its own list. Manually selected entities keep their existing count.

The optional **Device problems** page lists each offline Home Assistant device once under its device name. If the device has one connectivity sensor, it is listed after that sensor has been off or unavailable for more than 10 minutes. Otherwise, all relevant entities must have been unavailable for that long. Media players and remotes are excluded from that check. Use the Home Assistant label `offline_ignore` to exclude a device or entity. The page also shows batteries at 20% or less and binary battery sensors reporting low.

Preview the screens with `python3 firmware/tools/preview/home.py` (needs ffmpeg).

## Control from Home Assistant (MQTT, optional)

Every face can be controlled from Home Assistant over MQTT. It is off until you switch it on under **Home Assistant (MQTT)** on the settings page: enter the address of your MQTT broker (the Mosquitto add-on, for example) and, if it needs them, a username and password. Home Assistant then discovers the clock as a device with these entities:

- **Brightness**, **Auto brightness** and **Night clock** as controls.
- All the standard settings under the device's configuration: minimum brightness, night mode, night from sunset to sunrise, night start and end (`HH:MM`), display orientation (0, 90, 180, 270, and `auto` on an ESP32-S3 with the accelerometer; only 0, 180 and `auto` on a 64x32 panel), 24-hour clock, automatic time zone, time zone, time server, the light sensor's dark and bright levels, swap blue and green (restarts the clock), automatic updates and the remote console. Changes from Home Assistant apply at once and are stored a moment later; changes made on the settings page show up in Home Assistant too. Bad values are ignored.
- With **Auto brightness** on, the **Night mode** switch limits sensor-triggered night mode to the scheduled hours. With Auto brightness off, that switch enables scheduled night mode.
- **Light level** is the rounded ADC reading from the selected **Light sensor averaging** window. **Light level (2 s average)**, **Light level (5 s average)** and **Light level (10 s average)** show the same samples to two decimal places. The clock sends a state update about every 10 seconds. Readings are unknown while automatic brightness is off. The selected window and the 2-second comparison start with the first sample. The 5- and 10-second comparisons wait for their full windows after startup, re-enabling automatic brightness or changing the sensor pin. If the clock has too little free memory for the longer averages, the 5- and 10-second readings are unavailable.
- **Restart** and **Check for updates** buttons.
- **Firmware**, an update entity: Home Assistant shows when a newer version is available and installs it from the device page or an automation (the clock restarts when it is done, and shows the progress while it downloads). It follows the update source of the settings page.
- **Notification**: a notify entity. Call `notify.send_message` on it (it needs a Home Assistant release with MQTT notify entities) to show a message on the panel, whatever the face. Plain text understands two markers:

  - `Title|message` puts a title above the message (the first 20 characters of the title are shown).
  - A leading `!` makes it high priority.

  ```yaml
  action: notify.send_message
  target:
    entity_id: notify.ultimatrix_notification
  data:
    message: "!Front door|Someone is at the door"
  ```

  For a colour or a display time, publish JSON to `ultimatrix/<id>/notify/set`, for example with the `mqtt.publish` action:

  ```yaml
  action: mqtt.publish
  data:
    topic: ultimatrix/<id>/notify/set
    payload: '{"title": "Front door", "message": "Someone is at the door", "priority": "high", "color": "red", "seconds": 20}'
  ```

  JSON fields: `message` (up to 200 characters), `title`, `color` (a name such as `red` or `#rrggbb`), `seconds` (2 to 300) and `priority` (`normal` or `high`). Each line of message text is centred horizontally; short messages are also centred vertically below the header. Text that does not fit scrolls, and the message stays up long enough to scroll through. A **normal** message shows as plain text for 10 seconds, waits while night mode is on, with or without the night clock (up to an hour) and does not replace an urgent one. A **high** priority message shows at once at full brightness, whatever the hour, blinks like the doorbell on the Home face with a warning sign, and stays 30 seconds. An empty message dismisses what is showing.
  Static JPEG and PNG pictures use the same Notification entity: send a JSON string in its message field. For example, put a baseline JPEG at `/config/www/clock-picture.jpg` on Home Assistant, then send:

  ```yaml
  action: notify.send_message
  target:
    entity_id: notify.ultimatrix_notification
  data:
    message: >-
      {"image":"http://homeassistant.local:8123/local/clock-picture.jpg","seconds":15}
  ```

  To send a picture without hosting it, put a 64×64 RGB565 image in the JSON as `image_rgb565` (10,924 base64 characters, the same format as the [MQTT pixel commands](MQTT_PIXELS.md)), together with the optional `title`, `message`, `priority` and `seconds`. A 64×32 panel shows the middle 32 rows of this format. It works on the `notify/set` topic (the whole message is limited to 12 KB, and memory must be free when it arrives), and `firmware/tools/img2base64.py picture.jpg --notify --yaml` builds the complete action from any JPEG or PNG.

  Use your clock's actual entity ID. The `image` field also works with `mqtt.publish` on the existing notification topic. At normal priority, optional `title` and `message` alternate with the picture every three seconds (at least six seconds total so both can be seen). Image-only notifications fill the panel, fitting the picture with black bars to preserve its shape by default. Add `"scale":"fill"` to fill the panel, cropping the centre without stretching; `"scale":"fit"` keeps the whole picture. Normal priority still waits for night mode to end; high priority shows the picture continuously at full brightness, including during night mode, without borders, blinking or text. The duration starts after loading, then the clock returns to its face.

  Pictures can be baseline JPEGs or non-interlaced PNGs, served by an HTTP(S) URL the clock can reach (up to 256 characters). The clock sends no authentication headers and does not follow redirects; a Home Assistant `/local/` URL works without a token.

  - **JPEG** is the format for photos, camera snapshots and anything larger than the panel: up to 2048×2048 pixels and 128 KiB. It is decoded in small blocks and scaled down on the way, so its memory use does not depend on the picture size.
  - **PNG** is meant for small pictures such as icons and pixel art, ideally pre-sized to the panel. PNG decoding needs the whole decoded image in one block of memory, so large PNGs are refused (the console shows `PNG needs N bytes of decode memory`). Measured on the Home face: a 165×115 RGBA PNG needs about 79 KB and a 512×512 RGBA PNG about 1 MB, while the largest free block is usually under 30 KB. As a rule of thumb, stay below about 60×60 for RGBA, 70×70 for RGB and 120×120 for 8-bit palette PNGs. Larger pictures should be sent as JPEG. Supported: grayscale/palette at 1, 2, 4 or 8 bits and RGB/alpha at 8 bits per channel, with transparency shown against black. Not supported: interlaced, 16-bit and animated PNG.

  Picture downloads wait for available memory and quiet live feeds, and give up after 30 seconds. Failed pictures fall back to the supplied text; an image-only failure leaves the face visible. Images stay in RAM only. HTTPS follows the feeds' existing policy without certificate verification. Sending an empty message dismisses the notification, including its picture.

  To show a doorbell snapshot, use these actions after your automation's doorbell trigger. Replace the camera, notification entity and HA address:

  ```yaml
  actions:
    - action: camera.snapshot
      target:
        entity_id: camera.front_door
      data:
        filename: /config/www/doorbell.jpg
    - action: notify.send_message
      target:
        entity_id: notify.ultimatrix_notification
      data:
        message: >-
          {"image":"http://192.168.1.100:8123/local/doorbell.jpg","scale":"fill","seconds":20,"priority":"high"}
  ```

  This example crops the centre to fill the panel and shows only the image at full brightness for 20 seconds. Omit `scale` to keep the whole picture with black bars.

  Create `/config/www` first and allow HA to write snapshots there. This saves the camera's original image without resizing; it must meet the JPEG limits above. Files in `/config/www` are served under `/local/` without authentication, so use a picture you are comfortable making accessible to anyone who can reach that HA address.

Canvas has a **Download picture** button for the current editor image. It exports a static 64×64 `.bmp`. The middle 32 rows are shown on a 64×32 panel. Upload it in Home Assistant under Media, then pick the clock's media player (the DLNA Digital Media Renderer integration finds it automatically) and use Browse media > Play. The picture stays until Stop and takes priority over the automatic night clock. You can also serve the file at a reachable HTTP(S) URL and use it in a notification's `image` field. Animation frames are not exported. A BMP played with Home Assistant's Play media has been checked on a real clock; PNG and JPEG over DLNA have not. Home Assistant's Internal URL must be reachable from the clock (when Home Assistant runs in Docker, use the Docker host's LAN address).

- **Face** (Configuration): a dropdown of the seventeen faces that shows the face now running. Choosing another one installs that face's signed image over Wi-Fi and restarts the clock, exactly like the **Faces** category on the settings page. Choosing the current face does nothing. A live match or session can block a download. If the requested image is already prepared in the spare slot, the clock switches straight to it. A download needs a reachable update source; if memory is too short it restarts first and installs before the feeds start. Because one click downloads and installs another image, don't wire it to an automation unless you mean it, and keep your MQTT broker closed to untrusted clients. Only signed images are accepted.
- **WLED brightness**: while WLED has the panel, the panel is at full brightness and only the WLED brightness sets the light. The clock's brightness slider, automatic brightness and night level do not apply, and they return with the clock face. At 100% a full white panel draws much more current than a clock face, so use a power supply that can deliver it.
- **Saved picture** (with WLED enabled in the firmware): a dropdown of pictures and animations saved on the clock. Choose an item to show it, or **Off** to return to the clock face. WLED must be enabled in settings. This uses WLED playback, so the normal night/live-sports rules still apply. Items play until switched off, replaced, or the configured WLED idle timeout expires; animations loop.

  Save still drawings in **Canvas** on either panel size. The **Animations** page supports GIF search and GIF and photo import on both panel sizes. Imports use the active panel dimensions and keep the source proportions. You can save a played GIF for Home Assistant on either size. On a 64×32 build, older 64×64 animations stay listed in **Canvas** so you can delete them. They require a 64×64 build to play. JPEG and PNG through notifications or DLNA still work and fit the active panel.

  On a 64×64 build, to keep a played KLIPY GIF, open **Animations**, load it, enter a name and press **Save played GIF**. New saved animations are limited to the first **24 frames or 5 seconds**, whichever is shorter. Temporary imports can still play up to 64 frames (128 on the ESP32-S3). There are **8 shared slots** and 128 KiB of filesystem space shared with other clock data; saving checks available space and never overwrites an occupied slot. Saved items survive restarts. Use the saved list on Canvas or Animations to remove them. Cached data left by the faces can be cleared under **Advanced → Storage**. HA's dropdown refreshes within about five seconds; labels include the slot number so duplicate names remain distinct.

  ```yaml
  action: select.select_option
  target:
    entity_id: select.ultimatrix_saved_picture
  data:
    option: "1. Happy cat"
  ```

  Replace the entity ID and option with those shown in HA. Select `Off` with the same action to return to the face. KLIPY search results also show their copyable slug for identification; notifications cannot yet fetch a GIF by slug. Saving converted frames once avoids needing an HA conversion helper for later playback.

  **GIF search and earlier versions.** From v0.7.3 the GIF search goes through a small Cloudflare Worker that holds the KLIPY key, so the key is no longer inside the firmware. Versions before v0.7.3 searched with a key built into the firmware, and that key has been retired: **GIF search no longer works in v0.7.2 and earlier. Update to v0.7.3 or later.** Everything else in those versions is unaffected. A clock registers itself with the Worker the first time you search (the Home Assistant connection pauses for a few seconds), and the Worker limits searches per clock. If you fork the firmware, run your own Worker and point `kSearchHost` in `lib/wled/WledCanvas.cpp` and `SEARCH` in `web/canvas.html` at it.

- **Wi-Fi signal**, **Gateway ping** and **Free memory**, as diagnostics. Gateway ping uses the same local check as offline recovery. Each round starts five pings one second apart, with a new round every 30 seconds. The sensor shows the rounded average in milliseconds of the pings that answered in the last completed round. If none answered, it shows unknown. The reading expires after 75 seconds without an MQTT update. Some routers block ping.

The link is plain MQTT on your local network, without encryption. Broker writes and disconnects run outside the display loop. If the broker drops out, the clock keeps drawing while MQTT reconnects. Discovery and current state are sent again when it connects. The link uses about 4 KB of extra task stack while active and holds one outgoing message at a time.

The retained MQTT state at `ultimatrix/<id>/state` includes `light_level`, `light_level_2s`, `light_level_5s` and `light_level_10s`. A reading without enough samples is `null`.

## MQTT pixels

Automations can draw individual pixels or send a complete image over MQTT. The full-frame payload stays 64×64 on both panel sizes. The **Display** sensor reports the current display mode. See [MQTT pixel commands](MQTT_PIXELS.md) for topics, limits and Home Assistant examples.
