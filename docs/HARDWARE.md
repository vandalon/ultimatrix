# Hardware setup

How to connect and power a 64×64 or 64×32 HUB75 panel with an ESP32. For flashing the firmware afterwards, see [Install](INSTALL.md).

## What you need

| Part | Notes |
| --- | --- |
| Classic ESP32 board | ESP32-WROOM-32 with 4 MiB flash or more. See [Supported boards](#supported-boards). |
| HUB75 panel | One 64×64 panel with an E address line or one 64×32, 1/16-scan panel. P2.5, P3 and P4 refer to pixel pitch. |
| 5 V power supply | 4 A for one panel at normal brightness; 5 A or more leaves room for full white. |
| 16-pin HUB75 ribbon cable | Usually comes with the panel. |
| 14 jumper wires | Female-to-female for pin headers, or a breakout/shield (see [Wiring options](#wiring-options)). |
| USB data cable | For the first flash. Charge-only cables do not work. |
| Optional: LDR and 10 kΩ resistor | For automatic brightness. |

Also supported: the Adafruit Matrix Portal S3 (see [ESP32-S3](#esp32-s3)). Not supported: ESP32-S2, C3 and C6 boards, and classic ESP32 boards with PSRAM modules (WROVER, see [Pin conflicts](#pin-conflicts)).

## ESP32-S3

The S3 images are built for the Adafruit Matrix Portal S3 (8 MB flash, 2 MB quad PSRAM). The panel plugs into its HUB75 socket, so there are no jumper wires. Other ESP32-S3 boards use different pins and memory, and these images do not start on them. The firmware uses the PSRAM as extra heap for large buffers (such as imported GIF frames); the panel buffers stay in internal RAM. For automatic brightness, wire a [light sensor](#light-sensor-optional).

The pin map below is for the classic ESP32 only.

## Default wiring

The firmware drives the panel with these GPIOs. They are fixed in the firmware, so use exactly these pins.

| HUB75 signal | ESP32 GPIO | HUB75 signal | ESP32 GPIO |
| --- | --- | --- | --- |
| R1 | 25 | A | 23 |
| G1 | 26 | B | 19 |
| B1 | 27 | C | 5 |
| R2 | 14 | D | 17 |
| G2 | 12 | E | 18 |
| B2 | 13 | CLK | 16 |
| LAT | 4 | OE | 15 |

Two ground wires (HUB75 pins 4 and 16) go to any ESP32 GND pin. Connect both.

### HUB75 connector

Looking at the panel's **input** connector (usually marked with an arrow pointing into the panel, or "IN"), the standard 2×8 pinout is:

```
        ┌───────┐
  R1  1 │ ●   ● │ 2  G1
  B1  3 │ ●   ● │ 4  GND
  R2  5 │ ●   ● │ 6  G2
  B2  7 │ ●   ● │ 8  E
   A  9 │ ●   ● │ 10 B
   C 11 │ ●   ● │ 12 D
 CLK 13 │ ●   ● │ 14 LAT
  OE 15 │ ●   ● │ 16 GND
        └───────┘
```

The key notch (a gap in the shroud) is usually at the top. If your panel's silkscreen disagrees with this drawing, trust the silkscreen: manufacturers differ.

**Check the E line.** Most 64×64 panels have E on pin 8, as shown. A few put E on pin 4 (and a ground on pin 8) or have solder pads to choose. If the bottom half of the picture is scrambled or missing after wiring, check the panel's documentation for where E goes. Wire the E signal (GPIO 18) to the pin your panel uses.

### Pin map by board

The GPIO numbers are the same on every classic ESP32. Only the silkscreen labels differ. Look for `GPIOn`, `IOn` or `Dn` next to the pin.

| Signal | GPIO | ESP32 DevKit V1 (DOIT, 30/38 pin) | ESP32-DevKitC V4 | NodeMCU-32S |
| --- | --- | --- | --- | --- |
| R1 | 25 | D25 | IO25 | IO25 |
| G1 | 26 | D26 | IO26 | IO26 |
| B1 | 27 | D27 | IO27 | IO27 |
| R2 | 14 | D14 | IO14 | IO14 |
| G2 | 12 | D12 | IO12 | IO12 |
| B2 | 13 | D13 | IO13 | IO13 |
| A | 23 | D23 | IO23 | IO23 |
| B | 19 | D19 | IO19 | IO19 |
| C | 5 | D5 | IO5 | IO5 |
| D | 17 | TX2 | IO17 | IO17 |
| E | 18 | D18 | IO18 | IO18 |
| CLK | 16 | RX2 | IO16 | IO16 |
| LAT | 4 | D4 | IO4 | IO4 |
| OE | 15 | D15 | IO15 | IO15 |
| GND | – | GND (two) | GND (two) | GND (two) |

On the DOIT DevKit V1, GPIO 16 and 17 are labelled RX2 and TX2, which is the one trap in that table. They are ordinary GPIOs here, not a serial port.

### Wemos D1 R32 (Arduino Uno shape)

The D1 R32 (also sold as "ESP32 D1 R32" or "D1 Uno32") has the Arduino Uno layout and labels most pins `D0` to `D13` and `A0` to `A5` next to the GPIO number. The GPIOs are the same as above; only the names differ.

| Signal | GPIO | D1 R32 label | Header |
| --- | --- | --- | --- |
| R1 | 25 | D3 | digital |
| G1 | 26 | D2 | digital |
| B1 | 27 | D6 | digital |
| R2 | 14 | D7 | digital |
| G2 | 12 | D8 | digital |
| B2 | 13 | D9 | digital |
| A | 23 | D11 | digital |
| B | 19 | D12 | digital |
| C | 5 | D10 | digital |
| D | 17 | D4 | digital |
| E | 18 | D13 | digital |
| CLK | 16 | D5 | digital |
| LAT | 4 | A1 | analog |
| OE | 15 | IO15 | extra pad row, see below |
| GND | – | GND (two) | power or digital header |

- **OE (GPIO 15) is not on an Uno header.** It is on a separate 1×3 pad row beside the power header, labelled `IO15`, and it is usually not soldered. Solder a wire or a pin header there.
- **LAT is on A1.** Analog pins work as plain digital outputs here.
- **Do not use the board's A0.** It is GPIO 2, which also drives the on-board LED, and it is not used by the panel.
- **Silkscreen errors.** On some boards the labels on A2 and A4 are wrong (they print `IO36` and `IO38` but the pins are GPIO 35 and 36). These two pins are not used for the panel, but are relevant if you wire a light sensor: use GPIO 35 or 36 by number, not by the printed label.
- **Uno shields do not fit.** A normal Uno HUB75 shield assumes Uno pins. This pinout does not match any shield, so wire with jumpers.
- The light sensor default (GPIO 35) is the pin labelled `A2` on the D1 R32.

## Supported boards

The firmware is built and tested on a classic ESP32 Dev Module with 4 MiB flash. Any board with the same chip and pins works the same way, since the GPIO numbers above are all it needs.

| Board | Works | Notes |
| --- | --- | --- |
| ESP32 DevKit V1 (DOIT) | Yes | The most common board; the table above is for it. 30 and 38 pin versions both expose all 14 pins. |
| ESP32-DevKitC V4 (WROOM-32E/32D) | Yes | Espressif's own board. Pick the WROOM, not the WROVER variant. |
| NodeMCU-32S and similar clones | Yes | Same module and pins as the DevKit V1. |
| Wemos D1 R32 (Uno shape) | Yes, with a solder joint | Pin names are `D2`–`D13`, `A1` and `IO15`; see [its pin map](#wemos-d1-r32-arduino-uno-shape). `IO15` (OE) is on an unpopulated pad row. |
| ESP32 Trinity (Brian Lough) | Yes | Has a HUB75 connector wired to this exact pinout, so no jumper wires are needed. |
| Other WROOM-32 boards | Usually | Check that GPIO 4, 5, 12–19, 23, 25–27 are all brought out. Some small boards (Lolin D32, Feather-style, mini boards) do not expose every pin or label them differently. |
| ESP32-WROVER boards, ESP32-CAM | No | They use GPIO 16 and 17 for PSRAM or the camera. |
| Adafruit Matrix Portal S3 | Yes | Its own images, see [ESP32-S3](#esp32-s3). |
| Other ESP32-S3 boards | No | The S3 images are built for the Matrix Portal S3 pins and memory. |
| ESP32-S2, C3, C6 | No | Not supported by the panel driver. |

Boards other than the DevKit V1 class have not been tested by the project. If you get one working, a note in an issue helps others.

## Wiring options

### Jumper wires

Fine for a first test. Use female-to-female jumpers between the board's pin headers and the panel's connector, or a ribbon cable with a breakout adapter.

Keep the signal wires short (under 20 cm) and, if you can, twist a ground wire along the CLK wire. The clock runs at up to 20 MHz, and long loose wires cause flicker and noise.

### Breakout or shield

A small HUB75 adapter board (a 2×8 pin header on one side, labelled screw terminals on the other) saves most of the wiring, and gives you proper power terminals. Any board that exposes the standard HUB75 pins and lets you pick GPIOs works. Wire it to the table above.

### Dedicated ESP32 HUB75 boards

Boards built for HUB75 (for example the ESP32 Trinity) connect straight to the panel ribbon and take 5 V in one place. These are the easiest option if you want a tidy build. Check that the board's printed pin map matches the default wiring before relying on it. If it does not, you cannot change the pins in settings, so you would need to wire to the default GPIOs yourself.

## Power

An LED panel draws far more than an ESP32 can supply. Power them separately and connect the grounds.

1. Connect the 5 V supply to the panel's **power connector** (the red and black screw terminals or the four-pin power header), using the thick wires that came with it. Use both power leads if the panel has two.
2. Connect the supply's 5 V and GND to the ESP32's **5V/VIN** and **GND** pins as well, so one supply runs both. Do this with a separate short pair of wires, not by passing power through the signal cable.
3. Do **not** power the panel from the ESP32's 5 V pin. It cannot carry the current.
4. Make sure the grounds of the supply, panel and ESP32 are joined. Without a common ground, the signals have no reference and the panel shows noise or nothing.
5. Add a 1000 µF electrolytic capacitor across the 5 V and GND where the supply meets the panel if you see flicker or random resets at full brightness. Mind the polarity.

Notes:

- A 64×64 panel can pull about 4 A with every LED white. Typical clock use is far lower, but size the supply for the peak.
- If you also connect USB while the supply powers the board through VIN, it is normally fine on boards with a protection diode. If you are unsure, disconnect the supply's 5 V from VIN while flashing and power the ESP32 from USB alone (the panel stays off, which is fine).
- Use a supply with a stable 5 V. A cheap supply that sags under load shows up as dim colours or a restarting clock.

## Choose a face with the buttons (ESP32-S3)

The Adafruit Matrix Portal S3 has two buttons, UP (GPIO 6) and DOWN (GPIO 7). With them you install another face at the clock itself, without the settings page. The clock must be on your Wi-Fi network, because it downloads the face.

1. Press UP or DOWN. The panel shows the name of a face. Each press shows the next or the previous face. The face that runs now is not in the list.
2. Wait 3 seconds. After calibrating the pod position, the arrows match the buttons relative to the picture. Older calibrations keep the previous mapping until recalibrated.
3. Press the upper button, or the left button when they are side by side, to install. The panel shows the progress and restarts into the new face.
4. Press the lower button, or the right button when they are side by side, to go back to the list. If you turn the picture while holding a button, release both buttons before choosing again.

If you press nothing for 15 seconds, the clock comes back and nothing changes. After 2 seconds a line at the bottom shows how much time is left. The install is the same signed install as on the settings page. A classic ESP32 board has no such buttons, so this is not there.

## Automatic rotation (ESP32-S3)

The Adafruit Matrix Portal S3 has an LIS3DH accelerometer (a motion sensor) on its I2C bus: SDA is GPIO 16, SCL is GPIO 17 and the address is 0x19. The HUB75 socket uses none of these pins, and the clock uses them for nothing else.

The S3 checks for the sensor at startup and retries if it does not respond. After three failed attempts it checks again every ten seconds. Settings shows the detection status and offers **Automatic** and calibration when the sensor is ready. A clock already set to Automatic uses its last steady orientation while the sensor is unavailable (upright if none was saved). A fresh reading takes over as soon as the clock can tell which way the panel is facing. Classic ESP32 boards do not offer Automatic.

Automatic is the default on a clock with the sensor. A new install uses it. A clock that never had an orientation chosen also switches to it at the next start, which includes a clock that kept the old default of 0. If you chose 90, 180 or 270 before, the clock keeps your choice. If you choose 0 (or any other value) yourself, the clock remembers that you chose and does not switch back to Automatic.

In Automatic mode the clock reads the sensor 20 times a second, smooths the reading and ignores it while the clock lies flat. It keeps the current orientation until gravity points more than 60 degrees away from it. The picture turns about half a second after the clock does, so a bump does not flip it. At startup the clock starts the sensor before drawing. It waits briefly for a usable reading so the boot screen can start in the right orientation even if the clock was turned with the power off. It only saves a changed automatic orientation after ten seconds of steady readings. Manual settings and calibration previews never update that saved pose.

The [face picker buttons](#choose-a-face-with-the-buttons-esp32-s3) follow the displayed picture in both manual and automatic orientation after the calibration records where the pod sits and learns one physical button. Existing calibrations keep their previous button mapping until recalibrated.

New S3 installs use a calibration measured on a Matrix Portal S3. An existing valid calibration takes priority, including older calibrations. If the board is mounted differently and the picture turns the wrong way, choose **Automatic** and follow [the three calibration steps](SETTINGS.md#calibrate-the-display). The clock pairs two gravity readings with the picture orientations you choose on the panel. The two readings define the panel plane even if the board is mounted at an angle. Recalibrate after changing the mounting.

The page shows the current picture rotation and the X, Y and Z readings in milligravity units (1,000 mg = 1 g). Wait for **Steady**. The clock expects about a third of a second of stable readings between 0.8 and 1.2 g, with 70° to 110° between the two positions. If the readings hardly change, check that the board turns with the panel.

In step 2, face the screen and turn the whole clock 90° clockwise so the pink mark on the original top edge moves to the right. Hold it there. On a square panel, if the blue arrow points down, press **Arrow points down — flip 180°**. On a 64×32 panel the arrow stays sideways during this measurement. Wait for **Steady** and press **Start live preview**.

The preview uses the same automatic rotation as the clock face. On a square panel check all four positions, starting with the pink-marked edge on the right, then down, left and up. The calibration window shows the next position and confirmed positions. A correction at either side changes both side positions together and leaves upright and upside down alone. A correction at the top or bottom does the reverse. Only the final confirmation saves the axes.

On a 64x64 panel all four orientations fit. A 64x32 panel has only two: upright (0) and upside down (180). A 64x32 picture does not fit when it is turned 90 degrees, so the settings page and Home Assistant show only 0, 180 and Automatic, and Automatic turns the picture only between those two. The calibration still measures a quarter turn. If the clock kept a 90° or 270° setting from a 64x64 build, it starts upright. Because a quarter turn is not possible, the clock changes over when gravity is within 60 degrees of the other orientation. Chains are not supported in this build.

## Light sensor (optional)

Automatic brightness needs a light-dependent resistor. Wire a voltage divider:

```
3.3 V ──── LDR ────┬──── GPIO 35
                   │
                10 kΩ
                   │
                  GND
```

On the Matrix Portal S3, use A1 (GPIO 3, default), A2 (GPIO 9) or A3 (GPIO 10) and the board's 3.3 V. Automatic brightness is off until you switch it on. The rest of this paragraph is for the classic ESP32.

GPIO 35 is the default. The settings page accepts GPIO 32, 33, 34, 35, 36 or 39, which are the ADC1 pins. GPIO 34 to 39 are input-only, which suits a sensor. After wiring, open the settings page and turn on Automatic brightness. Set the dark and light calibration values while the sensor is in each condition.

## Dim colours (optional)

At low brightness a colour is only a few whole LED-on steps, so the mix of red, green and blue can drift (amber turns orange, a pale green turns fully green). How much depends on the panel, because the LEDs of different brands give different light per step. By default the clock uses the plain brightness table with no correction; the cleanest fix is a minimum brightness that keeps the colours right on your panel (Settings > Display > Calibrate colours, or the script below): the lowest brightness where your colours still look right becomes the panel's lowest step, so brightness 1 means that level and 255 stays full. A hue guard that keeps a dim pixel from turning black or grey, a nearest-colour search and per-LED weights are optional.

Options, over the clock's API (no settings-page entry yet):

- `GET /api/dim-colour` shows the current values.
- `POST /api/dim-colour` changes them: `search` (nearest-colour search for dim pixels, 0/1), `guard` (hue guard, 0/1), `restore`, `guardMin` (plane weights below which the guard leaves a pixel black), and the per-LED weights `wg wb gg gb og ob bg bb` (1 = neutral). `save=0` applies until the next restart; `reset=1` restores the defaults.
- `python3 firmware/tools/colour-calibrate.py CLOCK_IP` shows the test grid at rising panel brightness and stores the lowest level with right colours as the floor (`POST /api/dim-colour?floor=N`, 0-200; `floor=0` removes it; `reset=1` keeps it). Add `--tune` to also try the optional hue guard, search and weights and store the ones that look right.

## Pin conflicts

These behaviours come from the ESP32 itself, not from this firmware. They matter if the clock misbehaves at boot.

- **GPIO 12 (G2)** is a strapping pin that selects the flash voltage. Most boards with a 3.3 V flash are fine. If the panel pulls it high at power-up on a board with 1.8 V flash, boot fails; this is unusual with WROOM-32 modules.
- **GPIO 5 and 15** are strapping pins too. 15 also controls the early boot log. Panel inputs normally do not hold them in the wrong state, but if a board will not boot with the panel connected, unplug the panel to confirm.
- **GPIO 16 and 17** are used for PSRAM on WROVER modules. That is why WROVER boards do not work here.
- **GPIO 14, 12, 13** are JTAG pins, which is fine unless you use a JTAG debugger.

If the board refuses to boot only with the panel plugged in, disconnect the HUB75 ribbon, power up, and reconnect after boot to see which pin is the culprit.

## First power-up

1. Check all wires against the table once more, and that no wire is shifted by one pin (the most common mistake).
2. Flash the firmware over USB with the [browser installer](https://vandalon.github.io/ultimatrix/), or build it yourself: see [Install](INSTALL.md). The panel can be connected or unpowered while flashing.
3. Power the panel and the ESP32. The U logo should wipe in, then a blue pulse while it connects to Wi-Fi. On a fresh install the clock shows setup instructions and a QR code for the access point `UM-SETUP`.

## Troubleshooting

| Symptom | Likely cause |
| --- | --- |
| Panel stays black | No panel power or no common ground. Check the 5 V and GND connections; check that the ribbon is in the **input** connector. |
| Only the top half (or bottom half) works | R2/G2/B2 wires wrong or loose (GPIO 14, 12, 13). |
| Colours wrong (red OK, green and blue swapped) | Panel wiring order differs. Use the **swap blue and green** option on the settings page; it needs **Save & restart**. |
| Picture repeats or looks vertically scrambled | Address lines A–E wrong or loose (GPIO 23, 19, 5, 17, 18). Check E in particular for 64×64 panels. |
| Picture is mirrored or rotated | Change the display orientation on the settings page. |
| Flicker or noise, worse with long wires | Shorten and twist the signal wires; add a capacitor. |
| Random reboots at high brightness | Power supply too weak or wires too thin. Power the panel directly from the supply, and use a stronger supply. |
| Board does not boot with the panel connected | A strapping pin is being held. See [Pin conflicts](#pin-conflicts). |
| Dim, washed-out colours | Supply voltage sags under load. Measure 5 V at the panel connector. |
| The setup QR code shows on a clock that was already set up | The saved Wi-Fi network was not there when the clock started (router off or still starting). The clock looks for it once a minute and restarts into normal use when it is back; no action is needed. If the network changed, join **UM-SETUP** and choose the new one. |

## Chaining and other sizes

The firmware drives one panel at a time.

A single 64×32 panel (64 columns, 32 rows, 1/16 scan, no E line) is supported in a separate build: `UM_PANEL_ROWS=32 firmware/tools/idf.sh <face> build` (output in `firmware/build/<face>-r32`, or `firmware/build/<face>-s3-r32` with `UM_TARGET=esp32s3`; CMake option `ULTIMATRIX_PANEL_ROWS`). The default stays 64 rows. The browser flasher has a panel-size choice (64×64 or 64×32) and every release ships both images of every face; updates over Wi-Fi only offer the image for the clock's own panel height (see [UPDATES.md](UPDATES.md)).

What a 32-row build shows:

- **Own 32-row layout:** every face. Time in Words, Tetris (the clock: the time in blocks as big as on 64 rows with the date as text under it; the game: a playing field of 10 x 16 cells that fills all 32 rows), Pong (weekday and date in the middle of the top bar), Invaders (two rows of invaders that start right under the clock, low shields, the mystery ship only once the invaders have come down far enough, four life squares with the used ones dim, an extra ship every 750 points instead of 1500, no wave message, only GAME OVER), the migration bridge, the boot screens and the WLED effects were redrawn for 32 rows; Home, Football, F1, MotoGP, NBA, MLB, NFL, Radar, Pac-Man, Mario and Luigi are trimmed:
  - **Mario, Luigi:** the same world on a shorter ground; the time is in four small one-digit blocks (a pair each for the hours and the minutes) in the game's number style, the day of the month top left and the month number top right; there is no weekday or coin counter, and play yourself works as before.
  - **Pac-Man:** the full game runs on a 64 x 64 maze of 8 x 8 lanes with only a small ghost house in the middle (no clock box), and the right half of the panel shows a 32 x 32 window of it that keeps Pac-Man in the middle. A ghost outside the window shows as two pixels in its colour on the edge of the window. The left half shows the hours over the minutes, the score (four digits) and three lives (spare ones bright, used ones dim). The level is not shown.
  - **Home:** the header, then two or four tiles (two plus up to four state icons when one is lit), a divider one row higher than on 64 rows, with clear rows between the lines; Energy shows two rows and the tariff strip but no bars; Devices, Status and the alerts have compact versions. Devices shows three rows at a time and scrolls to the end of the list. There is no Now playing page and album art is not fetched or shown on this panel; the settings page hides the options that have no effect here (the Now playing page and its media players, the album art options, the three-row Energy page and the history for the energy graph).
  - **Football:** only live matches and the big clock. A live match is the top part of the 64-row live view (strip with competition, minute and clock, shirts either side of the flip-tile score, names, a one-row time bar along the bottom); goal and card marks and shootout rows are left out. The clock is the 64-row flip tiles and colours over the stands, boarding and grass, with the ball passing in front and a crowd that slowly dims and comes up again. When competitions are chosen, each chosen competition's whole table (place, three-letter team code, points) scrolls along the top row with the competition's name in front, one competition straight after the other, and the clock sits under it. The name and the place numbers have the competition's colour (gold when that colour is white). The crowd and the ball show a little dimmed behind the table. The ball has a see-through dark ring, so it stays clear in front of the digits. With none chosen the clock is centred. Goals, cards and substitutions have no animation on this panel: only the score changes.
  - **F1, MotoGP:** the session pages are a header (session name and flag), then a list of five rows of three-letter codes: the first place stays in the top row while the others scroll on (four at a time), and the idle page shows the next race under the clock. With no race to come (out of season) the clock digits take the full height of the panel. Standings pages use the same rows.
  - **NBA:** live games (title row, two team rows with colour bars and a quarter bar) and the big clock: hours in white and minutes in orange (no colon) over the 64-row crowd, boards, wood floor and a ball that dribbles, rolls and hops across it. With favourite or table settings on, the East and West top five (colour bar and name) take turns on the right.
  - **Radar:** the scope is a 31 px circle in the middle of the panel (the same rings, sweep, darts and airport marks, in a smaller radius), so the scale (top left), the time (top right) and the chosen plane's two text lines (bottom corners) sit beside it; the darts turn small when more than five planes are in the scope.
  - **MLB, NFL:** only live games and the big clock: a title row and two team rows per live game, otherwise the clock (thin seven-stroke digits over a crowd and a floor, with a baseball that pauses halfway or a rolling football). No upcoming games, today lists, quarter or inning scores or tables, so the upcoming/table/idle settings have no effect. The home-run and touchdown animations are left out.
- The **Animations** page resizes photos and GIFs to 64×32. Fit shows the whole image with black bars. Crop and Fill use more of the panel while keeping the image proportions. Saved GIFs can play from Home Assistant's **Saved picture** list. Older 64×64 animations require a 64×64 build to play.
- The **Canvas** editor keeps its square drawing grid and shades the rows outside the panel. New pictures and animations saved on 64×32 use a 32-row format that requires firmware with this 64×32 import support. Existing 64×64 still drawings show their middle 32 rows.
- A JPEG or PNG picture from Home Assistant (notification or DLNA) fits the 64×32 panel: the whole picture with black bars, or with `scale: fill` the middle part that covers the panel. A ready-made 64×64 picture (UMIMG, BMP, the base64 MQTT image) shows its middle 32 rows.
- MQTT pixel coordinates are rows of the panel: `y` goes from 0 to 31.
- WLED reports a 64×32 matrix (2048 LEDs) to WLED apps and pixel streams. The effects fill the 32 rows.
- The birthday screen has a 32-row layout: the name under the bunting, the age and the time on the left, a smaller cake on the right.
- The boot screens have 32-row layouts of their own: the U squeezed into 32 rows with the Wi-Fi symbol in its opening, the address under the symbol, a one-line "UPDATE AVAILABLE", "UPDATING" with its bar, "NO TIME" with the address, and the first-run text page. The Wi-Fi setup QR code is shown at one pixel a module when it fits 32 rows, otherwise the screen names the network and the address (192.168.4.1) instead.
