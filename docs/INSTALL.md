# Install and first setup

## Hardware at a glance

Wiring, board pin maps (including the Wemos D1 R32), power and troubleshooting: see the [hardware setup guide](HARDWARE.md).

Choose a classic ESP32 Dev Module with 4 MiB of flash or an Adafruit Matrix Portal S3, and one 64×64 or 64×32 HUB75 panel. The classic ESP32 uses this wiring. Leave E disconnected for a 64×32 panel.

| HUB75 signals | ESP32 GPIOs, in the same order |
| --- | --- |
| R1, G1, B1 | 25, 26, 27 |
| R2, G2, B2 | 14, 12, 13 |
| A, B, C, D, E | 23, 19, 5, 17, 18 |
| CLK, LAT, OE | 16, 4, 15 |

You can change the display orientation and swap blue and green in settings. Automatic brightness needs a light sensor; its default pin is GPIO 35.

The [Adafruit Matrix Portal S3](HARDWARE.md#esp32-s3) plugs directly into the HUB75 connector. See [panel sizes and 64×32 features](HARDWARE.md#chaining-and-other-sizes) before choosing a build.


## Install

<p><img src="previews/quickstart.gif" alt="Illustrated quick start: choose a face and flash from the browser, scan the QR code on the panel to join the clock's Wi-Fi, choose your home network" width="560"><br><em>Illustrated quick start (drawn from the real screens, not a recording).</em></p>

### Install from your browser

The easiest way to flash a clock is the browser installer at **[vandalon.github.io/ultimatrix](https://vandalon.github.io/ultimatrix/)**. The stable installer serves the latest stable release. The [beta installer](https://vandalon.github.io/ultimatrix/beta/) serves the latest published test build.

1. Wire the panel first: see the [hardware setup guide](HARDWARE.md).
2. Connect the ESP32 to your computer with a USB data cable. Open the installer in desktop Chrome or Edge.
3. Select your panel size (64×64 or 64×32), choose a face and click Install.
4. Leave the erase option off to keep Wi-Fi credentials and settings; turn it on for a fresh start.
5. Follow [First setup](#first-setup) once it restarts.

Signed update files are mirrored under [/updates/](https://vandalon.github.io/ultimatrix/updates/). After the first install you can update and switch faces over Wi-Fi.

### Build from source

The firmware uses ESP-IDF 5.5.5 with Arduino ESP32 3.3.12 as a component. Install Git, Python, CMake and Ninja, then run these commands from the repository root:

```sh
cd firmware
./tools/setup-idf.sh  # first setup only
./tools/idf.sh football build
```

Replace `football` with a build name from [Clock faces](FACES.md). Use `UM_TARGET=esp32s3` for Matrix Portal S3 and `UM_PANEL_ROWS=32` for a 64×32 panel. Set the same variables when building, flashing or monitoring. Each combination has its own build directory and SDK configuration. The image is `firmware/build/<mode>[-s3][-r32]/ultimatrix.bin` (add the suffixes for your board and panel).

For a first USB install, stay in `firmware/` and replace `PORT` with your board's serial port:

```sh
./tools/idf.sh football -p PORT flash
./tools/idf.sh football -p PORT monitor
```

Serial output runs at 115200 baud. If the clock already has the Ultimatrix bootloader and partition table, `app-flash` writes just the application and also erases the boot selection, so the clock boots the image you just flashed even after an over-the-air install (set `UM_KEEP_OTADATA=1` to skip the erase).

To change SDK settings, run `./tools/idf.sh football menuconfig`. `sdkconfig.defaults` supplies defaults for new builds; it does not overwrite a mode's saved `build/<mode>/sdkconfig`.

### Host the browser flasher yourself

The installer above is the page in [web-flasher/](../web-flasher/index.html). To run it locally with your own builds, generate its images from `firmware/`:

```sh
./tools/build-webflasher.sh football f1
```

This writes the flash parts and manifests for the available chip and panel builds. They go under `web-flasher/firmware/<face>/` for 64×64 and `web-flasher/firmware/<face>-r32/` for 64×32. From the repository root, you can serve the page locally:

```sh
python3 -m http.server 8000 --directory web-flasher
```

Open [localhost:8000](http://localhost:8000/) in Chrome or Edge on a desktop. A flasher hosted elsewhere needs HTTPS.

## First setup

1. Power on the clock. Join the open **UM-SETUP** Wi-Fi network, or scan the QR code on the panel.
2. Open [192.168.4.1](http://192.168.4.1/) if your phone does not open the setup portal. Choose your Wi-Fi network and enter its password.
3. After the clock restarts, reconnect your phone to your normal Wi-Fi. Open [ultimatrix.local](http://ultimatrix.local/) or the IP address shown on the panel and in the serial log.
4. On the first setup, the clock stays on its welcome screens until you press **Start the clock** on the settings page. It then restarts into the selected face.

If `ultimatrix.local` does not open on your device, use the IP address. It can change when your router assigns a new one.

The clock detects its timezone and approximate location from the network's public IP address. You can choose the timezone yourself. Europe/Amsterdam is the initial default if no location has been detected. Time is synced through NTP.

Your settings stay saved across restarts.
