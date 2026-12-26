# Development

## Previews

Native previews compile the actual drawing code with hardware replacements. They need a C++17 compiler, Python with Pillow and ffmpeg for animated previews.

From the repository root:

```sh
python3 firmware/tools/preview/refresh.py
```

This refreshes the eleven face previews selected in `refresh.py`, their settings thumbnails, the overview and the boot replay. Rebuild and install the firmware to see updated thumbnails on the clock.

To refresh all 17 native 64×32 settings thumbnails, run:

```sh
python3 firmware/tools/preview/refresh.py --setup-32
```

These PNGs go in `firmware/web/faces/r32/`. Each firmware build embeds the thumbnail set for its own panel height.

For one animated preview, use `--face football` with `showcase.py`, or `--face pacman` with `faces.py`. The sports previews replay data from `firmware/tools/preview/showcase-data.json`; they show recorded results rather than current feeds. Tetris uses a fixed clock, and the other animated faces use scripted clock scenarios.

Browse the saved previews: [Home](previews/home.gif), [Football](previews/football.gif), [F1](previews/f1.gif), [MotoGP](previews/motogp.gif), [Tetris](previews/tetris.gif), [Words](previews/word.gif), [Mario](previews/mario.gif), [Luigi](previews/luigi.gif), [Pac-Man](previews/pacman.gif), [Space Invaders](previews/invaders.gif), [Pong](previews/pong.gif) and [boot screens](previews/boot.gif). More recent examples cover [Words transitions](previews/word-transitions.gif) and [Pac-Man clock colours](previews/pacman-clock-colours.png).

The saved previews show drawing code at the time they were rendered. Use a real panel to check brightness, rotation, motion and live feeds.

## Release verification

The [release workflow](../.github/workflows/release.yml) builds 17 faces for both chips and both panel heights (68 builds). See [Updates and releases](UPDATES.md) for the stable and beta channels.

The v0.12.0-beta.2 release passed the build matrix and Pages checks. Pending device checks include the beta’s 64×32 changes and automatic sports switching.
