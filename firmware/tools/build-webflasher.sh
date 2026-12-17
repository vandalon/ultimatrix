#!/usr/bin/env bash
# Build the browser flasher payload: the flash parts (bootloader, partition table, otadata, app) per mode and chip, and one ESP Web
# Tools manifest per mode that lists the chips, written to web-flasher/firmware/. The parts stay separate on purpose: one merged image
# also covers the settings area (NVS) with blank bytes, so it erased Wi-Fi and settings even with "Erase" not ticked.
# Usage: build-webflasher.sh [mode ...]   (default: every mode that has been built)
# Run after building the modes (tools/idf.sh <mode> build; UM_TARGET=esp32s3 for the S3). CI runs it for releases; the output is not committed.
# UM_ALL_CHIPS=1 lists both chips in the manifest even when only one was built here: CI builds each chip in its own job.
set -euo pipefail
firmware_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
project_root=$(cd "$firmware_root/.." && pwd)
out="$project_root/web-flasher/firmware"
all=(home football f1 motogp tetris word mario luigi pacman invaders pong binary nba mlb nfl radar)
modes=("$@"); [ ${#modes[@]} -gt 0 ] || modes=("${all[@]}")

mkdir -p "$out"
for mode in "${modes[@]}"; do
  builds=(); version=
  for chip in esp32 esp32s3; do
    suffix=; family=ESP32; boot=4096  # 0x1000
    if [ "$chip" = esp32s3 ]; then suffix=-s3; family=ESP32-S3; boot=0; fi
    b="$firmware_root/build/$mode$suffix"
    name="ultimatrix-$mode$suffix"
    if [ -f "$b/ultimatrix.bin" ]; then
      version=$(head -c 112 "$b/ultimatrix.bin" | tail -c +49 | head -c 32 | tr -d '\0')
      mkdir -p "$out/$mode"
      cp "$b/bootloader/bootloader.bin" "$out/$mode/$name-bootloader.bin"
      cp "$b/partition_table/partition-table.bin" "$out/$mode/$name-partitions.bin"
      cp "$b/ota_data_initial.bin" "$out/$mode/$name-otadata.bin"
      cp "$b/ultimatrix.bin" "$out/$mode/$name.bin"
      echo "$mode$suffix: $version"
    elif [ "${UM_ALL_CHIPS:-0}" != 1 ]; then
      continue
    fi
    parts=
    for part in "-bootloader $boot" "-partitions 32768" "-otadata 57344" " 65536"; do  # offsets 0x8000, 0xe000, 0x10000
      parts+="${parts:+, }{ \"path\": \"$name${part% *}.bin\", \"offset\": ${part##* } }"
    done
    builds+=("    { \"chipFamily\": \"$family\", \"parts\": [ $parts ] }")
  done
  [ -n "$version" ] || { echo "$mode: not built, skipped" >&2; continue; }
  list=$(printf '%s,\n' "${builds[@]}")
  cat > "$out/$mode/manifest.json" <<JSON
{
  "name": "Ultimatrix $mode",
  "version": "$version",
  "new_install_prompt_erase": true,
  "builds": [
${list%,}
  ]
}
JSON
done
