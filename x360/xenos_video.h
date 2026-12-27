// The Xbox 360's side of WiiGX::Renderer: opening the display and showing frames.
#pragma once
#include <gccore.h>
namespace XenosVideo
{
    // The screen the Wii's coordinates are given in: the picture's own size.
    bool open();
    int width();
    int height();
    void show(u8 r, u8 g, u8 b);// the frame drawn so far; the colour is what the next one is cleared to
    u32 retraces();
    u64 waited();// microseconds spent waiting for the TV and the GPU since the last call
    int antialiasing();// 0 none, 1 two samples, 2 four
    void setAntialiasing(int level);
    void stop(const char* message);// says so in the console's own box, then quits
}
