# Roadmap to a complete race

Written 2026-12-27 from a full read of the branch and a clean devkitPPC build.
Where this disagrees with ISSUES.md / PROGRESS.md, trust this file.

## Where things stand

Works, checked in Dolphin 2603a: boot, no crash with or without game files, textured track and car drawn through
one camera from GPU display lists (`tests/wii/render_test.cpp`, no game files needed).

Written but not yet checked with real game files: player car physics, the game's own chase camera, the car model
and skin, analogue steering, start grid position, surface types.

Still switched off: AI cars, particles, HUD, menus, sound, TGA/BMP images, start countdown.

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
- The start position comes from the `.phy` file; the racing line is only a fallback.

## Controls

| | Steer | Accelerate | Brake | Pause |
|---|---|---|---|---|
| Classic Controller | left stick | A | B | + |
| Wiimote + Nunchuk | stick | Z | C | + |
| Wiimote sideways | D-pad | 2 | 1 | + |

Minus cycles the debug views. An empty `autodrive.txt` on the SD card holds the accelerator down.

## Order of work

1. **Run with real files** and fix what shows up: car settles on the road, steers the right way, skin is right.
2. **AI cars.** Same path as the player; keep the original AI. Give each car its own display lists and skin.
3. **HUD.** TGA/BMP decoding, one textured quad path for the overlay elements, then text.
4. **Lighting and distance.** Use the baked vertex colours from the DE2, mipmaps, and fog.
5. **Sound.** ASND behind the existing `SoundSource` interface, engine loop first.
6. **Countdown, laps, finish, menus**, then memory and frame rate passes on hardware.

Leave out: multiplayer, LUT texture upscaling, shadows, rear view mirror, video, Lua (only supplies render
settings; replace the reads with constants).

## Housekeeping

- `game/` is not compiled. The build is identical without it. Delete it so edits do not land in the wrong copy.
- `README.md` describes an old stub build.
- `build_full.sh` and `dolphin_fault_capture.sh` have hard coded home directory paths.
