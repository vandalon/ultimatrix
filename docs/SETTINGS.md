# Settings

## Settings

Set **Network → Clock name** to identify each clock in MQTT and WLED, for example “Living room clock”. The name is saved across restarts and face changes and defaults to “Ultimatrix”. Renaming updates MQTT discovery and the WLED API immediately; device IDs and MQTT topics stay the same. **Use clock name for network address** is off by default. When enabled, “Living room clock” becomes `living-room-clock.local` (lowercase letters/numbers with separators replaced by hyphens; a name with no usable letters/numbers falls back to `ultimatrix`). With it off, a lone clock uses `ultimatrix.local`. When clocks detect another Ultimatrix on the network, each adds the last three MAC bytes, for example `ultimatrix-abff01.local` or `living-room-clock-abff01.local`. The suffix stays until restart. Peer detection needs this firmware on the clocks and working multicast on the LAN. The current address is shown under Network; a page opened by its old `.local` name moves to the IP address after a rename.

Open the clock's address from a phone or computer on the same network. Most changes save automatically and apply while the clock runs. Swapping blue and green needs **Save & restart**. Changing Wi-Fi or installing a face also restarts the clock.

The page has controls for brightness, rotation (on an ESP32-S3 clock with the accelerometer, also **Automatic**, see [Automatic rotation](HARDWARE.md#automatic-rotation-esp32-s3)), time format, timezone, time server, the location (it shows the location in use and where it comes from, and you can set your own latitude and longitude) and the current face. Sports faces add page timing and favourites. Words adds language and transition choices. Radar adds the range limits, speed unit and airports. Mario and Luigi add the world picker and the Play yourself card. Pac-Man, Space Invaders and Pong add their colour and game controls and the Play yourself card (see [Playable games](FACES.md#playable-games)).

The page and its assets are stored in firmware flash. A new setting only appears after installing firmware that contains it. If an updated page still looks old, reload it without using the browser cache.

**Admin PIN** (Advanced) is optional and also asked once during the first Wi-Fi setup. With a PIN set, the settings page asks for it before it changes anything; everything WLED (the apps, Home Assistant's WLED link, presets, timers, backup and the drawing editor with saving) keeps working without it. If you forget it, flash the clock again.

**Who may open the clock** (Advanced) limits the settings pages, the APIs (including Home Assistant and the WLED app) and the telnet console to **private networks** (10.x, 172.16-31.x, 192.168.x; the default), **only the clock's own network**, or **everything that can reach it**. If the clock sits on a network with public addresses (some universities), private-only allows everything. Saving a choice that would lock out the computer you save from is refused. **Allow public host names** is off by default: the clock then refuses requests that arrive under a public domain name (a name under a real top-level domain), which stops a web page on the internet from steering your browser at the clock (DNS rebinding). Addresses, `.local`, `fritz.box` and internal names such as `joris.panel` keep working. Turn it on only if you reach the clock through a public name, for example a reverse proxy.

**Change Wi-Fi** opens provisioning again. The saved network stays available until you choose another one. The clock remembers up to five networks (for example home and work): at start it tries the one that connected last, then the strongest of the others. When a sixth is added, the one that connected longest ago is forgotten. If none connects, the setup portal opens. A clock that starts while its Wi-Fi is down (for example a router that is still starting after a power cut) also shows the setup portal. It then looks for its saved networks once a minute, as long as no phone is on **UM-SETUP**, and goes back to normal by itself when the network is there again. A hidden network gets a connection attempt each minute instead.

### Brightness and night display

Brightness can be fixed or follow a light sensor. With automatic brightness enabled, the panel dims to the minimum brightness, and the night clock comes on, when the sensor reads dark and also during the night hours or from sunset to sunrise, if you set those (switch the night clock off to keep the face up while it dims); use the live sensor reading to set the dark and bright limits. Readings are averaged, and small changes are ignored to reduce flicker.

Most faces can switch to a dim numeric clock during chosen hours, from sunset to sunrise, or when the sensor detects a dark room. These work together, also with automatic brightness on. It is dark red by default. Pac-Man uses the border colour for its night clock. The **Binary night clock** switch shows it as binary dots instead (hours and minutes, no seconds; filled discs for 1, empty rings for 0), on every face; it is on by default on the Binary face.

Mario and Luigi scenes follow sunrise and sunset. On these two faces the night schedule only dims the panel; only a dark room switches them to the dim numeric clock.

Changes tied to sunrise and sunset need a detected location. Automatic brightness and the night schedule are off by default.

### Birthdays

Add birthdays under **Birthdays** in settings: a name (capitals, digits and spaces, up to 12 characters), a day, a month and an optional birth year, up to 10. On that day every face is replaced by a birthday screen with the name, the age (or HAPPY BIRTHDAY! without a year) and the time. It steps aside while a favourite team's football match or any F1/MotoGP session is live (and for a minute afterwards), and the night clock still takes over at night. A 29 February birthday is celebrated on 1 March in other years. With the remote console on, `birthday` shows the screen for a minute whatever the date.

### HTTP API

Everything the settings page does goes through the clock's HTTP API: settings, display brightness and the colour tests, firmware updates, sports switching, saved pictures and GIFs, MQTT and Home Assistant setup. It is fully documented with OpenAPI: browse the [API documentation](https://vandalon.github.io/ultimatrix/api/) (the test versions are in the [beta documentation](https://vandalon.github.io/ultimatrix/beta/api/)) or read the spec in [docs/openapi.yaml](openapi.yaml). The same access rules apply as for the settings page: the admin PIN, and **Who may open the clock**.

## Display quality

The panel runs at 8 bit per channel with a 20 MHz clock and at least 100 Hz refresh. There is one level; the clock does not lower it when memory runs short (it still stops telnet and mDNS first).

## Remote console

The telnet console is off by default. Enable **Remote console** in settings, then connect on port 23:

```sh
telnet ultimatrix.local
```

It accepts one client at a time and has no password or encryption. Enable it only on a network you trust. It follows the same **Who may open the clock** setting as the settings pages.

Use `help` for the available commands. Shared commands include `status`, `heap`, `log on`, `log off`, `reboot`, `update`, `update-status`, `birthday` and `quit`. Arrow-key history and tab completion are supported; `q` or Ctrl-D on an empty line closes the session.

Mario and Luigi add `world list` and `world <name>`.

`factory-reset yes` erases Wi-Fi credentials, settings, cached data and update history, then restarts into setup.
