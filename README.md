# Powerslide Remake Wii

An unofficial Nintendo Wii port of [Powerslide Remake](https://github.com/dm999/powerslideremake) by dm999, an open
source remake of *Powerslide* (Ratbag, 1998). It runs as homebrew on a Wii and in the Dolphin emulator.

- All 12 tracks, up to 11 opponents with the original's neural network AI and physics
- Single race, championship with unlocks, time trial with a ghost, best laps
- The track's own lighting and fog, car shadows, dust, moving suspension, sound

**You need the PC game.** No game files are included here or in the releases.

## Playing on a Wii

1. Unzip the release onto the SD card. It adds `apps/powerslide`.
2. Copy `data.pf`, `store.pf` and `gameshell.pf` from your copy of Powerslide into a folder named `powerslide` on the
   SD card.
3. Start it from the Homebrew Channel.

```
sd:/apps/powerslide/boot.dol
sd:/powerslide/data.pf
sd:/powerslide/store.pf
sd:/powerslide/gameshell.pf
```

Settings, championship progress, ghosts and `debug.log` are kept in `sd:/powerslide`.

## Playing in Dolphin

Put the same files in a folder on the computer. In Config > Wii, tick *Insert SD Card*, set that folder as the *SD Sync
Folder* and convert it to an SD card file. Then open `boot.dol`.

## Controls

| | Steer | Accelerate | Brake | Pause |
|---|---|---|---|---|
| Wii Remote + Nunchuk | stick | Z | C | + or Home |
| Wii Remote sideways | D-pad | 2 | 1 | + or Home |
| Classic Controller | left stick | A | B | + |
| GameCube pad | left stick | A | B | Start |

Menus: the stick or D-pad moves, A or 2 picks, B or 1 goes back.

## Building

Install [devkitPro](https://devkitpro.org) with devkitPPC, libogc and libfat, then:

```
make
```

The program is `wii_build/powerslide.dol`. `ROADMAP.md` lists what works, what is planned and the test switches.

`wii_baker.py` can unpack the `.pf` files into `powerslide/wii_data` for looking at or changing single files. If that
folder is there, the game uses it in place of the `.pf` files.

## Credits and licences

- Powerslide Remake: Dmitry Polubotko (dm999), MIT licence, see `LICENSE`
- Wii port: davkdavk, with Claude
- Fonts: Anton and Barlow Condensed, SIL Open Font License, see `licenses/`
- Uses SimpleIni, libogc, libfat, wiiuse and ASND

Powerslide belongs to its owners. This project is not connected with or endorsed by them.
