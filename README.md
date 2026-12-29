# Ultimatrix

<p>
  <img src="docs/photos/home-assistant-connecting.jpg" alt="The Home face connecting to Home Assistant" width="24%">
  <img src="docs/photos/home-assistant-home.jpg" alt="Home Assistant Home page on the LED matrix clock" width="24%">
  <img src="docs/photos/home-assistant-energy.jpg" alt="Home Assistant Energy page on the LED matrix clock" width="24%">
  <img src="docs/photos/home-assistant-now-playing.jpg" alt="Home Assistant Now playing page on the LED matrix clock" width="24%">
</p>

<p align="center">
  <img src="docs/previews/quickstart.gif" alt="Flash the clock from the browser, join its Wi-Fi and pick a face" width="480">
</p>

Ultimatrix is an LED matrix clock for an ESP32 and a 64×64 or 64×32 HUB75 panel. It shows the time, and it can also show live sports, a radar of the aircraft overhead, or your Home Assistant data. Several faces can play themselves or let you take over from your phone.

## What you need

- An ESP32 board. The easy choice is the Adafruit Matrix Portal S3, which plugs straight into the panel. A classic ESP32 board with 4 MiB flash also works, with jumper wires.
- One HUB75 LED panel (P2.5, P3 or P4). Use a 64×64 panel with an E address line or a 64×32, 1/16-scan panel.
- A 5 V power supply, 4 A or more.
- A USB data cable for the first flash.

Total cost depends on the panel, controller, power supply and shipping. See the [hardware guide](docs/HARDWARE.md) for wiring and board options.

## Install

1. Open the [browser installer](https://vandalon.github.io/ultimatrix/) in Chrome or Edge.
2. Connect the board with the USB cable, select 64×64 or 64×32 to match your panel, choose a face, and flash it.
3. Join the `UM-SETUP` Wi-Fi network, pick your home Wi-Fi, and press Start the clock.

No compiler is needed. The steps in full, and how to build from source, are in [Install and first setup](docs/INSTALL.md).

## Clock faces

Each face has its own firmware image, so the clock runs one face at a time. You can switch faces from the settings page. Enable sports auto-switching in Settings to switch to a sports face around the start of a game or session.

<table><tr><td><img src="docs/previews/home.gif" alt="Home Assistant clock" title="Home Assistant clock" width="110" style="width:110px;max-width:110px"></td><td><img src="docs/previews/football.gif" alt="Football clock" title="Football clock" width="110" style="width:110px;max-width:110px"></td><td><img src="docs/previews/f1.gif" alt="Formula 1 clock" title="Formula 1 clock" width="110" style="width:110px;max-width:110px"></td><td><img src="docs/previews/motogp.gif" alt="MotoGP clock" title="MotoGP clock" width="110" style="width:110px;max-width:110px"></td></tr><tr><td><img src="docs/previews/tetris.gif" alt="Tetris clock" title="Tetris clock" width="110" style="width:110px;max-width:110px"></td><td><img src="docs/previews/word.gif" alt="Words clock" title="Words clock" width="110" style="width:110px;max-width:110px"></td><td><img src="docs/previews/mario.gif" alt="Mario clock" title="Mario clock" width="110" style="width:110px;max-width:110px"></td><td><img src="docs/previews/luigi.gif" alt="Luigi clock" title="Luigi clock" width="110" style="width:110px;max-width:110px"></td></tr></table>

- Home: the clock with Home Assistant data (energy, home status, now playing, alerts).
- Football, Formula 1, MotoGP, NBA, MLB and NFL: live scores, results, tables and standings.
- Flight Radar: a live radar of the aircraft around the clock.
- Tetris: falling blocks build the time. In Game style the computer plays real Tetris.
- Words: the time spelled out in 16 languages.
- Binary: the time as rows or columns of binary dots.
- Beat Time: Internet Time, the day in 1000 beats (@000 to @999), in three styles.
- Mario and Luigi: scrolling worlds with the time in the blocks.
- Pac-Man, Space Invaders and Pong: self-playing games with the time on screen.

All faces, their options and the [sports auto-switch](docs/FACES.md#sports-switching) are in [Clock faces](docs/FACES.md). The games and their controls are in [Playable games](docs/FACES.md#playable-games).

## Home Assistant

- The Home face reads your data over the Home Assistant WebSocket API with a long-lived access token. You set it up on the settings page.
- Pages: Energy, Home (people, doors, windows, lights, alarm) and Now playing, with album art.
- Alerts for the doorbell, a finished washer, an open door and the alarm.
- Optional MQTT link: send text and pictures from Home Assistant and control the clock from there. A 64×64 build can also play saved GIFs.

Setup and details: [Home Assistant](docs/HOME_ASSISTANT.md).

## More documentation

- [Install and first setup](docs/INSTALL.md)
- [Hardware](docs/HARDWARE.md)
- [Clock faces, sports and games](docs/FACES.md)
- [Home Assistant and MQTT](docs/HOME_ASSISTANT.md) and [MQTT pixels](docs/MQTT_PIXELS.md)
- [Settings](docs/SETTINGS.md), including the admin PIN, Wi-Fi, brightness and the remote console
- [Updates](docs/UPDATES.md)
- [Architecture](docs/ARCHITECTURE.md) and [development](docs/DEVELOPMENT.md)
- [HTTP API reference](https://vandalon.github.io/ultimatrix/api/) and [OpenAPI source](docs/openapi.yaml)

## Credits and licences

Ultimatrix is inspired by the original [Clockwise](https://github.com/jnthas/clockwise) project by Jonathan Thas. Thank you for the idea and the groundwork.

The HUB75 panel driver is a memory-optimised fork of [ESP32-HUB75-MatrixPanel-DMA](https://github.com/mrcodetastic/ESP32-HUB75-MatrixPanel-DMA), published separately as [ESP32-HUB75-DMA-Memory-Optimized](https://github.com/vandalon/ESP32-HUB75-DMA-Memory-Optimized).

Licences vary across the project. See [licence scope](LICENSE_SCOPE.md) and [third-party notices](THIRD_PARTY_NOTICES.md). This is an unofficial fan project. The character names belong to their owners. Name, domain and trademark availability have not been verified.
