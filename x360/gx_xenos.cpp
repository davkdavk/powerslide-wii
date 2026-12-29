// The Wii's graphics calls (include/gccore.h), drawn by the Xbox 360's Xenos through xsdk.
//
// Vertices all take one form. What is drawn once goes into memory of its frame; what the game puts in a display list
// gets memory of its own. A frame is recorded, and the GPU runs the recording once for each band of the picture that
// fits in the memory it draws in: 1920x1080 with depth is two bands, four with 2 samples a pixel and seven with 4.
// So a display list is kept in pieces of near triangles. Those off the screen are left out, the others run only in the
// bands they touch, and only those that a car's shadow can fall on look for shadows.
#include "xenos_video.h"

#include <algorithm>
#include <float.h>
#include <math.h>
#include <stddef.h>
#include <string.h>
#include <time.h>
#include <unordered_map>
#include <vector>

#include <xsdk/gpu.h>
#include <xsdk/log.h>
#include <xsdk/present.h>
#include <xsdk/shader.h>
#include <xsdk/splash.h>
#include <xsdk/texture.h>
#include <xsdk/thread.h>

#include "shaders.h"

namespace
{
    const int kFrames = 3;
    const u32 kFrameBytes = 4u * 1024 * 1024;
    const u32 kCommandWords = 512u * 1024;
    // A vertex stream holds at most 65535 words. A multiple of both 3 and 4.
    const u32 kMaxVertices = 9360;

    struct Vertex
    {
        f32 x, y, z;
        u32 colour;
        u32 normal;
        f32 u, v;
    };

    struct Texture
    {
        XsdkTexture texture;
        XsdkSampler sampler;
        XsdkSamplerState state;
    };

    struct Box { f32 low[3], high[3]; };

    // Triangles of a display list that lie together, as indices of one run of vertices.
    struct Piece
    {
        Box box;
        u32 vertices, vertexBytes;// address, size
        u32 first, count;// indices
    };

    // What a display list's memory holds.
    struct List
    {
        u32 magic;
        u32 count;
        Piece* pieces;
        u32 pieceCount;
        Box box;
        volatile u32* memory;// vertices, then indices
        u32 indices;// address
    };
    // Smaller than this on its longest side, or of fewer triangles, a piece is not cut any further.
    const f32 kPieceSide = 100.0f;
    const u32 kPieceTriangles = 48;
    const u32 kListMagic = 0x474C5354;

    struct Frame { volatile u32* memory; u32 used, fence; } sFrames[kFrames];
    Frame* sFrame = sFrames;
    XsdkCommandBuffer sCommands[kFrames];
    u32 sNumber = 1;// of the frame being drawn
    u32 sWidth = 1280, sHeight = 720, sScreen = 0;
    u32 sSamples = 1;
    int sAntialiasing = 1;
    u64 sWaited = 0;
    bool sOpen = false, sDrawing = false;
    u32 sBands = 1, sTop = 0, sBottom = 0;// of the picture; the rows that draws are now limited to
    float sClear[4] = {0.0f, 0.0f, 0.0f, 1.0f};

    // Freed a few frames later, as frames already queued may still read it.
    struct Dead { bool isTexture; XsdkTexture texture; volatile u32* memory; u32 frame; };
    std::vector<Dead> sDead;

    enum Shader { Plain, Picture, Twice, Mask, ShadePicture, ShadeTwice, Sun, ShaderCount };
    XsdkShader sPixel[ShaderCount];
    const XsdkBuiltShader* const kPixel[ShaderCount] = {&plain_frag, &picture_frag, &twice_frag, &mask_frag, &shade_picture_frag, &shade_twice_frag, &sun_frag};
    enum VertexShader { Game, Car, ShadeGame, ShadeCar, FromSun, VertexShaderCount };
    XsdkShader sVertexShader[VertexShaderCount];
    const XsdkBuiltShader* const kVertex[VertexShaderCount] = {&game_vert, &car_vert, &shade_game_vert, &shade_car_vert, &sun_vert};

    // What the sun sees of the cars: 768x768 for all of them, and 512x512 round the player's at its right.
    const u32 kSunWidth = 1280, kSunHeight = 768, kWide = 768, kFine = 512;
    struct Caster { const void* list; f32 light[3][4]; Box box; };// the box as the wide picture has it
    struct
    {
        XsdkTexture texture;
        XsdkSamplerState state;
        XsdkCommandBuffer commands[kFrames];
        std::vector<Caster> casters;
        f32 light[3][4], fine[4];
        bool on, there, drawn;// wanted by the player; there is memory for it; this frame has it
        bool pending;
    } sSun;

    // The state that the game has set, and what has changed since the last draw.
    struct
    {
        bool depthTest, depthWrite, blend;
        u32 compare;
        Mtx44 projection;
        bool perspective;
        Mtx model;
        f32 view[4];
        bool fog;
        f32 fogStart, fogStop;
        GXColor fogColour;
        u8 colourFrom;// GX_CC_*
        bool usesTexture, twice;
        bool lit, shaded;
        u8 lights;
        GXColor ambient;
        GXLightObj lamps[8];
        const Texture* texture;
    } sState;
    bool sStateChanged = true, sMatrixChanged = true, sViewportChanged = true, sTextureChanged = true;
    int sShaderNow = -1;
    f32 sClip[4][4], sView[4];// what the vertex shaders and the GPU have now, which the game may have moved on from
    u32 sStream = 0, sStreamBytes = 0;// the vertices that draws now take

    std::vector<Vertex> sVertices;
    Vertex sNext;
    u8 sPrimitive = 0;
    void* sList = NULL;
    std::vector<Vertex> sListVertices;
    bool sKeepOrder = false;

    // Drawn straight from the game, and still open for more of the same kind.
    struct { u32 at, count; Box box; } sPending;

    // The GPU's own time for each frame, and what the frames held.
    volatile u32* sClocks = NULL;
    bool sClocked[kFrames];
    XenosVideo::Load sLoad;

    void bury()
    {
        size_t kept = 0;
        for(size_t i = 0; i < sDead.size(); ++i)
            if(sNumber - sDead[i].frame > kFrames)
            {
                if(sDead[i].isTexture)
                    xsdk_texture_free(&sDead[i].texture);
                else
                    xsdk_gpu_free(sDead[i].memory);
            }
            else
                sDead[kept++] = sDead[i];
        sDead.resize(kept);
    }

    void drawSun();
    void flushPending();

