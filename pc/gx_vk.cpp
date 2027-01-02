// The Wii's graphics calls (x360/include/gccore.h), drawn with Vulkan 1.3 through SDL. A sister of x360/gx_xenos.cpp: the same
// vertices, display lists cut into pieces of near triangles, and shadows. What is unlike it: a frame is written down first and
// drawn when it is complete, as rays have to know all of the scene before the first pixel. The rays are ray queries, in
// shaders/trace.comp (the sun's shadows and the dark between near things) and shaders/scene.frag (what cars mirror).
#include "../x360/xenos_video.h"
#include "pc.h"
#include "bumps.h"

#include <algorithm>
#include <float.h>
#include <functional>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <unordered_map>
#include <vector>

#include <SDL.h>
#include <SDL_vulkan.h>
#include "vk_functions.h"
#include "shaders.h"

#define X(name) static PFN_##name name;
VK_OF_INSTANCE(X) VK_OF_DEVICE(X) VK_OF_RAYS(X)
#undef X

namespace
{
    const u32 kTimes = 7;// moments of a frame that the card writes down
    const u32 kMaxPictures = 4096, kFrames = 2, kRingBytes = 24u << 20;

    struct Vertex
    {
        f32 x, y, z;
        u32 colour;
        u32 normal;
        f32 u, v;
    };

    // A part of a large piece of the card's memory.
    struct Memory { int block; VkDeviceSize offset, size; u8* mapped; };
    struct Buffer { VkBuffer name; Memory memory; VkDeviceAddress address; VkDeviceSize size; };
    struct Image { VkImage name; VkImageView view; Memory memory; };
    struct Built { VkAccelerationStructureKHR name; Buffer buffer; VkDeviceAddress address; };// what rays are traced in

    struct Texture
    {
        Image image;
        u32 slot;
        bool mipmaps, repeatS, repeatT;
        Bumps::Relief* relief;// of what the track may be covered with
    };

    struct Box { f32 low[3], high[3]; };

    // Triangles of a display list that lie together.
    struct Piece
    {
        Box box;
        u32 first, count;// indices
        u32 farFirst, farCount;// the same place with fewer triangles, for when it is far away; 0: there is no such
    };

    // What a display list's memory holds.
    struct List
    {
        u32 magic;
        u32 count, corners;
        Piece* pieces;
        u32 pieceCount;
        Box box;
        Buffer* vertices;
        Buffer* indices;
        Buffer* far;// Bumps::Far for each of the vertices, or none
        Built* rays;
        bool backdrop;
        f32 gloss, deep;
    };
    // Smaller than this on its longest side, or of fewer triangles, a piece is not cut any further.
    const f32 kPieceSide = 100.0f;
    const u32 kPieceTriangles = 48;
    const f32 kFarAway = 230.0f;// from here on the shaped track has its coarser triangles; shaders/common.glsl has turned the finer ones into them by then
    const u32 kListMagic = 0x474C5354;

    SDL_Window* sWindow = NULL;
    u32 sWidth = 1280, sHeight = 720;// of the picture, which is always 16:9
    int sWindowWidth = 1280, sWindowHeight = 720;
    int sAntialiasing = 2, sSamples = -1, sRays = 2;// samples of the pictures there are now
    u64 sWaited = 0, sNext60 = 0;
    bool sOpen = false, sDrawing = false, sInStep = false, sCanTrace = false;
    f32 sClear[4] = {0.0f, 0.0f, 0.0f, 1.0f};

    enum Kind { Plain, Picture, Twice, Mask, KindCount };
    enum Shade { NoShade, MapShade, RayShade, ShineShade, ShadeCount };

    // What the sun sees of the cars, for cards without rays: 768x768 for all of them, and 512x512 round the player's at its right.
    const u32 kSunWidth = 1280, kSunHeight = 768, kWide = 768, kFine = 512;
    struct Caster { const List* list; f32 light[3][4]; };
    struct
    {
        Image picture, depth;
        std::vector<Caster> casters;
        f32 light[3][4], fine[4];
        bool on;// wanted by the player
        bool pending;
    } sSun;

    // The state that the game has set.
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
        f32 nearest, farthest;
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
    f32 sClip[4][4];// of the last draw written down

    // As shaders/common.glsl has them.
    struct Constants
    {
        f32 clip[4][4], fog[4], fogColour[4], view[3][4], ambient[4], lamp[6][4], light[6][4], sun[3][4], fine[4];
        u32 picture;
        f32 gloss, deep, toSun[3];
        u64 far;
        f32 daylight[4], painted[2], look[3];
    };
    struct Thing { u64 corners, indices; u32 picture, car; f32 light[3]; u32 pad; };

    // One draw of the frame: what is set for it, and its triangles.
    struct Draw
    {
        u8 kind, shade;
        bool lit, blend, depthTest, depthWrite, world;
        u8 compare;
        f32 view[4];
        u64 constants;
        const Buffer* indices;// none: loose triangles
        VkBuffer vertices;
        VkDeviceSize at;
        u32 firstRun, runs;
    };
    struct Run { u32 first, count; };
    std::vector<Draw> sDraws;
    std::vector<Run> sRuns;
    u64 sConstants = 0;
    u32 sConstantsPicture = ~0u;

    struct Instance { const List* list; Mtx model; Thing thing; };
    struct Part { const List* list; u32 picture; bool seeThrough; bool operator==(const Part& o) const { return list == o.list && picture == o.picture && seeThrough == o.seeThrough; } };
    std::vector<Part> sTrack, sTrackBuilt, sSky;// this frame's lists of the track, and those that sTrackRays is made of
    std::vector<Instance> sCars;
    Mtx sTrackModel;
    Mtx44 sEye;
    bool sHasEye = false;
    Built* sTrackRays[2] = {};// the track, and the sky round it
    u32 sTrackParts = 0;

    std::vector<Vertex> sVertices;
    Vertex sNext;
    u8 sPrimitive = 0;
    void* sList = NULL;
    std::vector<Vertex> sListVertices;
    bool sKeepOrder = false, sBackdrop = false;
    // The track's lists as they were recorded, until finishTrack() has made finer ones of them; those belong to the vertices of the first.
    struct Raw { const Buffer* vertices; std::vector<Vertex> corners; const Bumps::Relief* relief; f32 deep, gloss; bool sky; };
    std::vector<Raw> sRaw;
    // The lamps of tunnels and halls, in the track's space. Only tracks that were painted dark have them lit.
    struct Lamp { f32 at[3], size, colour[3], pad; };
    std::vector<Lamp> sLamps;
    // What full rays light a track with, instead of what was painted in 1998.
    // painted: what is left of that, in the open and under roofs.
    // shown: how clearly the sun itself is seen in the sky. at: towards it, where the game's own stands too high for its sky; or all 0.
    struct Day { const char* track; f32 sun[3], sky, exposure, painted[2], shown, at[3]; };
    const Day kDays[] =
    {
        {"desert", {2.4f, 2.15f, 1.75f}, 1.1f, 0.5f, {0.08f, 0.5f}, 1.0f},
        {"dam", {2.6f, 2.3f, 1.85f}, 1.9f, 0.85f, {0.16f, 0.7f}, 1.0f},
        {"alpine", {1.1f, 1.04f, 0.95f}, 1.7f, 0.62f, {0.1f, 0.6f}, 0.35f},
        {"luge", {1.6f, 1.5f, 1.35f}, 0.8f, 0.42f, {0.08f, 0.5f}, 0.5f},
        {"city", {1.6f, 1.48f, 1.25f}, 1.7f, 0.72f, {0.1f, 0.9f}, 0.5f},
        {"mountain forest", {0.0f, 0.0f, 0.0f}, 12.0f, 1.4f, {0.8f, 0.9f}, 0.0f},// the sunset goes all the way round its sky: there is no one sun
        {"mineshaft", {2.5f, 1.75f, 1.0f}, 1.5f, 1.3f, {0.3f, 0.4f}, 1.0f},
        {"nutopia", {0.0f, 0.0f, 0.0f}, 0.5f, 1.5f, {1.0f, 1.0f}, 0.0f},
        {"stunt", {2.1f, 1.15f, 0.6f}, 2.2f, 1.0f, {0.2f, 0.8f}, 1.0f},
        {"", {2.4f, 2.2f, 1.8f}, 1.1f, 0.6f, {0.1f, 0.6f}, 1.0f},
    };
    f32 sTune[XenosVideo::TuneCount] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    int sRayQuality = 0;// 1 to 4 stay as they are; 0 goes by the card's speed, but never down to 1
    // Nothing of this may change while a picture is being drawn: it is asked for here, and startFrame() sees to it.
    struct Look { int rays; bool bumps, shadows; };
    Look sAsked = {2, true, true}, sChosen = {2, true, true};
    bool sClassic = false;
    f32 exposed() { return powf(4.0f, sTune[XenosVideo::Bright] - 1.0f); }
    Day sDay = kDays[sizeof(kDays) / sizeof(kDays[0]) - 1];
    f32 sGain = 1.0f;// of bounced light: more where the track was painted dark
    std::unordered_map<const Buffer*, List*> sFine;
    bool sTracking = false, sBumps = true;
    const Texture* sCover = NULL;
    f32 sDeep = 0.0f, sDeepNow = 0.0f;
    f32 sGloss = 0.0f, sGlossNow = 0.0f;// of the lists being recorded, and of the one being drawn
    u64 sFarNow = 0;
    std::vector<Vertex> sPending;// drawn straight from the game, and still open for more of the same kind

    XenosVideo::Load sLoad;

    /////////////////////////////////////////////////////////////////////////
    // The card

    VkInstance sInstance;
    VkPhysicalDevice sCard;
    VkDevice sDevice;
    VkQueue sQueue;
    u32 sFamily = 0;
    u32 sMostPictures = kMaxPictures;// fewer where the card cannot have that many at once
    bool sPartly = false;// Vulkan on top of something else, which wants to be told that we know
    VkSurfaceKHR sSurface;
    VkPhysicalDeviceMemoryProperties sMemories;
    VkSampleCountFlags sMostSamples = 1;
    f32 sMostAnisotropy = 1.0f, sTick = 1.0f;
    u32 sScratchAlign = 256;
    VkPresentModeKHR sPresentMode = VK_PRESENT_MODE_FIFO_KHR;

    VkSwapchainKHR sChain;
    std::vector<VkImage> sChainImages;
    std::vector<VkSemaphore> sChainReady;
    VkFormat sChainFormat = VK_FORMAT_B8G8R8A8_UNORM;
    bool sChainOld = true;

    Image sColour, sDepth, sPicture, sFirst, sFirstDepth, sFound[2], sBounce[2], sMirror, sPastFirst, sPastLight, sPastBounce;
    VkSampler sSamplers[3][2][2], sSmooth, sNearest;// none/mipmaps/hard, repeated across, repeated down
    VkDescriptorSetLayout sLayout, sComputeLayout;
    VkPipelineLayout sDrawLayout, sTraceLayout;
    VkDescriptorPool sPool;
    VkDescriptorSet sSets[kFrames], sTraceSets[3];
    std::vector<u32> sFreeSlots;
    std::unordered_map<u32, VkPipeline> sPipelines;
    VkPipeline sGather;
    Mtx sPastModel;// the track's, and the camera's eye, in the last frame that was traced
    f32 sPastEye[4];
    bool sPastValid = false, sPastBounced = false;
    VkPipeline sTrace, sSmoothing, sSunPipeline;
    VkShaderModule sSceneVertex, sScenePixel, sFirstPixel, sSunVertex, sSunPixel;

