// Gives the track a shape finer than its triangles of 1998: they are cut up where the race goes by, and moved in and out by
// what their pictures show. Cars still drive on the track as it was, so the ground moves by centimetres; cliffs by more.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <vector>

namespace Bumps
{
    struct Corner
    {
        float at[3];
        uint32_t colour;// 0xRRGGBBAA
        uint32_t normal;// signed bytes. The fourth: how far there is ice above ice, as in a tube
        float u, v;
    };

    // Where a corner goes, and what it gets, as the surface turns into the coarse one.
    struct Far
    {
        float at[3];
        uint32_t colour, normal;
    };

    // A picture's brightness, each level half the size of the last.
    struct Relief
    {
        int w, h;
        float middle, spread;
        float colour[3] = {1.0f, 1.0f, 1.0f};// on average, of its brighter half
        std::vector<std::vector<uint8_t> > levels;
        void make(const uint8_t* bright, int width, int height);
    };

    struct Part
    {
        std::vector<Corner> corners;// three for each triangle; replaced by the finer ones
        std::vector<Far> far;// one for each of those
        std::vector<Corner> coarse;// the same place with fewer triangles. Each of the finer ones lies within one of these
        const Relief* relief;
        std::vector<uint32_t> group;// which group each of its triangles is in; no two parts share a number
        std::vector<uint32_t> made;// how many triangles each of those that went in has become
        std::vector<uint32_t> coarseMade;
        float deep;// how far it goes from its lowest to its highest, in units of about 25 cm. 0: it stays as it is
    };

    // path: points that the race goes through in turn. sun: towards it, or straight up where there is none.
    // fine: how long a triangle's sides may be close to the path; the coarse version's are
    // three times as long, but not where two groups meet, so that a coarse one and a fine one fit together there. Returns how many
    // triangles there are, or 0 if there would be too many.
    size_t make(std::vector<Part>& parts, const std::vector<float>& path, const float sun[3], float fine, size_t most, size_t& coarse);

    // By what a texture is called; also in units of 25 cm.
    float deepOf(const char* texture);
}
