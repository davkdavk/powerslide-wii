#!/bin/bash
# Builds PowerslideOnline for Linux and PowerslideOnline.exe for Windows, each one file, on Linux:
#   online/build.sh [work folder] [linux|windows ...]
# Needs git, cmake, ninja, python3 with "pip install ziglang==0.17.1", and the headers of X11, OpenGL,
# PulseAudio and ALSA (Debian: libx11-dev libxrandr-dev libgl-dev libpulse-dev libasound2-dev).
set -e
here=$(cd "$(dirname "$0")" && pwd); source=$(dirname "$here")
work=${1:-$source/build}; shift || true
targets=${*:-linux windows}
mkdir -p "$work"/{gen,x/pulse-alsa} && cd "$work" && work=$PWD

get() { # folder, address, version
    [ -d "$1" ] && return
    git init -q "$1" && git -C "$1" fetch -q --depth 1 "$2" "$3" && git -C "$1" checkout -q FETCH_HEAD
}
get ogre   https://github.com/OGRECave/ogre        refs/tags/v1.9.1
get ft     https://github.com/freetype/freetype    7f8530a61d4619cccd20009ad41bcd578703d71f
get ois    https://github.com/wgois/OIS            c0403341f30414ccb206e73523fe6ee0d151a942
get stb    https://github.com/nothings/stb         21866938dc8288aec83f31bb02e655a0d3847cd7
get openal https://github.com/kcat/openal-soft     refs/tags/1.24.2
git -C ogre diff --quiet && git -C ogre apply "$here/ogre-1.9.1.patch"
sed -i '/hvf_driver_class/d' ft/include/freetype/config/ftmodule.h
grep -q cstdlib openal/fmt-11.1.1/include/fmt/format.h || sed -i '0,/#include/s//#include <cstdlib>\n#include/' openal/fmt-11.1.1/include/fmt/format.h

mkdir -p xinc/linux; for d in X11 GL KHR; do ln -sfn /usr/include/$d xinc/linux/$d; done
for d in pulse alsa; do ln -sfn /usr/include/$d x/pulse-alsa/$d; done
for t in cc c++ ar ranlib; do
    case $t in cc|c++) a='-target $ZT ';; *) a=;; esac
    printf '#!/bin/bash\nexec python3 -m ziglang %s %s"$@"\n' $t "$a" > x/$t; chmod +x x/$t
done
for t in $targets; do
    if [ $t = linux ]; then
        export ZT=x86_64-linux-gnu.2.28; system=Linux; library=libopenal.a; l=/usr/lib/x86_64-linux-gnu
        more="-DALSOFT_REQUIRE_ALSA=ON -DALSOFT_REQUIRE_PULSEAUDIO=ON -DPULSEAUDIO_LIBRARY=$l/libpulse.so -DALSA_LIBRARY=$l/libasound.so -DPULSEAUDIO_INCLUDE_DIR=$work/x/pulse-alsa -DALSA_INCLUDE_DIR=$work/x/pulse-alsa"
    else
        export ZT=x86_64-windows-gnu; system=Windows; library=libOpenAL32.a
        more="-DCMAKE_RC_COMPILER=true -DALSOFT_BACKEND_ALSA=OFF -DALSOFT_BACKEND_PULSEAUDIO=OFF"
    fi
    [ -f openal-$t/$library ] && continue
    cmake -G Ninja -S openal -B openal-$t -DCMAKE_SYSTEM_NAME=$system -DCMAKE_SYSTEM_PROCESSOR=x86_64 \
        -DCMAKE_C_COMPILER="$work/x/cc" -DCMAKE_CXX_COMPILER="$work/x/c++" -DCMAKE_AR="$work/x/ar" -DCMAKE_RANLIB="$work/x/ranlib" \
        -DCMAKE_BUILD_TYPE=Release -DLIBTYPE=STATIC -DALSOFT_UTILS=OFF -DALSOFT_EXAMPLES=OFF -DALSOFT_TESTS=OFF -DALSOFT_INSTALL=OFF \
        -DALSOFT_NO_CONFIG_UTIL=ON -DALSOFT_EMBED_HRTF_DATA=OFF -DALSOFT_BACKEND_PIPEWIRE=OFF -DALSOFT_BACKEND_OSS=OFF \
        -DALSOFT_BACKEND_JACK=OFF -DALSOFT_BACKEND_PORTAUDIO=OFF -DALSOFT_BACKEND_SDL2=OFF -DALSOFT_RTKIT=OFF $more
    ninja -C openal-$t OpenAL
done
(cd "$here/res" && python3 -m ziglang rc app.rc "$work/gen/app.res")
python3 "$here/gen.py" "$work" "$source"
ninja $targets
ls -l "$work"/{linux,windows}/PowerslideOnline* 2>/dev/null
