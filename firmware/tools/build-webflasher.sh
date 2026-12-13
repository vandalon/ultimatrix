#!/usr/bin/env bash
# Build the browser flasher payload: one merged full-flash image (bootloader + partitions +
# otadata + app) per mode and chip, and one ESP Web Tools manifest per mode that lists the chips, written to web-flasher/firmware/.
# Usage: build-webflasher.sh [mode ...]   (default: every mode that has been built)
# Run after building the modes (tools/idf.sh <mode> build; UM_TARGET=esp32s3 for the S3). CI runs it for releases; the output is not committed.
# UM_ALL_CHIPS=1 lists both chips in the manifest even when only one was built here: CI builds each chip in its own job.
set -euo pipefail
firmware_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
project_root=$(cd "$firmware_root/.." && pwd)
out="$project_root/web-flasher/firmware"
all=(home football f1 motogp tetris word mario luigi pacman invaders pong binary nba mlb nfl)
modes=("$@"); [ ${#modes[@]} -gt 0 ] || modes=("${all[@]}")

for python_env in "$project_root"/.tools/espressif/python_env/idf5.5_py*_env; do
  if [ -x "$python_env/bin/python" ]; then py="$python_env/bin/python"; break; fi
done
py=${py:-python3}

mkdir -p "$out"
for mode in "${modes[@]}"; do
  builds=(); version=
  for chip in esp32 esp32s3; do
    suffix=; family=ESP32
    if [ "$chip" = esp32s3 ]; then suffix=-s3; family=ESP32-S3; fi
    b="$firmware_root/build/$mode$suffix"
    image="ultimatrix-$mode$suffix.bin"
    if [ -f "$b/ultimatrix.bin" ]; then
      version=$(head -c 112 "$b/ultimatrix.bin" | tail -c +49 | head -c 32 | tr -d '\0')
      mkdir -p "$out/$mode"
      # flash_args holds the flash settings and offsets of this build (the S3 bootloader is at 0x0, the classic one at 0x1000)
      (cd "$b" && "$py" -m esptool --chip "$chip" merge_bin -o "$out/$mode/$image" @flash_args) >/dev/null
      echo "$mode$suffix: $version"
    elif [ "${UM_ALL_CHIPS:-0}" != 1 ]; then
      continue
    fi
    builds+=("    { \"chipFamily\": \"$family\", \"parts\": [ { \"path\": \"$image\", \"offset\": 0 } ] }")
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