    void startFrame()
    {
        if(!sOpen || sDrawing)
            return;
        const u64 before = gettime();
        NTSTATUS status = xsdk_present_begin(&sScreen, 5000);
        if(!NT_SUCCESS(status))
        {
            xsdk_log_write("video: no picture came free, 0x%08X", static_cast<unsigned int>(status));
            exit(1);
        }
        ++sNumber;
        sFrame = &sFrames[sNumber % kFrames];
        if(sFrame->fence)
            xsdk_gpu_wait(sFrame->fence, 5000);
        sWaited += gettime() - before;
        sFrame->used = 0;
        volatile u32* const clocks = sClocks + (sNumber % kFrames) * 2 * XSDK_GPU_CLOCK_WORDS;
        if(sClocked[sNumber % kFrames])
        {
            const u32 took = static_cast<u32>((xsdk_gpu_clock_value(clocks + XSDK_GPU_CLOCK_WORDS) - xsdk_gpu_clock_value(clocks)) * 1000u / 498750u);
            sLoad.gpu += took;
            sLoad.gpuMost = std::max(sLoad.gpuMost, took);
            ++sLoad.frames;
        }
        xsdk_gpu_write_clock(xsdk_gpu_address(clocks), true);
        xsdk_gpu_invalidate(xsdk_gpu_address(sFrame->memory), kFrameBytes);
        bury();
        drawSun();
        sSamples = 1u << sAntialiasing;
        XsdkTiling tiling = {};
        tiling.width = sWidth;
        tiling.height = sHeight;
        tiling.samples = sSamples;
        tiling.targets[0].format = XSDK_TARGET_8_8_8_8;
        tiling.count = 1;
        tiling.depth = true;
        sBands = xsdk_gpu_tiling_bands(&tiling);
        sTop = 0;
        sBottom = sHeight;
        status = xsdk_gpu_begin_tiles(&tiling, &sCommands[sNumber % kFrames]);
        if(!NT_SUCCESS(status))
        {
            xsdk_log_write("video: the frame could not be started, 0x%08X", static_cast<unsigned int>(status));
            exit(1);
        }
        sStateChanged = sMatrixChanged = sViewportChanged = sTextureChanged = true;
        sShaderNow = -1;
        sStream = 0;
        sDrawing = true;
    }

    void endFrame()
    {
        if(!sDrawing)
            return;
        flushPending();
        XsdkTexture screen;
        XsdkTileResolve copy = {};
        copy.texture = &screen;
        memcpy(copy.clear_rgba, sClear, sizeof(sClear));
        xsdk_texture_init(&screen, XSDK_FORMAT_B8G8R8A8, sWidth, sHeight, 1, true);// as the display reads it
        xsdk_texture_attach(&screen, xsdk_present_pixels(sScreen));
        const NTSTATUS status = xsdk_gpu_end_tiles(&copy, 1);
        if(!NT_SUCCESS(status))
            xsdk_log_write("video: a frame was dropped, 0x%08X", static_cast<unsigned int>(status));
        xsdk_gpu_write_clock(xsdk_gpu_address(sClocks + ((sNumber % kFrames) * 2 + 1) * XSDK_GPU_CLOCK_WORDS), true);
        sClocked[sNumber % kFrames] = true;
        sFrame->fence = xsdk_gpu_fence();
        xsdk_present_end();
        sDrawing = false;
    }

    // The GPU must not be left with half a frame when the program ends: xsdk can't give it back to the dashboard then.
    void closeVideo()
    {
        endFrame();
        sOpen = false;
    }

    bool loadShaders()
    {
        // What a shader does not read is ignored: the track has colours, the cars have normals.
        XsdkVertexElement layout[4] = {};
        layout[0].usage = XSDK_USAGE_POSITION; layout[0].format = XSDK_VERTEX_FLOAT3; layout[0].offset_bytes = offsetof(Vertex, x);
        layout[1].usage = XSDK_USAGE_COLOR; layout[1].format = XSDK_VERTEX_UBYTE4N; layout[1].offset_bytes = offsetof(Vertex, colour);
        layout[2].usage = XSDK_USAGE_TEXCOORD; layout[2].format = XSDK_VERTEX_FLOAT2; layout[2].offset_bytes = offsetof(Vertex, u);
        layout[3].usage = XSDK_USAGE_TEXCOORD; layout[3].usage_index = 1; layout[3].format = XSDK_VERTEX_BYTE4N; layout[3].offset_bytes = offsetof(Vertex, normal);
        const uint32_t stride = sizeof(Vertex);
        for(int i = 0; i < VertexShaderCount; ++i)
        {
            NTSTATUS status = xsdk_shader_load(&sVertexShader[i], kVertex[i]->container, kVertex[i]->container_bytes);
            if(NT_SUCCESS(status))
                status = xsdk_shader_set_vertex_layout(&sVertexShader[i], layout, 4, &stride);
            if(!NT_SUCCESS(status))
            {
                xsdk_log_write("video: vertex shader %d, 0x%08X", i, static_cast<unsigned int>(status));
                return false;
            }
        }
        for(int i = 0; i < ShaderCount; ++i)
            if(!NT_SUCCESS(xsdk_shader_load(&sPixel[i], kPixel[i]->container, kPixel[i]->container_bytes)))
                return false;
        return true;
    }

    void sendState()
    {
        XsdkDepthStencil depth = {};
        depth.depth_test = sState.depthTest;
        depth.depth_write = sState.depthTest && sState.depthWrite;
        depth.depth_compare = sState.compare;// GX and Xenos number them alike
        XsdkDepthStencilState d;
        xsdk_gpu_depth_stencil_state(&d, &depth);
        xsdk_gpu_set_depth_stencil(&d);
        XsdkBlend blend = {};
        blend.color_source = sState.blend ? XSDK_BLEND_SRC_ALPHA : XSDK_BLEND_ONE;
        blend.color_dest = sState.blend ? XSDK_BLEND_ONE_MINUS_SRC_ALPHA : XSDK_BLEND_ZERO;
        blend.alpha_source = XSDK_BLEND_ONE;
        blend.write_mask = XSDK_WRITE_ALL;
        XsdkBlendState b;
        xsdk_gpu_blend_state(&b, &blend);
        xsdk_gpu_set_blend(&b);
        XsdkRaster raster = {};
        XsdkRasterState r;
        xsdk_gpu_raster_state(&r, &raster);
        xsdk_gpu_set_raster(&r);
        sStateChanged = false;
    }

    void sendViewport()
    {
        xsdk_gpu_set_viewport(sState.view[0], sState.view[1], sState.view[2], sState.view[3], 0.0f, 1.0f);
        memcpy(sView, sState.view, sizeof(sView));
        sViewportChanged = false;
    }

