Powerslide RT for Macs with Apple silicon (M1 or newer), macOS 14 or later
==========================================================================
An experiment: ray tracing on a Mac goes through a part that is not finished yet.

It needs the files of your own Powerslide game (data.pf and the other .pf files).
They are not included.

  1. Put PowerslideRT.app into Applications.
  2. This program is not registered with Apple, so macOS will not open it at first.
     Open Terminal, paste this and press Return:

         xattr -dr com.apple.quarantine /Applications/PowerslideRT.app

  3. Make a folder called Powerslide in your home folder (the one with your name),
     and copy the .pf files of the game into it.
  4. Start PowerslideRT.

The arrow keys drive, and a controller works too. Esc pauses. F10 (fn and F10 on
most Macs) switches between the look of 1998 and the remastered one. Under Options,
Video are ray tracing and sliders for the light.

If it does not start, try it without ray tracing, in Terminal:

    POWERSLIDE_NO_RAYS=1 /Applications/PowerslideRT.app/Contents/MacOS/PowerslideRT

and send the file powerslide.log from the Powerslide folder.
