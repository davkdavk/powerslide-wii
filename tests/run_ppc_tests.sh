#!/usr/bin/env bash
# Runs the loader checks on emulated big endian PowerPC.
# Debian/Ubuntu: apt install g++-powerpc-linux-gnu qemu-user
set -euo pipefail
cd "$(dirname "$0")"
ROOT="${1:-..}"; FLAGS="${CHARFLAG--fsigned-char}"
OUT="$(mktemp -d)"; trap 'rm -rf "$OUT"' EXIT
powerpc-linux-gnu-g++ -static -O1 -std=gnu++17 -w $FLAGS -Ishim \
  -I"$ROOT/wii_stubs/OGRE" -I"$ROOT/wii_stubs" -I"$ROOT/orig_src/includes" -I"$ROOT/orig_src" \
  terrain_map_test.cpp "$ROOT/orig_src/loaders/TRALoader.cpp" -o "$OUT/tra"
qemu-ppc "$OUT/tra"
CONV="$(ls "$ROOT"/orig_src/tools/Conversions.cpp 2>/dev/null || true)"
powerpc-linux-gnu-g++ -static -O1 -std=gnu++17 -w $FLAGS -Ishim -I"$ROOT/wii_stubs/OGRE" -I"$ROOT/wii_stubs" -I"$ROOT/orig_src/includes" -I"$ROOT/orig_src" phy_test.cpp $CONV -o "$OUT/phy"
qemu-ppc "$OUT/phy"