    // Everything that the vertex shaders take. The car's has more after what both have.
    void sendConstants(bool shaded)
    {
        f32 c[28][4];
        memset(c, 0, sizeof(c));
        Mtx44 all;
        for(int row = 0; row < 4; ++row)
            for(int col = 0; col < 4; ++col)
            {
                all[row][col] = col == 3 ? sState.projection[row][3] : 0.0f;
                for(int k = 0; k < 3; ++k)
                    all[row][col] += sState.projection[row][k] * sState.model[k][col];
            }
        for(int col = 0; col < 4; ++col)
        {
            // GX's depth runs from -w to 0, Xenos's from 0 to w.
            all[2][col] += all[3][col];
            // 2D is placed by pixels' corners, and a pixel's centre is at its number here.
            if(!sState.perspective)
            {
                all[0][col] -= all[3][col] / sWidth;
                all[1][col] += all[3][col] / sHeight;
            }
            for(int row = 0; row < 4; ++row)
                c[col][row] = sClip[row][col] = all[row][col];
        }
        if(sState.fog && sState.perspective && sState.fogStop > sState.fogStart)
        {
            c[4][0] = 1.0f / (sState.fogStop - sState.fogStart);
            c[4][1] = -sState.fogStart * c[4][0];
        }
        c[5][0] = sState.fogColour.r / 255.0f;
        c[5][1] = sState.fogColour.g / 255.0f;
        c[5][2] = sState.fogColour.b / 255.0f;
        int count = 6;
        if(sState.lit)
        {
            memcpy(c[6], sState.model, sizeof(Mtx));
            c[9][0] = sState.ambient.r / 255.0f;
            c[9][1] = sState.ambient.g / 255.0f;
            c[9][2] = sState.ambient.b / 255.0f;
            int lamp = 0;
            for(int i = 0; i < 8 && lamp < 6; ++i)
            {
                if(!(sState.lights & (1 << i)))
                    continue;
                const GXLightObj& light = sState.lamps[i];
                memcpy(c[10 + lamp], light.position, sizeof(light.position));
                c[16 + lamp][0] = light.colour.r / 255.0f;
                c[16 + lamp][1] = light.colour.g / 255.0f;
                c[16 + lamp][2] = light.colour.b / 255.0f;
                ++lamp;
            }
            for(; lamp < 6; ++lamp)
                c[10 + lamp][1] = 1.0e6f;// dark, but somewhere, so that its direction can be worked out
            count = 22;
        }
        if(shaded)
        {
            for(int row = 0; row < 3; ++row)
                for(int col = 0; col < 4; ++col)
                {
                    c[count + row][col] = col == 3 ? sSun.light[row][3] : 0.0f;
                    for(int k = 0; k < 3; ++k)
                        c[count + row][col] += sSun.light[row][k] * sState.model[k][col];
                }
            memcpy(c[count + 3], sSun.fine, sizeof(sSun.fine));
            count += 4;
        }
        xsdk_gpu_set_vertex_constants(GAME_VERT_PUSH, &c[0][0], count);// every vertex shader's start at the same place
        sMatrixChanged = false;
    }

    void setShaders(VertexShader vertex, Shader pixel)
    {
        xsdk_gpu_set_shaders(&sVertexShader[vertex], &sPixel[pixel]);
        xsdk_built_shader_set_literals(kVertex[vertex]);
        xsdk_built_shader_set_literals(kPixel[pixel]);
    }

    int shaderFor(bool shaded, Shader& pixel, VertexShader& vertex)
    {
        const bool texture = sState.usesTexture && sState.texture;
        pixel = !texture ? Plain : sState.colourFrom == GX_CC_ZERO ? Mask : shaded ? sState.twice ? ShadeTwice : ShadePicture : sState.twice ? Twice : Picture;
        vertex = shaded ? sState.lit ? ShadeCar : ShadeGame : sState.lit ? Car : Game;
        return pixel * VertexShaderCount + vertex;
    }

    bool looksForShadows() { return sState.shaded && sState.usesTexture && sState.texture && sState.colourFrom != GX_CC_ZERO; }

    void useShader(bool shaded)
    {
        Shader pixel;
        VertexShader vertex;
        const int shader = shaderFor(shaded, pixel, vertex);
        if(shader != sShaderNow)
        {
            setShaders(vertex, pixel);
            if(shaded)
                xsdk_gpu_set_texture(SHADE_PICTURE_FRAG_SAMPLER_0_1, &sSun.texture, &sSun.state);
            sShaderNow = shader;
            sMatrixChanged = true;
        }
        if(sMatrixChanged)
            sendConstants(shaded);
    }

    // Whether what comes now is drawn unlike what came last.
    bool changed()
    {
        Shader pixel;
        VertexShader vertex;
        return !sDrawing || sStateChanged || sViewportChanged || sMatrixChanged || (sState.usesTexture && sState.texture && sTextureChanged) ||
            shaderFor(looksForShadows(), pixel, vertex) != sShaderNow;
    }

    bool prepare(bool shaded)
    {
        flushPending();
        startFrame();
        if(!sDrawing)
            return false;
        if(sStateChanged)
            sendState();
        if(sViewportChanged)
            sendViewport();
        useShader(shaded);
        if(sState.usesTexture && sState.texture && sTextureChanged)
        {
            xsdk_gpu_set_texture(PICTURE_FRAG_SAMPLER_0_0, &sState.texture->texture, &sState.texture->state);
            sTextureChanged = false;
        }
        return true;
    }

    void emptyBox(Box& box)
    {
        for(int i = 0; i < 3; ++i)
        {
            box.low[i] = FLT_MAX;
            box.high[i] = -FLT_MAX;
        }
    }
    void grow(Box& box, const f32* low, const f32* high)
    {
        for(int i = 0; i < 3; ++i)
        {
            box.low[i] = std::min(box.low[i], low[i]);
            box.high[i] = std::max(box.high[i], high[i]);
        }
    }
    void grow(Box& box, const Vertex& v) { grow(box, &v.x, &v.x); }

    // The rows of the picture that a box can reach, and how near it comes to the camera; false if it is off the screen.
    bool onScreen(const Box& box, u32& top, u32& bottom, f32& nearest)
    {
        const f32 kLeast = 0.01f;
        f32 high = -FLT_MAX, low = FLT_MAX;
        u32 out = 0x3F;
        bool behind = false;
        nearest = FLT_MAX;
        for(int i = 0; i < 8; ++i)
        {
            const f32 x = i & 1 ? box.high[0] : box.low[0], y = i & 2 ? box.high[1] : box.low[1], z = i & 4 ? box.high[2] : box.low[2];
            f32 p[4];
            for(int row = 0; row < 4; ++row)
                p[row] = sClip[row][0] * x + sClip[row][1] * y + sClip[row][2] * z + sClip[row][3];
            // A little room at the edges, as samples lie beside a pixel's centre.
            const f32 w = p[3], room = fabsf(w) * 0.01f;
            out &= (p[0] < -w - room ? 1 : 0) | (p[0] > w + room ? 2 : 0) | (p[1] < -w - room ? 4 : 0) | (p[1] > w + room ? 8 : 0) |
                (p[2] < -room ? 16 : 0) | (p[2] > w + room ? 32 : 0);
            nearest = std::min(nearest, w);
            if(w > kLeast)
            {
                high = std::max(high, p[1] / w);
                low = std::min(low, p[1] / w);
            }
            else
                behind = true;
        }
        if(out)
            return false;
        top = 0;
        bottom = sHeight;
        if(!behind)
        {
            const f32 first = sView[1] + sView[3] * (0.5f - 0.5f * high) - 3.0f, last = sView[1] + sView[3] * (0.5f - 0.5f * low) + 3.0f;
            if(first >= sHeight || last <= 0.0f)
                return false;
            // Only what is certain; a number that is none leaves the whole picture.
            if(first > 0.0f)
                top = static_cast<u32>(first);
            if(last < sHeight)
                bottom = static_cast<u32>(last) + 1u;
            if(bottom <= top)
            {
                top = 0;
                bottom = sHeight;
            }
        }
        return true;
    }

