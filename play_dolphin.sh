#!/bin/bash
# Prepares a virtual SD card from your Powerslide files and starts the game in Dolphin.
#
#   ./play_dolphin.sh <folder with data.pf, store.pf and gameshell.pf> [boot.dol]
#
# The card is kept in ./wii_sd, so the slow part only happens once.
# For a real Wii, copy what is inside wii_sd to the SD card.
# Your choices in the menu are kept in wii_sd/powerslide/wii_settings.txt
set -e
cd "$(dirname "$0")"
SRC="$1"
DOL="${2:-boot.dol}"
[ -f "$DOL" ] || DOL=wii_build/powerslide.dol
SD="$PWD/wii_sd"
DATA="$SD/powerslide/wii_data"

if [ ! -f "$DATA/powerslide.str" ] || [ ! -f "$DATA/data/gameshell/bg.bmp" ]; then
    if [ ! -f "$SRC/data.pf" ] || [ ! -f "$SRC/store.pf" ] || [ ! -f "$SRC/gameshell.pf" ]; then
        echo "Usage: $0 <folder with data.pf, store.pf and gameshell.pf> [boot.dol]"
        exit 1
    fi
    python3 wii_baker.py "$SRC/data.pf" "$SRC/store.pf" "$SRC/gameshell.pf" --output "$DATA"
    # Films, not used by this version.
    rm -f "$DATA"/data/gameshell/*.avi "$DATA"/data/gameshell/*.aff
fi

if [ ! -f "$SD/powerslide/player.str" ]; then
    printf 'track choice = desert track\ncharacter choice = frantic\nnum opponents = 3\n' > "$SD/powerslide/player.str"
fi

DOLPHIN="${DOLPHIN:-dolphin-emu}"
case "$DOL" in /*) ;; *) DOL="$PWD/$DOL" ;; esac
exec $DOLPHIN -b -e "$DOL" \
    -C "Dolphin.Core.WiiSDCard=True" \
    -C "Dolphin.Core.WiiSDCardEnableFolderSync=True" \
    -C "Dolphin.General.WiiSDCardSyncFolder=$SD"
