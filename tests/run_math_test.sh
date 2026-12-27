#!/usr/bin/env bash
# Needs a host g++ and real OGRE 1.9 headers/libs (Debian/Ubuntu: libogre-1.9-dev).
set -euo pipefail
cd "$(dirname "$0")"
OUT="$(mktemp -d)"; trap 'rm -rf "$OUT"' EXIT
STUBS="${1:-../wii_stubs/OGRE}"
g++ -O1 -std=gnu++17 -I"$STUBS" ogre_math_test.cpp -o "$OUT/stub"
g++ -O1 -std=gnu++14 -DREAL_OGRE -I/usr/include/OGRE ogre_math_test.cpp -o "$OUT/real" $(pkg-config --libs OGRE 2>/dev/null || echo -lOgreMain)
"$OUT/stub" > "$OUT/stub.txt"; "$OUT/real" > "$OUT/real.txt"
python3 compare_math.py "$OUT/stub.txt" "$OUT/real.txt"