    // A run of vertices, if it is not the one that the last draw had.
    void setStream(u32 address, u32 bytes)
    {
        if(address == sStream && bytes == sStreamBytes)
            return;
        xsdk_gpu_set_vertices(0, address, bytes);
        sStream = address;
        sStreamBytes = bytes;
    }

    void limitRows(u32 top, u32 bottom)
    {
        if(sBands < 2 || (top == sTop && bottom == sBottom))
            return;
        xsdk_gpu_set_draw_rows(top, bottom);
        sTop = top;
        sBottom = bottom;
    }

    // A box, given what takes it there.
    void moveBox(const f32 m[3][4], const Box& from, Box& to)
    {
        for(int row = 0; row < 3; ++row)
        {
            f32 middle = m[row][3], reach = 0.0f;
            for(int k = 0; k < 3; ++k)
            {
                middle += m[row][k] * (from.low[k] + from.high[k]) * 0.5f;
                reach += fabsf(m[row][k]) * (from.high[k] - from.low[k]) * 0.5f;
            }
            to.low[row] = middle - reach;
            to.high[row] = middle + reach;
        }
    }

    // Whether any car's shadow can fall into this box. The numbers are those of shade_picture.frag, with some room.
    bool inShadow(const Box& box, f32 nearest, const f32 toSun[3][4])
    {
        if(nearest > 141.0f)// a shadow has faded away 140 units from the camera
            return false;
        Box there;
        moveBox(toSun, box, there);
        f32 low = FLT_MAX, high = -FLT_MAX;
        for(size_t i = 0; i < sSun.casters.size(); ++i)
        {
            const Box& car = sSun.casters[i].box;
            const f32 kRoom = 0.01f;// the shadow's soft edge
            if(there.low[0] > car.high[0] + kRoom || there.high[0] < car.low[0] - kRoom || there.low[1] > car.high[1] + kRoom || there.high[1] < car.low[1] - kRoom)
                continue;
            low = std::min(low, car.low[2]);
            high = std::max(high, car.high[2]);
        }
        // It ends 50 of 200 units below the car, and does not fall on what is nearer to the sun.
        return low <= high && there.high[2] > low - 0.02f && there.low[2] < high + 0.26f;
    }

    void drawVertices(u32 address, u32 count)
    {
        for(u32 first = 0; first < count; first += kMaxVertices)
        {
            const u32 n = std::min(count - first, kMaxVertices);
            setStream(address + first * sizeof(Vertex), n * sizeof(Vertex));
            xsdk_gpu_draw(XSDK_PRIMITIVE_TRIANGLE_LIST, n);
            ++sLoad.draws;
        }
        sLoad.triangles += count / 3u;
    }

    void flushPending()
    {
        const u32 count = sPending.count;
        sPending.count = 0;
        u32 top, bottom;
        f32 nearest;
        if(!count || !sDrawing || !onScreen(sPending.box, top, bottom, nearest))
            return;
        limitRows(top, bottom);
        drawVertices(xsdk_gpu_address(sFrame->memory) + sPending.at, count);
    }

    // Pieces that follow each other in memory go in one draw, if they are for the same bands.
    struct Run
    {
        const List* list;
        u32 vertices, vertexBytes, first, count, top, bottom;

        void draw()
        {
            if(!count)
                return;
            limitRows(top, bottom);
            setStream(vertices, vertexBytes);
            xsdk_gpu_draw_indexed(XSDK_PRIMITIVE_TRIANGLE_LIST, list->indices + first * 2u, count, false);
            ++sLoad.draws;
            sLoad.triangles += count / 3u;
            count = 0;
        }
        void add(const Piece& piece, u32 t, u32 b)
        {
            // Within a band is close enough: 32 rows are the least that one can have.
            if(count && (piece.vertices != vertices || piece.first != first + count || count + piece.count > 65535u || t / 32u != top / 32u || b / 32u != bottom / 32u))
                draw();
            if(!count)
            {
                vertices = piece.vertices;
                vertexBytes = piece.vertexBytes;
                first = piece.first;
                top = t;
                bottom = b;
            }
            count += piece.count;
            top = std::min(top, t);
            bottom = std::max(bottom, b);
        }
    };

    void drawList(const List& list)
    {
        const bool looks = looksForShadows();
        if(!prepare(looks && sState.lit))
            return;
        f32 toSun[3][4];
        if(looks)
            for(int row = 0; row < 3; ++row)
                for(int col = 0; col < 4; ++col)
                {
                    toSun[row][col] = col == 3 ? sSun.light[row][3] : 0.0f;
                    for(int k = 0; k < 3; ++k)
                        toSun[row][col] += sSun.light[row][k] * sState.model[k][col];
                }
        u32 top, bottom;
        f32 nearest;
        sLoad.all += list.count / 3u;
        if(!onScreen(list.box, top, bottom, nearest))
            return;
        // First what no shadow falls on, then the rest.
        const bool any = looks && inShadow(list.box, nearest, toSun);
        for(int shaded = 0; shaded < (any ? 2 : 1); ++shaded)
        {
            Run run = {};
            run.list = &list;
            for(u32 i = 0; i < list.pieceCount; ++i)
            {
                const Piece& piece = list.pieces[i];
                if(!onScreen(piece.box, top, bottom, nearest) || (any && inShadow(piece.box, nearest, toSun)) != (shaded != 0))
                    continue;
                useShader(shaded != 0);
                if(shaded)
                    sLoad.shaded += piece.count / 3u;
                run.add(piece, top, bottom);
            }
            run.draw();
        }
    }

    // Cuts the triangles into pieces that lie together. order holds the number of each triangle, and stays in order within a piece.
    struct Cutter
    {
        const std::vector<Vertex>& in;
        std::vector<u32>& order;
        std::vector<u32>& ends;

        void cut(u32 first, u32 last)
        {
            Box box;
            emptyBox(box);
            for(u32 i = first; i < last; ++i)
                for(u32 k = 0; k < 3; ++k)
                    grow(box, in[order[i] * 3u + k]);
            int axis = 0;
            for(int i = 1; i < 3; ++i)
                if(box.high[i] - box.low[i] > box.high[axis] - box.low[axis])
                    axis = i;
            const u32 half = first + (last - first) / 2u;
            if(last - first > kPieceTriangles && box.high[axis] - box.low[axis] > kPieceSide)
            {
                const std::vector<Vertex>& from = in;
                const auto middle = [&from, axis](u32 t) { return (&from[t * 3u].x)[axis] + (&from[t * 3u + 1u].x)[axis] + (&from[t * 3u + 2u].x)[axis]; };
                std::nth_element(order.begin() + first, order.begin() + half, order.begin() + last, [&middle](u32 a, u32 b)
                {
                    const f32 x = middle(a), y = middle(b);
                    return x != y ? x < y : a < b;
                });
                cut(first, half);
                cut(half, last);
                return;
            }
            std::sort(order.begin() + first, order.begin() + last);
            ends.push_back(last);
        }
    };

