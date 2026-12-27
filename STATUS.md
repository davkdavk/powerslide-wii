# STATUS REPORT - 2026-09-12

## Current Baseline

- M4 bring-up in progress: player car + Classic Controller input enabled (player-only init, AI skipped).
- Dolphin crash/hang hunt completed in asset-less environment: full frames now complete with empty data (no DSI hang).
- Terrain/world-object direct GX path unchanged and preserved (renders in normal physics path, not just fallback).

## Confirmed Root Causes (Dolphin crash)

- `PSControllableCar::processFrameBeforePhysics` dereferenced null wheel particles (tail skipped on Wii) -> DSI.
- Uninitialized AI cars ran `processFrameBeforePhysics` -> null model/world deref.
- `CollisionDetection::performCollisionDetection` on empty tree (`global=0`) read OOB root; `getOnlyNegative` zeroed NaN diffs so `0>=0` descended into garbage subparts forever -> hang.
- Empty LLT data (`laptrack.lpf` missing without SD) fed OOB `mLLTDataSegments[0]` in checkpoint code.
- Wii stick code divided raw unsigned `vec2b_t` by 128 without centering, so neutral read as full deflection (`stick=1.00`).

## Confirmed Fixes

- Null-guard wheel particles; skip uninitialized AI cars (`continue`); empty-tree early-out in `performCollisionDetection`; empty-LLT guards in `checkCheckPoints`/`getClosestSegment`/`getRelativeClosestSegment` + `hasLapData()` gate for arrow orientation.
- Stick centered on calibration (`center` or 128 fallback) with clamp + deadzone; neutral now reads `0.00`.
- Non-finite car setup reset to origin/identity with log; player setup selection logged (`[RACE] player setup ...`).
- Classic button codes corrected to `WPAD_CLASSIC_BUTTON_*` values.
- Race auto-starts on Wii native path (start-sequence UI is stubbed, otherwise car stays frozen by `zeroImpulses`).
- Makefile switched to relative paths so builds work from folders containing spaces.

## Current Build

- `wii_build/powerslide.dol`
- Size: `2694956`
- NOT yet deployed to SD; needs hardware run with real assets.

## 2026-09-12 SimpleIni stub root-caused NaN car (real physics now)

- Symptom: `mass=0 invMass=inf` -> NaN car pos, even with real assets.
- Root cause: Wii `CSimpleIniA::LoadData` was a no-op stub, so EVERY `.str` lookup returned defaults. Car ran with mass 0 and zeroed tuning.
- Fix: implemented real minimal INI parsing in the stub (`LoadData` fills section/key map; comments, quotes, `=`/`:` handled).
- Verified in Dolphin with SD assets: `mass=45.00 invMass=0.0222 velScale=1.000`, car stable at desert start `(-515.3, 6.5, -476.9)`.
- NOTE: Makefile has no header dependency tracking (`-MMD`); header edits need `make clean` to take effect.

## 2026-09-12 terrain-type read-error fix + visible car (M4 milestone)

- Symptom: `Unable to resolve read address ..., PC 8003f5ec` repeating; orange car cube visible.
- Root cause: `getTerrainMap()` dereferenced `mTerrainMaps.end()` when the terrain name was missing (native path never loads `Ogre::Image` maps) -> garbage Image -> OOB pixel read in `getColourAt`.
- Fix: return NULL on map miss (callers already handle NULL as -1); added buffer-size guard in stub `getColourAt`.
- Also: chase camera enabled (`kForceTransformIsolation=false`), live player-pos feed, orange GX car marker cube at player pose.
- Verified via screenshot: canyon terrain + orange car on track, chase view, zero exception/read-error lines in 90s GUI run.

## 2026-09-12 procedural car mesh (visible car)

- Empty stub entities (`PT_SPHERE` creates no geometry) meant no real car could ever draw; full DE2 car models deferred.
- Added `renderCarMeshF32`: red body + dark cabin (yaw-rotated) + 4 wheel boxes at live node positions, chase camera shared with terrain.
- Yaw from `getForwardAxis` (`atan2(x,z)`); wheel transforms from existing scene nodes.
- Verified in log: runs every frame with zero errors; visual check left to user (screen busy).

- Symptom: `Exception (ISI) at PC=00000000, LR=80175030` in GUI Dolphin (screenshot).
- Root cause: `updateCameraFromInput()` called GameCube `PAD_ScanPads()`/`PAD_ButtonsHeld()` without `PAD_Init`; `PAD_Read` jumps through a null SI vector.
- Fix: removed all `PAD_*` use from debug camera path (Wiimote-only now). Verified: GUI run shows clean render window, frames progressing, zero exceptions.

## Notes

- This environment has no `wii_data`/`.pf` assets, so Dolphin runs here are content-empty: expect `[LLT] gate: file unreadable`, `[COL] empty tree, skip`, NaN car pos. Real validation needs hardware (or asset-synced Dolphin).
- Kept throttled bring-up logs: `[PHYS]`, `[VEH]`, `[COL]`, `[WII_INPUT]`, `[WII_CAR]`, `[WII_RACE]`.
- Next: GX car marker render, then hardware validation of real-asset car init/physics.
