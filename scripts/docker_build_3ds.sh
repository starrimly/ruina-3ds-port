#!/usr/bin/env bash
set -euo pipefail

export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
export DEVKITARM="${DEVKITARM:-/opt/devkitpro/devkitARM}"
export PATH="${DEVKITARM}/bin:${DEVKITPRO}/tools/bin:${PATH}"

make -f Makefile.3ds clean
make -f Makefile.3ds -j4

# Audit link map to guarantee zero forbidden third-party runtime symbols
MAP_FILE="work/build_3ds/ruina-3ds.map"
if [ ! -f "$MAP_FILE" ]; then
  echo "Missing link map: $MAP_FILE" >&2
  exit 1
fi
if grep -iE 'easyrpg|liblcf|renpy|rpg_rt\.exe' "$MAP_FILE"; then
  echo "Forbidden third-party runtime symbol found in link map!" >&2
  exit 1
fi

arm-none-eabi-size dist/ruina-3ds.elf
ls -la dist/ruina-3ds.elf dist/ruina-3ds.3dsx dist/icon.smdh