    struct SameVertex { bool operator()(const Vertex& a, const Vertex& b) const { return !memcmp(&a, &b, sizeof(Vertex)); } };
    struct HashVertex
    {
        size_t operator()(const Vertex& v) const
        {
            const u32* const w = reinterpret_cast<const u32*>(&v);
            u32 h = 2166136261u;
            for(u32 i = 0; i < sizeof(Vertex) / 4u; ++i)
                h = (h ^ w[i]) * 16777619u ^ (h >> 15);
            return h;
        }
    };

    bool buildList(List& list, const std::vector<Vertex>& in, bool keepOrder)
    {
        const u32 triangles = static_cast<u32>(in.size() / 3u);
        std::vector<u32> order(triangles), ends;
        for(u32 i = 0; i < triangles; ++i)
            order[i] = i;
        if(keepOrder)
            for(u32 i = 0; i < triangles; i += kPieceTriangles)
                ends.push_back(std::min(i + kPieceTriangles, triangles));
        else
        {
            Cutter cutter = {in, order, ends};
            cutter.cut(0, triangles);
        }
        // Corners that are the same in all are kept once. A run of vertices ends where the next piece might not fit.
        std::vector<Vertex> out;
        std::vector<u16> indices;
        std::vector<Piece> pieces;
        std::vector<u32> starts;// the first vertex of each piece's run
        std::unordered_map<Vertex, u16, HashVertex, SameVertex> known;
        out.reserve(in.size() / 2u);
        indices.reserve(in.size() + 1u);
        u32 start = 0, first = 0;
        emptyBox(list.box);
        for(size_t p = 0; p < ends.size(); ++p)
            for(u32 from = first; from < ends[p]; first = from)
            {
                // A piece that can't be cut, of many triangles in one place, is told apart by number.
                const u32 to = std::min(ends[p], from + kMaxVertices / 3u);
                if(out.size() - start + (to - from) * 3u > kMaxVertices)
                {
                    start = static_cast<u32>(out.size());
                    known.clear();
                }
                Piece piece = {};
                emptyBox(piece.box);
                piece.first = static_cast<u32>(indices.size());
                piece.count = (to - from) * 3u;
                for(; from < to; ++from)
                    for(u32 k = 0; k < 3; ++k)
                    {
                        const Vertex& v = in[order[from] * 3u + k];
                        const std::pair<std::unordered_map<Vertex, u16, HashVertex, SameVertex>::iterator, bool> at =
                            known.insert(std::make_pair(v, static_cast<u16>(out.size() - start)));
                        if(at.second)
                            out.push_back(v);
                        indices.push_back(at.first->second);
                        grow(piece.box, v);
                    }
                grow(list.box, piece.box.low, piece.box.high);
                pieces.push_back(piece);
                starts.push_back(start);
            }
        if(indices.size() & 1u)
            indices.push_back(0);
        const u32 vertexBytes = static_cast<u32>(out.size() * sizeof(Vertex)), indexAt = (vertexBytes + 127u) & ~127u, bytes = indexAt + static_cast<u32>(indices.size()) * 2u;
        list.memory = xsdk_gpu_alloc(bytes);
        list.pieces = static_cast<Piece*>(malloc(pieces.size() * sizeof(Piece)));
        if(!list.memory || !list.pieces)
        {
            if(list.memory)
                xsdk_gpu_free(list.memory);
            free(list.pieces);
            return false;
        }
        memcpy(const_cast<u32*>(list.memory), &out[0], vertexBytes);
        for(size_t i = 0; i < indices.size(); i += 2u)
            list.memory[(indexAt + i * 2u) / 4u] = static_cast<u32>(indices[i]) << 16 | indices[i + 1u];
        const u32 address = xsdk_gpu_address(list.memory);
        list.indices = address + indexAt;
        list.count = static_cast<u32>(in.size());
        list.pieceCount = static_cast<u32>(pieces.size());
        for(size_t i = 0; i < pieces.size(); ++i)
        {
            size_t next = i;
            while(next < pieces.size() && starts[next] == starts[i])
                ++next;
            const u32 end = next < pieces.size() ? starts[next] : static_cast<u32>(out.size());
            pieces[i].vertices = address + starts[i] * sizeof(Vertex);
            pieces[i].vertexBytes = (end - starts[i]) * sizeof(Vertex);
            list.pieces[i] = pieces[i];
        }
        xsdk_gpu_invalidate(address, bytes);
        sLoad.listVertices += out.size();
        return true;
    }

    // A caster into one part of the picture: its square's left edge and side, and the scale and offset onto it.
    void drawCaster(const Caster& caster, u32 left, u32 side, f32 scale, f32 x, f32 y)
    {
        const List* const list = static_cast<const List*>(caster.list);
        f32 c[4][4] = {};
        for(int col = 0; col < 4; ++col)
        {
            const f32 one = col == 3 ? 1.0f : 0.0f;
            const f32 across = (caster.light[0][col] * scale + one * x) * side + one * left;
            const f32 down = (caster.light[1][col] * scale + one * y) * side;
            // A pixel's centre is at its number.
            c[0][col] = (across - one * 0.5f) * 2.0f / kSunWidth - one;
            c[1][col] = one - (down - one * 0.5f) * 2.0f / kSunHeight;
            c[2][col] = caster.light[2][col];
        }
        xsdk_gpu_set_vertex_constants(SUN_VERT_PUSH, &c[0][0], 4);
        for(u32 i = 0; i < list->pieceCount; ++i)
        {
            const Piece& piece = list->pieces[i];
            setStream(piece.vertices, piece.vertexBytes);
            xsdk_gpu_draw_indexed(XSDK_PRIMITIVE_TRIANGLE_LIST, list->indices + piece.first * 2u, piece.count, false);
        }
    }

    // Before the frame itself, as it draws in the same memory.
    void drawSun()
    {
        sSun.drawn = false;
        if(!sSun.pending)
            return;
        sSun.pending = false;
        XsdkTiling tiling = {};
        tiling.width = kSunWidth;
        tiling.height = kSunHeight;
        tiling.samples = 1;
        tiling.targets[0].format = XSDK_TARGET_8_8_8_8;
        tiling.count = 1;
        tiling.depth = true;
        NTSTATUS status = xsdk_gpu_begin_tiles(&tiling, &sSun.commands[sNumber % kFrames]);
        if(NT_SUCCESS(status))
        {
            XsdkDepthStencil depth = {};
            depth.depth_test = depth.depth_write = true;
            depth.depth_compare = XSDK_COMPARE_LESS;
            XsdkDepthStencilState d;
            xsdk_gpu_depth_stencil_state(&d, &depth);
            xsdk_gpu_set_depth_stencil(&d);
            XsdkBlend blend = {};
            blend.color_source = blend.alpha_source = XSDK_BLEND_ONE;
            blend.write_mask = XSDK_WRITE_ALL;
            XsdkBlendState b;
            xsdk_gpu_blend_state(&b, &blend);
            xsdk_gpu_set_blend(&b);
            XsdkRaster raster = {};
            XsdkRasterState r;
            xsdk_gpu_raster_state(&r, &raster);
            xsdk_gpu_set_raster(&r);
            setShaders(FromSun, Sun);
            sStream = 0;
            // An empty edge, as what lies outside takes its colour from there.
            xsdk_gpu_set_scissor(4, 4, kWide - 8, kWide - 8);
            for(size_t i = 0; i < sSun.casters.size(); ++i)
                drawCaster(sSun.casters[i], 0, kWide, 1.0f, 0.0f, 0.0f);
            xsdk_gpu_set_scissor(kWide + 4, 4, kFine - 8, kFine - 8);
            for(size_t i = 0; i < sSun.casters.size(); ++i)
            {
                const f32 x = sSun.casters[i].light[0][3] * sSun.fine[0] + sSun.fine[1], y = sSun.casters[i].light[1][3] * sSun.fine[0] + sSun.fine[2];
                if(x > -1.0f && x < 2.0f && y > -1.0f && y < 2.0f)
                    drawCaster(sSun.casters[i], kWide, kFine, sSun.fine[0], sSun.fine[1], sSun.fine[2]);
            }
            XsdkTileResolve copy = {};
            copy.texture = &sSun.texture;
            status = xsdk_gpu_end_tiles(&copy, 1);
        }
        if(NT_SUCCESS(status))
            sSun.drawn = true;
        else
            xsdk_log_write("video: no shadows, 0x%08X", static_cast<unsigned int>(status));
    }

