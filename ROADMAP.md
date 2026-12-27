# Roadmap to a complete race

Written 2026-12-27 from a full read of the branch and a clean devkitPPC build.
Where this disagrees with ISSUES.md / PROGRESS.md, trust this file.

## Where things stand

Works, checked in Dolphin 2603a with the real `data.pf` and `store.pf`: textured tracks, the player's car with
the original physics and tuning, chase camera, three opponents driven by the original AI with their own cars and
skins, lap counting. No bad memory accesses, about 47 MB of MEM2 free. Not yet run on a real Wii.

Still switched off: particles, HUD, menus, sound, TGA/BMP images, start countdown, race finish.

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
- The start position comes from the `.phy` file; the racing line is only a fallback.

## Controls

| | Steer | Accelerate | Brake | Pause |
|---|---|---|---|---|
| Classic Controller | left stick | A | B | + |
| Wiimote + Nunchuk | stick | Z | C | + |
| Wiimote sideways | D-pad | 2 | 1 | + |

Minus cycles the debug views. An empty `autodrive.txt` in the root of the SD card makes the car drive itself.

## Running it

`./play_dolphin.sh <folder with data.pf and store.pf>` prepares `wii_sd` and starts Dolphin. For a Wii, copy what is
inside `wii_sd` to the SD card. `sd:/powerslide/player.str` picks the track, driver and number of opponents (3 to
11). It can be a file saved by the PC game or plain text.

## Order of work

1. **HUD and countdown.** TGA/BMP decoding, one textured quad path for the overlay elements, then text.
2. **Race finish and menus**, so tracks and drivers can be picked with the controller.
3. **Sound.** ASND behind the existing `SoundSource` interface, engine loop first.
4. **Lighting and distance.** Baked vertex colours from the DE2, mipmaps, and fog.
5. Particles, suspension arms that move with the wheels.
6. Frame rate and memory passes on hardware.

Leave out: multiplayer, LUT texture upscaling, shadows, rear view mirror, video, Lua (only supplies render
settings; replace the reads with constants).

## Housekeeping

- `game/` is not compiled. The build is identical without it. Delete it so edits do not land in the wrong copy.
- `README.md` describes an old stub build.
- `build_full.sh` and `dolphin_fault_capture.sh` have hard coded home directory paths.
