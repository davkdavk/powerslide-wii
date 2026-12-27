# Roadmap to a complete race

Written 2026-12-27 from a full read of the branch and a clean devkitPPC build.
Where this disagrees with ISSUES.md / PROGRESS.md, trust this file.

## Where things stand

Works in Dolphin reading `data.pf`, `store.pf` and `gameshell.pf` straight from the card, on all 12 tracks: menu (track, driver,
level, opponents, laps, gears), loading screen, start lights, dashboard, up to 11 opponents driven by the original
AI, lap counting, race finish and results, pause menu, engine, tyre, crash and menu sounds.

Also: championship with unlocks, time trial with a ghost, best laps, fog, baked track light, lit cars, car shadows,
wheel dust, mipmaps, see-through textures and moving suspension arms.

Build 3 runs well on a real Wii, with some tearing and slowdown on dam and desert. Build 4 addresses both (three
pictures, one game step per TV picture, cheaper texture filter) and build 5 evens out the sound; neither has been
confirmed on the console yet. `sd:/powerslide/debug.log` holds a `[TIME]` line every 600 frames with the longest frame
and where on the track it was.

## Fixed on this branch

- Crash on the second frame: GameCube pad was read without `PAD_Init`.
- The track was drawn from the centre of the map while the car used a chase camera, so the track never moved.
  Both now use the game's camera (`CameraMan`).
- Steering was reversed and fought keyboard mode. The Wii build now uses analogue steering, left positive.
- Car body and wheels use their full orientation instead of heading only.
- Stub OGRE maths checked against real OGRE (`tests/run_math_test.sh`).
- `Ogre::Timer` reads the clock instead of adding 16 ms per call.
- Surface type maps, `.phy` byte order, signed `char` (`tests/run_ppc_tests.sh`).
- Textures 32 byte aligned, as GX requires.
- INI section and key names ignore case, like the real SimpleIni.
- SD card writes on every physics step removed.
- Text files (`terrain.txt` and others) were read as empty, so every surface had no forward grip and the car could
  not pull away. `DataStream::readLine` and `getAsString` now work.
- Collision-only surfaces (`defaulttexture`) are no longer drawn; they showed as solid white.
- Memory kept after every race (about 4.5 MB) is released.
- Short button taps were lost; presses are now worked out from the held buttons.
- Crash when a race finished.
- The start position comes from the `.phy` file; the racing line is only a fallback.

## Controls

| | Steer | Accelerate | Brake | Pause |
|---|---|---|---|---|
| Classic Controller | left stick | A | B | + |
| Wiimote + Nunchuk | stick | Z | C | + |
| Wiimote sideways | D-pad | 2 | 1 | + |
| GameCube pad | left stick | A | B | Start |

In menus the stick or D-pad moves and A or 2 picks.

Minus cycles the debug views. An empty `autodrive.txt` in the root of the SD card makes the car drive itself.

## Running it

`make dist` makes the zip for the SD card; `README.md` says how to install it. `./play_dolphin.sh <folder with data.pf, store.pf and gameshell.pf>` prepares `wii_sd` and starts Dolphin. For a Wii, copy what is
inside `wii_sd` to the SD card. Menu choices are kept in
`sd:/powerslide/wii_settings.txt`.

## Order of work

1. Whatever the `[TIME]` lines from a real Wii show: CMPR textures, leaving out track sections that are not in view.
2. Luge sky edge, brightness setting, shadows on uneven ground, order of the results after a short race.
3. Trophy screen, shine on the player's car, rear view mirror (draws the scene twice).

Leave out: multiplayer, LUT texture upscaling, video, Lua (only supplies render
settings; replace the reads with constants).

## Housekeeping

- `game/` is not compiled. The build is identical without it. Delete it so edits do not land in the wrong copy.
- `README.md` describes an old stub build.
- `build_full.sh` and `dolphin_fault_capture.sh` have hard coded home directory paths.