    // Quads, fans and strips become triangles.
    void addTriangles(std::vector<Vertex>& out)
    {
        const std::vector<Vertex>& in = sVertices;
        switch(sPrimitive)
        {
        case GX_TRIANGLES:
            out.insert(out.end(), in.begin(), in.end() - in.size() % 3);
            break;
        case GX_QUADS:
            for(size_t i = 0; i + 3 < in.size(); i += 4)
            {
                const Vertex six[6] = {in[i], in[i + 1], in[i + 2], in[i], in[i + 2], in[i + 3]};
                out.insert(out.end(), six, six + 6);
            }
            break;
        case GX_TRIANGLEFAN:
            for(size_t i = 1; i + 1 < in.size(); ++i)
            {
                const Vertex three[3] = {in[0], in[i], in[i + 1]};
                out.insert(out.end(), three, three + 3);
            }
            break;
        case GX_TRIANGLESTRIP:
            for(size_t i = 0; i + 2 < in.size(); ++i)
                out.insert(out.end(), in.begin() + i, in.begin() + i + 3);
            break;
        }
    }
}

namespace XenosVideo
{
    int width() { return static_cast<int>(sWidth); }
    int height() { return static_cast<int>(sHeight); }
    int antialiasing() { return sAntialiasing; }
    void setAntialiasing(int level) { sAntialiasing = level < 0 ? 0 : level > 2 ? 2 : level; }

    bool realShadows() { return sSun.on && sSun.there; }
    void setRealShadows(bool on) { sSun.on = on; }

    void keepOrder(bool keep) { sKeepOrder = keep; }

    Load load()
    {
        const Load all = sLoad;
        sLoad = Load();
        return all;
    }

    void startShadows(const f32 light[3][4], const f32 fine[3])
    {
        sSun.casters.clear();
        sSun.pending = sOpen && !sDrawing && sSun.there;
        memcpy(sSun.light, light, sizeof(sSun.light));
        memcpy(sSun.fine, fine, 3 * sizeof(f32));
    }

    void castShadow(const void* data, const f32 light[3][4])
    {
        const List* const list = static_cast<const List*>(data);
        if(!sSun.pending || !list || list->magic != kListMagic)
            return;
        Caster caster;
        caster.list = list;
        memcpy(caster.light, light, sizeof(caster.light));
        moveBox(light, list->box, caster.box);
        sSun.casters.push_back(caster);
    }

    void shade()
    {
        startFrame();
        if(sSun.drawn)
            sState.shaded = true;
    }

    bool open()
    {
        if(sOpen)
            return true;
        NTSTATUS status = xsdk_splash_show(1500);// xsdk's logo, as its makers ask
        if(!NT_SUCCESS(status))
            xsdk_log_write("video: no logo, 0x%08X", static_cast<unsigned int>(status));
        status = xsdk_gpu_open();
        if(NT_SUCCESS(status))
        {
            // The same program under a name with 1080 in it draws the larger picture.
            const char* const name = xsdk_log_path();
            status = xsdk_present_open(name && strstr(name, "1080") ? XSDK_DISPLAY_1080P : XSDK_DISPLAY_720P, 3, 1, &sWidth, &sHeight);
        }
        if(!NT_SUCCESS(status))
        {
            xsdk_log_write("video: could not open the display, 0x%08X", static_cast<unsigned int>(status));
            return false;
        }
        for(int i = 0; i < kFrames; ++i)
        {
            sFrames[i].memory = xsdk_gpu_alloc(kFrameBytes);
            if(!sFrames[i].memory || !NT_SUCCESS(xsdk_gpu_command_buffer_create(&sCommands[i], kCommandWords)))
            {
                xsdk_log_write("video: no memory for frame %d", i);
                return false;
            }
        }
        sClocks = xsdk_gpu_alloc(kFrames * 2 * XSDK_GPU_CLOCK_WORDS * 4u);
        if(!sClocks)
            return false;
        if(!loadShaders())
        {
            xsdk_log_write("video: the shaders did not load");
            return false;
        }
        // The console blends neighbouring texels wrongly in 10 bit formats (xsdk, docs/HARDWARE.md), which Xenia does not show.
        sSun.there = NT_SUCCESS(xsdk_texture_create(&sSun.texture, XSDK_FORMAT_R8G8B8A8, kSunWidth, kSunHeight, 1, true));
        for(int i = 0; i < kFrames && sSun.there; ++i)
            sSun.there = NT_SUCCESS(xsdk_gpu_command_buffer_create(&sSun.commands[i], 64u * 1024));
        XsdkSampler sampler = {};
        sampler.mag_filter = sampler.min_filter = XSDK_FILTER_LINEAR;
        sampler.address_u = sampler.address_v = XSDK_ADDRESS_CLAMP;
        xsdk_texture_sampler_state(&sSun.state, &sampler);
        sSun.on = true;
        if(!sSun.there)
            xsdk_log_write("video: no memory for shadows");
        guMtxIdentity(sState.model);
        sState.compare = GX_LEQUAL;
        sState.depthTest = sState.depthWrite = true;
        sState.view[2] = static_cast<f32>(sWidth);
        sState.view[3] = static_cast<f32>(sHeight);
        xsdk_log_write("video: %ux%u", static_cast<unsigned int>(sWidth), static_cast<unsigned int>(sHeight));
        sOpen = true;
        atexit(closeVideo);
        return true;
    }

    void show(u8 r, u8 g, u8 b)
    {
        sClear[0] = r / 255.0f;
        sClear[1] = g / 255.0f;
        sClear[2] = b / 255.0f;
        startFrame();
        endFrame();
    }

    u64 waited()
    {
        const u64 all = sWaited;
        sWaited = 0;
        return all;
    }

    u32 retraces()
    {
        XsdkPresentStats stats;
        xsdk_present_stats(&stats);
        return stats.vblanks;
    }
}

