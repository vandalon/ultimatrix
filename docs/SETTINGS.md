# Settings

Set **Network → Clock name** to identify each clock in MQTT and WLED, for example “Living room clock”. The name is saved across restarts and face changes and defaults to “Ultimatrix”. Renaming updates MQTT discovery and the WLED API immediately; device IDs and MQTT topics stay the same. **Use clock name for network address** is off by default. When enabled, “Living room clock” becomes `living-room-clock.local` (lowercase letters/numbers with separators replaced by hyphens; a name with no usable letters/numbers falls back to `ultimatrix`). With it off, a lone clock uses `ultimatrix.local`. When clocks detect another Ultimatrix on the network, each adds the last three MAC bytes, for example `ultimatrix-abff01.local` or `living-room-clock-abff01.local`. The suffix stays until restart. Peer detection needs this firmware on the clocks and working multicast on the LAN. The current address is shown under Network; a page opened by its old `.local` name moves to the IP address after a rename.

Open the clock's address from a phone or computer on the same network. Most changes save automatically and apply while the clock runs. Swapping blue and green needs **Save & restart**. Changing Wi-Fi or installing a face also restarts the clock. The previews under **Faces** match the clock’s panel size (64×64 or 64×32).

The page has controls for brightness, rotation (on an ESP32-S3 clock with the accelerometer, also **Automatic**, which is the default there; a 64x32 panel offers only 0° and 180°; see [Automatic rotation](HARDWARE.md#automatic-rotation-esp32-s3)), time format, timezone, time server, the location (it shows the location in use and where it comes from, and you can set your own latitude and longitude) and the current face. Sports faces add page timing and favourites. Words adds language and transition choices. Radar adds the range limits, speed unit and airports. Mario and Luigi add the world picker and the Play yourself card. Pac-Man, Space Invaders and Pong add their colour and game controls and the Play yourself card (see [Playable games](FACES.md#playable-games)).

New S3 installs use a default rotation calibration. If the board is mounted differently and the picture turns the wrong way, [calibrate the display](#calibrate-the-display). Existing valid calibrations are kept. Automatic reads the sensor during startup and uses the last steady orientation while waiting for a usable reading.

**Tetris** defaults to **Falling digits** with **Digit pieces** set to **Random**. Choose **Always the same** to reuse the original piece layouts. Changing the option restarts the digit animation. In **Game** style, computer difficulty is 1 to 9 (default 6).

**Sports** shows how many automatic switches into a sport succeeded today. Returning to a non-sports home face leaves the count unchanged. If an automatic install starts and then fails, the clock waits 30 minutes before retrying. A face running older firmware can still return home, but it cannot count the switch that brought it there. See [Sports switching](FACES.md#sports-switching).

The page and its assets are stored in firmware flash. A new setting only appears after installing firmware that contains it. If an updated page still looks old, reload it without using the browser cache.

**Admin PIN** (Advanced) is optional and can be set during first Wi-Fi setup. Use 4 to 8 digits. With a PIN set, changing clock settings or installing firmware requires it. Reads, WLED controls, Canvas saving and DLNA still work without it. The clock rejects cross-site POSTs and WLED WebSocket connections regardless of the PIN. If you forget the PIN, use the browser installer’s erase option to clear the saved settings.

**Who may open the clock** (Advanced) limits the settings pages, the APIs (including Home Assistant and the WLED app) and the telnet console to **private networks** (10.x, 172.16-31.x, 192.168.x; the default), **only the clock's own network**, or **everything that can reach it**. If the clock sits on a network with public addresses (some universities), private-only allows everything. Saving a choice that would lock out the computer you save from is refused. **Allow public host names** is off by default: the clock then refuses requests that arrive under a public domain name (a name under a real top-level domain), which stops a web page on the internet from steering your browser at the clock (DNS rebinding). Addresses, `.local`, `fritz.box` and internal names such as `joris.panel` keep working. Turn it on only if you reach the clock through a public name, for example a reverse proxy.

**Change Wi-Fi** opens provisioning again. The saved network stays available until you choose another one. The clock remembers up to five networks (for example home and work): at start it tries the one that connected last, then the strongest of the others. When a sixth is added, the one that connected longest ago is forgotten. If none connects, the setup portal opens. A clock that starts while its Wi-Fi is down (for example a router that is still starting after a power cut) also shows the setup portal. It tries a saved network once a minute while nobody is using **UM-SETUP** and closes the portal after connecting. It scans for visible networks first. Hidden networks are tried without scanning. A configured clock starts a round of five pings to its local gateway every 30 seconds. It starts the pings one second apart without pausing the display. After 10 minutes without a valid reply, it gives the gateway one last round, then restarts once and keeps trying. Three consecutive rounds with at least one reply each allow another recovery restart if a later outage occurs. First-time and manual setup suspend recovery. An update delays the restart while the clock keeps checking the gateway. A router that blocks ping can trigger the one restart even when other traffic works. The one-restart guard survives software restarts and clears after power loss.

### Brightness and night display

Under **Light sensor settings**, **Light sensor averaging** sets the window for automatic brightness and dark mode. Choose 0 to 30 seconds in 1-second steps. The default is 10 seconds. At 0, the clock uses the latest sample from the same roughly 100 ms sampling cycle. The slider shows the live value in sensor counts to three decimal places. The calibration marker and buttons use its rounded value.

While the window fills, brightness uses the available samples and the live readout shows the sample count. The sensor starts checking for a dark room once half the window is filled, or after the first sample at 0. For a threshold above 0, the sensor enters night mode when the unrounded average falls below the threshold. At a threshold of 0, it enters only at exactly zero. It clears sensor-triggered night mode when the average reaches the threshold plus one sensor count. Between the two boundaries, it keeps its current state.

Switching automatic brightness off or changing the sensor pin starts the sample history over. The fixed 2-, 5-, and 10-second comparisons use the same samples. The 5- and 10-second readings wait for their full windows. If the longer history cannot fit in memory, the clock uses up to 2 seconds and labels the fallback in the readout.

**Night schedule** uses your chosen hours or sunset to sunrise. With **Automatic brightness** on, the sensor can trigger night mode during scheduled hours. With the schedule off, it can trigger night mode at any time. The panel still follows ordinary automatic brightness outside scheduled hours. With Automatic brightness off, the enabled schedule itself turns night mode on.

When **Night clock** is on, most faces switch to a dim numeric clock while night mode is active. It is dark red by default. Pac-Man uses the border colour for its night clock. The **Binary night clock** switch shows it as binary dots instead (hours and minutes, no seconds; filled discs for 1, empty rings for 0), on every face; it is on by default on the Binary face.

WLED effects and streams, Canvas drawings, photos, GIFs and pictures played from Home Assistant stay on screen. When playback ends, the night clock comes back if it is still due.

Mario and Luigi scenes follow sunrise and sunset. The schedule can dim these faces with Automatic brightness off. Their night clock needs a dark room and respects any enabled schedule.

Sunset-to-sunrise scheduling uses fixed hours until the clock has a location. An enabled schedule stays inactive until the time syncs. The schedule is off by default.

### Birthdays

Add birthdays under **Birthdays** in settings: a name (capitals, digits and spaces, up to 12 characters), a day, a month and an optional birth year, up to 10. On that day every face is replaced by a birthday screen with the name, the age (or HAPPY BIRTHDAY! without a year) and the time. It steps aside while a favourite team's football match or any F1/MotoGP session is live (and for a minute afterwards), and the night clock still takes over at night. A 29 February birthday is celebrated on 1 March in other years. With the remote console on, `birthday` shows the screen for a minute whatever the date.

### HTTP API

The settings page uses the HTTP API for display, updates, sports switching, Canvas, and MQTT and Home Assistant setup. Browse the [stable API reference](https://vandalon.github.io/ultimatrix/api/), the [beta API reference](https://vandalon.github.io/ultimatrix/beta/api/), or the [OpenAPI source](openapi.yaml).

## Calibrate the display

Choose **Automatic** under **Display orientation**, then press **Calibrate** to open the calibration window. If the motion sensor is still being detected, the page shows its status and makes calibration available as soon as the sensor responds. A blue arrow and a yellow bar temporarily replace the clock face. Keep the screen vertical. The arrow should point at the ceiling with the bar below it. Wait for **Steady** at each position.

1. Stand the clock upright facing you. Use **Turn arrow** until the arrow points up, then press **Arrow points up**. A pink mark appears on the original top edge and stays there. Choose which side has the button pod. Release both buttons, press and hold the upper button if they are stacked or the left button if they are side by side, then release it. When the page recognises the button, press **Continue**. If the buttons are inaccessible, choose **Skip buttons** to retain the current mapping.
2. Turn the whole clock 90° clockwise so the pink edge moves to the right. Hold it there.
   - **64×64** — If the arrow points down, press **Arrow points down — flip 180°** once. When it points up, press **Start live preview**.
   - **64×32** — The arrow stays sideways for this measurement. Press **Start live preview**.
3. In the live preview, check the arrow yourself. A checkmark means you confirmed that position.
   - **64×64** — Keep the pink edge on the right, then turn the clock clockwise in quarter turns so that edge points down, left and finally up. The window shows the next position and your progress. At each of the first three positions, press **Arrow points up — confirm** only if it does.
   - **64×32** — Turn the clock upside down. Confirm the arrow points up, then return the clock upright.

   If the arrow points down, press **Arrow points down — flip 180°**. This corrects that position and its opposite. Recheck the positions requested on the page. Back in the starting position, press **Arrow points up — save** only if the arrow points up.

The button position and rotation are saved together only at the final confirmation. **Cancel** or Escape closes the window and restores the previous calibration and button mapping. The preview also stops after 15 seconds without contact with the page or after three minutes in total. Only one page can calibrate the clock at a time. If the picture looks wrong, cancel and repeat the measurements. See [sensor readings and mounting](HARDWARE.md#automatic-rotation-esp32-s3).

## Display quality

The panel runs at 8 bit per channel with a 20 MHz clock and at least 100 Hz refresh. There is one level; the clock does not lower it when memory runs short (it still stops telnet and mDNS first).

## Clock stalls on ESP32-S3

After the clock responds again, open `/api/firmware` on the clock and look at `loopStall.last`. A report gives the loop stage, how long the monitor saw it wait, and the last Wi-Fi station event. The stage shows where the loop was waiting and the trigger may be elsewhere.

The monitor attempts to save a report after at least eight seconds in one stage. A saved report survives a power cycle. A full system hang, an early power cut, or unavailable settings storage can prevent a report from being saved. `monitoring` shows whether the monitor could start on this boot.

## Remote console

The telnet console is off by default. Enable **Remote console** in settings, then connect on port 23:

```sh
telnet ultimatrix.local
```

It accepts one client at a time and has no password or encryption. Enable it only on a network you trust. It follows the same **Who may open the clock** setting as the settings pages.

When enabled, the console checks available memory once a second while running or waiting for memory to free up. If the readings stay low for three seconds, the console closes until enough memory is free. An allocation failure can also close it immediately. The console pauses while the clock prepares a face update or loads an album cover.

Use `help` for the available commands. Shared commands include `status`, `heap`, `log on`, `log off`, `reboot`, `update`, `update-status`, `birthday` and `quit`. Arrow-key history and tab completion are supported; `q` or Ctrl-D on an empty line closes the session.

Mario and Luigi add `world list` and `world <name>`.

`factory-reset yes` erases Wi-Fi credentials, settings, cached data and update history, then restarts into setup.

## USB console

The clock also takes commands over its USB cable. Use it when you cannot reach the clock over the network. It is always on, because it needs the cable.

Open the serial port at 115200 baud and send one command per line. The clock does not echo what you type. Each answer ends with a `> ` prompt. The log of the clock comes over the same port, so log lines can appear between answers.

| Command | What it does |
| --- | --- |
| `help` | Shows the commands. |
| `api GET <path>` | Calls a route of the clock's web server, for example `api GET /api/settings`. |
| `api POST <path> [body]` | The same with a form body, for example `api POST /api/night-test level=20`. Keep the form body to 500 characters. The complete command can contain up to 559 characters before the newline. |
| `pin <pin>` | Logs in on a clock that has an admin PIN. |
| `reboot` | Restarts the clock. |
| `wifi <name> <password>` | Saves a Wi-Fi network and restarts the clock to connect to it. Put a name with spaces in double quotes. |

The commands of the [remote console](#remote-console) that belong to the face also work.

An `api` answer starts with a line `< 200` (the HTTP status), then the body follows as the route sent it. The routes are in the [HTTP API description](openapi.yaml). The web server starts when the clock is on Wi-Fi, so before that an `api` call tells you that there is no web server yet.

If the clock has an admin PIN, the same rules apply as on the network. Send `pin <pin>` first. Without it, the face commands are refused and a `POST` gets the answer `401`.

On an ESP32-S3 clock, the clock can restart when a program opens the serial port. Wait for the start to end before you send a command.

`firmware/tools/serial-console.py <port> "<command>"` sends one command and prints the answer. It needs the Python package pyserial.
