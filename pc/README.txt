POWERSLIDE RT for Windows and Linux (test 13)
The console version of Powerslide Remake on the PC, drawn with Vulkan and ray tracing.

You need the original game, from GOG or Steam. No part of it is in here.

1. Put PowerslideRT (Linux) or PowerslideRT.exe (Windows) into the folder of
   the game, the one with data.pf in it. The original game stays as it is.
   Or copy data.pf, store.pf and gameshell.pf beside the program.
2. Start it.

Linux: if it does not start with a double click, allow it to run first:
   chmod +x PowerslideRT

WHAT IT NEEDS
  A graphics card and driver with Vulkan 1.3. For ray tracing an Nvidia RTX, an
  AMD RX 6000 or an Intel Arc, or newer. Without one it plays the same, with the
  shadows of the Xbox 360 version.

RAY TRACING, in the options (the cogs) or with F10 during a race
  Off       as on the Xbox 360
  Shadows   the sun's shadows of cars and scenery, and soft shade between things
  Full      the whole track lit anew: the sun with its shadows, the sky, light that
            rock and sand throw back, and lamps in tunnels; and cars, ice, water and
            polished floors that mirror
  With either, TRACK SURFACE in the options can be BUMPY, which gives rock, dirt,
  snow and roads a real shape and curves the ice of the luge run, or FLAT, as in
  the original. Cars drive the same on both.
  If it is slow: Shadows instead of Full, ANTIALIASING off, or a smaller window.
  When the card falls behind, the game uses fewer rays for a while by itself.
  powerslide.log lists how long the card needs for each step of a picture.

KEYS
  Arrows or WASD   steer, accelerate, brake and reverse
  Q and E          gear down and up, if the transmission is manual
  Enter, Esc       pick, go back or pause
  Mouse            in the menus: point and click, wheel up and down, right button
                   goes back
  F10              between the classic look of 1998 and the remastered one, at any time
  F11              full screen on or off
  F12              save a picture
An Xbox pad, or any other that SDL knows, works too.

If something goes wrong, powerslide.log beside the program says what happened.
How the picture looks can be set under Options, Video, or under Video while a race is paused.
Settings are in wii_settings.txt, video.txt and window.txt.

Powerslide is by Ratbag Games. This comes from Dmitry Polubotko's (dm999)
Powerslide Remake, https://github.com/dm999/powerslideremake.
Source: https://github.com/davkdavk/powerslide-wii, branch x360, folder pc.
The licences of what is in it are in the folder licenses.