    VkCommandPool sCommands;
    struct Frame
    {
        VkCommandBuffer commands;
        VkFence done;
        VkSemaphore shown;
        Buffer ring, scratch;
        VkDeviceSize used;
        Built world;
        VkQueryPool times;
        bool timed;
    } sFrames[kFrames];
    u64 sFrame = 0;// of those begun
    f32 sSteps[kTimes] = {};
    u32 sSpareWait = 0;
    u32 sStepFrames = 0, sSlowSaid = 0;
    // The game takes a step a picture, so a picture that takes too long slows it down. Fewer rays are the lesser evil.
    u32 sSpare = 1;// 0 all rays, 3 the fewest
    f32 sTook = 8000.0f;// us that the card needs for a picture, on average
    void stamp(VkCommandBuffer commands, u32 i) { vkCmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, sFrames[sFrame % kFrames].times, i); }
    struct Gone { u64 frame; std::function<void()> free; };
    std::vector<Gone> sGone;// what may still be drawn by a frame under way

    // Loading goes through this, and is sent before the next frame.
    struct { VkCommandBuffer commands; VkFence done; bool open; std::vector<Buffer> buffers; VkDeviceSize bytes; } sSetup;

    void check(VkResult result, const char* what)
    {
        if(result >= 0)
            return;
        SYS_Report("video: %s: %d", what, static_cast<int>(result));
        XenosVideo::stop(result == VK_ERROR_DEVICE_LOST ? "The graphics card stopped answering. Ray tracing can be turned off in powerslide's settings file, wii_settings.txt." :
            "The graphics card could not do what the game asked of it. powerslide.log says more.");
    }

    /////////////////////////////////////////////////////////////////////////
    // Memory: large blocks, handed out in parts

    struct Block { VkDeviceMemory name; u32 type; bool images; u8* mapped; VkDeviceSize size; std::vector<std::pair<VkDeviceSize, VkDeviceSize> > free; };
    std::vector<Block> sBlocks;

    u32 memoryType(u32 bits, VkMemoryPropertyFlags wanted, VkMemoryPropertyFlags better)
    {
        for(int pass = 0; pass < 2; ++pass)
            for(u32 i = 0; i < sMemories.memoryTypeCount; ++i)
            {
                const VkMemoryPropertyFlags has = sMemories.memoryTypes[i].propertyFlags, need = pass ? wanted : wanted | better;
                if((bits & (1u << i)) && (has & need) == need)
                    return i;
            }
        return 0;
    }

    Memory allocate(const VkMemoryRequirements& need, bool images, VkMemoryPropertyFlags wanted, VkMemoryPropertyFlags better = 0)
    {
        const u32 type = memoryType(need.memoryTypeBits, wanted, better);
        for(int pass = 0; pass < 2; ++pass)
        {
            for(size_t b = 0; b < sBlocks.size(); ++b)
            {
                Block& block = sBlocks[b];
                if(block.type != type || block.images != images)
                    continue;
                for(size_t i = 0; i < block.free.size(); ++i)
                {
                    const VkDeviceSize from = block.free[i].first, size = block.free[i].second, at = (from + need.alignment - 1) / need.alignment * need.alignment;
                    if(at + need.size > from + size)
                        continue;
                    const VkDeviceSize after = from + size - at - need.size;
                    if(at > from && after)
                    {
                        block.free[i].second = at - from;
                        block.free.insert(block.free.begin() + i + 1, std::make_pair(at + need.size, after));
                    }
                    else if(at > from)
                        block.free[i].second = at - from;
                    else if(after)
                        block.free[i] = std::make_pair(at + need.size, after);
                    else
                        block.free.erase(block.free.begin() + i);
                    const Memory memory = {static_cast<int>(b), at, need.size, block.mapped ? block.mapped + at : NULL};
                    return memory;
                }
            }
            Block block = {};
            block.type = type;
            block.images = images;
            block.size = std::max<VkDeviceSize>(need.size, 32u << 20);
            VkMemoryAllocateFlagsInfo flags = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, NULL, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0};
            VkMemoryAllocateInfo info = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, images ? NULL : &flags, block.size, type};
            check(vkAllocateMemory(sDevice, &info, NULL, &block.name), "memory");
            if((sMemories.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) && !images)
                check(vkMapMemory(sDevice, block.name, 0, VK_WHOLE_SIZE, 0, reinterpret_cast<void**>(&block.mapped)), "map");
            block.free.push_back(std::make_pair(VkDeviceSize(0), block.size));
            sBlocks.push_back(block);
        }
        return Memory();
    }

    void release(const Memory& memory)
    {
        std::vector<std::pair<VkDeviceSize, VkDeviceSize> >& free = sBlocks[memory.block].free;
        size_t i = 0;
        while(i < free.size() && free[i].first < memory.offset)
            ++i;
        free.insert(free.begin() + i, std::make_pair(memory.offset, memory.size));
        if(i + 1 < free.size() && free[i].first + free[i].second == free[i + 1].first)
        {
            free[i].second += free[i + 1].second;
            free.erase(free.begin() + i + 1);
        }
        if(i && free[i - 1].first + free[i - 1].second == free[i].first)
        {
            free[i - 1].second += free[i].second;
            free.erase(free.begin() + i);
        }
    }

    Buffer makeBuffer(VkDeviceSize size, VkBufferUsageFlags usage, bool mapped, VkMemoryPropertyFlags better = 0)
    {
        Buffer b = {};
        b.size = size;
        VkBufferCreateInfo info = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = size;
        info.usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        check(vkCreateBuffer(sDevice, &info, NULL, &b.name), "buffer");
        VkMemoryRequirements need;
        vkGetBufferMemoryRequirements(sDevice, b.name, &need);
        b.memory = allocate(need, false, mapped ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, better);
        check(vkBindBufferMemory(sDevice, b.name, sBlocks[b.memory.block].name, b.memory.offset), "buffer's memory");
        const VkBufferDeviceAddressInfo at = {VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b.name};
        b.address = vkGetBufferDeviceAddress(sDevice, &at);
        return b;
    }
    void freeBuffer(const Buffer& b)
    {
        if(!b.name)
            return;
        vkDestroyBuffer(sDevice, b.name, NULL);
        release(b.memory);
    }
    void freeBuilt(const Built& b)
    {
        if(b.name)
            vkDestroyAccelerationStructureKHR(sDevice, b.name, NULL);
        freeBuffer(b.buffer);
    }

    Image makeImage(u32 w, u32 h, u32 levels, VkFormat format, VkImageUsageFlags usage, u32 samples = 1)
    {
        Image image = {};
        VkImageCreateInfo info = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = format;
        info.extent = {w, h, 1};
        info.mipLevels = levels;
        info.arrayLayers = 1;
        info.samples = static_cast<VkSampleCountFlagBits>(samples);
        info.usage = usage;
        check(vkCreateImage(sDevice, &info, NULL, &image.name), "image");
        VkMemoryRequirements need;
        vkGetImageMemoryRequirements(sDevice, image.name, &need);
        image.memory = allocate(need, true, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkBindImageMemory(sDevice, image.name, sBlocks[image.memory.block].name, image.memory.offset), "image's memory");
        VkImageViewCreateInfo view = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = image.name;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = format;
        view.subresourceRange = {static_cast<VkImageAspectFlags>(format == VK_FORMAT_D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, levels, 0, 1};
        check(vkCreateImageView(sDevice, &view, NULL, &image.view), "view");
        return image;
    }
    void freeImage(Image& image)
    {
        if(image.name)
        {
            vkDestroyImageView(sDevice, image.view, NULL);
            vkDestroyImage(sDevice, image.name, NULL);
            release(image.memory);
        }
        image = Image();
    }

    void later(const std::function<void()>& free)
    {
        const Gone gone = {sFrame, free};
        sGone.push_back(gone);
    }

    /////////////////////////////////////////////////////////////////////////
    // Commands

    void begin(VkCommandBuffer commands)
    {
        vkResetCommandBuffer(commands, 0);
        VkCommandBufferBeginInfo info = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(commands, &info), "commands");
    }

    // Everything before is done and seen by everything after. Simple, and there are few of them.
    void wait(VkCommandBuffer commands)
    {
        VkMemoryBarrier2 all = {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        all.srcStageMask = all.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        all.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        all.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        VkDependencyInfo info = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        info.memoryBarrierCount = 1;
        info.pMemoryBarriers = &all;
        vkCmdPipelineBarrier2(commands, &info);
    }
    void turn(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to, bool depth = false)
    {
        VkImageMemoryBarrier2 b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        b.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        b.oldLayout = from;
        b.newLayout = to;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image;
        b.subresourceRange = {static_cast<VkImageAspectFlags>(depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, VK_REMAINING_MIP_LEVELS, 0, 1};
        VkDependencyInfo info = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        info.imageMemoryBarrierCount = 1;
        info.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(commands, &info);
    }

    VkCommandBuffer setup()
    {
        if(!sSetup.open)
            begin(sSetup.commands);
        sSetup.open = true;
        return sSetup.commands;
    }
    void finishSetup()
    {
        if(!sSetup.open)
            return;
        wait(sSetup.commands);
        check(vkEndCommandBuffer(sSetup.commands), "loading");
        VkCommandBufferSubmitInfo commands = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        commands.commandBuffer = sSetup.commands;
        VkSubmitInfo2 info = {VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        info.commandBufferInfoCount = 1;
        info.pCommandBufferInfos = &commands;
        check(vkQueueSubmit2(sQueue, 1, &info, sSetup.done), "loading");
        check(vkWaitForFences(sDevice, 1, &sSetup.done, VK_TRUE, UINT64_MAX), "loading");
        vkResetFences(sDevice, 1, &sSetup.done);
        for(size_t i = 0; i < sSetup.buffers.size(); ++i)
            freeBuffer(sSetup.buffers[i]);
        sSetup.buffers.clear();
        sSetup.bytes = 0;
        sSetup.open = false;
    }
    void sweep(bool all)
    {
        bool any = false;
        for(size_t i = 0; i < sGone.size() && !any; ++i)
            any = all || sGone[i].frame + kFrames < sFrame;
        if(!any)
            return;
        finishSetup();// it may still be about to fill what goes
        size_t left = 0;
        for(size_t i = 0; i < sGone.size(); ++i)
            if(all || sGone[i].frame + kFrames < sFrame)
                sGone[i].free();
            else
                sGone[left++] = sGone[i];
        sGone.resize(left);
    }
    // Memory to fill, which the card copies from.
    Buffer staging(VkDeviceSize size)
    {
        if(sSetup.bytes > (64u << 20))
            finishSetup();
        const Buffer b = makeBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
        setup();
        sSetup.buffers.push_back(b);
        sSetup.bytes += size;
        return b;
    }
    Buffer* upload(const void* data, VkDeviceSize size, VkBufferUsageFlags usage)
    {
        const Buffer from = staging(size);
        memcpy(from.memory.mapped, data, size);
        Buffer* const to = new Buffer(makeBuffer(size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false));
        const VkBufferCopy copy = {0, 0, size};
        vkCmdCopyBuffer(setup(), from.name, to->name, 1, &copy);
        return to;
    }

    Frame& frame() { return sFrames[sFrame % kFrames]; }
    // Room in this frame's own memory.
    u8* room(VkDeviceSize size, VkDeviceSize align, VkDeviceSize& at)
    {
        Frame& f = frame();
        at = (f.used + align - 1) / align * align;
        if(at + size > f.ring.size)
            return NULL;
        f.used = at + size;
        return f.ring.memory.mapped + at;
    }

    /////////////////////////////////////////////////////////////////////////
    // Pictures drawn to

    void describe(VkDescriptorSet set, u32 binding, VkDescriptorType type, VkImageView view, VkImageLayout layout, VkSampler sampler, u32 at = 0)
    {
        const VkDescriptorImageInfo image = {sampler, view, layout};
        VkWriteDescriptorSet write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = set;
        write.dstBinding = binding;
        write.dstArrayElement = at;
        write.descriptorCount = 1;
        write.descriptorType = type;
        write.pImageInfo = &image;
        vkUpdateDescriptorSets(sDevice, 1, &write, 0, NULL);
    }

    // The picture's own size: the largest 16:9 that fits in the window.
    void fit()
    {
        SDL_Vulkan_GetDrawableSize(sWindow, &sWindowWidth, &sWindowHeight);
        const int w = std::max(std::min(sWindowWidth, sWindowHeight * 16 / 9), 320), h = std::max(std::min(sWindowHeight, sWindowWidth * 9 / 16), 180);
        int samples = 1 << sAntialiasing;
        while(samples > 1 && !(sMostSamples & samples))
            samples /= 2;
        if(static_cast<u32>(w) == sWidth && static_cast<u32>(h) == sHeight && samples == sSamples)
            return;
        finishSetup();
        vkDeviceWaitIdle(sDevice);
        sWidth = w;
        sHeight = h;
        sSamples = samples;
        Image* const all[] = {&sColour, &sDepth, &sPicture, &sFirst, &sFirstDepth, &sFound[0], &sFound[1], &sBounce[0], &sBounce[1], &sMirror, &sPastFirst, &sPastLight, &sPastBounce};
        for(size_t i = 0; i < sizeof(all) / sizeof(all[0]); ++i)
            freeImage(*all[i]);
        sPicture = makeImage(w, h, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        if(samples > 1)
            sColour = makeImage(w, h, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, samples);
        sDepth = makeImage(w, h, 1, VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, samples);
        for(int i = 0; i < 2; ++i)
        {
            sFound[i] = makeImage(w, h, 1, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
            turn(setup(), sFound[i].name, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
            sBounce[i] = makeImage(w, h, 1, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
            turn(setup(), sBounce[i].name, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        }
        sMirror = makeImage(w, h, 1, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        turn(setup(), sMirror.name, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        for(u32 i = 0; i < kFrames; ++i)
        {
            describe(sSets[i], 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, sFound[1].view, VK_IMAGE_LAYOUT_GENERAL, sNearest);
            describe(sSets[i], 4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, sMirror.view, VK_IMAGE_LAYOUT_GENERAL, sNearest);
            describe(sSets[i], 5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, sBounce[1].view, VK_IMAGE_LAYOUT_GENERAL, sNearest);
        }
        if(sCanTrace)
        {
            sFirst = makeImage(w, h, 1, VK_FORMAT_R32G32B32A32_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
            Image* const past[3] = {&sPastFirst, &sPastLight, &sPastBounce};
            for(int i = 0; i < 3; ++i)
            {
                *past[i] = makeImage(w, h, 1, i ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_R32G32B32A32_SFLOAT, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
                turn(setup(), past[i]->name, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
            }
            sPastValid = false;
            sFirstDepth = makeImage(w, h, 1, VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
            // Traced into the first, smoothed into the second, the first and the second; bounced light once more into the first.
            for(int i = 0; i < 3; ++i)
            {
                // The rays write to where smoothing then reads from.
                describe(sTraceSets[i], 4, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, sBounce[i == 1 ? 0 : 1].view, VK_IMAGE_LAYOUT_GENERAL, VK_NULL_HANDLE);
                describe(sTraceSets[i], 5, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, sBounce[i == 1 ? 1 : 0].view, VK_IMAGE_LAYOUT_GENERAL, VK_NULL_HANDLE);
                for(u32 k = 0; k < 3; ++k)
                    describe(sTraceSets[i], 6 + k, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, past[k]->view, VK_IMAGE_LAYOUT_GENERAL, VK_NULL_HANDLE);
                describe(sTraceSets[i], 0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, sFirst.view, VK_IMAGE_LAYOUT_GENERAL, VK_NULL_HANDLE);
                describe(sTraceSets[i], 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, sFound[i == 2 ? 1 : 0].view, VK_IMAGE_LAYOUT_GENERAL, VK_NULL_HANDLE);
                describe(sTraceSets[i], 2, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, sFound[i == 2 ? 0 : 1].view, VK_IMAGE_LAYOUT_GENERAL, VK_NULL_HANDLE);
                describe(sTraceSets[i], 3, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, sMirror.view, VK_IMAGE_LAYOUT_GENERAL, VK_NULL_HANDLE);
            }
        }
        // The game places things by this size as it goes.
        sState.view[2] = static_cast<f32>(w);
        sState.view[3] = static_cast<f32>(h);
        sViewportChanged = true;
        sChainOld = true;
        SYS_Report("video: %dx%d in a window of %dx%d, %d samples", w, h, sWindowWidth, sWindowHeight, samples);
    }

    void makeChain()
    {
        vkDeviceWaitIdle(sDevice);
        VkSurfaceCapabilitiesKHR can;
        if(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(sCard, sSurface, &can) != VK_SUCCESS || !can.currentExtent.width || !can.currentExtent.height)
            return;// hidden
        const VkSwapchainKHR old = sChain;
        VkSwapchainCreateInfoKHR info = {VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        info.surface = sSurface;
        info.minImageCount = std::max(can.minImageCount, 3u);
        if(can.maxImageCount)
            info.minImageCount = std::min(info.minImageCount, can.maxImageCount);
        u32 count = 0;
        vkGetPhysicalDeviceSurfaceFormatsKHR(sCard, sSurface, &count, NULL);
        std::vector<VkSurfaceFormatKHR> formats(count);
        vkGetPhysicalDeviceSurfaceFormatsKHR(sCard, sSurface, &count, formats.data());
        VkSurfaceFormatKHR format = formats[0];
        for(u32 i = count; i-- > 0;)
            if((formats[i].format == VK_FORMAT_B8G8R8A8_UNORM || formats[i].format == VK_FORMAT_R8G8B8A8_UNORM) && formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
                format = formats[i];
        info.imageFormat = sChainFormat = format.format;
        info.imageColorSpace = format.colorSpace;
        info.imageExtent = can.currentExtent.width != ~0u ? can.currentExtent : VkExtent2D{static_cast<u32>(sWindowWidth), static_cast<u32>(sWindowHeight)};
        sWindowWidth = info.imageExtent.width;
        sWindowHeight = info.imageExtent.height;
        info.imageArrayLayers = 1;
        info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        info.preTransform = can.currentTransform;
        info.compositeAlpha = (can.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
        info.presentMode = sPresentMode;
        info.clipped = VK_TRUE;
        info.oldSwapchain = old;
        check(vkCreateSwapchainKHR(sDevice, &info, NULL, &sChain), "screen");
        if(old)
            vkDestroySwapchainKHR(sDevice, old, NULL);
        vkGetSwapchainImagesKHR(sDevice, sChain, &count, NULL);
        sChainImages.resize(count);
        vkGetSwapchainImagesKHR(sDevice, sChain, &count, sChainImages.data());
        for(size_t i = 0; i < sChainReady.size(); ++i)
            vkDestroySemaphore(sDevice, sChainReady[i], NULL);
        sChainReady.resize(count);
        const VkSemaphoreCreateInfo semaphore = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        for(u32 i = 0; i < count; ++i)
            check(vkCreateSemaphore(sDevice, &semaphore, NULL, &sChainReady[i]), "screen");
        sChainOld = false;
    }
    /////////////////////////////////////////////////////////////////////////
    // Shaders

    VkShaderModule module(const u32* code, size_t bytes)
    {
        VkShaderModuleCreateInfo info = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        info.codeSize = bytes;
        info.pCode = code;
        VkShaderModule made;
        check(vkCreateShaderModule(sDevice, &info, NULL, &made), "shader");
        return made;
    }

    VkPipeline makePipeline(VkShaderModule vertex, VkShaderModule pixel, const u32 choices[4], bool blend, u32 samples, VkFormat format)
    {
        const VkSpecializationMapEntry entries[4] = {{0, 0, 4}, {1, 4, 4}, {2, 8, 4}, {3, 12, 4}};
        const VkSpecializationInfo special = {4, entries, 16, choices};
        VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}, {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vertex;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = pixel;
        for(int i = 0; i < 2; ++i)
        {
            stages[i].pName = "main";
            stages[i].pSpecializationInfo = &special;
        }
        const VkVertexInputBindingDescription binding = {0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attributes[4] = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, x)}, {1, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(Vertex, colour)},
            {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, u)}, {3, 0, VK_FORMAT_R8G8B8A8_SNORM, offsetof(Vertex, normal)}};
        VkPipelineVertexInputStateCreateInfo input = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        input.vertexBindingDescriptionCount = 1;
        input.pVertexBindingDescriptions = &binding;
        input.vertexAttributeDescriptionCount = 4;
        input.pVertexAttributeDescriptions = attributes;
        VkPipelineInputAssemblyStateCreateInfo assembly = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo raster = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo multi = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        multi.rasterizationSamples = static_cast<VkSampleCountFlagBits>(samples);
        VkPipelineDepthStencilStateCreateInfo depth = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        VkPipelineColorBlendAttachmentState colour = {};
        colour.blendEnable = blend;
        colour.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        colour.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        colour.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        colour.colorWriteMask = pixel ? 15 : 0;
        VkPipelineColorBlendStateCreateInfo blending = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blending.attachmentCount = 1;
        blending.pAttachments = &colour;
        const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE, VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP};
        VkPipelineDynamicStateCreateInfo dynamic = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamic.dynamicStateCount = sizeof(states) / sizeof(states[0]);
        dynamic.pDynamicStates = states;
        VkPipelineRenderingCreateInfo rendering = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachmentFormats = &format;
        rendering.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;
        VkGraphicsPipelineCreateInfo info = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rendering};
        info.stageCount = pixel ? 2 : 1;
        info.pStages = stages;
        info.pVertexInputState = &input;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &multi;
        info.pDepthStencilState = &depth;
        info.pColorBlendState = &blending;
        info.pDynamicState = &dynamic;
        info.layout = sDrawLayout;
        VkPipeline made;
        check(vkCreateGraphicsPipelines(sDevice, VK_NULL_HANDLE, 1, &info, NULL, &made), "pipeline");
        return made;
    }
    VkPipeline makeCompute(const u32* code, size_t bytes)
    {
        VkComputePipelineCreateInfo info = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        info.stage.module = module(code, bytes);
        info.stage.pName = "main";
        info.layout = sTraceLayout;
        VkPipeline made;
        check(vkCreateComputePipelines(sDevice, VK_NULL_HANDLE, 1, &info, NULL, &made), "pipeline");
        return made;
    }

    // Made when it is first needed.
    VkPipeline pipelineFor(const Draw& d)
    {
        const u32 key = d.kind | d.shade << 4 | d.lit << 8 | d.blend << 9 | sSamples << 10;
        VkPipeline& p = sPipelines[key];
        if(!p)
        {
            const u32 choices[4] = {d.lit, d.kind, d.shade == ShineShade ? 2u : d.shade, d.shade == ShineShade};
            p = makePipeline(sSceneVertex, sScenePixel, choices, d.blend, sSamples, VK_FORMAT_R8G8B8A8_UNORM);
        }
        return p;
    }
    VkPipeline firstPipeline(bool lit)
    {
        VkPipeline& p = sPipelines[1u << 31 | lit];
        const u32 choices[4] = {lit, 0, 0, 0};
        if(!p)
            p = makePipeline(sSceneVertex, sFirstPixel, choices, false, 1, VK_FORMAT_R32G32B32A32_SFLOAT);
        return p;
    }

    VkPipeline depthPipeline(bool lit)
    {
        VkPipeline& p = sPipelines[1u << 30 | sSamples << 10 | lit];
        const u32 choices[4] = {lit, 0, 0, 0};
        if(!p)
            p = makePipeline(sSceneVertex, VK_NULL_HANDLE, choices, false, sSamples, VK_FORMAT_R8G8B8A8_UNORM);
        return p;
    }

    /////////////////////////////////////////////////////////////////////////
    // Writing a frame down

    bool tracing() { return sCanTrace && sRays > 0; }

    void flushPending();

    void startFrame()
    {
        if(!sOpen || sDrawing)
            return;
        if(sAsked.rays != sRays)
            sPastValid = false;
        sRays = sAsked.rays;
        sBumps = sAsked.bumps;
        sSun.on = sAsked.shadows;
        fit();
        ++sFrame;
        Frame& f = frame();
        const u64 before = gettime();
        check(vkWaitForFences(sDevice, 1, &f.done, VK_TRUE, UINT64_MAX), "frame");
        sWaited += gettime() - before;
        if(f.timed)
        {
            u64 t[kTimes] = {};
            if(vkGetQueryPoolResults(sDevice, f.times, 0, kTimes, sizeof(t), t, 8, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
            {
                const u32 took = static_cast<u32>((t[kTimes - 1] - t[0]) * sTick / 1000.0);
                for(u32 i = 0; i + 1 < kTimes; ++i)
                    sSteps[i] += (t[i + 1] - t[i]) * sTick / 1000.0f;
                static const u32 sEvery = SDL_getenv("POWERSLIDE_STEPS") ? 4u : 600u;
                if(++sStepFrames == sEvery)
                {
                    SYS_Report("gpu: per frame, us: world %.0f, first look %.0f, rays %.0f, smoothing %.0f, picture %.0f, showing %.0f; %ux%u, %d samples, rays %d, spared %u, bumps %d",
                        sSteps[0] / sEvery, sSteps[1] / sEvery, sSteps[2] / sEvery, sSteps[3] / sEvery, sSteps[4] / sEvery, sSteps[5] / sEvery, sWidth, sHeight, sSamples, sRays, sSpare, sBumps ? 1 : 0);
                    memset(sSteps, 0, sizeof(sSteps));
                    sStepFrames = 0;
                }
                sLoad.gpu += took;
                if(sRayQuality)
                    sSpare = 4 - sRayQuality;
                else if(sSpareWait)
                    --sSpareWait;
                else if(sSpare > 2)
                    sSpare = 2;
                else if((sTook > 13800.0f && sSpare < 2) || (sTook < 7800.0f && sSpare > 0))
                {
                    sSpare += sTook > 13800.0f ? 1 : -1;
                    sSpareWait = sTook > 13800.0f ? 30 : 240;
                }
                // Where the card does not keep up with 60 pictures a second, and with what: the log is there to find out why.
                sTook += (std::min(static_cast<f32>(took), 50000.0f) - sTook) * 0.2f;
                if(sTook > 15000.0f && SDL_GetTicks() - sSlowSaid > 500u && !sTrack.empty())
                {
                    sSlowSaid = SDL_GetTicks();
                    f32 at[3];
                    for(int c = 0; c < 3; ++c)
                        at[c] = -(sTrackModel[0][c] * sTrackModel[0][3] + sTrackModel[1][c] * sTrackModel[1][3] + sTrackModel[2][c] * sTrackModel[2][3]) /
                            std::max(sTrackModel[0][c] * sTrackModel[0][c] + sTrackModel[1][c] * sTrackModel[1][c] + sTrackModel[2][c] * sTrackModel[2][c], 1e-6f);
                    const f32 ms = sTick / 1000000.0f;
                    SYS_Report("slow: %s at %.0f %.0f %.0f: %.1f ms; world %.1f, first look %.1f, rays %.1f, smoothing %.1f, picture %.1f, showing %.1f; lamps %u, cars %u, quality %d",
                        sDay.track, at[0], at[1], at[2], took / 1000.0f, (t[1] - t[0]) * ms, (t[2] - t[1]) * ms, (t[3] - t[2]) * ms, (t[4] - t[3]) * ms, (t[5] - t[4]) * ms, (t[6] - t[5]) * ms,
                        static_cast<u32>(sLamps.size()), static_cast<u32>(sCars.size()), sRayQuality);
                }
                sLoad.gpuMost = std::max(sLoad.gpuMost, took);
            }
            f.timed = false;
        }
        sweep(false);
        f.used = 0;
        sDraws.clear();
        sRuns.clear();
        sTrack.clear();
        sSky.clear();
        sCars.clear();
        sHasEye = false;
        sConstants = 0;
        ++sLoad.frames;
        sStateChanged = sMatrixChanged = sViewportChanged = sTextureChanged = true;
        sDrawing = true;
    }

    // Towards the sun, in the camera's space. False if there is none.
    bool findSun(f32 to[3])
    {
        f32 length = 0.0f;
        for(int k = 0; k < 3; ++k)
            length += sSun.light[2][k] * sSun.light[2][k];
        if(!sSun.pending || length <= 0.0f)
        {
            to[0] = to[1] = to[2] = 0.0f;
            return false;
        }
        for(int k = 0; k < 3; ++k)
            to[k] = -sSun.light[2][k] / sqrtf(length);
        return true;
    }

    // What all draws with the same matrices and lamps share.
    f32 sFogSpeed = 0.0f;
    void sendConstants()
    {
        VkDeviceSize at;
        Constants* const c = reinterpret_cast<Constants*>(room(sizeof(Constants), 16, at));
        if(!c)
            return;
        memset(c, 0, sizeof(*c));
        sConstants = frame().ring.address + at;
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
            // GX's depth runs from -w to 0, Vulkan's from 0 to w, and each view has its own part of it.
            all[2][col] = (all[2][col] + all[3][col]) * (sState.farthest - sState.nearest) + all[3][col] * sState.nearest;
            for(int row = 0; row < 4; ++row)
                c->clip[col][row] = sClip[row][col] = all[row][col];
        }
        if(sState.fog && sState.perspective && sState.fogStop > sState.fogStart)
        {
            c->fog[0] = 1.0f / (sState.fogStop - sState.fogStart);
            c->fog[1] = -sState.fogStart * c->fog[0];
        }
        c->fogColour[0] = sState.fogColour.r / 255.0f;
        c->fogColour[1] = sState.fogColour.g / 255.0f;
        c->fogColour[2] = sState.fogColour.b / 255.0f;
        memcpy(c->view, sState.model, sizeof(Mtx));
        for(int i = 0; i < 6; ++i)
            c->lamp[i][1] = 1.0e6f;// dark, but somewhere, so that its direction can be worked out
        if(sState.lit)
        {
            c->ambient[0] = sState.ambient.r / 255.0f;
            c->ambient[1] = sState.ambient.g / 255.0f;
            c->ambient[2] = sState.ambient.b / 255.0f;
            for(int i = 0, lamp = 0; i < 8 && lamp < 6; ++i)
            {
                if(!(sState.lights & (1 << i)))
                    continue;
                const GXLightObj& light = sState.lamps[i];
                memcpy(c->lamp[lamp], light.position, sizeof(light.position));
                c->light[lamp][0] = light.colour.r / 255.0f;
                c->light[lamp][1] = light.colour.g / 255.0f;
                c->light[lamp][2] = light.colour.b / 255.0f;
                ++lamp;
            }
        }
        for(int row = 0; row < 3; ++row)
            for(int col = 0; col < 4; ++col)
            {
                c->sun[row][col] = col == 3 ? sSun.light[row][3] : 0.0f;
                for(int k = 0; k < 3; ++k)
                    c->sun[row][col] += sSun.light[row][k] * sState.model[k][col];
            }
        memcpy(c->fine, sSun.fine, sizeof(sSun.fine));
        if(sState.perspective && sState.fog)
            sFogSpeed = c->fog[0];
        c->gloss = sGlossNow;
        c->deep = sDeepNow;
        c->far = sFarNow;
        if(sRays > 1)
        {
            for(int k = 0; k < 3; ++k)
                c->daylight[k] = sDay.sun[k] * sTune[XenosVideo::Sunlight];
            c->daylight[3] = sDay.exposure * exposed();
            memcpy(c->painted, sDay.painted, sizeof(sDay.painted));
        }
        c->look[0] = sTune[XenosVideo::Detail];
        c->look[1] = sTune[XenosVideo::Colour];
        c->look[2] = exposed();
        if(!findSun(c->toSun))
            for(int k = 0; k < 3; ++k)
                c->toSun[k] = sState.model[k][1];
        c->picture = sState.texture ? sState.texture->slot : 0;
    }

    bool changed() { return !sDrawing || sStateChanged || sViewportChanged || sMatrixChanged || sTextureChanged; }

    bool prepare()
    {
        flushPending();
        startFrame();
        if(!sDrawing)
            return false;
        if(sMatrixChanged || sTextureChanged || !sConstants)
            sendConstants();
        sStateChanged = sViewportChanged = sMatrixChanged = sTextureChanged = false;
        return sConstants != 0;
    }

    Draw newDraw()
    {
        Draw d = {};
        const bool texture = sState.usesTexture && sState.texture;
        d.kind = !texture ? Plain : sState.colourFrom == GX_CC_ZERO ? Mask : sState.twice ? Twice : Picture;
        d.lit = sState.lit;
        d.world = sState.shaded && sState.perspective && texture && sState.colourFrom != GX_CC_ZERO;
        d.shade = !d.world ? NoShade : tracing() ? sRays > 1 ? ShineShade : RayShade : sSun.on && sSun.pending ? MapShade : NoShade;
        d.blend = sState.blend;
        d.depthTest = sState.depthTest;
        d.depthWrite = sState.depthTest && sState.depthWrite;
        d.compare = sState.compare & 7u;
        memcpy(d.view, sState.view, sizeof(d.view));
        d.constants = sConstants;
        d.firstRun = static_cast<u32>(sRuns.size());
        return d;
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
    // Whether a box can be seen with what the last draw was written down with.
    bool onScreen(const Box& box)
    {
        u32 out = 0x3F;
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
        }
        return !out;
    }

    Draw sPendingDraw;
    void flushPending()
    {
        if(sPending.empty())
            return;
        VkDeviceSize at;
        if(u8* const to = sDrawing ? room(sPending.size() * sizeof(Vertex), 4, at) : NULL)
        {
            memcpy(to, &sPending[0], sPending.size() * sizeof(Vertex));
            Draw d = sPendingDraw;
            d.vertices = frame().ring.name;
            d.at = at;
            d.firstRun = static_cast<u32>(sRuns.size());
            d.runs = 1;
            const Run run = {0, static_cast<u32>(sPending.size())};
            sRuns.push_back(run);
            sDraws.push_back(d);
        }
        sPending.clear();
    }

    void drawList(const List& asked)
    {
        const List* chosen = &asked;
        if(sBumps && tracing() && !sFine.empty())
        {
            const std::unordered_map<const Buffer*, List*>::const_iterator fine = sFine.find(asked.vertices);
            if(fine != sFine.end())
                chosen = fine->second;
        }
        const List& list = *chosen;
        const f32 deep = sBumps ? list.deep : 0.0f;
        const u64 far = list.far ? list.far->address : 0;
        if(sGlossNow != list.gloss || sDeepNow != deep || sFarNow != far)
        {
            sFarNow = far;
            sGlossNow = list.gloss;
            sDeepNow = deep;
            sMatrixChanged = true;
        }
        if(!prepare())
            return;
        Draw d = newDraw();
        if(list.backdrop)
            d.shade = NoShade;
        sLoad.all += list.count / 3u;
        // What rays can meet is wanted whole, seen or not.
        if(tracing() && sState.perspective && sState.usesTexture && sState.texture)
        {
            const Part part = {&list, sState.texture->slot, sState.blend};
            if(d.world && !sState.lit)
            {
                if(sTrack.empty() && sSky.empty())
                    memcpy(sTrackModel, sState.model, sizeof(Mtx));
                (list.backdrop ? sSky : sTrack).push_back(part);
            }
            else if(d.world)
            {
                Instance car = {};
                car.list = &list;
                memcpy(car.model, sState.model, sizeof(Mtx));
                car.thing.corners = list.vertices->address;
                car.thing.indices = list.indices->address;
                car.thing.picture = part.picture;
                car.thing.car = 1;
                const u8* const ambient = &sState.ambient.r;
                for(int k = 0; k < 3; ++k)
                {
                    f32 light = ambient[k] / 255.0f;
                    for(int i = 0; i < 8; ++i)
                        if(sState.lights & (1 << i))
                            light += (&sState.lamps[i].colour.r)[k] / 255.0f * 0.4f;
                    car.thing.light[k] = std::min(light * (sState.twice ? 2.0f : 1.0f), 2.0f);
                }
                sCars.push_back(car);
            }
            else if(sState.blend && !sState.lit && !sTrack.empty() && !memcmp(sTrackModel, sState.model, sizeof(Mtx)))
                (list.backdrop ? sSky : sTrack).push_back(part);
        }
        if(d.world && !sHasEye)
        {
            memcpy(sEye, sState.projection, sizeof(Mtx44));
            // The dashboard covers the bottom, so the scene's view is higher than the picture.
            sEye[0][2] -= 2.0f * sState.view[0] / sState.view[2];
            sEye[1][2] += 2.0f * sState.view[1] / sState.view[3];
            sHasEye = true;
        }
        if(!onScreen(list.box))
            return;
        d.indices = list.indices;
        d.vertices = list.vertices->name;
        // Where the camera is among the list's own corners; the track is only turned and moved, never stretched.
        f32 eye[3];
        for(int k = 0; k < 3; ++k)
            eye[k] = -(sState.model[0][k] * sState.model[0][3] + sState.model[1][k] * sState.model[1][3] + sState.model[2][k] * sState.model[2][3]);
        // Pieces that follow each other in memory go in one draw.
        Run run = {0, 0};
        for(u32 i = 0; i < list.pieceCount; ++i)
        {
            const Piece& piece = list.pieces[i];
            if(!onScreen(piece.box))
                continue;
            u32 first = piece.first, count = piece.count;
            if(piece.farCount)
            {
                f32 away = 0.0f;
                for(int k = 0; k < 3; ++k)
                {
                    const f32 d = std::max(std::max(piece.box.low[k] - eye[k], eye[k] - piece.box.high[k]), 0.0f);
                    away += d * d;
                }
                if(away > kFarAway * kFarAway)
                {
                    first = piece.farFirst;
                    count = piece.farCount;
                }
            }
            if(run.count && first != run.first + run.count)
            {
                sRuns.push_back(run);
                run.count = 0;
            }
            if(!run.count)
                run.first = first;
            run.count += count;
        }
        if(run.count)
            sRuns.push_back(run);
        d.runs = static_cast<u32>(sRuns.size()) - d.firstRun;
        if(d.runs)
            sDraws.push_back(d);
    }

    // Cuts the triangles into pieces that lie together. order holds the number of each triangle, and stays in order within a piece.
    struct Cutter
    {
        const std::vector<Vertex>& in;
        std::vector<u32>& order;
        std::vector<u32>& ends;
        u32 least;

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
            if(last - first > least && box.high[axis] - box.low[axis] > kPieceSide)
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
            Cutter cutter = {in, order, ends, kPieceTriangles};
            cutter.cut(0, triangles);
        }
        // Corners that are the same in all are kept once.
        std::vector<Vertex> out;
        std::vector<u32> indices;
        std::unordered_map<Vertex, u32, HashVertex, SameVertex> known;
        out.reserve(in.size() / 2u);
        indices.reserve(in.size());
        emptyBox(list.box);
        list.pieces = static_cast<Piece*>(malloc(ends.size() * sizeof(Piece)));
        if(!list.pieces)
            return false;
        for(size_t p = 0; p < ends.size(); ++p)
        {
            Piece& piece = list.pieces[p];
            piece.farFirst = piece.farCount = 0;
            emptyBox(piece.box);
            piece.first = static_cast<u32>(indices.size());
            for(u32 from = piece.first / 3u; from < ends[p]; ++from)
                for(u32 k = 0; k < 3; ++k)
                {
                    const Vertex& v = in[order[from] * 3u + k];
                    const std::pair<std::unordered_map<Vertex, u32, HashVertex, SameVertex>::iterator, bool> at = known.insert(std::make_pair(v, static_cast<u32>(out.size())));
                    if(at.second)
                        out.push_back(v);
                    indices.push_back(at.first->second);
                    grow(piece.box, v);
                }
            piece.count = static_cast<u32>(indices.size()) - piece.first;
            grow(list.box, piece.box.low, piece.box.high);
        }
        const VkBufferUsageFlags rays = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | (sCanTrace ? VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR : 0);
        list.vertices = upload(&out[0], out.size() * sizeof(Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | rays);
        list.indices = upload(&indices[0], indices.size() * 4u, VK_BUFFER_USAGE_INDEX_BUFFER_BIT | rays);
        list.far = NULL;
        list.rays = NULL;
        list.backdrop = sBackdrop;
        list.gloss = sGloss;
        list.deep = sDeep;
        list.corners = static_cast<u32>(out.size());
        list.count = static_cast<u32>(in.size());
        list.pieceCount = static_cast<u32>(ends.size());
        sLoad.listVertices += out.size();
        return true;
    }

    // A list of the shaped track, in two levels of detail. ends are groups of the triangles that it was made from.
    void buildFine(List& list, const std::vector<u32>& ends, const Bumps::Part& part)
    {
        std::vector<Vertex> out;
        std::vector<u32> indices;
        std::vector<Bumps::Far> far;
        std::unordered_map<Vertex, u32, HashVertex, SameVertex> known;
        known.reserve(part.corners.size() / 2u);
        emptyBox(list.box);
        list.pieces = static_cast<Piece*>(calloc(ends.size(), sizeof(Piece)));
        for(int level = 0; level < 2; ++level)
        {
            const std::vector<Bumps::Corner>& corners = level ? part.coarse : part.corners;
            const std::vector<u32>& made = level ? part.coarseMade : part.made;
            size_t from = 0, at = 0;
            for(size_t p = 0; p < ends.size(); ++p)
            {
                Piece& piece = list.pieces[p];
                if(!level)
                    emptyBox(piece.box);
                const u32 first = static_cast<u32>(indices.size());
                for(; from < ends[p]; ++from)
                    for(u32 k = 0; k < made[from] * 3u; ++k, ++at)
                    {
                        Vertex v;
                        memcpy(static_cast<void*>(&v), &corners[at], sizeof(v));
                        const std::pair<std::unordered_map<Vertex, u32, HashVertex, SameVertex>::iterator, bool> got = known.insert(std::make_pair(v, static_cast<u32>(out.size())));
                        if(got.second)
                        {
                            out.push_back(v);
                            const Bumps::Far same = {{v.x, v.y, v.z}, v.colour, v.normal};
                            far.push_back(level ? same : part.far[at]);
                        }
                        indices.push_back(got.first->second);
                        grow(piece.box, v);
                    }
                (level ? piece.farFirst : piece.first) = first;
                (level ? piece.farCount : piece.count) = static_cast<u32>(indices.size()) - first;
                grow(list.box, piece.box.low, piece.box.high);
            }
            if(!level)
                list.count = static_cast<u32>(indices.size());// rays meet the finer one only
        }
        const VkBufferUsageFlags rays = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
        list.vertices = upload(&out[0], out.size() * sizeof(Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | rays);
        list.indices = upload(&indices[0], indices.size() * 4u, VK_BUFFER_USAGE_INDEX_BUFFER_BIT | rays);
        list.far = upload(&far[0], far.size() * sizeof(Bumps::Far), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        list.rays = NULL;
        list.backdrop = sBackdrop;
        list.gloss = sGloss;
        list.deep = sDeep;
        list.corners = static_cast<u32>(out.size());
        list.pieceCount = static_cast<u32>(ends.size());
    }

    /////////////////////////////////////////////////////////////////////////
    // What rays are traced in

    // Makes or makes again one structure. room is kept for the next time if it is large enough.
    void build(VkCommandBuffer commands, Built& to, const std::vector<VkAccelerationStructureGeometryKHR>& parts, const std::vector<u32>& counts, bool world, Buffer* scratch)
    {
        VkAccelerationStructureBuildGeometryInfoKHR info = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
        info.type = world ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
        info.geometryCount = static_cast<u32>(parts.size());
        info.pGeometries = parts.data();
        VkAccelerationStructureBuildSizesInfoKHR sizes = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
        vkGetAccelerationStructureBuildSizesKHR(sDevice, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, counts.data(), &sizes);
        if(!to.name || to.buffer.size < sizes.accelerationStructureSize)
        {
            const Built old = to;
            if(old.name)
                later([old]() { freeBuilt(old); });
            to.buffer = makeBuffer(sizes.accelerationStructureSize * (world ? 2 : 1), VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, false);
            VkAccelerationStructureCreateInfoKHR make = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
            make.buffer = to.buffer.name;
            make.size = to.buffer.size;
            make.type = info.type;
            check(vkCreateAccelerationStructureKHR(sDevice, &make, NULL, &to.name), "rays");
            const VkAccelerationStructureDeviceAddressInfoKHR at = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR, NULL, to.name};
            to.address = vkGetAccelerationStructureDeviceAddressKHR(sDevice, &at);
        }
        Buffer own = {};
        Buffer& work = scratch ? *scratch : own;
        if(work.size < sizes.buildScratchSize + sScratchAlign)
        {
            const Buffer old = work;
            if(old.name)
                later([old]() { freeBuffer(old); });
            work = makeBuffer(sizes.buildScratchSize * (world ? 2 : 1) + sScratchAlign, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false);
        }
        info.dstAccelerationStructure = to.name;
        info.scratchData.deviceAddress = (work.address + sScratchAlign - 1) / sScratchAlign * sScratchAlign;
        std::vector<VkAccelerationStructureBuildRangeInfoKHR> ranges(parts.size());
        for(size_t i = 0; i < parts.size(); ++i)
            ranges[i].primitiveCount = counts[i];
        const VkAccelerationStructureBuildRangeInfoKHR* const range = ranges.data();
        vkCmdBuildAccelerationStructuresKHR(commands, 1, &info, &range);
        if(!scratch)
            later([own]() { freeBuffer(own); });
    }

    VkAccelerationStructureGeometryKHR shapeOf(const List& list, bool seeThrough)
    {
        VkAccelerationStructureGeometryKHR shape = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
        shape.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
        shape.flags = seeThrough ? 0 : VK_GEOMETRY_OPAQUE_BIT_KHR;
        VkAccelerationStructureGeometryTrianglesDataKHR& t = shape.geometry.triangles;
        t.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
        t.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
        t.vertexData.deviceAddress = list.vertices->address;
        t.vertexStride = sizeof(Vertex);
        t.maxVertex = list.corners - 1;
        t.indexType = VK_INDEX_TYPE_UINT32;
        t.indexData.deviceAddress = list.indices->address;
        return shape;
    }

    void forgetTrack()
    {
        sTrackBuilt.clear();
        for(int i = 0; i < 2; ++i)
        {
            if(Built* const old = sTrackRays[i])
                later([old]() { freeBuilt(*old); delete old; });
            sTrackRays[i] = NULL;
        }
    }

    // All that is in this frame's world. The address of the list of things is returned, or 0 if there is no world.
    u64 buildWorld(VkCommandBuffer commands)
    {
        if(sTrack.empty())
            return 0;
        bool built = false;
        const u32 ground = static_cast<u32>(sTrack.size());
        sTrack.insert(sTrack.end(), sSky.begin(), sSky.end());
        if(!(sTrack == sTrackBuilt) || ground != sTrackParts)
        {
            forgetTrack();
            for(u32 k = 0; k < 2; ++k)
            {
                std::vector<VkAccelerationStructureGeometryKHR> parts;
                std::vector<u32> counts;
                for(size_t i = k ? ground : 0; i < (k ? sTrack.size() : ground); ++i)
                {
                    parts.push_back(shapeOf(*sTrack[i].list, sTrack[i].seeThrough));
                    counts.push_back(sTrack[i].list->count / 3u);
                }
                if(parts.empty())
                    continue;
                sTrackRays[k] = new Built();
                build(commands, *sTrackRays[k], parts, counts, false, NULL);
            }
            sTrackParts = ground;
            sTrackBuilt = sTrack;
            built = true;
            SYS_Report("rays: a track of %u parts and a sky of %u", ground, static_cast<unsigned int>(sTrack.size()) - ground);
        }
        for(size_t i = 0; i < sCars.size(); ++i)
        {
            List* const list = const_cast<List*>(sCars[i].list);
            if(list->rays)
                continue;
            list->rays = new Built();
            build(commands, *list->rays, std::vector<VkAccelerationStructureGeometryKHR>(1, shapeOf(*list, false)), std::vector<u32>(1, list->count / 3u), false, NULL);
            built = true;
        }
        if(built)
            wait(commands);

        VkDeviceSize thingsAt, instancesAt;
        Thing* const things = reinterpret_cast<Thing*>(room((sTrack.size() + sCars.size()) * sizeof(Thing), 16, thingsAt));
        VkAccelerationStructureInstanceKHR* const instances = reinterpret_cast<VkAccelerationStructureInstanceKHR*>(room((sCars.size() + 2) * sizeof(VkAccelerationStructureInstanceKHR), 16, instancesAt));
        if(!things || !instances)
            return 0;
        for(size_t i = 0; i < sTrack.size(); ++i)
        {
            const Thing thing = {sTrack[i].list->vertices->address, sTrack[i].list->indices->address, sTrack[i].picture, 0, {1.0f, 1.0f, 1.0f}, 0};
            things[i] = thing;
        }
        u32 count = 0;
        for(size_t i = 0; i < sCars.size() + 2; ++i)
        {
            VkAccelerationStructureInstanceKHR one = {};
            if(i < 2 && !sTrackRays[i])
                continue;
            const bool car = i >= 2;
            memcpy(&one.transform, car ? sCars[i - 2].model : sTrackModel, sizeof(one.transform));
            one.instanceCustomIndex = car ? static_cast<u32>(sTrack.size() + i - 2) : i ? ground : 0;
            one.mask = car ? 2 : i ? 4 : 1;// as shaders/trace.comp asks for them
            one.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
            one.accelerationStructureReference = car ? sCars[i - 2].list->rays->address : sTrackRays[i]->address;
            instances[count++] = one;
            if(car)
                things[sTrack.size() + i - 2] = sCars[i - 2].thing;
        }
        VkAccelerationStructureGeometryKHR shape = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
        shape.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
        shape.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
        shape.geometry.instances.data.deviceAddress = frame().ring.address + instancesAt;
        Frame& f = frame();
        const VkAccelerationStructureKHR before = f.world.name;
        build(commands, f.world, std::vector<VkAccelerationStructureGeometryKHR>(1, shape), std::vector<u32>(1, count), true, &f.scratch);
        if(f.world.name != before)
        {
            VkWriteDescriptorSetAccelerationStructureKHR world = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR, NULL, 1, &f.world.name};
            VkWriteDescriptorSet write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, &world};
            write.dstSet = sSets[sFrame % kFrames];
            write.dstBinding = 3;
            write.descriptorCount = 1;
            write.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
            vkUpdateDescriptorSets(sDevice, 1, &write, 0, NULL);
        }
        wait(commands);
        return f.ring.address + thingsAt;
    }

    /////////////////////////////////////////////////////////////////////////
    // Drawing what was written down

    void beginPass(VkCommandBuffer commands, const Image& colour, const Image* resolve, const Image& depth, u32 w, u32 h, const f32 clear[4])
    {
        VkRenderingAttachmentInfo c = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}, d = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        c.imageView = colour.view;
        c.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        c.loadOp = d.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        c.storeOp = resolve ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
        if(resolve)
        {
            c.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
            c.resolveImageView = resolve->view;
            c.resolveImageLayout = VK_IMAGE_LAYOUT_GENERAL;
        }
        memcpy(c.clearValue.color.float32, clear, 16);
        d.imageView = depth.view;
        d.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        d.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        d.clearValue.depthStencil.depth = 1.0f;
        VkRenderingInfo info = {VK_STRUCTURE_TYPE_RENDERING_INFO};
        info.renderArea.extent = {w, h};
        info.layerCount = 1;
        info.colorAttachmentCount = 1;
        info.pColorAttachments = &c;
        info.pDepthAttachment = &d;
        vkCmdBeginRendering(commands, &info);
    }

    void setDepth(VkCommandBuffer commands, bool test, bool write, VkCompareOp compare)
    {
        vkCmdSetDepthTestEnable(commands, test);
        vkCmdSetDepthWriteEnable(commands, write);
        vkCmdSetDepthCompareOp(commands, compare);
    }

    enum Pass { FirstPass, DepthPass, WholePass };
    void drawAll(VkCommandBuffer commands, Pass pass, u64 things)
    {
        const VkShaderStageFlags both = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        const VkRect2D whole = {{0, 0}, {sWidth, sHeight}};
        vkCmdSetScissor(commands, 0, 1, &whole);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, sDrawLayout, 0, 1, &sSets[sFrame % kFrames], 0, NULL);
        u64 push = 0;
        VkPipeline now = VK_NULL_HANDLE;
        for(size_t i = 0; i < sDraws.size(); ++i)
        {
            Draw d = sDraws[i];
            if(pass != WholePass && (!d.world || d.blend || d.shade < RayShade))
                continue;
            if(!things && d.shade >= RayShade)
                d.shade = NoShade;
            const VkPipeline pipeline = pass == FirstPass ? firstPipeline(d.lit) : pass == DepthPass ? depthPipeline(d.lit) : pipelineFor(d);
            if(pipeline != now)
                vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
            now = pipeline;
            // Upside down, as OpenGL's and the consoles' pictures are to Vulkan's.
            const VkViewport view = {d.view[0], d.view[1] + d.view[3], d.view[2], -d.view[3], 0.0f, 1.0f};
            vkCmdSetViewport(commands, 0, 1, &view);
            setDepth(commands, d.depthTest, d.depthWrite, static_cast<VkCompareOp>(d.compare));// GX counts them alike
            push = d.constants;
            vkCmdPushConstants(commands, sDrawLayout, both, 0, sizeof(push), &push);
            vkCmdBindVertexBuffers(commands, 0, 1, &d.vertices, &d.at);
            if(d.indices)
                vkCmdBindIndexBuffer(commands, d.indices->name, 0, VK_INDEX_TYPE_UINT32);
            for(u32 r = d.firstRun; r < d.firstRun + d.runs; ++r)
            {
                if(d.indices)
                    vkCmdDrawIndexed(commands, sRuns[r].count, 1, sRuns[r].first, 0, 0);
                else
                    vkCmdDraw(commands, sRuns[r].count, 1, sRuns[r].first, 0);
                ++sLoad.draws;
                sLoad.triangles += sRuns[r].count / 3u;
            }
        }
    }

    void traceLight(VkCommandBuffer commands, u64 things)
    {
        const f32 nothing[4] = {};
        turn(commands, sFirst.name, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        turn(commands, sFirstDepth.name, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, true);
        beginPass(commands, sFirst, NULL, sFirstDepth, sWidth, sHeight, nothing);
        drawAll(commands, FirstPass, things);
        vkCmdEndRendering(commands);
        wait(commands);
        stamp(commands, 2);

        struct { u64 things; f32 eye[4], sun[4]; s32 rays[4]; f32 tune[4], sky[4], up[4]; u64 lamps; s32 lampCount, relit; } push = {};
        push.things = things;
        push.eye[0] = sEye[0][0];
        push.eye[1] = sEye[1][1];
        push.eye[2] = sEye[0][2];
        push.eye[3] = sEye[1][2];
        const bool shines = findSun(push.sun);
        push.sun[3] = 0.012f;// how large the sun is: its radius at a distance of 1
        const bool full = sRays > 1;
        // Shadows keep enough rays at every level: a second one only goes out where the first two disagree, so they cost little.
        push.rays[0] = shines && (!full || sDay.sun[0] > 0.0f) ? (sSpare > 1 ? 4 : 6) : 0;
        push.rays[1] = !full ? 4 : sSpare > 1 ? 2 : sSpare ? 4 : 6;
        push.rays[2] = (full ? 1 : 0) | (sSpare > 2 ? 2 : 0) | (sSpare ? 4 : 0);// 2: only every fourth pixel sends rays in a frame, instead of every other; 4: fewer rays to the lamps
        const bool light = full;
        push.relit = light ? sGain > 1.7f ? 1 : 2 : 0;// 2: what the lamps give is in the painted light, and they are only for the cars' shadows
        push.rays[3] = static_cast<s32>(sFrame & 63);
        {
            // The nearest ones, in the camera's space.
            std::vector<std::pair<f32, Lamp> > near;
            for(size_t i = 0; i < sLamps.size(); ++i)
            {
                Lamp l = sLamps[i];
                f32 away = 0.0f;
                for(int r = 0; r < 3; ++r)
                {
                    l.at[r] = sTrackModel[r][0] * sLamps[i].at[0] + sTrackModel[r][1] * sLamps[i].at[1] + sTrackModel[r][2] * sLamps[i].at[2] + sTrackModel[r][3];
                    away += l.at[r] * l.at[r];
                }
                if(l.at[2] < 180.0f && away < 900.0f * 900.0f)
                    near.push_back(std::make_pair(away, l));
            }
            const size_t most = std::min<size_t>(near.size(), 40);
            std::partial_sort(near.begin(), near.begin() + most, near.end(), [](const std::pair<f32, Lamp>& a, const std::pair<f32, Lamp>& b) { return a.first < b.first; });
            VkDeviceSize lampsAt;
            // What goes before them is as shaders/common.glsl has it.
            struct Head { f32 sun[3], sky, painted[2], pad[2]; };
            if(u8* const to = room(sizeof(Head) + most * sizeof(Lamp), 16, lampsAt))
            {
                Head& head = *reinterpret_cast<Head*>(to);
                for(int k = 0; k < 3; ++k)
                    head.sun[k] = sDay.sun[k] * sTune[XenosVideo::Sunlight];
                head.sky = sDay.sky * sTune[XenosVideo::Skylight];
                memcpy(head.painted, sDay.painted, sizeof(head.painted));
                for(size_t i = 0; i < most; ++i)
                {
                    Lamp& l = reinterpret_cast<Lamp*>(to + sizeof(Head))[i];
                    l = near[i].second;
                    for(int k = 0; k < 3 && light; ++k)
                        l.colour[k] *= sTune[XenosVideo::Lamplight];
                }
                push.lamps = frame().ring.address + lampsAt;
                push.lampCount = static_cast<s32>(most);
            }
            else
                push.relit = 0;
        }
        memcpy(push.sky, sClear, 12);
        push.sky[3] = sFogSpeed;
        for(int k = 0; k < 3; ++k)
            push.up[k] = sTrackModel[k][1];
        push.up[3] = 45.0f;// how far the dark between large things reaches
        push.tune[0] = 0.72f;// how much a car takes of the sun, and the track itself
        push.tune[1] = 0.58f;
        push.tune[2] = 0.75f;// how dark it gets between near things, and how near that is
        push.tune[3] = 9.0f;
        for(int k = 0; k < 3; ++k)
            push.tune[k] = std::min(push.tune[k] * sTune[XenosVideo::Shade], 1.0f);
        if(push.relit)
        {
            push.tune[0] = sTune[XenosVideo::Mirrors];// other things there: see trace.comp
            push.tune[1] = sTune[XenosVideo::Shade];
        }
        const VkShaderStageFlags stage = VK_SHADER_STAGE_COMPUTE_BIT;
        const VkDescriptorSet sets[2] = {sSets[sFrame % kFrames], sTraceSets[0]};
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, sTraceLayout, 0, 2, sets, 0, NULL);
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, sTrace);
        vkCmdPushConstants(commands, sTraceLayout, stage, 0, sizeof(push), &push);
        const u32 across = (sWidth + 7) / 8, down = (sHeight + 7) / 8;
        vkCmdDispatch(commands, across, down, 1);
        stamp(commands, 3);
        // Together with the frames before: out of the first picture into the second.
        {
            struct { f32 was[3][4], eye[4], pastEye[4]; s32 valid, bounced; } gather = {};
            // Back into the track's space and out of it as it was then; it is only turned and moved.
            for(int row = 0; row < 3; ++row)
            {
                for(int col = 0; col < 3; ++col)
                    for(int k = 0; k < 3; ++k)
                        gather.was[row][col] += sPastModel[row][k] * sTrackModel[col][k];
                gather.was[row][3] = sPastModel[row][3];
                for(int k = 0; k < 3; ++k)
                    gather.was[row][3] -= gather.was[row][k] * sTrackModel[k][3];
            }
            memcpy(gather.eye, push.eye, sizeof(gather.eye));
            memcpy(gather.pastEye, sPastEye, sizeof(gather.pastEye));
            gather.valid = sPastValid && sPastBounced == light;
            gather.bounced = light;
            wait(commands);
            vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, sGather);
            vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, sTraceLayout, 1, 1, &sTraceSets[1], 0, NULL);
            vkCmdPushConstants(commands, sTraceLayout, stage, 0, sizeof(gather), &gather);
            vkCmdDispatch(commands, across, down, 1);
            wait(commands);
            const VkImage from[3] = {sFirst.name, sFound[1].name, sBounce[1].name}, to[3] = {sPastFirst.name, sPastLight.name, sPastBounce.name};
            VkImageCopy copy = {};
            copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            copy.extent = {sWidth, sHeight, 1};
            for(int k = 0; k < (light ? 3 : 2); ++k)
                vkCmdCopyImage(commands, from[k], VK_IMAGE_LAYOUT_GENERAL, to[k], VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
            memcpy(sPastModel, sTrackModel, sizeof(Mtx));
            memcpy(sPastEye, push.eye, sizeof(sPastEye));
            sPastValid = true;
            sPastBounced = light;
        }
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, sSmoothing);
        // Every step is odd: rays went from every other pixel, and an even one would never bring the two kinds together.
        // It ends in the second picture, for shadows after two turns, for light from all round after two more.
        for(s32 i = 0; i < (light ? 4 : 2); ++i)
        {
            wait(commands);
            struct { s32 step, bounced, only, pad; f32 eye[4]; } smooth = {2 * i + 1, light, i >= 2, 0, {push.eye[0], push.eye[1], push.eye[2], push.eye[3]}};
            vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, sTraceLayout, 1, 1, &sTraceSets[i & 1 ? 1 : 2], 0, NULL);
            vkCmdPushConstants(commands, sTraceLayout, stage, 0, sizeof(smooth), &smooth);
            vkCmdDispatch(commands, across, down, 1);
        }
        wait(commands);
        stamp(commands, 4);
    }

    // A caster into one part of the picture: its square's left edge and side, and the scale and offset onto it.
    void drawCaster(VkCommandBuffer commands, const Caster& caster, u32 left, u32 side, f32 scale, f32 x, f32 y)
    {
        f32 c[4][4] = {};
        for(int col = 0; col < 4; ++col)
        {
            const f32 one = col == 3 ? 1.0f : 0.0f;
            const f32 across = (caster.light[0][col] * scale + one * x) * side + one * left;
            const f32 down = (caster.light[1][col] * scale + one * y) * side;
            c[col][0] = across * 2.0f / kSunWidth - one;
            c[col][1] = down * 2.0f / kSunHeight - one;
            c[col][2] = caster.light[2][col];
            c[col][3] = one;
        }
        vkCmdPushConstants(commands, sDrawLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(c), c);
        const VkDeviceSize none = 0;
        vkCmdBindVertexBuffers(commands, 0, 1, &caster.list->vertices->name, &none);
        vkCmdBindIndexBuffer(commands, caster.list->indices->name, 0, VK_INDEX_TYPE_UINT32);
        vkCmdDrawIndexed(commands, caster.list->count, 1, 0, 0, 0);
    }

    void drawSun(VkCommandBuffer commands)
    {
        const f32 nothing[4] = {};
        turn(commands, sSun.picture.name, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        turn(commands, sSun.depth.name, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, true);
        beginPass(commands, sSun.picture, NULL, sSun.depth, kSunWidth, kSunHeight, nothing);
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, sSunPipeline);
        const VkViewport view = {0.0f, 0.0f, static_cast<f32>(kSunWidth), static_cast<f32>(kSunHeight), 0.0f, 1.0f};
        vkCmdSetViewport(commands, 0, 1, &view);
        setDepth(commands, true, true, VK_COMPARE_OP_LESS);
        // An empty edge, as what lies outside takes its colour from there.
        const VkRect2D wide = {{4, 4}, {kWide - 8, kWide - 8}}, fine = {{static_cast<s32>(kWide) + 4, 4}, {kFine - 8, kFine - 8}};
        vkCmdSetScissor(commands, 0, 1, &wide);
        for(size_t i = 0; i < sSun.casters.size(); ++i)
            drawCaster(commands, sSun.casters[i], 0, kWide, 1.0f, 0.0f, 0.0f);
        vkCmdSetScissor(commands, 0, 1, &fine);
        for(size_t i = 0; i < sSun.casters.size(); ++i)
        {
            const f32 x = sSun.casters[i].light[0][3] * sSun.fine[0] + sSun.fine[1], y = sSun.casters[i].light[1][3] * sSun.fine[0] + sSun.fine[2];
            if(x > -1.0f && x < 2.0f && y > -1.0f && y < 2.0f)
                drawCaster(commands, sSun.casters[i], kWide, kFine, sSun.fine[0], sSun.fine[1], sSun.fine[2]);
        }
        vkCmdEndRendering(commands);
        wait(commands);
    }

    void endFrame()
    {
        if(!sDrawing)
            return;
        flushPending();
        finishSetup();
        Frame& f = frame();
        if(sChainOld || !sChain)
            makeChain();
        u32 image = 0;
        bool shown = !sChainOld && sChain;
        if(shown)
        {
            const VkResult got = vkAcquireNextImageKHR(sDevice, sChain, UINT64_MAX, f.shown, VK_NULL_HANDLE, &image);
            if(got == VK_ERROR_OUT_OF_DATE_KHR)
                shown = false;
            else
                check(got, "next picture");
            if(got != VK_SUCCESS)
                sChainOld = true;
        }
        const VkCommandBuffer commands = f.commands;
        begin(commands);
        vkCmdResetQueryPool(commands, f.times, 0, kTimes);
        vkCmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, f.times, 0);
        wait(commands);
        u64 things = 0;
        if(tracing() && sHasEye)
            things = buildWorld(commands);
        if(things)
        {
            stamp(commands, 1);
            traceLight(commands, things);
        }
        else
        {
            if(sSun.pending)
                drawSun(commands);
            for(u32 i = 1; i < 5; ++i)
                stamp(commands, i);
        }
        turn(commands, sPicture.name, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        turn(commands, sDepth.name, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, true);
        if(sSamples > 1)
            turn(commands, sColour.name, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        beginPass(commands, sSamples > 1 ? sColour : sPicture, sSamples > 1 ? &sPicture : NULL, sDepth, sWidth, sHeight, sClear);
        // What lies behind something else is not worth its colour: only depth first.
        if(things)
            drawAll(commands, DepthPass, things);
        drawAll(commands, WholePass, things);
        vkCmdEndRendering(commands);
        wait(commands);
        stamp(commands, 5);
        const bool save = pcWantsPicture();
        Buffer saved = {};
        if(save)
        {
            saved = makeBuffer(static_cast<VkDeviceSize>(sWidth) * sHeight * 4u, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
            VkBufferImageCopy copy = {};
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            copy.imageExtent = {sWidth, sHeight, 1};
            vkCmdCopyImageToBuffer(commands, sPicture.name, VK_IMAGE_LAYOUT_GENERAL, saved.name, 1, &copy);
            wait(commands);
        }
        if(shown)
        {
            const VkImage screen = sChainImages[image];
            turn(commands, screen, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            const VkClearColorValue black = {{0.0f, 0.0f, 0.0f, 1.0f}};
            const VkImageSubresourceRange all = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(commands, screen, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &all);
            wait(commands);
            const s32 w = std::min(static_cast<s32>(sWidth), sWindowWidth), h = std::min(static_cast<s32>(sHeight), sWindowHeight), x = (sWindowWidth - w) / 2, y = (sWindowHeight - h) / 2;
            VkImageBlit blit = {};
            blit.srcSubresource = blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            blit.srcOffsets[1] = {static_cast<s32>(sWidth), static_cast<s32>(sHeight), 1};
            blit.dstOffsets[0] = {x, y, 0};
            blit.dstOffsets[1] = {x + w, y + h, 1};
            vkCmdBlitImage(commands, sPicture.name, VK_IMAGE_LAYOUT_GENERAL, screen, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
            turn(commands, screen, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        }
        stamp(commands, 6);
        check(vkEndCommandBuffer(commands), "frame");
        f.timed = true;
        vkResetFences(sDevice, 1, &f.done);
        VkCommandBufferSubmitInfo what = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        what.commandBuffer = commands;
        VkSemaphoreSubmitInfo before = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO}, after = before;
        before.semaphore = f.shown;
        before.stageMask = after.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        VkSubmitInfo2 submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        submit.commandBufferInfoCount = 1;
        submit.pCommandBufferInfos = &what;
        if(shown)
        {
            after.semaphore = sChainReady[image];
            submit.waitSemaphoreInfoCount = submit.signalSemaphoreInfoCount = 1;
            submit.pWaitSemaphoreInfos = &before;
            submit.pSignalSemaphoreInfos = &after;
        }
        check(vkQueueSubmit2(sQueue, 1, &submit, f.done), "frame");
        const u64 start = gettime();
        if(shown)
        {
            VkPresentInfoKHR present = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
            present.waitSemaphoreCount = 1;
            present.pWaitSemaphores = &sChainReady[image];
            present.swapchainCount = 1;
            present.pSwapchains = &sChain;
            present.pImageIndices = &image;
            const VkResult result = vkQueuePresentKHR(sQueue, &present);
            if(result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
                sChainOld = true;
            else
                check(result, "showing");
        }
        if(save)
        {
            vkQueueWaitIdle(sQueue);
            pcSavePicture(saved.memory.mapped, sWidth, sHeight);
            freeBuffer(saved);
        }
        sSun.pending = false;
        // The game takes one step a frame, 60 a second, whatever the screen does. With a screen that does 60 itself, this
        // only holds back one that does not wait for it.
        u64 now = gettime();
        sNext60 += 16667;
        if(now > sNext60 + 50000)
            sNext60 = now;
        const u64 until = sNext60 - (sInStep ? 4000 : 0);
        while(now < until)
        {
            if(until - now > 2000)
                SDL_Delay(static_cast<Uint32>((until - now - 1000) / 1000));
            now = gettime();
        }
        sWaited += now - start;
        sDrawing = false;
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

    /////////////////////////////////////////////////////////////////////////
    // Start

    bool openCard()
    {
        const PFN_vkGetInstanceProcAddr find = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
        const PFN_vkCreateInstance create = find ? reinterpret_cast<PFN_vkCreateInstance>(find(NULL, "vkCreateInstance")) : NULL;
        unsigned int count = 0;
        if(!create || !SDL_Vulkan_GetInstanceExtensions(sWindow, &count, NULL))
            return false;
        std::vector<const char*> wanted(count);
        SDL_Vulkan_GetInstanceExtensions(sWindow, &count, wanted.data());
        VkApplicationInfo about = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
        about.pApplicationName = "Powerslide";
        about.apiVersion = VK_API_VERSION_1_3;
        VkInstanceCreateInfo info = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        info.pApplicationInfo = &about;
        info.enabledExtensionCount = count;
        info.ppEnabledExtensionNames = wanted.data();
        const char* const checker = "VK_LAYER_KHRONOS_validation";
        info.ppEnabledLayerNames = &checker;
        info.enabledLayerCount = SDL_getenv("POWERSLIDE_CHECK") ? 1 : 0;
        if(create(&info, NULL, &sInstance) != VK_SUCCESS)
            return false;
#define X(name) name = reinterpret_cast<PFN_##name>(find(sInstance, #name)); if(!name) { SYS_Report("video: no %s", #name); return false; }
        VK_OF_INSTANCE(X)
#undef X
        if(!SDL_Vulkan_CreateSurface(sWindow, sInstance, &sSurface))
            return false;

        // The best card that can show pictures in this window: with rays before without, a card of its own before one in the processor.
        vkEnumeratePhysicalDevices(sInstance, &count, NULL);
        std::vector<VkPhysicalDevice> cards(count);
        vkEnumeratePhysicalDevices(sInstance, &count, cards.data());
        int best = -1;
        for(size_t c = 0; c < cards.size(); ++c)
        {
            VkPhysicalDeviceProperties2 about2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
            vkGetPhysicalDeviceProperties2(cards[c], &about2);
            const VkPhysicalDeviceProperties& p = about2.properties;
            vkGetPhysicalDeviceQueueFamilyProperties(cards[c], &count, NULL);
            std::vector<VkQueueFamilyProperties> families(count);
            vkGetPhysicalDeviceQueueFamilyProperties(cards[c], &count, families.data());
            int family = -1;
            for(u32 i = count; i-- > 0;)
            {
                VkBool32 shows = VK_FALSE;
                vkGetPhysicalDeviceSurfaceSupportKHR(cards[c], i, sSurface, &shows);
                if(shows && (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (families[i].queueFlags & VK_QUEUE_COMPUTE_BIT))
                    family = i;
            }
            vkEnumerateDeviceExtensionProperties(cards[c], NULL, &count, NULL);
            std::vector<VkExtensionProperties> has(count);
            vkEnumerateDeviceExtensionProperties(cards[c], NULL, &count, has.data());
            const auto with = [&has](const char* name)
            {
                for(size_t i = 0; i < has.size(); ++i)
                    if(!strcmp(has[i].extensionName, name))
                        return true;
                return false;
            };
            bool rays = with(VK_KHR_RAY_QUERY_EXTENSION_NAME) && with(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) && with(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
            VkPhysicalDeviceRayQueryFeaturesKHR query = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
            VkPhysicalDeviceAccelerationStructureFeaturesKHR structure = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, &query};
            VkPhysicalDeviceFeatures2 can = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, rays ? &structure : NULL};
            if(p.apiVersion >= VK_API_VERSION_1_1)
                vkGetPhysicalDeviceFeatures2(cards[c], &can);
            rays = rays && query.rayQuery && structure.accelerationStructure && structure.descriptorBindingAccelerationStructureUpdateAfterBind;
            SYS_Report("video: found %s, Vulkan %u.%u%s", p.deviceName, VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion), rays ? ", ray tracing" : "");
            if(family < 0 || p.apiVersion < VK_API_VERSION_1_3 || !with(VK_KHR_SWAPCHAIN_EXTENSION_NAME))
                continue;
            const int score = (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? 0 : 4) + (rays ? 2 : 0) + (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 1 : 0);
            if(score <= best)
                continue;
            best = score;
            sCard = cards[c];
            sFamily = family;
            sCanTrace = rays;
            sPartly = with("VK_KHR_portability_subset");
            sMostSamples = p.limits.framebufferColorSampleCounts & p.limits.framebufferDepthSampleCounts;
            sMostAnisotropy = can.features.samplerAnisotropy ? std::min(p.limits.maxSamplerAnisotropy, 16.0f) : 1.0f;
            sTick = p.limits.timestampPeriod;
        }
        if(best < 0)
            return false;
        if(SDL_getenv("POWERSLIDE_NO_RAYS"))
            sCanTrace = false;

        vkGetPhysicalDeviceMemoryProperties(sCard, &sMemories);
        if(sCanTrace)
        {
            VkPhysicalDeviceAccelerationStructurePropertiesKHR rays = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
            VkPhysicalDeviceProperties2 about2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &rays};
            vkGetPhysicalDeviceProperties2(sCard, &about2);
            sScratchAlign = std::max(rays.minAccelerationStructureScratchOffsetAlignment, 1u);
        }
        VkPhysicalDeviceVulkan12Properties most = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
        VkPhysicalDeviceProperties2 about3 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &most};
        vkGetPhysicalDeviceProperties2(sCard, &about3);
        const u32 room = std::min(std::min(most.maxPerStageDescriptorUpdateAfterBindSamplers, most.maxPerStageDescriptorUpdateAfterBindSampledImages),
            std::min(most.maxDescriptorSetUpdateAfterBindSamplers, most.maxDescriptorSetUpdateAfterBindSampledImages));
        sMostPictures = std::min(kMaxPictures, room > 24 ? room - 8 : 16u);
        SYS_Report("video: room for %u pictures", sMostPictures);
        const f32 one = 1.0f;
        VkDeviceQueueCreateInfo queue = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        queue.queueFamilyIndex = sFamily;
        queue.queueCount = 1;
        queue.pQueuePriorities = &one;
        VkPhysicalDeviceRayQueryFeaturesKHR query = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR, NULL, VK_TRUE};
        VkPhysicalDeviceAccelerationStructureFeaturesKHR structure = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, &query};
        structure.accelerationStructure = structure.descriptorBindingAccelerationStructureUpdateAfterBind = VK_TRUE;
        VkPhysicalDeviceVulkan13Features three = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, sCanTrace ? &structure : NULL};
        three.synchronization2 = three.dynamicRendering = VK_TRUE;
        VkPhysicalDeviceVulkan12Features two = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &three};
        two.descriptorIndexing = two.runtimeDescriptorArray = two.descriptorBindingPartiallyBound = two.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
        two.shaderSampledImageArrayNonUniformIndexing = two.bufferDeviceAddress = two.scalarBlockLayout = VK_TRUE;
        VkPhysicalDeviceFeatures2 features = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &two};
        features.features.samplerAnisotropy = sMostAnisotropy > 1.0f;
        features.features.shaderInt64 = VK_TRUE;
        std::vector<const char*> extensions(1, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        if(sCanTrace)
        {
            extensions.push_back(VK_KHR_RAY_QUERY_EXTENSION_NAME);
            extensions.push_back(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME);
            extensions.push_back(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
        }
        if(sPartly)
            extensions.push_back("VK_KHR_portability_subset");
        VkDeviceCreateInfo device = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &features};
        device.queueCreateInfoCount = 1;
        device.pQueueCreateInfos = &queue;
        device.enabledExtensionCount = static_cast<u32>(extensions.size());
        device.ppEnabledExtensionNames = extensions.data();
        const VkResult made = vkCreateDevice(sCard, &device, NULL, &sDevice);
        if(made != VK_SUCCESS)
        {
            SYS_Report("video: the card does not open: %d", static_cast<int>(made));
            return false;
        }
#define X(name) name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(sDevice, #name)); if(!name) { SYS_Report("video: no %s", #name); return false; }
        VK_OF_DEVICE(X)
        if(sCanTrace)
        {
            VK_OF_RAYS(X)
        }
#undef X
        vkGetDeviceQueue(sDevice, sFamily, 0, &sQueue);

        if(!sInStep)
        {
            vkGetPhysicalDeviceSurfacePresentModesKHR(sCard, sSurface, &count, NULL);
            std::vector<VkPresentModeKHR> modes(count);
            vkGetPhysicalDeviceSurfacePresentModesKHR(sCard, sSurface, &count, modes.data());
            for(u32 i = 0; i < count; ++i)
                if(modes[i] == VK_PRESENT_MODE_MAILBOX_KHR || (modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR && sPresentMode != VK_PRESENT_MODE_MAILBOX_KHR))
                    sPresentMode = modes[i];
        }
        return true;
    }

    VkSampler makeSampler(VkFilter filter, bool mipmaps, bool repeatS, bool repeatT)
    {
        VkSamplerCreateInfo info = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        info.magFilter = info.minFilter = filter;
        info.mipmapMode = mipmaps ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        info.addressModeU = repeatS ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.addressModeV = repeatT ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.maxLod = mipmaps ? VK_LOD_CLAMP_NONE : 0.0f;
        // The road is seen at a flat angle. The Wii could not afford this.
        info.anisotropyEnable = mipmaps && sMostAnisotropy > 1.0f;
        info.maxAnisotropy = sMostAnisotropy;
        VkSampler made;
        check(vkCreateSampler(sDevice, &info, NULL, &made), "sampler");
        return made;
    }

    void makeEverything()
    {
        for(int kind = 0; kind < 3; ++kind)
            for(int s = 0; s < 2; ++s)
                for(int t = 0; t < 2; ++t)
                    sSamplers[kind][s][t] = makeSampler(kind == 2 ? VK_FILTER_NEAREST : VK_FILTER_LINEAR, kind == 1, s != 0, t != 0);
        sSmooth = sSamplers[0][0][0];
        sNearest = sSamplers[2][0][0];

        const VkShaderStageFlags all = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;
        const VkDescriptorSetLayoutBinding bindings[6] = {{5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, all, NULL}, {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, sMostPictures, all, NULL}, {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, all, NULL},
            {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, all, NULL}, {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, all, NULL}, {3, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, all, NULL}};
        const VkDescriptorBindingFlags flag = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT, flags[6] = {flag, flag, flag, flag, flag, flag};
        VkDescriptorSetLayoutBindingFlagsCreateInfo extra = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, NULL, sCanTrace ? 6u : 5u, flags};
        VkDescriptorSetLayoutCreateInfo layout = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &extra, VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT, extra.bindingCount, bindings};
        check(vkCreateDescriptorSetLayout(sDevice, &layout, NULL, &sLayout), "layout");
        const VkDescriptorSetLayoutBinding images[9] = {{6, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, all, NULL}, {7, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, all, NULL}, {8, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, all, NULL}, {4, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, all, NULL}, {5, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, all, NULL}, {0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, all, NULL}, {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, all, NULL}, {2, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, all, NULL},
            {3, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, all, NULL}};
        VkDescriptorSetLayoutCreateInfo compute = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 9, images};
        check(vkCreateDescriptorSetLayout(sDevice, &compute, NULL, &sComputeLayout), "layout");
        const VkDescriptorSetLayout layouts[2] = {sLayout, sComputeLayout};
        const VkPushConstantRange drawn = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 64}, traced = {VK_SHADER_STAGE_COMPUTE_BIT, 0, 120};
        VkPipelineLayoutCreateInfo info = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, layouts, 1, &drawn};
        check(vkCreatePipelineLayout(sDevice, &info, NULL, &sDrawLayout), "layout");
        info.setLayoutCount = 2;
        info.pPushConstantRanges = &traced;
        check(vkCreatePipelineLayout(sDevice, &info, NULL, &sTraceLayout), "layout");

        const VkDescriptorPoolSize sizes[3] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, (sMostPictures + 4) * kFrames}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 27}, {VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, kFrames}};
        VkDescriptorPoolCreateInfo pool = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT, kFrames + 3, sCanTrace ? 3u : 2u, sizes};
        check(vkCreateDescriptorPool(sDevice, &pool, NULL, &sPool), "pool");
        for(u32 i = 0; i < kFrames + 3; ++i)
        {
            VkDescriptorSetAllocateInfo one = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, sPool, 1, i < kFrames ? &sLayout : &sComputeLayout};
            check(vkAllocateDescriptorSets(sDevice, &one, i < kFrames ? &sSets[i] : &sTraceSets[i - kFrames]), "set");
        }
        for(u32 i = sMostPictures; i-- > 0;)
            sFreeSlots.push_back(i);

        const VkCommandPoolCreateInfo commands = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, sFamily};
        check(vkCreateCommandPool(sDevice, &commands, NULL, &sCommands), "commands");
        const VkCommandBufferAllocateInfo buffer = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, sCommands, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
        const VkFenceCreateInfo done = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, NULL, VK_FENCE_CREATE_SIGNALED_BIT}, open = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        const VkSemaphoreCreateInfo semaphore = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        const VkQueryPoolCreateInfo times = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, NULL, 0, VK_QUERY_TYPE_TIMESTAMP, kTimes, 0};
        check(vkAllocateCommandBuffers(sDevice, &buffer, &sSetup.commands), "commands");
        check(vkCreateFence(sDevice, &open, NULL, &sSetup.done), "fence");
        for(u32 i = 0; i < kFrames; ++i)
        {
            Frame& f = sFrames[i];
            check(vkAllocateCommandBuffers(sDevice, &buffer, &f.commands), "commands");
            check(vkCreateFence(sDevice, &done, NULL, &f.done), "fence");
            check(vkCreateSemaphore(sDevice, &semaphore, NULL, &f.shown), "semaphore");
            check(vkCreateQueryPool(sDevice, &times, NULL, &f.times), "times");
            f.ring = makeBuffer(kRingBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                (sCanTrace ? VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR : 0), true, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        }

#define MODULE(name) module(name, sizeof(name))
        sSceneVertex = MODULE(scene_vert);
        sScenePixel = MODULE(scene_frag);
        sSunVertex = MODULE(sun_vert);
        sSunPixel = MODULE(sun_frag);
        if(sCanTrace)
        {
            sFirstPixel = MODULE(first_frag);
            sTrace = makeCompute(trace_comp, sizeof(trace_comp));
            sGather = makeCompute(gather_comp, sizeof(gather_comp));
            sSmoothing = makeCompute(smooth_comp, sizeof(smooth_comp));
        }
#undef MODULE
        const u32 none[4] = {};
        sSunPipeline = makePipeline(sSunVertex, sSunPixel, none, false, 1, VK_FORMAT_R8G8B8A8_UNORM);
        sSun.picture = makeImage(kSunWidth, kSunHeight, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        sSun.depth = makeImage(kSunWidth, kSunHeight, 1, VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
        turn(setup(), sSun.picture.name, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        for(u32 i = 0; i < kFrames; ++i)
            describe(sSets[i], 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, sSun.picture.view, VK_IMAGE_LAYOUT_GENERAL, sSmooth);
    }

    void describeTexture(const Texture& t, bool hard)
    {
        for(u32 i = 0; i < kFrames; ++i)
            describe(sSets[i], 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, t.image.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                sSamplers[hard ? 2 : t.mipmaps ? 1 : 0][t.repeatS][t.repeatT], t.slot);
    }
}

namespace XenosVideo
{
    int width() { return static_cast<int>(sWidth); }
    int height() { return static_cast<int>(sHeight); }
    int antialiasing() { return sAntialiasing; }
    void setAntialiasing(int level) { sAntialiasing = level < 0 ? 0 : level > 2 ? 2 : level; }

    float tune(int which) { return sTune[which]; }
    void setTune(int which, float value) { sTune[which] = std::min(std::max(value, 0.0f), 2.0f); }
    int rayQuality() { return sRayQuality; }
    void setRayQuality(int level) { sRayQuality = level < 0 || level > 4 ? 0 : level; }

    // What was chosen waits in here while the classic look is on. Choosing something else ends that.
    bool realShadows() { return sAsked.shadows; }
    void setRealShadows(bool on) { setClassic(false); sAsked.shadows = on; }
    bool classic() { return sClassic; }
    int chosenRays() { return sClassic ? sChosen.rays : sAsked.rays; }
    bool chosenBumps() { return sClassic ? sChosen.bumps : sAsked.bumps; }
    bool chosenShadows() { return sClassic ? sChosen.shadows : sAsked.shadows; }
    void setClassic(bool on)
    {
        if(on == sClassic)
            return;
        sClassic = on;
        if(on)
            sChosen = sAsked;
        const Look old = {0, false, false};
        sAsked = on ? old : sChosen;
    }

    bool canTrace() { return sCanTrace; }
    int rays() { return sAsked.rays; }
    void setRays(int level) { setClassic(false); sAsked.rays = level < 0 ? 0 : level > 2 ? 2 : level; }

    void keepOrder(bool keep) { sKeepOrder = keep; }
    void surface(bool sky, float gloss, const char* name, const GXTexObj* texture)
    {
        sBackdrop = sky;
        sGloss = gloss;
        sTracking = name != NULL;
        sCover = texture ? static_cast<const Texture*>(texture->xenos) : NULL;
        sDeep = name && !sky && sCover && sCover->relief ? Bumps::deepOf(name) : 0.0f;
    }

    bool bumps() { return sAsked.bumps; }
    void setBumps(bool on) { setClassic(false); sAsked.bumps = on; }

    void sunShown(float to[3])
    {
        if(sDay.at[1] > 0.0f)
            memcpy(to, sDay.at, sizeof(sDay.at));
    }
    bool sunLook(float colour[4])
    {
        const f32 most = std::max(sDay.sun[0], std::max(sDay.sun[1], sDay.sun[2]));
        if(!sRays || !sCanTrace || sDay.shown <= 0.0f || most <= 0.0f)
            return false;
        for(int k = 0; k < 3; ++k)
            colour[k] = sqrtf(sDay.sun[k] / most);
        colour[3] = sDay.shown;
        return true;
    }
    void setDaylight(const char* track)
    {
        for(size_t i = 0; i < sizeof(kDays) / sizeof(kDays[0]); ++i)
            if(!strncmp(track, kDays[i].track, strlen(kDays[i].track)))
            {
                if(strcmp(sDay.track, kDays[i].track))
                    sMatrixChanged = true;
                sDay = kDays[i];
                break;
            }
    }

    void finishTrack(const std::vector<f32>& path, const f32 sun[3])
    {
        sTracking = false;
        if(!sCanTrace || path.size() < 9)
        {
            sRaw.clear();
            return;
        }
        const u64 start = gettime();
        // Each part in groups that lie together first: those are what is later left out of sight, or drawn coarser far away.
        std::vector<Bumps::Part> parts(sRaw.size());
        double lit = 0.0, area = 0.0;
        for(size_t i = 0; i < sRaw.size(); ++i)
            for(size_t k = 0; !sRaw[i].sky && k + 2 < sRaw[i].corners.size(); k += 3)
            {
                const Vertex* const v = &sRaw[i].corners[k];
                const f32 a[3] = {v[1].x - v[0].x, v[1].y - v[0].y, v[1].z - v[0].z}, b[3] = {v[2].x - v[0].x, v[2].y - v[0].y, v[2].z - v[0].z};
                const f32 c[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
                const f32 size = std::min(sqrtf(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]), 2000.0f);// not for the far mountains' sake
                const u32 o = v[0].colour;
                lit += size * ((o >> 24) * 0.3f + (o >> 16 & 255u) * 0.5f + (o >> 8 & 255u) * 0.2f) / 255.0f * (sRaw[i].relief ? sRaw[i].relief->middle : 0.3f);
                area += size;
            }
        const f32 painted = area > 0.0 ? static_cast<f32>(lit / area) : 0.3f;
        sGain = std::min(0.3f / std::max(painted, 0.01f), 4.0f);
        if(sGain < 1.0f)
            sGain *= sGain;// snow is bright enough
        sLamps.clear();
        for(size_t i = 0; i < sRaw.size(); ++i)
            for(size_t k = 0; sRaw[i].gloss < 0.0f && k + 2 < sRaw[i].corners.size(); k += 3)
            {
                const Vertex* const v = &sRaw[i].corners[k];
                Lamp one = {{(v[0].x + v[1].x + v[2].x) / 3.0f, (v[0].y + v[1].y + v[2].y) / 3.0f, (v[0].z + v[1].z + v[2].z) / 3.0f}, 0.0f, {1.0f, 0.9f, 0.75f}, 0.0f};
                const f32 a[3] = {v[1].x - v[0].x, v[1].y - v[0].y, v[1].z - v[0].z}, b[3] = {v[2].x - v[0].x, v[2].y - v[0].y, v[2].z - v[0].z};
                const f32 c[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
                one.size = 0.5f * sqrtf(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
                if(sRaw[i].relief)
                    memcpy(one.colour, sRaw[i].relief->colour, sizeof(one.colour));
                // Triangles that lie together are one lamp; its place is their middle.
                size_t with = 0;
                for(; with < sLamps.size(); ++with)
                {
                    const f32 x = sLamps[with].at[0] - one.at[0], y = sLamps[with].at[1] - one.at[1], z = sLamps[with].at[2] - one.at[2];
                    if(x * x + y * y + z * z < 32.0f * 32.0f)
                        break;
                }
                if(with == sLamps.size())
                    sLamps.push_back(one);
                else
                {
                    Lamp& l = sLamps[with];
                    const f32 share = one.size / std::max(one.size + l.size, 1e-3f);
                    for(int n = 0; n < 3; ++n)
                    {
                        l.at[n] += (one.at[n] - l.at[n]) * share;
                        l.colour[n] += (one.colour[n] - l.colour[n]) * share;
                    }
                    l.size += one.size;
                }
            }
        SYS_Report("rays: painted %.3f bright, bounced light times %.2f, %u lamps", painted, sGain, static_cast<unsigned int>(sLamps.size()));
        if(SDL_getenv("POWERSLIDE_STEPS"))
            for(size_t i = 0; i < sLamps.size(); ++i)
                SYS_Report("lamp %.0f %.0f %.0f size %.0f colour %.2f %.2f %.2f", sLamps[i].at[0], sLamps[i].at[1], sLamps[i].at[2], sLamps[i].size, sLamps[i].colour[0], sLamps[i].colour[1], sLamps[i].colour[2]);
        std::vector<std::vector<u32> > ends(sRaw.size());
        u32 groups = 0;
        for(size_t i = 0; i < sRaw.size(); ++i)
        {
            const std::vector<Vertex>& in = sRaw[i].corners;
            std::vector<u32> order(in.size() / 3u);
            for(size_t k = 0; k < order.size(); ++k)
                order[k] = static_cast<u32>(k);
            Cutter cutter = {in, order, ends[i], 2u};
            if(!order.empty())
                cutter.cut(0, static_cast<u32>(order.size()));
            parts[i].group.resize(order.size());
            for(size_t e = 0, k = 0; e < ends[i].size(); ++e, ++groups)
                for(; k < ends[i][e]; ++k)
                    parts[i].group[k] = groups;
            parts[i].relief = sRaw[i].relief;
            parts[i].deep = sRaw[i].deep;
            parts[i].corners.resize(order.size() * 3u);
            for(size_t k = 0; k < parts[i].corners.size(); ++k)
                memcpy(&parts[i].corners[k], &in[order[k / 3u] * 3u + k % 3u], sizeof(Vertex));
        }
        size_t fewer = 0;
        const size_t triangles = Bumps::make(parts, path, sun, 2.2f, 1200000, fewer);
        if(SDL_getenv("POWERSLIDE_STEPS") && triangles)
        {
            // How far the two versions lie apart, on ground and on walls: shaders/trace.comp has to allow for it.
            std::vector<f32> off[2];
            for(size_t i = 0; i < parts.size(); ++i)
                for(size_t k = 0; k < parts[i].far.size(); ++k)
                {
                    const Bumps::Corner& c = parts[i].corners[k];
                    const Bumps::Far& f = parts[i].far[k];
                    off[abs(static_cast<s8>(c.normal >> 8)) > 90 ? 0 : 1].push_back(sqrtf((c.at[0] - f.at[0]) * (c.at[0] - f.at[0]) + (c.at[1] - f.at[1]) * (c.at[1] - f.at[1]) + (c.at[2] - f.at[2]) * (c.at[2] - f.at[2])));
                }
            for(int k = 0; k < 2; ++k)
                if(!off[k].empty())
                {
                    std::sort(off[k].begin(), off[k].end());
                    SYS_Report("bumps: %s apart %.2f %.2f %.2f %.2f", k ? "walls" : "ground", off[k][off[k].size() / 2], off[k][off[k].size() * 9 / 10], off[k][off[k].size() * 99 / 100], off[k].back());
                }
        }
        const u64 made = gettime();
        for(size_t i = 0; i < parts.size() && fewer; ++i)
        {
            if(parts[i].corners.size() == sRaw[i].corners.size() && parts[i].deep <= 0.0f)
                continue;// as it was
            sBackdrop = sRaw[i].sky;
            sGloss = sRaw[i].gloss;
            sDeep = sRaw[i].deep;
            List* const fine = new List();
            buildFine(*fine, ends[i], parts[i]);
            sFine[sRaw[i].vertices] = fine;
        }
        sBackdrop = false;
        sGloss = sDeep = 0.0f;
        sRaw.clear();
        SYS_Report("bumps: %u triangles, %u far away, %u ms to shape and %u ms to store", static_cast<unsigned int>(triangles), static_cast<unsigned int>(fewer), static_cast<unsigned int>((made - start) / 1000u), static_cast<unsigned int>((gettime() - made) / 1000u));
    }

    Load load()
    {
        const Load all = sLoad;
        sLoad = Load();
        return all;
    }

    void startShadows(const f32 light[3][4], const f32 fine[3])
    {
        sSun.casters.clear();
        sSun.pending = sOpen && !sDrawing;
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
        sSun.casters.push_back(caster);
    }

    void shade()
    {
        startFrame();
        sState.shaded = true;
    }

    // Makes all there is to draw and trace with, which is where another system's Vulkan would fail. For -selftest, which needs no game files.
    void selfTest()
    {
        for(u32 samples = 1; samples <= 4; samples *= 4)
            for(u32 i = 0; i < 48; ++i)
            {
                const u32 shade = i / 6 % 4, choices[4] = {i % 2, i / 2 % 3, std::min(shade, 2u), shade == ShineShade};
                if(shade < RayShade || sCanTrace)
                    makePipeline(sSceneVertex, sScenePixel, choices, i / 24 != 0, samples, VK_FORMAT_R8G8B8A8_UNORM);
            }
        for(u32 lit = 0; lit < 2; ++lit)
        {
            depthPipeline(lit != 0);
            if(sCanTrace)
                firstPipeline(lit != 0);
        }
        SYS_Report("selftest: passed, ray tracing %s", sCanTrace ? "yes" : "no");
    }

    bool open()
    {
        if(sOpen)
            return true;
        sWindow = pcOpenWindow(sInStep);
        if(!sWindow || !openCard())
            return false;
        makeEverything();
        guMtxIdentity(sState.model);
        sState.compare = GX_LEQUAL;
        sState.depthTest = sState.depthWrite = true;
        sState.farthest = 1.0f;
        sOpen = true;
        fit();
        SYS_Report("video: %s", sCanTrace ? "rays" : "no rays: shadows as on the consoles");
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

    u32 retraces() { return static_cast<u32>(gettime() * 60u / 1000000u); }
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
    if(sPending.empty() || changed())
    {
        if(!prepare())
            return;
        sPendingDraw = newDraw();
    }
    sPending.insert(sPending.end(), out.begin(), out.end());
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
    if(sTracking && sCanTrace)
    {
        Raw raw = {list->vertices, std::vector<Vertex>(), sCover ? sCover->relief : NULL, sDeep, sGloss, sBackdrop};
        raw.corners.swap(sListVertices);
        sRaw.push_back(raw);
    }
    std::vector<Vertex>().swap(sListVertices);
    return bytes;
}

void GX_CallDispList(const void* data, u32)
{
    const List* const list = static_cast<const List*>(data);
    if(list && list->magic == kListMagic)
        drawList(*list);
}

static void dropList(List* list)
{
    for(size_t i = 0; i < sTrackBuilt.size(); ++i)
        if(sTrackBuilt[i].list == list)
        {
            forgetTrack();
            break;
        }
    const List old = *list;
    later([old]()
    {
        freeBuffer(*old.vertices);
        freeBuffer(*old.indices);
        if(old.rays)
            freeBuilt(*old.rays);
        if(old.far)
            freeBuffer(*old.far);
        delete old.far;
        delete old.vertices;
        delete old.indices;
        delete old.rays;
    });
    free(list->pieces);
}

void GX_FreeDispList(void* data)
{
    List* const list = static_cast<List*>(data);
    if(list && list->magic == kListMagic)
    {
        flushPending();
        const std::unordered_map<const Buffer*, List*>::iterator fine = sFine.find(list->vertices);
        if(fine != sFine.end())
        {
            dropList(fine->second);
            delete fine->second;
            sFine.erase(fine);
        }
        dropList(list);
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

void GX_SetViewport(f32 x, f32 y, f32 w, f32 h, f32 nearest, f32 farthest)
{
    if(sState.nearest != nearest || sState.farthest != farthest)
    {
        sState.nearest = nearest;
        sState.farthest = farthest;
        sMatrixChanged = true;
    }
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
    sStateChanged = true;
    sState.usesTexture = mode != GX_PASSCLR;
    sState.colourFrom = GX_CC_TEXC;
    sState.twice = false;
}

void GX_SetTevColorIn(u8, u8, u8 b, u8, u8)
{
    sStateChanged = true;
    sState.usesTexture = true;
    sState.colourFrom = b;// the texture, or nothing: then only the vertices' colour counts
}

void GX_SetTevColorOp(u8, u8, u8, u8 scale, u8, u8) { sState.twice = scale == GX_CS_SCALE_2; sStateChanged = true; }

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
    if(sFreeSlots.empty())
        return;
    u32 levels = 1;
    if(mipmaps)
        for(u32 side = std::max(w, h); side > 1u; side >>= 1)
            ++levels;
    Texture* const made = new Texture();
    made->mipmaps = levels > 1u;
    made->repeatS = wrapS == GX_REPEAT;
    made->repeatT = wrapT == GX_REPEAT;
    made->slot = sFreeSlots.back();
    sFreeSlots.pop_back();
    const u32 bytes = format == GX_TF_I8 ? 1u : format == GX_TF_RGBA8 ? 4u : 2u;
    made->image = makeImage(w, h, levels, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    std::vector<VkBufferImageCopy> copies(levels);
    u32 all = 0, lw = w, lh = h;
    for(u32 level = 0; level < levels; ++level)
    {
        copies[level] = VkBufferImageCopy();
        copies[level].bufferOffset = all;
        copies[level].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
        copies[level].imageExtent = {lw, lh, 1};
        all += lw * lh * 4u;
        lw = lw > 1u ? lw / 2u : 1u;
        lh = lh > 1u ? lh / 2u : 1u;
    }
    const Buffer buffer = staging(all);
    const u8* from = static_cast<const u8*>(texels);
    const u32 blockW = format == GX_TF_I8 ? 8u : 4u;
    for(u32 level = 0; level < levels; ++level)
    {
        u8* const rows = buffer.memory.mapped + copies[level].bufferOffset;
        lw = copies[level].imageExtent.width;
        lh = copies[level].imageExtent.height;
        for(u32 by = 0; by < lh; by += 4u)
            for(u32 bx = 0; bx < lw; bx += blockW)
            {
                for(u32 y = 0; y < 4u; ++y)
                    for(u32 x = 0; x < blockW; ++x)
                    {
                        if(by + y >= lh || bx + x >= lw)
                            continue;
                        u8* const out = rows + ((by + y) * lw + bx + x) * 4u;
                        const u32 i = y * blockW + x;
                        if(bytes == 1u)
                            out[0] = out[1] = out[2] = out[3] = from[i];
                        else if(bytes == 2u)
                        {
                            // The console's order of bytes.
                            const u32 v = from[i * 2u] << 8 | from[i * 2u + 1u], r = v >> 11, g = v >> 5 & 63u, b = v & 31u;
                            out[0] = static_cast<u8>(r << 3 | r >> 2);
                            out[1] = static_cast<u8>(g << 2 | g >> 4);
                            out[2] = static_cast<u8>(b << 3 | b >> 2);
                            out[3] = 255;
                        }
                        else
                        {
                            out[0] = from[i * 2u + 1u];
                            out[1] = from[32u + i * 2u];
                            out[2] = from[33u + i * 2u];
                            out[3] = from[i * 2u];
                        }
                    }
                from += bytes == 4u ? 64u : 32u;
            }
    }
    if(sCanTrace && made->mipmaps && bytes != 1u && w >= 16u && h >= 16u)
    {
        std::vector<u8> bright(static_cast<size_t>(w) * h);
        for(size_t i = 0; i < bright.size(); ++i)
            bright[i] = static_cast<u8>((buffer.memory.mapped[i * 4u] * 77u + buffer.memory.mapped[i * 4u + 1u] * 150u + buffer.memory.mapped[i * 4u + 2u] * 29u) >> 8);
        made->relief = new Bumps::Relief();
        made->relief->make(&bright[0], w, h);
        double sum[3] = {0.0, 0.0, 0.0}, count = 0.0;
        for(size_t i = 0; i < bright.size(); ++i)
            if(bright[i] >= made->relief->middle * 255.0f)
            {
                for(int k = 0; k < 3; ++k)
                    sum[k] += buffer.memory.mapped[i * 4u + k];
                ++count;
            }
        for(int k = 0; k < 3; ++k)
            made->relief->colour[k] = count > 0.0 ? static_cast<f32>(sum[k] / count / 255.0) : 1.0f;
    }
    turn(setup(), made->image.name, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vkCmdCopyBufferToImage(setup(), buffer.name, made->image.name, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, levels, copies.data());
    turn(setup(), made->image.name, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    describeTexture(*made, false);
    sTextureChanged = true;
    object->xenos = made;
}

void GX_InitTexObjLOD(GXTexObj* object, u8, u8 larger, f32, f32, f32, u8, u8, u8)
{
    Texture* const texture = static_cast<Texture*>(object->xenos);
    if(texture && !texture->mipmaps)
        describeTexture(*texture, larger == GX_NEAR);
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
    flushPending();
    if(sState.texture == texture)
        sState.texture = NULL;
    later([texture]()
    {
        freeImage(texture->image);
        sFreeSlots.push_back(texture->slot);
        delete texture->relief;
        delete texture;
    });
    object->xenos = NULL;
}

void VIDEO_WaitVSync(void)
{
    const u32 now = sOpen ? XenosVideo::retraces() : 0;
    for(int ms = 0; ms < 20 && (!sOpen || XenosVideo::retraces() == now); ++ms)
        SDL_Delay(1);
}

u64 gettime(void)
{
    static const u64 rate = SDL_GetPerformanceFrequency();
    const u64 t = SDL_GetPerformanceCounter();
    return t / rate * 1000000u + t % rate * 1000000u / rate;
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
