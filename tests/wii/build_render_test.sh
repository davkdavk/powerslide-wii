#!/usr/bin/env bash
# Run after `make`; writes wii_build/render_test.dol.
set -euo pipefail
cd "$(dirname "$0")/../.."
export PATH="$DEVKITPRO/tools/bin:$DEVKITPPC/bin:$PATH"
M="-mrvl -mcpu=750 -meabi -mhard-float"
powerpc-eabi-g++ -O2 -w $M -fsigned-char -fno-exceptions -fno-rtti -std=gnu++17 -DWII -D__wii__ -DGEKKO -DNO_OPENAL -DWII_NATIVE_ASSET_PIPELINE \
  -Iwii_stubs -Iwii_stubs/OGRE -Iorig_src -I"$DEVKITPRO/libogc/include" -c tests/wii/render_test.cpp -o wii_build/render_test.o
powerpc-eabi-g++ $M wii_build/render_test.o $(find wii_build/obj -name '*.o' ! -name stubs.o) -T "$DEVKITPPC/powerpc-eabi/lib/rvl.ld" \
  -L"$DEVKITPRO/libogc/lib/wii" -lfat -lwiiuse -lbte -logc -lm -o wii_build/render_test.elf
elf2dol wii_build/render_test.elf wii_build/render_test.dol
