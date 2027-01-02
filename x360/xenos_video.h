// The Xbox 360's side of WiiGX::Renderer: opening the display and showing frames.
#pragma once
#include <gccore.h>
#if defined(PC)
#include <vector>
#endif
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
    // Cars' shadows: what the sun sees is drawn before the frame, and the road and the cars look there (shaders/sun.vert,
    // shade_*.frag). Off, the game draws the Wii's flat ones.
    bool realShadows();
    void setRealShadows(bool on);
    // Before anything of the frame is drawn. light takes the camera's space to 0..1 across, down and deep in the wide
    // picture; fine is the scale and offset from there to the picture round the player's car.
    void startShadows(const f32 light[3][4], const f32 fine[3]);
    // A display list, and what takes it to 0..1 in the wide picture.
    void castShadow(const void* list, const f32 light[3][4]);
    void shade();// what is drawn next, till the next GX_ClearVtxDesc(), lies in the cars' shadows
#if defined(PC)
    void selfTest();
    bool canTrace();// the card traces rays
    int rays();// 0 none, 1 shadows, 2 all there is
    void setRays(int level);
    // Of the display lists recorded from now on: whether they are the sky, which no shadow falls on or from, and how much they mirror.
    // name and texture are what the track is covered with there; without a name it is no track.
    void surface(bool sky, float gloss, const char* name = 0, const GXTexObj* texture = 0);
    // All of the track's lists are recorded: finer ones are made of them along path, whose points come in threes of numbers.
    // What the player has set, 1 being as it is meant: 0 to 2.
    enum Tune { Bright, Sunlight, Skylight, Lamplight, Shade, Mirrors, Detail, Colour, TuneCount };
    float tune(int which);
    void setTune(int which, float value);
    int rayQuality();// 0: by how fast the card is, 1 the fewest to 4 the most
    void setRayQuality(int level);
    bool classic();// as it looked in 1998: no rays, flat ground and simple shadows, whatever is chosen for the rest of the time
    void setClassic(bool on);
    int chosenRays();
    bool chosenBumps(), chosenShadows();
    void sunShown(float to[3]);// puts that where the sky has it, on tracks where the game's own sun stands elsewhere
    bool sunLook(float colour[4]);
    void setDaylight(const char* track);// by the track's name: how strong and what colour its sun is
    void finishTrack(const std::vector<float>& path, const float sun[3]);
    bool bumps();// those are drawn, with ray tracing
    void setBumps(bool on);
#endif
    void keepOrder(bool keep);// display lists recorded from now on: see-through triangles are drawn in the order they came
    // What the frames since the last call took: the GPU's microseconds, together and at most, for so many frames;
    // draws, triangles sent, those of them that looked for shadows, and those there would be with nothing left out.
    struct Load { u32 frames, gpu, gpuMost, draws, triangles, shaded, all, listVertices; };
    Load load();
    void stop(const char* message);// says so in the console's own box, then quits
}
