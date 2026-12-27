# Roadmap to a complete race

Written 2026-12-27 from a full read of the branch and a clean devkitPPC build.
Where this disagrees with ISSUES.md / PROGRESS.md, trust this file.

## Where things stand

Works: boot, SD access, track geometry and textures, bring-up camera.

Missing because it is switched off on Wii:

| Feature | Where it is switched off |
|---|---|
| Player car, AI cars, laps | `BaseRaceMode::initModel` returns early under `WII_NATIVE_ASSET_PIPELINE` |
| Car model | `PSBaseGraphicsVehicle::initGraphicsModel` returns immediately; `ModelsPool::getCopyOfVehicle` returns spheres |
| Drawing any mesh | `RenderWindow::update` skips `drawMeshEntities()`; `Mesh::clone` returns an empty mesh |
| Chase camera | `kForceTransformIsolation = true`; `Camera::lookAt` and `setFOVy` do nothing |
| HUD and menus | overlay classes store values but nothing draws them; the boot path skips the menu |
| TGA/BMP images | `Image::load` ignores the file and returns 64x64 black |
| Input | `WiiInput::update` returns early and nothing raises OIS key events |
| Sound | `NO_OPENAL`, and `sf::Sound` / `sf::Music` are empty |

## Fixed on this branch

- Stub OGRE maths did not rotate anything. Rewritten, checked against real OGRE (`tests/run_math_test.sh`).
- `Ogre::Timer` added 16 ms per call. It now reads the clock, so 60 Hz physics and lap times are real.
- Scene nodes ignored their parent when computing world transforms.
- Surface type maps: header read in the wrong byte order, R8 pixels read out of bounds, and
  `char` being unsigned on PowerPC broke the "no surface" marker (`tests/run_ppc_tests.sh`).
- Terrain textures were not 32 byte aligned, which GX requires.
- `wii_baker.py` swapped `.de2`, which `DE2Loader` expects unswapped. `PHYLoader` accepts either order.
- One SD card write per rendered frame removed.

## Order of work

1. **Car physics on, still invisible.** Remove the early return in `BaseRaceMode::initModel` for the player
   only. Give `initGraphicsModel` real nodes with placeholder meshes. Log car position each second.
   Done when: the car settles on the track and does not fall through.
2. **Controls.** Feed WPAD/PAD state into the paths `InputHandler` uses for steering, throttle and brake.
   Done when: the logged position responds to the stick.
3. **Real camera.** Implement `Camera` orientation, `lookAt` and FOV, build the GX view matrix from it, and drop
   `kForceTransformIsolation`. Done when: the view follows the car.
4. **Terrain on the GPU.** Terrain is currently transformed on the CPU, rounded to whole units, and resolved by
   texture name every frame. Upload once as fixed point vertex arrays and call a display list per texture batch.
   Done when: 60 fps with the full track.
5. **Car model.** Make `Mesh::clone` copy data, load the car DE2, draw meshes with position and rotation.
   Done when: car body and four wheels are visible and turn.
6. **AI cars.** Same path as the player. The original AI is a small matrix evaluation per car, so keep it unless
   profiling says otherwise; writing a waypoint AI is more work and plays worse.
7. **HUD.** TGA/BMP decoding, then one textured quad path for the overlay elements, then text.
8. **Sound.** ASND behind the existing `SoundSource` interface, engine loop first.
9. **Menus**, then start to finish race, then memory and frame rate passes.

Leave out: multiplayer, LUT texture upscaling, shadows, rear view mirror, video, Lua (only supplies render
settings; replace the reads with constants).

## Housekeeping

- `game/` is not compiled. The build is identical without it. Delete it so edits do not land in the wrong copy.
- `README.md` describes an old stub build.
- `build_full.sh` and `dolphin_fault_capture.sh` have hard coded home directory paths.
