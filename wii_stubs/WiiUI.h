// 2D drawing for the menus and the race display: images, rectangles, text.
// Everything is placed on a 640 x 480 screen, whatever the TV mode.
#ifndef WIIUI_H
#define WIIUI_H

#include <gccore.h>
#include <string>

namespace WiiUI
{
    struct Image;

    enum LoadMode
    {
        Plain,      // as stored; uses the file's alpha if it has any
        BlackKey,   // black is transparent
        CornerKey,  // so is the colour of its first corner
        Mask        // brightness becomes opacity, drawn in the colour given
    };

    enum Font { Big, Small };
    enum Align { Left, Center, Right };

    // Path under sd:/powerslide/wii_data/data. Reads .tex, .tga and .bmp. Kept until freeImages().
    // NULL if the file is missing, which every draw call accepts.
    Image* load(const std::string& path, LoadMode mode = Plain);
    void freeImages();
    int width(const Image* image);
    int height(const Image* image);

    // Colours are 0xRRGGBBAA.
    void begin();
    void image(const Image* image, float x, float y, float w, float h, u32 colour = 0xFFFFFFFF);
    // Part of an image; u and v run from 0 to 1.
    void part(const Image* image, float x, float y, float w, float h, float u0, float v0, float u1, float v1, u32 colour = 0xFFFFFFFF);
    // Any four corners, clockwise from the top left, as x,y pairs and u,v pairs.
    void quad(const Image* image, const float xy[8], const float uv[8], u32 colour = 0xFFFFFFFF);
    void rect(float x, float y, float w, float h, u32 colour);
    // size is the height of a capital letter. y is the top of it.
    float textWidth(Font font, const std::string& text, float size);
    void text(Font font, float x, float y, float size, const std::string& text, u32 colour = 0xFFFFFFFF, Align align = Left);
}

#endif