extern "C" {

/////////////////////////////////////////////////////////////////////////////
// Drawing

void GX_Begin(u8 primitive, u8, u16 count)
{
    sPrimitive = primitive;
    sVertices.clear();
    sVertices.reserve(count);
    sNext = Vertex();
}

void GX_Position3f32(f32 x, f32 y, f32 z)
{
    // A position starts a vertex; what belongs to it comes after.
    sNext.x = x; sNext.y = y; sNext.z = z;
    sVertices.push_back(sNext);
}
void GX_Color1u32(u32 rgba) { if(!sVertices.empty()) sVertices.back().colour = rgba; }
void GX_Normal3s8(s8 x, s8 y, s8 z)
{
    if(!sVertices.empty())
        sVertices.back().normal = static_cast<u8>(x) | static_cast<u32>(static_cast<u8>(y)) << 8 | static_cast<u32>(static_cast<u8>(z)) << 16;
}
void GX_TexCoord2f32(f32 u, f32 v) { if(!sVertices.empty()) { sVertices.back().u = u; sVertices.back().v = v; } }

void GX_End(void)
{
    if(sList)
    {
        addTriangles(sListVertices);
        return;
    }
    static std::vector<Vertex> out;
    out.clear();
    addTriangles(out);
    if(out.empty())
        return;
    const u32 bytes = static_cast<u32>(out.size() * sizeof(Vertex));
    const bool goesOn = sPending.count && !changed();
    if(!goesOn && !prepare(looksForShadows()))
        return;
    const u32 at = goesOn ? sFrame->used : (sFrame->used + 127u) & ~127u;
    if(at + bytes > kFrameBytes)
        return;
    memcpy(const_cast<u32*>(sFrame->memory) + at / 4u, &out[0], bytes);
    sFrame->used = at + bytes;
    if(!goesOn)
    {
        sPending.at = at;
        emptyBox(sPending.box);
    }
    for(size_t i = 0; i < out.size(); ++i)
        grow(sPending.box, out[i]);
    sPending.count += static_cast<u32>(out.size());
}

void GX_BeginDispList(void* list, u32)
{
    sList = list;
    sListVertices.clear();
}

u32 GX_EndDispList(void)
{
    List* const list = static_cast<List*>(sList);
    sList = NULL;
    const u32 bytes = static_cast<u32>(sListVertices.size() * sizeof(Vertex));
    if(!bytes || !buildList(*list, sListVertices, sKeepOrder))
        return 0;
    list->magic = kListMagic;
    std::vector<Vertex>().swap(sListVertices);
    return bytes;
}

void GX_CallDispList(const void* data, u32)
{
    const List* const list = static_cast<const List*>(data);
    if(list && list->magic == kListMagic)
        drawList(*list);
}

void GX_FreeDispList(void* data)
{
    List* const list = static_cast<List*>(data);
    if(list && list->magic == kListMagic)
    {
        Dead dead = {};
        dead.memory = list->memory;
        free(list->pieces);
        dead.frame = sNumber;
        sDead.push_back(dead);
        list->magic = 0;
    }
    free(data);
}

/////////////////////////////////////////////////////////////////////////////
// State

void GX_ClearVtxDesc(void)
{
    // Every kind of drawing starts with this, and only the cars set their own light after it.
    if(sState.lit || sState.shaded)
        sMatrixChanged = true;
    sState.lit = sState.shaded = false;
}

void GX_LoadProjectionMtx(const Mtx44 m, u8 type)
{
    if(sState.perspective == (type == GX_PERSPECTIVE) && !memcmp(sState.projection, m, sizeof(Mtx44)))
        return;
    memcpy(sState.projection, m, sizeof(Mtx44));
    sState.perspective = type == GX_PERSPECTIVE;
    sMatrixChanged = true;
}

void GX_LoadPosMtxImm(const Mtx m, u32)
{
    if(!memcmp(sState.model, m, sizeof(Mtx)))
        return;
    memcpy(sState.model, m, sizeof(Mtx));
    sMatrixChanged = true;
}

void GX_SetViewport(f32 x, f32 y, f32 w, f32 h, f32, f32)
{
    const f32 view[4] = {x, y, w, h};
    if(!memcmp(sState.view, view, sizeof(view)))
        return;
    memcpy(sState.view, view, sizeof(view));
    sViewportChanged = true;
}

void GX_SetZMode(u8 on, u8 compare, u8 write)
{
    if(sState.depthTest == (on != 0) && sState.depthWrite == (write != 0) && sState.compare == compare)
        return;
    sState.depthTest = on != 0;
    sState.depthWrite = write != 0;
    sState.compare = compare;
    sStateChanged = true;
}

void GX_SetBlendMode(u8 type, u8, u8, u8)
{
    if(sState.blend == (type == GX_BM_BLEND))
        return;
    sState.blend = type == GX_BM_BLEND;// always by the source's alpha in this game
    sStateChanged = true;
}

void GX_SetFog(u8 type, f32 start, f32 stop, f32, f32, GXColor colour)
{
    sState.fog = type != GX_FOG_NONE;
    sState.fogStart = start;
    sState.fogStop = stop;
    sState.fogColour = colour;
    sMatrixChanged = true;
}

void GX_SetTevOp(u8, u8 mode)
{
    sState.usesTexture = mode != GX_PASSCLR;
    sState.colourFrom = GX_CC_TEXC;
    sState.twice = false;
}

void GX_SetTevColorIn(u8, u8, u8 b, u8, u8)
{
    sState.usesTexture = true;
    sState.colourFrom = b;// the texture, or nothing: then only the vertices' colour counts
}

void GX_SetTevColorOp(u8, u8, u8, u8 scale, u8, u8) { sState.twice = scale == GX_CS_SCALE_2; }

void GX_SetChanCtrl(s32 channel, u8 on, u8, u8, u8 lights, u8, u8)
{
    if(channel == GX_ALPHA0)
        return;
    sState.lit = on != 0;
    sState.lights = lights;
    sMatrixChanged = true;
}

void GX_SetChanAmbColor(s32, GXColor colour) { sState.ambient = colour; sMatrixChanged = true; }

void GX_InitLightPos(GXLightObj* light, f32 x, f32 y, f32 z) { light->position[0] = x; light->position[1] = y; light->position[2] = z; }
void GX_InitLightColor(GXLightObj* light, GXColor colour) { light->colour = colour; }
void GX_LoadLightObj(const GXLightObj* light, u8 id)
{
    for(int i = 0; i < 8; ++i)
        if(id == (1 << i))
            sState.lamps[i] = *light;
    sMatrixChanged = true;
}

/////////////////////////////////////////////////////////////////////////////
// Textures

void GX_InitTexObj(GXTexObj* object, const void* texels, u16 w, u16 h, u8 format, u8 wrapS, u8 wrapT, u8 mipmaps)
{
    GX_FreeTexObj(object);
    u32 levels = 1;
    if(mipmaps)
        for(u32 side = std::max(w, h); side > 1u; side >>= 1)
            ++levels;
    Texture* const made = new Texture();
    const u32 kind = format == GX_TF_I8 ? XSDK_FORMAT_R8 : format == GX_TF_RGBA8 ? XSDK_FORMAT_A8R8G8B8 : XSDK_FORMAT_R5G6B5;
    const u32 bytes = format == GX_TF_I8 ? 1u : format == GX_TF_RGBA8 ? 4u : 2u;
    if(!NT_SUCCESS(xsdk_texture_create(&made->texture, kind, w, h, levels, true)))
    {
        xsdk_log_write("video: no texture of %ux%u", w, h);
        delete made;
        return;
    }
    const u8* from = static_cast<const u8*>(texels);
    std::vector<u8> rows;
    u32 lw = w, lh = h;
    const u32 blockW = format == GX_TF_I8 ? 8u : 4u;
    for(u32 level = 0; level < levels; ++level)
    {
        // Whole words a row, which upload faster.
        const u32 pitch = (lw * bytes + 3u) & ~3u;
        rows.assign(static_cast<size_t>(pitch) * lh, 0);
        for(u32 by = 0; by < lh; by += 4u)
            for(u32 bx = 0; bx < lw; bx += blockW)
            {
                for(u32 y = 0; y < 4u; ++y)
                    for(u32 x = 0; x < blockW; ++x)
                    {
                        if(by + y >= lh || bx + x >= lw)
                            continue;
                        u8* const out = &rows[(by + y) * pitch + (bx + x) * bytes];
                        const u32 i = y * blockW + x;
                        if(bytes == 1u)
                            out[0] = from[i];
                        else if(bytes == 2u)
                        {
                            out[0] = from[i * 2u];
                            out[1] = from[i * 2u + 1u];
                        }
                        else
                        {
                            out[0] = from[i * 2u];
                            out[1] = from[i * 2u + 1u];
                            out[2] = from[32u + i * 2u];
                            out[3] = from[33u + i * 2u];
                        }
                    }
                from += bytes == 4u ? 64u : 32u;
            }
        xsdk_texture_upload(&made->texture, level, &rows[0], pitch);
        lw = lw > 1u ? lw / 2u : 1u;
        lh = lh > 1u ? lh / 2u : 1u;
    }
    xsdk_gpu_invalidate(made->texture.address, made->texture.size_bytes);
    XsdkSampler& sampler = made->sampler;
    sampler.mag_filter = sampler.min_filter = XSDK_FILTER_LINEAR;
    sampler.mip_filter = levels > 1u ? XSDK_FILTER_LINEAR : XSDK_FILTER_POINT;
    sampler.address_u = wrapS == GX_REPEAT ? XSDK_ADDRESS_WRAP : XSDK_ADDRESS_CLAMP;
    sampler.address_v = wrapT == GX_REPEAT ? XSDK_ADDRESS_WRAP : XSDK_ADDRESS_CLAMP;
    // The road is seen at a flat angle. The Wii could not afford this.
    sampler.max_anisotropy = levels > 1u ? 8 : 0;
    xsdk_texture_sampler_state(&made->state, &sampler);
    object->xenos = made;
}

void GX_InitTexObjLOD(GXTexObj* object, u8 smaller, u8 larger, f32, f32, f32, u8, u8, u8)
{
    Texture* const texture = static_cast<Texture*>(object->xenos);
    if(!texture)
        return;
    texture->sampler.min_filter = smaller == GX_NEAR ? XSDK_FILTER_POINT : XSDK_FILTER_LINEAR;
    texture->sampler.mag_filter = larger == GX_NEAR ? XSDK_FILTER_POINT : XSDK_FILTER_LINEAR;
    xsdk_texture_sampler_state(&texture->state, &texture->sampler);
}

void GX_LoadTexObj(const GXTexObj* object, u8)
{
    const Texture* const texture = object ? static_cast<const Texture*>(object->xenos) : NULL;
    if(texture != sState.texture)
        sTextureChanged = true;
    sState.texture = texture;
}

void GX_FreeTexObj(GXTexObj* object)
{
    Texture* const texture = static_cast<Texture*>(object->xenos);
    if(!texture)
        return;
    Dead dead = {};
    dead.isTexture = true;
    dead.texture = texture->texture;
    dead.frame = sNumber;
    sDead.push_back(dead);
    if(sState.texture == texture)
        sState.texture = NULL;
    delete texture;
    object->xenos = NULL;
}

void VIDEO_WaitVSync(void)
{
    const u32 now = sOpen ? XenosVideo::retraces() : 0;
    for(int ms = 0; ms < 20 && (!sOpen || XenosVideo::retraces() == now); ++ms)
        xsdk_thread_sleep(1);
}

u64 gettime(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<u64>(t.tv_sec) * 1000000u + t.tv_nsec / 1000;
}

/////////////////////////////////////////////////////////////////////////////
// Matrices, as libogc's

void guMtxIdentity(Mtx m) { guMtxScale(m, 1.0f, 1.0f, 1.0f); }

void guMtxScale(Mtx m, f32 x, f32 y, f32 z)
{
    memset(m, 0, sizeof(Mtx));
    m[0][0] = x; m[1][1] = y; m[2][2] = z;
}

void guMtxConcat(const Mtx a, const Mtx b, Mtx out)
{
    Mtx r;
    for(int row = 0; row < 3; ++row)
        for(int col = 0; col < 4; ++col)
            r[row][col] = a[row][0] * b[0][col] + a[row][1] * b[1][col] + a[row][2] * b[2][col] + (col == 3 ? a[row][3] : 0.0f);
    memcpy(out, r, sizeof(r));
}

void guMtxTransApply(const Mtx in, Mtx out, f32 x, f32 y, f32 z)
{
    if(in != out)
        memcpy(out, in, sizeof(Mtx));
    out[0][3] += x; out[1][3] += y; out[2][3] += z;
}

void guVecMultiply(const Mtx m, const guVector* in, guVector* out)
{
    const guVector v = *in;
    out->x = m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z + m[0][3];
    out->y = m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z + m[1][3];
    out->z = m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z + m[2][3];
}

// Only for test pictures that this version never shows.
void guLookAt(Mtx m, const guVector* camera, const guVector*, const guVector*)
{
    guMtxIdentity(m);
    m[0][3] = -camera->x; m[1][3] = -camera->y; m[2][3] = -camera->z;
}

void guPerspective(Mtx44 m, f32 fovy, f32 aspect, f32 n, f32 f)
{
    const f32 cot = 1.0f / tanf(fovy * 0.5f * 3.14159265f / 180.0f);
    memset(m, 0, sizeof(Mtx44));
    m[0][0] = cot / aspect;
    m[1][1] = cot;
    m[2][2] = -n / (f - n);
    m[2][3] = -(f * n) / (f - n);
    m[3][2] = -1.0f;
}

void guOrtho(Mtx44 m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 f)
{
    memset(m, 0, sizeof(Mtx44));
    m[0][0] = 2.0f / (r - l);
    m[0][3] = -(r + l) / (r - l);
    m[1][1] = 2.0f / (t - b);
    m[1][3] = -(t + b) / (t - b);
    m[2][2] = -1.0f / (f - n);
    m[2][3] = -f / (f - n);
    m[3][3] = 1.0f;
}

}
