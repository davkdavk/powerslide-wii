# Powerslide Remake for the Xbox 360

For consoles that run unsigned programs (RGH or JTAG). The game is the same code as the Wii version, in `orig_src` and `wii_stubs`. This folder holds what is different: the Wii's graphics, sound and pad calls, done with [xsdk](https://github.com/xenosworks/xsdk). No Microsoft SDK is used.

## Playing

Download it from the [releases](https://github.com/davkdavk/powerslide-wii/releases). **You need the PC game**, from [GOG](https://www.gog.com/game/powerslide) or [Steam](https://store.steampowered.com/app/675970/Powerslide). No game files are included.

1. Install the PC game and open its folder (GOG: usually `C:\GOG Games\Powerslide`; Steam: right click, Manage, Browse local files).
2. Copy `data.pf`, `gameshell.pf` and `store.pf` from there into the unzipped `Powerslide` folder, beside `default.xex`. Nothing else is needed.
3. Copy the `Powerslide` folder to the console's hard disk or a USB drive and start `default.xex` (720p) or `powerslide-1080.xex` (1080p).

## Building

Build xsdk's compiler, apply `patches/xsdk-display.patch` to xsdk and build it. Then:

    make -C x360 XSDK=~/xsdk XSDK_TOOLCHAIN=~/xsdk-gcc

The program is `x360_build/default.xex`. It draws 1280x720. The same file under a name with `1080` in it, such as `powerslide-1080.xex`, draws 1920x1080 if the console is set to that.

## Files

- `gx_xenos.cpp`: the part of the Wii's GX that the game uses, drawn by the Xbox 360's GPU. `include/gccore.h` declares it.
- `sound_x360.cpp`: the part of libasnd that the game uses, mixed on a core of its own.
- `pad_x360.cpp`: the controls.
- `system_x360.cpp`: start up, log and messages. Files named `sd:/powerslide/...` are looked for beside the program.

## Controls

| | |
|---|---|
| Left stick, D-pad | Steer |
| Right trigger, A | Accelerate |
| Left trigger, X | Brake, reverse |
| RB / LB | Gear up / down, with manual gears |
| Start | Pause |

In menus A picks and B goes back.

## Testing

`menu_test.txt` beside the program presses buttons, one letter each half second: `u d l r a b p`, and `.` for nothing. An empty `autodrive.txt` makes the car drive itself. The log is `default.log`, or the program's own name with `.log`. In Xenia, set `allow_game_relative_writes = true`, or nothing can be saved.

## Car shadows

CAR SHADOWS in the race menu is REAL or SIMPLE. Simple is the Wii's: one flat outline on the ground. Real draws the
cars once from the sun into a 1280x768 picture before the frame, 160 units across for all of them and finer round the
player's car (`shaders/sun.*`), and the road and the cars look there (`shaders/shade_*`): the shadow has the car's own
shape, follows bumps and falls on other cars. A track without a sun keeps the simple ones.

## Speed

A picture larger than the GPU's own 10 MB is drawn in bands, each from the whole frame's commands: 7 at 1920x1080 with 4X
antialiasing. So what is drawn from memory is kept in pieces of near triangles (`buildList` in `gx_xenos.cpp`). Pieces off the
screen are left out, the others run only in the bands they touch, and only those that a car's shadow can reach use the longer
`shade_*` shaders. Every 600 frames the log has the CPU's and the GPU's time a frame, and how many draws and triangles.

## Multiplayer

`net/` is the network library, `../orig_src/gamemodes/WiiOnline.inl` the screens, `../server` the server with its own README. Up
to 12 cars, consoles and the PC version together. The console finds a server on its own network by itself; any other address is
typed in, or put in `wii_online.txt` as `server <address>`. In Xenia, UDP does not work as of this writing: it swaps the bytes of
the addresses in `XSocket::SendTo`.
