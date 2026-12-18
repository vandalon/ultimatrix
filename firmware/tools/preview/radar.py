#!/usr/bin/env python3
"""Render the Radar face (sweep, planes, airports, corner text, no planes) with the real drawing code and made-up aircraft.

Writes a contact sheet; needs a C++ compiler and ffmpeg (no Pillow)."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FIRMWARE = HERE.parent.parent
REPO = FIRMWARE.parent


def build(work):
    gfx = FIRMWARE / "vendor/gfx"
    binary = work / "radar-preview"
    command = [os.environ.get("CXX", "c++"), "-std=c++17", "-O1", "-DARDUINO=100", "-w", "-DUM_RADAR"]
    if os.environ.get("UM_PANEL_ROWS"):  # UM_PANEL_ROWS=32 renders the 64x32 layout
        command.append(f"-DUM_PANEL_ROWS={os.environ['UM_PANEL_ROWS']}")
    for include in (HERE / "shim", HERE, gfx, FIRMWARE / "clockfaces/radar", FIRMWARE / "lib/faces", FIRMWARE / "lib/core", FIRMWARE / "lib/radar-feed"):
        command += ["-I", str(include)]
    command += [str(HERE / "radar.cpp"), str(gfx / "Adafruit_GFX.cpp"), str(FIRMWARE / "clockfaces/radar/RadarRenderer.cpp"), "-o", str(binary)]
    subprocess.run(command, check=True)
    return binary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=REPO / "docs/previews", help="where radar-sheet.png goes")
    parser.add_argument("--size", type=int, default=256, help="pixels per screen on the sheet")
    parser.add_argument("--columns", type=int, default=6)
    parser.add_argument("--gif", action="store_true", help="also write radar.gif: 12 seconds of the sweep and the plane after plane round")
    parser.add_argument("--thumb", type=Path, help="also write the 64x64 face picture (the settings page's face list) to this PNG")
    parser.add_argument("--web-gif", type=Path, help="with --gif: also write the LED-dot GIF for the web flasher (256 px) here")
    parser.add_argument("--keep", type=Path, help="also keep the scene PPMs in this folder")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="ultimatrix-radar-") as temporary:
        work = Path(temporary)
        scenes = work / "scenes"
        scenes.mkdir()
        subprocess.run([str(build(work)), str(scenes)], check=True)
        if args.gif:
            frames = work / "frames"
            frames.mkdir()
            subprocess.run([str(build(work)), str(frames), "gif"], check=True)
            if args.web_gif:
                import showcase
                showcase.animate(frames, args.web_gif, 256)
                print("wrote", args.web_gif)
            subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-framerate", "20", "-i", str(frames / "frame-%04d.ppm"), "-vf",
                            "scale=256:256:flags=neighbor,split[a][b];[a]palettegen=max_colors=64[p];[b][p]paletteuse=dither=none", str(args.out / "radar.gif")], check=True)
            print("wrote", args.out / "radar.gif")
        names = [line.split("\t") for line in (scenes / "scenes.tsv").read_text().splitlines()]
        rows = -(-len(names) // args.columns)
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-pattern_type", "glob", "-i", str(scenes / "scene-*.ppm"), "-vf",
                        f"scale={args.size}:{args.size * int(os.environ.get('UM_PANEL_ROWS', 64)) // 64}:flags=neighbor,tile={args.columns}x{rows}:padding=8:color=0x303030",
                        "-frames:v", "1", str(args.out / "radar-sheet.png")], check=True)
        if args.thumb:
            subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", str(scenes / "scene-00.ppm"), "-frames:v", "1", str(args.thumb)], check=True)
        if args.keep:
            args.keep.mkdir(parents=True, exist_ok=True)
            for ppm in scenes.glob("scene-*.ppm"):
                (args.keep / ppm.name).write_bytes(ppm.read_bytes())
        for index, (_, caption) in enumerate(names):
            print(f"{index + 1:2}. {caption}")
    print("wrote", args.out / "radar-sheet.png")


if __name__ == "__main__":
    main()
