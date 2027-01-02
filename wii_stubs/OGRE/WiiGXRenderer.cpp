#include <algorithm>
/*
 * Wii GX Renderer - Based on devkitPro triangle example
 */

#include "WiiGXRenderer.h"
#include "WiiParticles.h"
#include <strings.h>
#include <ogc/lwp_watchdog.h>
#include "Ogre.h"
#include "../../orig_src/WiiDebugLog.h"
#include <gccore.h>
#include <ogc/gx.h>
#include <ogc/gu.h>
#include <ogc/system.h>
#include <ogc/console.h>
#include <ogc/pad.h>
#include <wiiuse/wpad.h>
#if defined(X360)
#include "../../x360/xenos_video.h"
#endif
#include <malloc.h>
#include <string.h>
#include <math.h>

// libogc's assembler version is linked wrongly in a program this size: it reads one of its constants from
// some other place in memory, and the cars are stretched whenever that is not zero.
#undef guMtxConcat
#define guMtxConcat c_guMtxConcat

#if defined(WII) || defined(__wii__)
#define OSReport SYS_Report
#ifndef WII_TERRAIN_DIAG_STAGE
#define WII_TERRAIN_DIAG_STAGE 4
#endif
static volatile int gWiiTerrainDiagStage = WII_TERRAIN_DIAG_STAGE;
static const bool kForceTransformIsolation = false;
static volatile bool gUseGameplayCameraMode = true;
static volatile float gCameraYawDeg = 0.0f;
enum TerrainPipelineStage
{
    TERRAIN_PIPELINE_BATCH_COLOR = 0,
    TERRAIN_PIPELINE_UV_CHECKER = 1,
    TERRAIN_PIPELINE_TEXTURE_ID = 2,
    TERRAIN_PIPELINE_REAL_TEXTURE = 3
};

static const char* getTerrainPipelineStageName(int stage)
{
    switch(stage)
    {
        case TERRAIN_PIPELINE_BATCH_COLOR: return "batch-color";
        case TERRAIN_PIPELINE_UV_CHECKER: return "uv-checker";
        case TERRAIN_PIPELINE_TEXTURE_ID: return "texture-id";
        case TERRAIN_PIPELINE_REAL_TEXTURE: return "real-texture";
        default: return "unknown";
    }
}

static int getNextTerrainPipelineStage(int stage)
{
    switch(stage)
    {
        case TERRAIN_PIPELINE_UV_CHECKER: return TERRAIN_PIPELINE_BATCH_COLOR;
        case TERRAIN_PIPELINE_BATCH_COLOR: return TERRAIN_PIPELINE_REAL_TEXTURE;
        case TERRAIN_PIPELINE_REAL_TEXTURE: return TERRAIN_PIPELINE_TEXTURE_ID;
        case TERRAIN_PIPELINE_TEXTURE_ID:
        default:
            return TERRAIN_PIPELINE_UV_CHECKER;
    }
}

static void getTextureIdColor(const std::string& name, u8& r, u8& g, u8& b)
{
    if(name.empty())
    {
        r = 200; g = 200; b = 200;
        return;
    }
    unsigned int hash = 2166136261u;
    for(size_t i = 0; i < name.size(); ++i)
    {
        hash ^= static_cast<unsigned char>(name[i]);
        hash *= 16777619u;
    }
    r = static_cast<u8>(96u + (hash & 0x5Fu));
    g = static_cast<u8>(96u + ((hash >> 8) & 0x5Fu));
    b = static_cast<u8>(96u + ((hash >> 16) & 0x5Fu));
}

static void buildCheckerTextureRGB565(u16* dest, unsigned int width, unsigned int height)
{
    for(unsigned int tileY = 0; tileY < height; tileY += 4u)
    {
        for(unsigned int tileX = 0; tileX < width; tileX += 4u)
        {
            for(unsigned int y = 0; y < 4u; ++y)
            {
                for(unsigned int x = 0; x < 4u; ++x)
                {
                    const unsigned int px = tileX + x;
                    const unsigned int py = tileY + y;
                    const bool bright = (((px >> 6) + (py >> 6)) & 1u) == 0u;
                    const unsigned int r = bright ? 255u : 16u;
                    const unsigned int g = bright ? 255u : 16u;
                    const unsigned int b = bright ? 16u : 255u;
                    const u16 r5 = static_cast<u16>((r >> 3) & 0x1F);
                    const u16 g6 = static_cast<u16>((g >> 2) & 0x3F);
                    const u16 b5 = static_cast<u16>((b >> 3) & 0x1F);
                    *dest++ = static_cast<u16>((r5 << 11) | (g6 << 5) | b5);
                }
            }
        }
    }
}

static void sampleTextureRGB(const unsigned char* src, unsigned int srcW, unsigned int sx, unsigned int sy, Ogre::PixelFormat srcFmt,
    unsigned int& r, unsigned int& g, unsigned int& b)
{
    r = g = b = 255u;

    if(srcFmt == Ogre::PF_R5G6B5)
    {
        const size_t idx = (static_cast<size_t>(sy) * srcW + sx) * 2u;
        const u16 packed = static_cast<u16>(src[idx + 0] | (static_cast<unsigned int>(src[idx + 1]) << 8));
        r = static_cast<unsigned int>((packed >> 11) & 0x1Fu) * 255u / 31u;
        g = static_cast<unsigned int>((packed >> 5) & 0x3Fu) * 255u / 63u;
        b = static_cast<unsigned int>(packed & 0x1Fu) * 255u / 31u;
    }
    else if(srcFmt == Ogre::PF_BYTE_BGRA || srcFmt == Ogre::PF_B8G8R8A8)
    {
        const size_t idx = (static_cast<size_t>(sy) * srcW + sx) * 4u;
        b = src[idx + 0];
        g = src[idx + 1];
        r = src[idx + 2];
    }
    else if(srcFmt == Ogre::PF_A8R8G8B8)
    {
        const size_t idx = (static_cast<size_t>(sy) * srcW + sx) * 4u;
        r = src[idx + 1];
        g = src[idx + 2];
        b = src[idx + 3];
    }
    else if(srcFmt == Ogre::PF_R8G8B8)
    {
        const size_t idx = (static_cast<size_t>(sy) * srcW + sx) * 3u;
        r = src[idx + 0];
        g = src[idx + 1];
        b = src[idx + 2];
    }
    else if(srcFmt == Ogre::PF_B8G8R8)
    {
        const size_t idx = (static_cast<size_t>(sy) * srcW + sx) * 3u;
        b = src[idx + 0];
        g = src[idx + 1];
        r = src[idx + 2];
    }
    else if(srcFmt == Ogre::PF_BYTE_RGB)
    {
        const size_t idx = (static_cast<size_t>(sy) * srcW + sx) * 3u;
        r = src[idx + 0];
        g = src[idx + 1];
        b = src[idx + 2];
    }
}

static u16 packRGB565(unsigned int r, unsigned int g, unsigned int b)
{
    const u16 r5 = static_cast<u16>((r >> 3) & 0x1F);
    const u16 g6 = static_cast<u16>((g >> 2) & 0x3F);
    const u16 b5 = static_cast<u16>((b >> 3) & 0x1F);
    return static_cast<u16>((r5 << 11) | (g6 << 5) | b5);
}

static u16 sampleTextureRGB565(const unsigned char* src, unsigned int srcW, unsigned int sx, unsigned int sy, Ogre::PixelFormat srcFmt)
{
    unsigned int r, g, b;
    sampleTextureRGB(src, srcW, sx, sy, srcFmt, r, g, b);
    return packRGB565(r, g, b);
}

// Texels one mip level takes: whole 4x4 blocks, one block at least.
static size_t mipLevelTexels(unsigned int w, unsigned int h)
{
    return static_cast<size_t>((w + 3u) & ~3u) * ((h + 3u) & ~3u);
}

// Halves an 8 bit RGBA picture in place, averaging each 2x2 group. The game's own
// smaller sizes (name_m_2.tex and so on) are made the same way.
static void halveRGBA(std::vector<u8>& rgba, unsigned int& w, unsigned int& h)
{
    const unsigned int nw = w > 1u ? w / 2u : 1u;
    const unsigned int nh = h > 1u ? h / 2u : 1u;
    const unsigned int dx = w > 1u ? 1u : 0u;
    const unsigned int dy = h > 1u ? 1u : 0u;
    for(unsigned int y = 0; y < nh; ++y)
        for(unsigned int x = 0; x < nw; ++x)
        {
            const u8* a = &rgba[(static_cast<size_t>(y << dy) * w + (x << dx)) * 4u];
            const u8* b = a + static_cast<size_t>(dy) * w * 4u;
            u8* out = &rgba[(static_cast<size_t>(y) * nw + x) * 4u];
            for(unsigned int c = 0; c < 4u; ++c)
                out[c] = static_cast<u8>((a[c] + a[dx * 4u + c] + b[c] + b[dx * 4u + c] + 2u) / 4u);
        }
    w = nw;
    h = nh;
}

// GX, and what takes its place, reads a texel's high byte first.
static u16 forGX(u16 v)
{
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return static_cast<u16>(v << 8 | v >> 8);
#else
    return v;
#endif
}

// Writes all levels one after another, each in 4x4 blocks, as GX reads them.
// A block is 32 bytes of RGB565, or with alpha 32 bytes of AR pairs and then 32 of GB pairs.
static void buildMipChain(u16* dest, unsigned int w, unsigned int h, unsigned int levels, bool withAlpha, const unsigned char* src, Ogre::PixelFormat srcFmt)
{
    std::vector<u8> rgba(static_cast<size_t>(w) * h * 4u);
    for(unsigned int y = 0; y < h; ++y)
        for(unsigned int x = 0; x < w; ++x)
        {
            unsigned int r, g, b;
            sampleTextureRGB(src, w, x, y, srcFmt, r, g, b);
            const size_t at = (static_cast<size_t>(y) * w + x) * 4u;
            rgba[at + 0u] = static_cast<u8>(r);
            rgba[at + 1u] = static_cast<u8>(g);
            rgba[at + 2u] = static_cast<u8>(b);
            rgba[at + 3u] = withAlpha ? src[at + 3u] : 255u;
        }
    for(unsigned int level = 0; level < levels; ++level)
    {
        if(level > 0u)
            halveRGBA(rgba, w, h);
        for(unsigned int tileY = 0; tileY < h; tileY += 4u)
            for(unsigned int tileX = 0; tileX < w; tileX += 4u)
            {
                for(unsigned int i = 0; i < 16u; ++i)
                {
                    // Levels under 4 texels wide or high repeat to fill the block.
                    const unsigned int sx = (tileX + (i & 3u)) % w;
                    const unsigned int sy = (tileY + (i >> 2)) % h;
                    const u8* texel = &rgba[(static_cast<size_t>(sy) * w + sx) * 4u];
                    if(withAlpha)
                    {
                        dest[i] = forGX(static_cast<u16>((texel[3] << 8) | texel[0]));
                        dest[i + 16u] = forGX(static_cast<u16>((texel[1] << 8) | texel[2]));
                    }
                    else
                        dest[i] = forGX(packRGB565(texel[0], texel[1], texel[2]));
                }
                dest += withAlpha ? 32u : 16u;
            }
    }
}

#if defined(PC)
// Skies, clouds and painted mountains stand round the track as large pictures. The sun shines through them.
static bool isBackdrop(const std::string& texture)
{
    std::string name;
    for(size_t i = 0; i < texture.size(); ++i)
        name += static_cast<char>(tolower(static_cast<unsigned char>(texture[i])));
    return name.find("sky") != std::string::npos || name.find("cloud") != std::string::npos || name.find("mountains") != std::string::npos || name.find("background") != std::string::npos ||
        name.find("_bg_") != std::string::npos || name.compare(0, 3, "bg ") == 0;
}

// How much a surface mirrors, by what its picture is called: the game has no other word for what things are made of. Only
// what is wet, frozen or polished does; dry roads, dirt and concrete do not. The first letters are the track's: al the
// Alps, rc the city under its grey sky, nu the halls of Nutopia, luge the ice run.
static float glossOf(const std::string& texture)
{
    static const struct { const char* word; float gloss; } kWords[] = {
        {"water", 0.85f}, {"_swamp_road", 0.4f}, {"_icey", 0.45f}, {"_iced", 0.3f}, {"icey_", 0.3f}, {"_ice_snow", 0.45f}, {"_ice.", 0.8f}, {"al_tx_road", 0.2f},
        {"rc_tx_ground_road", 0.3f}, {"rc_tx_opensewer_ground.", 0.4f}, {"rc_tx_sewer", 0.4f}, {"centreglass", 0.6f}, {"gs3_glass", 0.6f},
        {"nu_tx_neptuneplaza", 0.75f}, {"nu_tx_plaza", 0.7f}, {"nu_tx_bb_groundfloor", 0.6f}, {"nu_tx_corp", 0.4f}, {"nu_tx_metal", 0.5f}, {"nu_tx_grill", 0.4f},
        {"nu_tx_tunnel_road", 0.4f}, {"nu_tx_road_ugnd", 0.4f}, {"nu_tx_startfinish", 0.5f}};
    std::string name;
    for(size_t i = 0; i < texture.size(); ++i)
        name += static_cast<char>(tolower(static_cast<unsigned char>(texture[i])));
    // What shines itself comes first, as -1.
    static const char* const kLamps[] = {"halogen", "inner light", "_innerlight", "tunnel_lights", "_lighttga", "_pth_lights", "darkstuff_lights", "vent_lights",
        "light_lip", "red_lit_lip", "_beam_lit", "blend_neon", "ground_light", "walkway_lights"};
    for(size_t i = 0; i < sizeof(kLamps) / sizeof(kLamps[0]); ++i)
        if(name.find(kLamps[i]) != std::string::npos)
            return -1.0f;
    for(size_t i = 0; i < sizeof(kWords) / sizeof(kWords[0]); ++i)
        if(name.find(kWords[i].word) != std::string::npos)
            return kWords[i].gloss;
    return 0.0f;
}
#endif

// The few 32 bit pictures (trees, crane arms, lamp glow) are see-through in places.
static bool hasAlpha(const Ogre::Texture& tex)
{
    if(tex.getFormat() != Ogre::PF_BYTE_BGRA)
        return false;
    const unsigned char* texels = tex.getRawData();
    const size_t count = static_cast<size_t>(tex.getWidth()) * tex.getHeight();
    for(size_t i = 0; i < count; ++i)
        if(texels[i * 4u + 3u] != 255u)
            return true;
    return false;
}

static void buildTiledTextureRGB565(u16* dest, unsigned int width, unsigned int height, const unsigned char* src, Ogre::PixelFormat srcFmt)
{
    if(!dest || !src || width == 0u || height == 0u)
        return;

    for(unsigned int tileY = 0; tileY < height; tileY += 4u)
    {
        for(unsigned int tileX = 0; tileX < width; tileX += 4u)
        {
            for(unsigned int y = 0; y < 4u; ++y)
            {
                const unsigned int sy = (tileY + y < height) ? (tileY + y) : (height - 1u);
                for(unsigned int x = 0; x < 4u; ++x)
                {
                    const unsigned int sx = (tileX + x < width) ? (tileX + x) : (width - 1u);
                    *dest++ = forGX(sampleTextureRGB565(src, width, sx, sy, srcFmt));
                }
            }
        }
    }
}

static volatile int gTerrainPipelineStage = TERRAIN_PIPELINE_REAL_TEXTURE;
#endif

namespace Ogre
{
    extern bool gAssetsLoaded;
}

namespace WiiGX
{
    // GX drops the low 5 bits of a texture's address, so texel data must start
    // on a 32 byte boundary. malloc() only guarantees 8.
    template <typename T>
    struct GXAlignedAllocator
    {
        typedef T value_type;
        GXAlignedAllocator() {}
        template <typename U> GXAlignedAllocator(const GXAlignedAllocator<U>&) {}
        T* allocate(size_t n) { return static_cast<T*>(memalign(32, (n * sizeof(T) + 31u) & ~static_cast<size_t>(31u))); }
        void deallocate(T* p, size_t) { free(p); }
        template <typename U> bool operator==(const GXAlignedAllocator<U>&) const { return true; }
        template <typename U> bool operator!=(const GXAlignedAllocator<U>&) const { return false; }
    };

    struct TerrainTextureCacheEntry
    {
        std::vector<u16, GXAlignedAllocator<u16> > pixels;
        unsigned int width;
        unsigned int height;

        TerrainTextureCacheEntry()
            : width(0u),
              height(0u)
        {
        }
    };

#if defined(X360)
    static float sCameraAt[3] = {0.0f, 0.0f, 0.0f};
    u32 Renderer::retraces() { return XenosVideo::retraces(); }
#else
    static GXRModeObj* sScreenMode = NULL;
    static void* sFrameBuffer = NULL;
    // Three pictures: one on the TV, one waiting for the next retrace, one being filled. The TV never
    // shows a picture while it is written, and one late frame does not hold up the next.
    static void* sPictures[3] = {NULL, NULL, NULL};
    static vs32 sShown = 0;
    static vs32 sWaiting = -1;
    static vu32 sRetraces = 0;
    static float sCameraAt[3] = {0.0f, 0.0f, 0.0f};

    // Antialiasing. The GPU takes three samples of each pixel only when its picture is at most 264 lines high, so a
    // race is drawn in two halves. The first is drawn as the game goes along, and all that the game sends is kept;
    // the second is the same again, one set of lines further down. Lists of the track and the cars that are out of
    // sight in one half are left out of it.
    static const int kHalfLines = 242;// 240 shown, and 2 of the other half for the filter
    static const int kLowerStart = 238;
    static const u32 kTapeBytes = 512u * 1024u;
    struct TapeStep { void* data; u32 size; u8 halves; };
    static bool sSmooth = true;// what the player chose
    static bool sSmoothNow = false;// how the GPU is set
    static bool sTaping = false;
    static u8* sTape = NULL;
    static u32 sTapeUsed = 0, sTapeMost = 0;
    static std::vector<TapeStep> sSteps;
    static u32 sCornersDrawn = 0;

    void Renderer::setSmooth(bool on) { sSmooth = on; }
    bool Renderer::smooth() { return sSmooth; }

    static void openTape()
    {
        GX_BeginDispList(sTape + sTapeUsed, kTapeBytes - sTapeUsed);
    }

    static void playList(void* data, u32 size, u8 halves)
    {
        if(sTaping)
        {
            const TapeStep step = {data, size, halves};
            sSteps.push_back(step);
        }
        if(halves & 1u)
            GX_CallDispList(data, size);
    }

    static void closeTape()
    {
        const u32 size = GX_EndDispList();
        if(size == 0u || sTapeUsed + size + 64u * 1024u > kTapeBytes)
        {
            // Never seen; the rest of this frame would not fit, so the game goes on without antialiasing.
            WiiDebugLog("[SMOOTH] a frame of more than %u bytes: antialiasing is off\n", static_cast<unsigned int>(sTapeUsed));
            sSmooth = false;
            if(size == 0u)
                return;
        }
        playList(sTape + sTapeUsed, size, 3u);
        sTapeUsed += size;
        sTapeMost = std::max(sTapeMost, sTapeUsed);
    }

    // Lists cannot hold lists: what the game sends stops being kept while one is played.
    struct TapePause
    {
        TapePause() { if(sTaping) closeTape(); }
        ~TapePause() { if(sTaping) openTape(); }
    };

    // GX_DrawDone() on its own would be kept with the frame, and waited for without end.
    void Renderer::waitForGpu()
    {
        TapePause pause;
        GX_DrawDone();
    }

    static void onRetrace(u32)
    {
        sRetraces = sRetraces + 1;
        if(sWaiting >= 0)
        {
            sShown = sWaiting;
            sWaiting = -1;
        }
    }

    u32 Renderer::retraces()
    {
        return sRetraces;
    }

    // The game runs at 60 steps a second, so a console set to 50 Hz is switched to 60 Hz while it plays.
    static GXRModeObj* chooseScreenMode()
    {
        GXRModeObj* mode = VIDEO_GetPreferredMode(NULL);
        if((mode->viTVMode >> 2) == VI_PAL)
            mode = VIDEO_HaveComponentCable() && CONF_GetProgressiveScan() > 0 ? &TVEurgb60Hz480Prog : &TVEurgb60Hz480IntDf;
        return mode;
    }

#endif

    Renderer& Renderer::getInstance()
    {
        static Renderer instance;
        return instance;
    }
    
    Renderer::Renderer()
        : mClearColor{0,0,0,0},
          mXfb(NULL),
          mProjection(), mViewMatrix(), mWorldMatrix(),
          mCurrentMaterial(),
          mVertexBuffer{},
          mVertexCount(0),
          mFPS(60.0f), mDeltaTime(1.0f/60.0f), mFrameCount(0), mLastFrameTime(0),
          mRotation(0.0f),
          mDepthTestEnabled(true), mDepthWriteEnabled(true), mBlendEnabled(false),
          mViewport{0,0,0,0},
          mTrackVertices(NULL),
          mTrackVertexCount(0),
          mTerrainVertices(NULL),
          mTerrainVertexCount(0),
          mTerrainProbeCreateMeshSeen(false),
          mTerrainProbeTriCount(0),
          mTerrainProbeUploadOk(false),
          mTerrainProbeUploadVerts(0),
          mTerrainProbeRenderCalled(false),
          mTerrainProbeDrawCount(0),
           mTerrainFocusX(0.0f),
           mTerrainFocusY(0.0f),
           mTerrainFocusZ(0.0f),
           mCarStartX(0.0f),
           mCarStartY(0.0f),
           mCarStartZ(0.0f),
           mCarForwardX(0.0f),
           mCarForwardY(0.0f),
           mCarForwardZ(-1.0f),
           mPlayerX(0.0f),
           mPlayerY(0.0f),
           mPlayerZ(0.0f),
           mPlayerValid(false),
           mCameraOffsetX(0.0f),
           mCameraOffsetY(0.0f),
           mCameraOffsetZ(0.0f),
           mChunkR(1.0f),
           mChunkG(0.2f),
           mChunkB(0.2f),
            mTerrainTextureName(),
            mTerrainTextureClamp(false),
            mTerrainTextureScaleU(1.0f),
            mTerrainTextureScaleV(1.0f),
             mFramePresentEnabled(true)
     {
         guMtxIdentity(mGameView);
         mGameFovy = 60.0f;
         mSceneShift = 0.0f;
         mGameCameraValid = false;
         mTerrainListsBuilt = false;
         mTextureBytes = 0;
         mMipBytes = 0;
         mFogEnabled = false;
         memset(mCarArms, 0, sizeof(mCarArms));
         mCarLightMask = GX_LIGHTNULL;
     }

    void Renderer::clearTerrainBuffer()
    {
        freeTerrainLists();
        mTerrainVertexCount = 0;
        mTerrainProbeUploadOk = false;
        mTerrainProbeUploadVerts = 0;
        mTerrainFocusX = 0.0f;
        mTerrainFocusY = 0.0f;
        mTerrainFocusZ = 0.0f;
        mTerrainDirectVertices.clear();
        mTerrainDirectIndices.clear();
        mTerrainDirectUVByIndex.clear();
        mTerrainDirectColours.clear();
        mTerrainChunkBatches.clear();
        mTerrainTextureName.clear();
        mTerrainTextureClamp = false;
        mTerrainTextureScaleU = 1.0f;
        mTerrainTextureScaleV = 1.0f;
        mTerrainDirectDataValid = false;
    }
    
    Renderer::~Renderer()
    {
        shutdown();
    }
    
#if defined(X360)
    void Renderer::init() { XenosVideo::open(); }
    void Renderer::waitForGpu() { GX_DrawDone(); }
#else
    void Renderer::init()
    {
        VIDEO_Init();
        WPAD_Init();
        PAD_Init();

        sScreenMode = chooseScreenMode();
        GXRModeObj* rmode = sScreenMode;

        for(int i = 0; i < 3; ++i)
        {
            sPictures[i] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
            VIDEO_ClearFrameBuffer(rmode, sPictures[i], COLOR_BLACK);
        }
        sFrameBuffer = sPictures[0];
        mXfb = sFrameBuffer;

        VIDEO_Configure(rmode);
        VIDEO_SetNextFramebuffer(sFrameBuffer);
        VIDEO_SetPostRetraceCallback(onRetrace);
        VIDEO_SetBlack(false);
        VIDEO_Flush();
        VIDEO_WaitVSync();
        
        void* gxfifo = MEM_K0_TO_K1(memalign(32, 1024*256));
        memset(gxfifo, 0, 1024*256);
        GX_Init(gxfifo, 1024*256);

        GXColor startupProbeRed = {0, 0, 0, 255};
        GX_SetCopyClear(startupProbeRed, 0x00FFFFFF);
        GX_CopyDisp(sFrameBuffer, GX_TRUE);
        GX_Flush();
        VIDEO_WaitVSync();
        VIDEO_WaitVSync();
         
        mViewport[0] = 0;
        mViewport[1] = 0;
        mViewport[2] = rmode->fbWidth;
        mViewport[3] = rmode->efbHeight;
        
        setupGX(rmode);
        
        mClearColor[0] = 0;
        mClearColor[1] = 0;
        mClearColor[2] = 0;
        
        mRotation = 0.0f;
        
        {
            u64 ticks;
            __asm__ volatile("mftbl %0" : "=r"(ticks));
            mLastFrameTime = ticks;
        }
        mFPS = 60.0f;
    }
    
#endif

    void Renderer::shutdown()
    {
        if(mTrackVertices)
        {
            free(mTrackVertices);
            mTrackVertices = NULL;
            mTrackVertexCount = 0;
        }
        if(mTerrainVertices)
        {
            free(mTerrainVertices);
            mTerrainVertices = NULL;
            mTerrainVertexCount = 0;
        }
        printf("WiiGX: Shutting down...\n");
    }
    
#if defined(X360)
    void Renderer::beginFrame() { useSceneViewport(); }

    void Renderer::endFrame()
    {
        if(!mFramePresentEnabled)
            return;
        static u64 sStart = 0, sSum = 0, sMost = 0;
        static u32 sFrames = 0, sLate = 0, sLastRetrace = 0;
        static float sWorstAt[3] = {0.0f, 0.0f, 0.0f};
        if(sStart)
        {
            const u64 took = gettime() - sStart - XenosVideo::waited();
            sSum += took;
            if(took > sMost)
            {
                sMost = took;
                memcpy(sWorstAt, sCameraAt, sizeof(sWorstAt));
            }
        }
        XenosVideo::show(mClearColor[0], mClearColor[1], mClearColor[2]);
        XenosVideo::waited();
        const u32 now = retraces();
        if(now - sLastRetrace > 1)
            ++sLate;
        sLastRetrace = now;
        sStart = gettime();
        if(++sFrames == 600)
        {
            WiiDebugLog("[TIME] per frame, us of 16667: CPU %u, longest %u at %.0f,%.0f,%.0f; %u of 600 late\n",
                static_cast<unsigned int>(sSum / sFrames), static_cast<unsigned int>(sMost), sWorstAt[0], sWorstAt[1], sWorstAt[2],
                static_cast<unsigned int>(sLate));
            const XenosVideo::Load load = XenosVideo::load();
            const u32 n = load.frames ? load.frames : 1u;
            WiiDebugLog("[TIME] GPU %u, longest %u; %u draws, %u triangles of %u, %u of them look for shadows\n", static_cast<unsigned int>(load.gpu / n),
                static_cast<unsigned int>(load.gpuMost), static_cast<unsigned int>(load.draws / n), static_cast<unsigned int>(load.triangles / n),
                static_cast<unsigned int>(load.all / n), static_cast<unsigned int>(load.shaded / n));
            sFrames = sLate = 0;
            sSum = sMost = 0;
        }
    }
#else
    void Renderer::setupGX(GXRModeObj* rmode)
    {
        GXColor bg = {0, 0, 0, 255};
        GX_SetCopyClear(bg, 0x00FFFFFF);

        GX_SetViewport(0, 0, rmode->fbWidth, rmode->efbHeight, 0, 1.0f);
        GX_SetDispCopyYScale((f32)rmode->xfbHeight / (f32)rmode->efbHeight);
        GX_SetScissor(0, 0, rmode->fbWidth, rmode->efbHeight);
        GX_SetDispCopySrc(0, 0, rmode->fbWidth, rmode->efbHeight);
        GX_SetDispCopyDst(rmode->fbWidth, rmode->xfbHeight);
        
        GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, GX_TRUE, rmode->vfilter);
        GX_SetFieldMode(rmode->field_rendering, ((rmode->viHeight == 2 * rmode->xfbHeight) ? GX_ENABLE : GX_DISABLE));
        
        GX_SetCullMode(GX_CULL_NONE);
        GX_CopyDisp(sFrameBuffer, GX_TRUE);
        GX_SetDispCopyGamma(GX_GM_1_0);

        // Vertex format - match devkitPro triangle sample
        GX_ClearVtxDesc();
        GX_SetVtxDesc(GX_VA_POS, GX_INDEX16);
        GX_SetVtxDesc(GX_VA_CLR0, GX_INDEX16);

        GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
        GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);

        GX_SetNumChans(1);
        GX_SetNumTexGens(0);
        GX_SetNumTevStages(1);
        
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
        
        GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
        
        // Projection
        Mtx44 projection;
        const float aspect = (CONF_GetAspectRatio() == CONF_ASPECT_16_9) ? (16.0f / 9.0f) : (4.0f / 3.0f);
        guPerspective(projection, 60, aspect, 1.0f, 20000.0f);
        GX_LoadProjectionMtx(projection, GX_PERSPECTIVE);
    }
    
    // From libogc's modes with antialiasing: in twelfths of a pixel, for each of four pixels.
    static u8 kSamples[12][2] = {{3, 2}, {9, 6}, {3, 10}, {3, 2}, {9, 6}, {3, 10}, {9, 2}, {3, 6}, {9, 10}, {9, 2}, {3, 6}, {9, 10}};

    void Renderer::beginFrame()
    {
        if (!sScreenMode) {
            return;
        }
        GX_SetDrawDone();
        GXColor bg = {mClearColor[0], mClearColor[1], mClearColor[2], 255};
        GX_SetCopyClear(bg, 0x00FFFFFF);
        // Frames that are never shown leave the GPU as it is.
        const bool wanted = mFramePresentEnabled ? sSmooth && mTerrainListsBuilt && mGameCameraValid : sSmoothNow;
        if(wanted && !sTape)
        {
            sTape = static_cast<u8*>(memalign(32, kTapeBytes));
            if(sTape)
                DCInvalidateRange(sTape, kTapeBytes);
            else
                sSmooth = false;
            sSteps.reserve(4096);
        }
        const bool now = wanted && sTape;
        if(now != sSmoothNow)
        {
            // What the GPU holds means nothing in the other format, so it is cleared once.
            sSmoothNow = now;
            GX_DrawDone();
            // 16 bits of depth, spread so that near and far are told apart equally well.
            GX_SetPixelFmt(now ? GX_PF_RGB565_Z16 : GX_PF_RGB8_Z24, now ? GX_ZC_FAR : GX_ZC_LINEAR);
            GX_SetCopyFilter(now ? GX_TRUE : GX_FALSE, now ? kSamples : sScreenMode->sample_pattern, GX_TRUE, sScreenMode->vfilter);
            GX_SetScissor(0, 0, sScreenMode->fbWidth, now ? kHalfLines : sScreenMode->efbHeight);
            GX_SetScissorBoxOffset(0, 0);
            GX_SetDispCopySrc(0, 0, sScreenMode->fbWidth, now ? kHalfLines : sScreenMode->efbHeight);
            GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
            GX_SetColorUpdate(GX_TRUE);
            int spare = 0;
            while(spare == sShown || spare == sWaiting)
                ++spare;
            GX_CopyDisp(sPictures[spare], GX_TRUE);
            GX_DrawDone();
            WiiDebugLog("[SMOOTH] %s\n", now ? "three samples a pixel, in two halves" : "off");
        }
        if(sSmoothNow && mFramePresentEnabled)
        {
            GX_SetMisc(GX_MT_DL_SAVE_CTX, 0);
            sSteps.clear();
            sTapeUsed = 0;
            sTaping = true;
            openTape();
        }
        useSceneViewport();
        GX_InvVtxCache();
        GX_InvalidateTexAll();
    }
    
    void Renderer::endFrame()
    {
        if (!sScreenMode) {
            return;
        }
        if(!mFramePresentEnabled)
        {
            return;
        }
        static u64 sFrameStart = 0, sCpu = 0, sAll = 0, sCpuMax = 0, sAllMax = 0;
        static u32 sFrames = 0, sLate = 0, sLastRetrace = 0;
        static float sWorstAt[3] = {0.0f, 0.0f, 0.0f};
        const bool halves = sTaping;
        if(halves)
        {
            closeTape();
            sTaping = false;
            GX_SetMisc(GX_MT_DL_SAVE_CTX, 1);
        }
        const u64 cpuDone = gettime();
        int next = 0;
        while(next == sShown || next == sWaiting)
            ++next;
        if(halves)
        {
            const u16 width = sScreenMode->fbWidth;
            u8* const picture = static_cast<u8*>(sPictures[next]);
            static u8 sSpare[2 * 720 * 4] ATTRIBUTE_ALIGN(32);
            GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
            GX_SetColorUpdate(GX_TRUE);
            GX_SetDispCopySrc(0, 0, width, kHalfLines);
            GX_CopyDisp(picture, GX_TRUE);

            GX_SetScissor(0, kLowerStart, width, kHalfLines);
            GX_SetScissorBoxOffset(0, kLowerStart);
            for(size_t i = 0; i < sSteps.size(); ++i)
                if(sSteps[i].halves & 2u)
                    GX_CallDispList(sSteps[i].data, sSteps[i].size);
            GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
            GX_SetColorUpdate(GX_TRUE);
            const u16 extra = 240 - kLowerStart;
            GX_SetDispCopySrc(0, extra, width, kHalfLines - extra);
            GX_SetCopyClamp(GX_CLAMP_BOTTOM);// the line above it is there to be filtered with
            GX_CopyDisp(picture + 240 * VIDEO_PadFramebufferWidth(width) * VI_DISPLAY_PIX_SZ, GX_TRUE);
            GX_SetCopyClamp(GX_CLAMP_TOP | GX_CLAMP_BOTTOM);
            // A copy clears only what it copies.
            GX_SetDispCopySrc(0, 0, width, extra);
            GX_CopyDisp(sSpare, GX_TRUE);
            GX_SetScissor(0, 0, width, kHalfLines);
            GX_SetScissorBoxOffset(0, 0);
        }
        GX_DrawDone();
        const u64 allDone = gettime();
        if(!halves)
        {
            GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
            GX_SetColorUpdate(GX_TRUE);
            GX_CopyDisp(sPictures[next], GX_TRUE);
            GX_DrawDone();
        }
        while(sWaiting >= 0)
            VIDEO_WaitVSync();
        const u32 level = IRQ_Disable();
        VIDEO_SetNextFramebuffer(sPictures[next]);
        VIDEO_Flush();
        sWaiting = next;
        IRQ_Restore(level);

        if(sFrameStart)
        {
            const u64 cpu = cpuDone - sFrameStart, all = allDone - sFrameStart;
            sCpu += cpu;
            sAll += all;
            if(cpu > sCpuMax)
                sCpuMax = cpu;
            if(all > sAllMax)
            {
                sAllMax = all;
                memcpy(sWorstAt, sCameraAt, sizeof(sWorstAt));
            }
            if(sRetraces - sLastRetrace > 1)
                ++sLate;
        }
        sLastRetrace = sRetraces;
        sFrameStart = gettime();
        if(++sFrames == 600)
        {
            WiiDebugLog("[TIME] per frame, us of 16683: CPU %u, longest %u; with drawing %u, longest %u at %.0f,%.0f,%.0f; %u of 600 late\n",
                static_cast<unsigned int>(ticks_to_microsecs(sCpu) / sFrames), static_cast<unsigned int>(ticks_to_microsecs(sCpuMax)),
                static_cast<unsigned int>(ticks_to_microsecs(sAll) / sFrames), static_cast<unsigned int>(ticks_to_microsecs(sAllMax)),
                sWorstAt[0], sWorstAt[1], sWorstAt[2], static_cast<unsigned int>(sLate));
            WiiDebugLog("[TIME] antialiasing %s; %u corners of the track a frame; %u bytes kept\n", sSmoothNow ? "on" : "off",
                static_cast<unsigned int>(sCornersDrawn / sFrames), static_cast<unsigned int>(sTapeMost));
            sCornersDrawn = sTapeMost = 0;
            sFrames = sLate = 0;
            sCpu = sAll = sCpuMax = sAllMax = 0;
        }
    }

#endif

    void Renderer::setFramePresentEnabled(bool enable)
    {
        mFramePresentEnabled = enable;
    }
    
    void Renderer::setClearColor(u8 r, u8 g, u8 b, u8 a)
    {
        mClearColor[0] = r;
        mClearColor[1] = g;
        mClearColor[2] = b;
        mClearColor[3] = a;
    }

#if defined(X360)
    void Renderer::useSceneViewport()
    {
        const float w = XenosVideo::width(), h = XenosVideo::height();
        GX_SetViewport(0, -mSceneShift * h, w, h, 0, 1.0f);
    }
    void Renderer::useFullViewport() { GX_SetViewport(0, 0, XenosVideo::width(), XenosVideo::height(), 0, 1.0f); }
    void Renderer::stopWithMessage(const std::string& message)
    {
        WiiDebugLog("[STOP] %s\n", message.c_str());
        XenosVideo::stop(message.c_str());
    }
#else
    void Renderer::useSceneViewport()
    {
        if(sScreenMode)
            GX_SetViewport(0, -mSceneShift * sScreenMode->efbHeight, sScreenMode->fbWidth, sScreenMode->efbHeight, 0, 1.0f);
    }

    void Renderer::useFullViewport()
    {
        if(sScreenMode)
            GX_SetViewport(0, 0, sScreenMode->fbWidth, sScreenMode->efbHeight, 0, 1.0f);
    }

    void Renderer::stopWithMessage(const std::string& message)
    {
        WiiDebugLog("[STOP] %s\n", message.c_str());
        if(!sScreenMode)
            init();
        GX_DrawDone();
        VIDEO_SetPostRetraceCallback(NULL);
        VIDEO_ClearFrameBuffer(sScreenMode, sFrameBuffer, COLOR_BLACK);
        console_init(sFrameBuffer, 40, 40, sScreenMode->fbWidth - 80, sScreenMode->xfbHeight - 80,
            sScreenMode->fbWidth * VI_DISPLAY_PIX_SZ);
        VIDEO_SetNextFramebuffer(sFrameBuffer);
        VIDEO_SetBlack(false);
        VIDEO_Flush();
        printf("\n\n  POWERSLIDE\n\n%s\n\n  Press HOME (or START) to quit.\n", message.c_str());
        for(;;)
        {
            WPAD_ScanPads();
            PAD_ScanPads();
            if((WPAD_ButtonsDown(0) & (WPAD_BUTTON_HOME | WPAD_CLASSIC_BUTTON_HOME)) || (PAD_ButtonsDown(0) & PAD_BUTTON_START))
                exit(0);
            VIDEO_WaitVSync();
        }
    }

#endif

    void Renderer::presentProbeColor(u8 r, u8 g, u8 b, u8 a)
    {
#if defined(WII_NATIVE_ASSET_PIPELINE)
        (void)r;
        (void)g;
        (void)b;
        (void)a;
        return;
#else
        if (!sScreenMode)
        {
            return;
        }

        setClearColor(r, g, b, a);
        beginFrame();
        endFrame();
#endif
    }
    
    void Renderer::clearBuffers()
    {
    }
    
    void Renderer::setProjection(const Matrix4x4& proj)
    {
    }
    
    void Renderer::setView(const Matrix4x4& view)
    {
        mViewMatrix = view;
    }
    
    void Renderer::setWorld(const Matrix4x4& world)
    {
        mWorldMatrix = world;
    }
    
    void Renderer::setMaterial(const Material& mat)
    {
    }
    
    void Renderer::drawPrimitives(int type, const Vertex* vertices, u32 count)
    {
        if (!vertices || count == 0) return;

        if (count > WIIGX_MAX_VERTICES) count = WIIGX_MAX_VERTICES;

        static s16 gxVertices[WIIGX_MAX_VERTICES * 3] ATTRIBUTE_ALIGN(32);
        static u8 gxColors[WIIGX_MAX_VERTICES * 4] ATTRIBUTE_ALIGN(32);

        for (u32 i = 0; i < count; ++i)
        {
            gxVertices[i * 3 + 0] = static_cast<s16>(vertices[i].position.x);
            gxVertices[i * 3 + 1] = static_cast<s16>(vertices[i].position.y);
            gxVertices[i * 3 + 2] = static_cast<s16>(vertices[i].position.z);

            gxColors[i * 4 + 0] = vertices[i].color.r;
            gxColors[i * 4 + 1] = vertices[i].color.g;
            gxColors[i * 4 + 2] = vertices[i].color.b;
            gxColors[i * 4 + 3] = vertices[i].color.a;
        }

        GX_SetArray(GX_VA_POS, gxVertices, 3 * sizeof(s16));
        GX_SetArray(GX_VA_CLR0, gxColors, 4 * sizeof(u8));

        Mtx view, modelView;
        guVector camera = {0.0f, 0.0f, 0.0f};
        guVector up = {0.0f, 1.0f, 0.0f};
        guVector look = {0.0f, 0.0f, -1.0f};
        guLookAt(view, &camera, &up, &look);

        guMtxIdentity(modelView);
        guMtxTransApply(modelView, modelView, 0.0f, 0.0f, -50.0f);
        guMtxConcat(view, modelView, modelView);
        GX_LoadPosMtxImm(modelView, GX_PNMTX0);

        GX_Begin(type, GX_VTXFMT0, count);
        for (u32 i = 0; i < count; ++i) {
            GX_Position1x16(static_cast<u16>(i));
            GX_Color1x16(static_cast<u16>(i));
        }
        GX_End();
    }

    void Renderer::drawIndexedPrimitives(int type, const Vertex* vertices, u32 vcount, const u16* indices, u32 icount)
    {
        if (!vertices || !indices || vcount == 0 || icount == 0) return;

        if (vcount > WIIGX_MAX_VERTICES) vcount = WIIGX_MAX_VERTICES;
        if (icount > WIIGX_MAX_VERTICES * 3) icount = WIIGX_MAX_VERTICES * 3;
        
        static s16 gxVertices[WIIGX_MAX_VERTICES * 3] ATTRIBUTE_ALIGN(32);
        static u8 gxColors[WIIGX_MAX_VERTICES * 4] ATTRIBUTE_ALIGN(32);

        for (u32 i = 0; i < vcount; ++i)
        {
            gxVertices[i * 3 + 0] = static_cast<s16>(vertices[i].position.x);
            gxVertices[i * 3 + 1] = static_cast<s16>(vertices[i].position.y);
            gxVertices[i * 3 + 2] = static_cast<s16>(vertices[i].position.z);

            gxColors[i * 4 + 0] = vertices[i].color.r;
            gxColors[i * 4 + 1] = vertices[i].color.g;
            gxColors[i * 4 + 2] = vertices[i].color.b;
            gxColors[i * 4 + 3] = vertices[i].color.a;
        }

        GX_SetArray(GX_VA_POS, gxVertices, 3 * sizeof(s16));
        GX_SetArray(GX_VA_CLR0, gxColors, 4 * sizeof(u8));

        Mtx view, modelView;

        guVector camera = {0.0f, 0.0f, 0.0f};
        guVector up = {0.0f, 1.0f, 0.0f};
        guVector look = {0.0f, 0.0f, -1.0f};
        guLookAt(view, &camera, &up, &look);

        guMtxIdentity(modelView);
        guMtxTransApply(modelView, modelView, 0.0f, 0.0f, -50.0f);
        guMtxConcat(view, modelView, modelView);
        GX_LoadPosMtxImm(modelView, GX_PNMTX0);
        
        GX_Begin(type, GX_VTXFMT0, icount);
        
        for (u32 i = 0; i < icount; i++) {
            u16 idx = indices[i];
            if (idx >= vcount) {
                idx = 0;
            }
            GX_Position1x16(static_cast<u16>(idx));
            GX_Color1x16(static_cast<u16>(idx));
        }
        
        GX_End();
    }
    
    void Renderer::uploadVertices(const Vertex* vertices, u32 count)
    {
    }
    
    void Renderer::enableDepthTest(bool enable)
    {
        mDepthTestEnabled = enable;
    }
    
    void Renderer::enableDepthWrite(bool enable)
    {
        mDepthWriteEnabled = enable;
    }
    
    void Renderer::enableBlend(bool enable)
    {
        mBlendEnabled = enable;
    }

    bool Renderer::uploadTrackBufferBE(const void* beXYZS16, u32 vertexCount)
    {
        if(!beXYZS16 || vertexCount == 0)
            return false;

        if(vertexCount > WIIGX_MAX_VERTICES)
            vertexCount = WIIGX_MAX_VERTICES;

        if(!mTrackVertices)
        {
            mTrackVertices = static_cast<s16*>(memalign(32, WIIGX_MAX_VERTICES * 3 * sizeof(s16)));
            if(!mTrackVertices)
                return false;
        }

        const unsigned char* src = static_cast<const unsigned char*>(beXYZS16);
        for(u32 i = 0; i < vertexCount; ++i)
        {
            const u32 o = i * 6;
            mTrackVertices[i * 3 + 0] = static_cast<s16>((src[o + 0] << 8) | src[o + 1]);
            mTrackVertices[i * 3 + 1] = static_cast<s16>((src[o + 2] << 8) | src[o + 3]);
            mTrackVertices[i * 3 + 2] = static_cast<s16>((src[o + 4] << 8) | src[o + 5]);
        }

        mTrackVertexCount = vertexCount;
        DCFlushRange(mTrackVertices, mTrackVertexCount * 3 * sizeof(s16));
        return true;
    }

    void Renderer::renderTrackBuffer()
    {
        if(!mTrackVertices || mTrackVertexCount == 0)
            return;

        static u8 cyan[4] ATTRIBUTE_ALIGN(32) = {0, 255, 255, 255};
        static u8 roadColors[WIIGX_MAX_VERTICES * 2 * 4] ATTRIBUTE_ALIGN(32);
        static s16 roadVerts[WIIGX_MAX_VERTICES * 2 * 3] ATTRIBUTE_ALIGN(32);

        s16 minX = mTrackVertices[0];
        s16 maxX = mTrackVertices[0];
        s16 minY = mTrackVertices[1];
        s16 maxY = mTrackVertices[1];
        s16 minZ = mTrackVertices[2];
        s16 maxZ = mTrackVertices[2];
        for(u32 i = 1; i < mTrackVertexCount; ++i)
        {
            const s16 x = mTrackVertices[i * 3 + 0];
            const s16 y = mTrackVertices[i * 3 + 1];
            const s16 z = mTrackVertices[i * 3 + 2];
            if(x < minX) minX = x;
            if(x > maxX) maxX = x;
            if(y < minY) minY = y;
            if(y > maxY) maxY = y;
            if(z < minZ) minZ = z;
            if(z > maxZ) maxZ = z;
        }

        const f32 cx = 0.5f * (static_cast<f32>(minX) + static_cast<f32>(maxX));
        const f32 cy = 0.5f * (static_cast<f32>(minY) + static_cast<f32>(maxY));
        const f32 cz = 0.5f * (static_cast<f32>(minZ) + static_cast<f32>(maxZ));
        const f32 dx = static_cast<f32>(maxX - minX);
        const f32 dz = static_cast<f32>(maxZ - minZ);
        f32 span = (dx > dz) ? dx : dz;
        if(span < 200.0f)
            span = 200.0f;

        f32 roadHalfWidth = span * 0.03f;
        if(roadHalfWidth < 18.0f)
            roadHalfWidth = 18.0f;
        if(roadHalfWidth > 80.0f)
            roadHalfWidth = 80.0f;

        Mtx view;
        guVector camera = {cx, cy + span * 1.5f, cz + span * 1.2f};
        guVector up = {0.0f, 1.0f, 0.0f};
        guVector look = {cx, cy, cz};
        guLookAt(view, &camera, &up, &look);
        GX_LoadPosMtxImm(view, GX_PNMTX0);

        const u32 n = mTrackVertexCount;
        const u32 roadCount = (n * 2u <= WIIGX_MAX_VERTICES * 2u) ? (n * 2u) : (WIIGX_MAX_VERTICES * 2u);
        const u32 usableN = roadCount / 2u;

        for(u32 i = 0; i < usableN; ++i)
        {
            const u32 ip = (i == 0) ? (usableN - 1) : (i - 1);
            const u32 in = (i + 1u) % usableN;

            const f32 px = static_cast<f32>(mTrackVertices[ip * 3 + 0]);
            const f32 pz = static_cast<f32>(mTrackVertices[ip * 3 + 2]);
            const f32 cx0 = static_cast<f32>(mTrackVertices[i * 3 + 0]);
            const f32 cy0 = static_cast<f32>(mTrackVertices[i * 3 + 1]);
            const f32 cz0 = static_cast<f32>(mTrackVertices[i * 3 + 2]);
            const f32 nx = static_cast<f32>(mTrackVertices[in * 3 + 0]);
            const f32 nz = static_cast<f32>(mTrackVertices[in * 3 + 2]);

            f32 tx = nx - px;
            f32 tz = nz - pz;
            const f32 tlen = sqrtf(tx * tx + tz * tz);
            if(tlen > 0.001f)
            {
                tx /= tlen;
                tz /= tlen;
            }
            else
            {
                tx = 1.0f;
                tz = 0.0f;
            }

            const f32 rx = -tz;
            const f32 rz = tx;

            const f32 lx = cx0 + rx * roadHalfWidth;
            const f32 lz = cz0 + rz * roadHalfWidth;
            const f32 rxp = cx0 - rx * roadHalfWidth;
            const f32 rzp = cz0 - rz * roadHalfWidth;
            const s16 y = static_cast<s16>(cy0 + 2.0f);

            const u32 li = i * 2u;
            const u32 ri = li + 1u;

            roadVerts[li * 3 + 0] = static_cast<s16>(lx);
            roadVerts[li * 3 + 1] = y;
            roadVerts[li * 3 + 2] = static_cast<s16>(lz);

            roadVerts[ri * 3 + 0] = static_cast<s16>(rxp);
            roadVerts[ri * 3 + 1] = y;
            roadVerts[ri * 3 + 2] = static_cast<s16>(rzp);

            roadColors[li * 4 + 0] = 180;
            roadColors[li * 4 + 1] = 230;
            roadColors[li * 4 + 2] = 255;
            roadColors[li * 4 + 3] = 255;

            roadColors[ri * 4 + 0] = 180;
            roadColors[ri * 4 + 1] = 230;
            roadColors[ri * 4 + 2] = 255;
            roadColors[ri * 4 + 3] = 255;
        }

        DCFlushRange(roadVerts, roadCount * 3u * sizeof(s16));
        DCFlushRange(roadColors, roadCount * 4u * sizeof(u8));

        GX_SetArray(GX_VA_POS, roadVerts, 3 * sizeof(s16));
        GX_SetArray(GX_VA_CLR0, roadColors, 4 * sizeof(u8));
        GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, roadCount);
        for(u32 i = 0; i < roadCount; ++i)
        {
            GX_Position1x16(static_cast<u16>(i));
            GX_Color1x16(static_cast<u16>(i));
        }
        GX_End();

        GX_SetArray(GX_VA_POS, mTrackVertices, 3 * sizeof(s16));
        GX_SetArray(GX_VA_CLR0, cyan, 0);
        const u32 drawCount = (usableN > 1) ? (usableN + 1u) : usableN;
        GX_Begin(GX_LINESTRIP, GX_VTXFMT0, drawCount);
        for(u32 i = 0; i < usableN; ++i)
        {
            GX_Position1x16(static_cast<u16>(i));
            GX_Color1x16(0);
        }
        if(usableN > 1)
        {
            GX_Position1x16(0);
            GX_Color1x16(0);
        }
        GX_End();
    }

    bool Renderer::uploadTerrainBufferF32(const float* xyzF32, u32 vertexCount)
    {
        OSReport("[TERRAIN] upload vertCount=%d\n", static_cast<int>(vertexCount));
        mTerrainProbeUploadOk = false;
        mTerrainProbeUploadVerts = vertexCount;
        if(!xyzF32 || vertexCount < 3)
            return false;

        if(mTerrainVertexCount >= WIIGX_MAX_TERRAIN_VERTICES)
            return false;

        const u32 remaining = WIIGX_MAX_TERRAIN_VERTICES - mTerrainVertexCount;
        if(vertexCount > remaining)
            vertexCount = remaining;

        if(!mTerrainVertices)
        {
            mTerrainVertices = static_cast<s16*>(memalign(32, WIIGX_MAX_TERRAIN_VERTICES * 3 * sizeof(s16)));
            if(!mTerrainVertices)
                return false;
        }

        const u32 baseVertex = mTerrainVertexCount;
        for(u32 i = 0; i < vertexCount; ++i)
        {
            const u32 dst = (baseVertex + i) * 3;
            mTerrainVertices[dst + 0] = static_cast<s16>(xyzF32[i * 3 + 0]);
            mTerrainVertices[dst + 1] = static_cast<s16>(xyzF32[i * 3 + 1]);
            mTerrainVertices[dst + 2] = static_cast<s16>(xyzF32[i * 3 + 2]);
        }

        mTerrainVertexCount += vertexCount;
        DCFlushRange(mTerrainVertices, mTerrainVertexCount * 3 * sizeof(s16));
        mTerrainProbeUploadOk = true;
        mTerrainProbeUploadVerts = mTerrainVertexCount;
        return true;
    }

    void Renderer::setTerrainBuildProbe(u32 triCount)
    {
        mTerrainProbeCreateMeshSeen = true;
        mTerrainProbeTriCount = triCount;
    }

    void Renderer::setTerrainFocusF32(float x, float y, float z)
    {
        if(mTerrainVertexCount == 0)
        {
            mTerrainFocusX = x;
            mTerrainFocusY = y;
            mTerrainFocusZ = z;
        }
    }

    void Renderer::setCarStartPositionF32(float x, float y, float z)
    {
        mCarStartX = x;
        mCarStartY = y;
        mCarStartZ = z;
    }

    void Renderer::setCarForwardDirF32(float x, float y, float z)
    {
        mCarForwardX = x;
        mCarForwardY = y;
        mCarForwardZ = z;
    }

    void Renderer::setPlayerPosF32(float x, float y, float z)
    {
        if(x == x && y == y && z == z)
        {
            mPlayerX = x;
            mPlayerY = y;
            mPlayerZ = z;
            mPlayerValid = true;
        }
    }

    static void WiiGX_RotateXZ(float dx, float dz, float yawRad, float* outX, float* outZ)
    {
        const float c = cosf(yawRad);
        const float s = sinf(yawRad);
        *outX = dx * c - dz * s;
        *outZ = dx * s + dz * c;
    }

    struct Renderer::GXTexture
    {
        std::vector<u16, GXAlignedAllocator<u16> > pixels;
        GXTexObj object;
        bool withAlpha;
    };

    // Returns NULL when the game never loaded a texture of that name.
    // After the definition of GXTexture, or its texels would not be freed.
    void Renderer::clearScene()
    {
        clearTerrainBuffer();
        WiiParticles::clear();
        waitForGpu();
        for(std::map<std::string, CarModel>::iterator car = mCars.begin(); car != mCars.end(); ++car)
            for(int part = 0; part < 5; ++part)
                GX_FreeDispList(car->second.parts[part].data);
        mCars.clear();
        for(std::map<std::string, GXTexture*>::iterator t = mTextures.begin(); t != mTextures.end(); ++t)
        {
            if(t->second)
                GX_FreeTexObj(&t->second->object);
            delete t->second;
        }
        mTextures.clear();
        mTextureBytes = 0;
        mMipBytes = 0;
        mFogEnabled = false;
        mLights.clear();
        mCarLightMask = GX_LIGHTNULL;
        mGameCameraValid = false;
        mPlayerValid = false;
    }

    Renderer::GXTexture* Renderer::getTexture(const std::string& name, bool clamp)
    {
        const std::string key = name + (clamp ? "|clamp" : "|wrap");
        std::map<std::string, GXTexture*>::iterator found = mTextures.find(key);
        if(found != mTextures.end())
            return found->second;

        std::vector<std::string> candidates;
        candidates.push_back(name);
        const std::string base = name.substr(0, name.find_last_of('.'));
        if(!base.empty())
        {
            candidates.push_back(base + "_m_1.tex");
            candidates.push_back(base + "_m_2.tex");
            candidates.push_back(base + "_m_3.tex");
            candidates.push_back(base + ".tga");
            candidates.push_back(base + ".png");
        }

        GXTexture* result = NULL;
        for(size_t i = 0; i < candidates.size() && !result; ++i)
        {
            Ogre::TexturePtr tex = Ogre::TextureManager::getSingleton().getByName(candidates[i], "tempRes");
            if(!tex.get() || !tex->getRawData() || tex->getWidth() == 0 || tex->getHeight() == 0)
                continue;
            const unsigned int w = tex->getWidth();
            const unsigned int h = tex->getHeight();
            if(w > 1024u || h > 1024u)
            {
                WiiDebugLog("[GXTEX] '%s' is %ux%u, GX allows at most 1024\n", candidates[i].c_str(), w, h);
                continue;
            }
            result = new GXTexture();
            // GX can only repeat a texture or use smaller sizes of it when its sides are powers of two.
            const bool powerOfTwo = (w & (w - 1u)) == 0u && (h & (h - 1u)) == 0u;
            unsigned int levels = 1;
            size_t texels = mipLevelTexels(w, h);
            if(powerOfTwo)
                for(unsigned int lw = w, lh = h; lw > 1u || lh > 1u; ++levels)
                {
                    lw = lw > 1u ? lw / 2u : 1u;
                    lh = lh > 1u ? lh / 2u : 1u;
                    texels += mipLevelTexels(lw, lh);
                }
            result->withAlpha = powerOfTwo && hasAlpha(*tex.get());
            const size_t perTexel = result->withAlpha ? 2u : 1u;
            result->pixels.resize(texels * perTexel);
            if(powerOfTwo)
                buildMipChain(&result->pixels[0], w, h, levels, result->withAlpha, tex->getRawData(), tex->getFormat());
            else
                buildTiledTextureRGB565(&result->pixels[0], w, h, tex->getRawData(), tex->getFormat());
            DCFlushRange(&result->pixels[0], result->pixels.size() * sizeof(u16));
            mTextureBytes += static_cast<u32>(result->pixels.size() * sizeof(u16));
            mMipBytes += static_cast<u32>((texels - mipLevelTexels(w, h)) * perTexel * sizeof(u16));
            const u8 wrap = (clamp || !powerOfTwo) ? GX_CLAMP : GX_REPEAT;
            GX_InitTexObj(&result->object, &result->pixels[0], w, h, result->withAlpha ? GX_TF_RGBA8 : GX_TF_RGB565, wrap, wrap, levels > 1u ? GX_TRUE : GX_FALSE);
            if(levels > 1u)
                // The road is seen at a flat angle, where GX picks too small a size: the bias keeps
                // it sharp. More samples (GX_ANISO_2) look a little better but double the drawing time.
                GX_InitTexObjLOD(&result->object, GX_LIN_MIP_LIN, GX_LINEAR, 0.0f, static_cast<f32>(levels - 1u), -0.5f, GX_FALSE, GX_TRUE, GX_ANISO_1);
            else
                GX_InitTexObjLOD(&result->object, GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
            GX_InvalidateTexAll();
        }
        if(!result)
            WiiDebugLog("[GXTEX] no texture for '%s'\n", name.c_str());
        mTextures[key] = result;
        return result;
    }

    // Position, colour and texture coordinate, all stored in the vertex.
    static const u32 kStaticVertexBytes = 3u * sizeof(f32) + 4u + 2u * sizeof(f32);

    static void setStaticVertexFormat()
    {
        GX_ClearVtxDesc();
        GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
        GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
        GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
        GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
        GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
        GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
        GX_SetNumChans(1);
        GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
        GX_SetNumTexGens(1);
        GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        GX_SetNumTevStages(1);
        GX_SetCullMode(GX_CULL_NONE);
        GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
        GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    }

    // Position, normal in 1/64ths and texture coordinate: the light on a car changes as it turns.
    static const u32 kCarVertexBytes = 3u * sizeof(f32) + 3u + 2u * sizeof(f32);

    static void setCarVertexFormat(u8 lightMask)
    {
        setStaticVertexFormat();
        GX_SetVtxDesc(GX_VA_CLR0, GX_NONE);
        GX_SetVtxDesc(GX_VA_NRM, GX_DIRECT);
        GX_SetVtxAttrFmt(GX_VTXFMT3, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
        GX_SetVtxAttrFmt(GX_VTXFMT3, GX_VA_NRM, GX_NRM_XYZ, GX_S8, 0);
        GX_SetVtxAttrFmt(GX_VTXFMT3, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
        GX_SetChanCtrl(GX_COLOR0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, lightMask, GX_DF_CLAMP, GX_AF_NONE);
        GX_SetChanCtrl(GX_ALPHA0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
        // The PC version's ambient for cars is 0.5. GX stops light at 1 where the PC does not, so all of it
        // is halved here and doubled again when the texture is applied.
        const GXColor ambient = {64, 64, 64, 255};
        const GXColor white = {255, 255, 255, 255};
        GX_SetChanAmbColor(GX_COLOR0A0, ambient);
        GX_SetChanMatColor(GX_COLOR0A0, white);
    }

    static void bindTexture(GXTexObj* texture)
    {
        if(texture)
        {
            GX_LoadTexObj(texture, GX_TEXMAP0);
            GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
            GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
        }
        else
        {
            GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
            GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
        }
    }

    static const float kNear = 1.0f;
    static const float kFar = 200000.0f;// skies stand far out: round the luge run 29000 at their corners, round the speedway more

    static void loadPerspective(float fovy)
    {
        Mtx44 projection;
        const float aspect = (CONF_GetAspectRatio() == CONF_ASPECT_16_9) ? (16.0f / 9.0f) : (4.0f / 3.0f);
        guPerspective(projection, fovy, aspect, kNear, kFar);
        GX_LoadProjectionMtx(projection, GX_PERSPECTIVE);
    }

    void Renderer::setFog(float start, float stop, u8 r, u8 g, u8 b)
    {
        mFogEnabled = true;
        mFogStart = start;
        mFogStop = stop;
        mFogColor.r = r;
        mFogColor.g = g;
        mFogColor.b = b;
        mFogColor.a = 255;
    }

    void Renderer::applyFog()
    {
        // GX works out the distance from the depth buffer, so it needs the projection's near and far.
        if(mFogEnabled)
            GX_SetFog(GX_FOG_PERSP_LIN, mFogStart, mFogStop, kNear, kFar, mFogColor);
    }

#if defined(PC)
    // The game has its suns as lamps a few kilometres off. Seen from a car that drives about they would wander across the sky, so
    // they are taken to stand where they do from the middle of the track. Some tracks have weaker lamps of that kind too.
    void Renderer::sunWay(float to[3]) const
    {
        float middle[3] = {0.0f, 0.0f, 0.0f}, most = 0.0f;
        for(size_t i = 0; i + 2u < mTrackPath.size(); i += 3u)
            for(int k = 0; k < 3; ++k)
                middle[k] += mTrackPath[i + k] * 3.0f / mTrackPath.size();
        to[0] = to[2] = 0.0f;
        to[1] = 1.0f;
        for(size_t i = 0; i < mLights.size(); ++i)
        {
            const Light& l = mLights[i];
            if(l.rangeOut < 20000.0f)
                continue;
            const float d[3] = {l.position[0] - middle[0], l.position[1] - middle[1], l.position[2] - middle[2]};
            const float away = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), much = away * (l.rgb[0] + l.rgb[1] + l.rgb[2]);
            if(much <= most)
                continue;
            most = much;
            for(int k = 0; k < 3; ++k)
                to[k] = d[k] / away;
        }
        XenosVideo::sunShown(to);
    }

    // So that one sees where the light comes from: the sun and its glow, over the sky and behind all else.
    void Renderer::drawSun()
    {
        float look[4], way[3];// colour, and how clearly it shows through the clouds
        if(!XenosVideo::sunLook(look))
            return;
        sunWay(way);
        const float kAway = 9000.0f;
        const Ogre::Vector3 to(way[0], way[1], way[2]);
        Ogre::Vector3 across = to.crossProduct(Ogre::Vector3::UNIT_Y);
        across.normalise();
        const Ogre::Vector3 up = across.crossProduct(to);
        const Ogre::Vector3 eye(-(mGameView[0][0] * mGameView[0][3] + mGameView[1][0] * mGameView[1][3] + mGameView[2][0] * mGameView[2][3]),
            -(mGameView[0][1] * mGameView[0][3] + mGameView[1][1] * mGameView[1][3] + mGameView[2][1] * mGameView[2][3]),
            -(mGameView[0][2] * mGameView[0][3] + mGameView[1][2] * mGameView[1][3] + mGameView[2][2] * mGameView[2][3]));
        // Rings from the middle out, in degrees: how bright each is, and how much of the sun's white heat is in it.
        static const float kRings[][3] = {{0.0f, 1.0f, 1.0f}, {1.25f, 1.0f, 1.0f}, {1.5f, 0.62f, 0.35f}, {2.2f, 0.46f, 0.15f}, {3.5f, 0.32f, 0.05f}, {6.0f, 0.18f, 0.0f}, {10.0f, 0.08f, 0.0f},
            {16.0f, 0.025f, 0.0f}, {24.0f, 0.0f, 0.0f}};
        const GXColor none = {0, 0, 0, 0};
        GX_SetFog(GX_FOG_NONE, 0.0f, 1.0f, kNear, kFar, none);
        loadPerspective(mGameFovy);
        GX_LoadPosMtxImm(mGameView, GX_PNMTX0);
        GX_SetCurrentMtx(GX_PNMTX0);
        GX_ClearVtxDesc();
        GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
        GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
        GX_SetVtxAttrFmt(GX_VTXFMT4, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
        GX_SetVtxAttrFmt(GX_VTXFMT4, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
        GX_SetNumChans(1);
        GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
        GX_SetNumTexGens(0);
        GX_SetNumTevStages(1);
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
        GX_SetCullMode(GX_CULL_NONE);
        GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
        GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_CLEAR);
        // A curve goes through them: with straight steps between so few, the eye sees each one as a ring in the glow.
        const int kAround = 60, kKnown = sizeof(kRings) / sizeof(kRings[0]), kFine = 6, rings = (kKnown - 2) * kFine + 2;
        static float fine[rings][3];
        for(int i = 0; i < rings && fine[1][0] == 0.0f; ++i)
        {
            const int at = i == 0 ? 0 : std::min((i - 1) / kFine + 1, kKnown - 2);
            const float t = i == 0 ? 0.0f : ((i - 1) - (at - 1) * kFine) / static_cast<float>(kFine);
            const float* const before = kRings[std::max(at - 1, 1)], * const a = kRings[at], * const b = kRings[at + 1], * const after = kRings[std::min(at + 2, kKnown - 1)];
            for(int k = 0; k < 3; ++k)
            {
                // The disc itself keeps its hard edge.
                const float from = at < 3 ? b[k] - a[k] : (b[k] - before[k]) * 0.5f, to1 = at < 2 ? b[k] - a[k] : (after[k] - a[k]) * 0.5f;
                const float t2 = t * t, t3 = t2 * t;
                fine[i][k] = std::max(a[k] * (2.0f * t3 - 3.0f * t2 + 1.0f) + from * (t3 - 2.0f * t2 + t) + b[k] * (3.0f * t2 - 2.0f * t3) + to1 * (t3 - t2), 0.0f);
            }
        }
        GX_Begin(GX_TRIANGLES, GX_VTXFMT4, static_cast<u16>((rings - 1) * kAround * 6));
        for(int r = 0; r + 1 < rings; ++r)
            for(int i = 0; i < kAround * 6; ++i)
            {
                static const int kOut[6] = {0, 1, 1, 0, 1, 0}, kNext[6] = {0, 0, 1, 0, 1, 1};
                const float* const ring = fine[r + kOut[i % 6]];
                const float turn = (i / 6 + kNext[i % 6]) * 6.2831853f / kAround, out = tanf(ring[0] * 0.0174533f) * kAway;
                const Ogre::Vector3 p = eye + to * kAway + across * (cosf(turn) * out) + up * (sinf(turn) * out);
                GX_Position3f32(p.x, p.y, p.z);
                u32 colour = static_cast<u32>(std::min(ring[1] * look[3], 1.0f) * 255.0f);
                for(int k = 0; k < 3; ++k)
                    colour |= static_cast<u32>((look[k] + (1.0f - look[k]) * ring[2] * 0.75f) * 255.0f) << (24 - k * 8);
                GX_Color1u32(colour);
            }
        GX_End();
    }
#endif

    void Renderer::endScene()
    {
#if defined(PC)
        if(mGameCameraValid && mTerrainListsBuilt)
            drawSun();
#endif
        if(mGameCameraValid)
        {
            // See-through parts of the track go over the cars behind them.
            if(mTerrainListsBuilt)
                drawTerrainLists(true);
            loadPerspective(mGameFovy);
            WiiParticles::draw(mGameView);
        }
        const GXColor none = {0, 0, 0, 0};
        GX_SetFog(GX_FOG_NONE, 0.0f, 1.0f, kNear, kFar, none);
    }

    // Records count vertices, calling emit(i) for each, into a list the GPU can
    // replay without the CPU touching the vertices again.
    template <typename Emit>
    static void* recordTriangles(u32 count, const Emit& emit, u32& listSize, u8 format = GX_VTXFMT1, u32 vertexBytes = kStaticVertexBytes)
    {
        listSize = 0;
        count = (count / 3u) * 3u;
        const u32 maxPerDraw = 65535u - (65535u % 3u);
        const u32 draws = (count + maxPerDraw - 1u) / maxPerDraw;
        if(count == 0)
            return NULL;

        // 3 bytes of header per draw, room for state GX may flush into the
        // list, and rounding to whole 32 byte blocks.
        const u32 capacity = (count * vertexBytes + draws * 3u + 1024u + 63u) & ~31u;
        void* data = memalign(32, capacity);
        if(!data)
        {
            WiiDebugLog("[GXLIST] out of memory for %u vertices\n", static_cast<unsigned int>(count));
            return NULL;
        }
        DCInvalidateRange(data, capacity);
        GX_BeginDispList(data, capacity);
        for(u32 first = 0; first < count; first += maxPerDraw)
        {
            const u32 n = (count - first < maxPerDraw) ? (count - first) : maxPerDraw;
            GX_Begin(GX_TRIANGLES, format, static_cast<u16>(n));
            for(u32 i = 0; i < n; ++i)
                emit(first + i);
            GX_End();
        }
        listSize = GX_EndDispList();
        if(listSize == 0)
        {
            WiiDebugLog("[GXLIST] list overflow for %u vertices\n", static_cast<unsigned int>(count));
            free(data);
            return NULL;
        }
        return data;
    }

    static bool isFinite(float v) { return v - v == 0.0f; }

    static void makeTransform(Mtx out, const Ogre::Quaternion& rotation, const Ogre::Vector3& translation)
    {
        Ogre::Matrix3 r;
        rotation.ToRotationMatrix(r);
        for(int row = 0; row < 3; ++row)
        {
            for(int col = 0; col < 3; ++col)
                out[row][col] = r[row][col];
            out[row][3] = translation[row];
        }
    }

    void Renderer::setGameCamera(const float position[3], const float q[4], float fovyDegrees)
    {
        for(int i = 0; i < 3; ++i)
            if(!isFinite(position[i])) return;
        for(int i = 0; i < 4; ++i)
            if(!isFinite(q[i])) return;

        // The view matrix is the inverse of the camera's own transform.
        const Ogre::Quaternion inverse(q[0], -q[1], -q[2], -q[3]);
        const Ogre::Vector3 back = inverse * Ogre::Vector3(-position[0], -position[1], -position[2]);
        makeTransform(mGameView, inverse, back);
        mGameFovy = fovyDegrees;
        mGameCameraValid = true;
        memcpy(sCameraAt, position, sizeof(sCameraAt));
    }

    bool Renderer::whereOnScreen(const float point[3], float& x, float& y, float& away) const
    {
        float seen[3];
        for(int i = 0; i < 3; ++i)
            seen[i] = mGameView[i][0] * point[0] + mGameView[i][1] * point[1] + mGameView[i][2] * point[2] + mGameView[i][3];
        away = -seen[2];
        if(!mGameCameraValid || !(away > 1.0f))
            return false;
        const float aspect = (CONF_GetAspectRatio() == CONF_ASPECT_16_9) ? (16.0f / 9.0f) : (4.0f / 3.0f);
        const float half = tanf(mGameFovy * 3.14159265f / 360.0f) * away;
        x = 320.0f + 320.0f * seen[0] / (half * aspect);
        y = 240.0f - 240.0f * seen[1] / half - mSceneShift * 480.0f;
        return true;
    }

    void Renderer::freeTerrainLists()
    {
        if(!mTerrainLists.empty())
            waitForGpu();
        for(size_t i = 0; i < mTerrainLists.size(); ++i)
        {
            GX_FreeDispList(mTerrainLists[i].list.data);
#if !defined(X360)
            free(mTerrainLists[i].bind.data);
#endif
        }
        mTerrainLists.clear();
        mTerrainListsBuilt = false;
    }

    void Renderer::buildTerrainLists()
    {
        freeTerrainLists();
        mTerrainListsBuilt = true;

        const u32 vertexCount = static_cast<u32>(mTerrainDirectVertices.size() / 3u);
        const u32 indexCount = static_cast<u32>(mTerrainDirectIndices.size());
        u32 untextured = 0, hidden = 0, bytes = 0;
#if !defined(X360)
        u32 sent = 0, pieces = 0;
#endif
        setStaticVertexFormat();

        for(size_t b = 0; b < mTerrainChunkBatches.size(); ++b)
        {
            const TerrainChunkBatch& batch = mTerrainChunkBatches[b];
            if(batch.indexCount < 3u || batch.indexStart + batch.indexCount > indexCount)
                continue;
            // The game marks collision-only surfaces with this texture; they are
            // never drawn.
            if(strncasecmp(batch.textureName.c_str(), "defaulttexture", 14) == 0)
            {
                ++hidden;
                continue;
            }

            TerrainList out;
            out.texture = batch.textureName.empty() ? NULL : getTexture(batch.textureName, batch.clampTexture);
            const bool hasUV = (static_cast<size_t>(batch.uvStart) + batch.indexCount) * 2u <= mTerrainDirectUVByIndex.size();
            const u8 shade = out.texture ? 255 : 128;
            if(!out.texture)
                ++untextured;

            const float* positions = &mTerrainDirectVertices[0];
            const u32* indices = &mTerrainDirectIndices[batch.indexStart];
            const GXColor* colours = static_cast<size_t>(batch.uvStart) + batch.indexCount <= mTerrainDirectColours.size() ?
                &mTerrainDirectColours[batch.uvStart] : NULL;
            const float* uvs = hasUV ? &mTerrainDirectUVByIndex[batch.uvStart * 2u] : NULL;
#if defined(X360)
            XenosVideo::keepOrder(out.texture && out.texture->withAlpha);
#if defined(PC)
            // Trees and fences are their picture's shape already.
            XenosVideo::surface(isBackdrop(batch.textureName) || (out.texture && out.texture->withAlpha), glossOf(batch.textureName), batch.textureName.c_str(), out.texture ? &out.texture->object : NULL);
#endif
            out.list.data = recordTriangles(batch.indexCount, [&](u32 i)
            {
                const u32 v = indices[i] < vertexCount ? indices[i] : 0u;
                const float* pos = positions + v * 3u;
                GX_Position3f32(pos[0], pos[1], pos[2]);
                if(colours && out.texture)
                    GX_Color4u8(colours[i].r, colours[i].g, colours[i].b, 255);
                else
                    GX_Color4u8(shade, shade, shade, 255);
                if(uvs)
                    GX_TexCoord2f32(uvs[i * 2u] * batch.textureScaleU, uvs[i * 2u + 1u] * batch.textureScaleV);
                else
                    GX_TexCoord2f32(pos[0] / 10.0f, pos[2] / 10.0f);
            }, out.list.size);
#else
            // Into pieces, so that what the camera does not see is left out, and strips, which send shared corners once.
            std::vector<TrackCorner> corners(batch.indexCount / 3u * 3u);
            for(size_t i = 0; i < corners.size(); ++i)
            {
                TrackCorner& c = corners[i];
                const float* pos = positions + (indices[i] < vertexCount ? indices[i] : 0u) * 3u;
                for(int k = 0; k < 3; ++k)
                    c.position[k] = pos[k];
                const bool lit = colours && out.texture;
                c.colour[0] = lit ? colours[i].r : shade;
                c.colour[1] = lit ? colours[i].g : shade;
                c.colour[2] = lit ? colours[i].b : shade;
                c.colour[3] = 255;
                c.uv[0] = uvs ? uvs[i * 2u] * batch.textureScaleU : pos[0] / 10.0f;
                c.uv[1] = uvs ? uvs[i * 2u + 1u] * batch.textureScaleV : pos[2] / 10.0f;
            }
            TrackCutter cutter;
            cutter.cut(corners, out.texture && out.texture->withAlpha);
            if(cutter.bytes.empty())
                continue;
            out.list.size = cutter.bytes.size();
            out.list.data = memalign(32, out.list.size);
            if(out.list.data)
            {
                memcpy(out.list.data, &cutter.bytes[0], out.list.size);
                DCFlushRange(out.list.data, out.list.size);
                out.pieces.swap(cutter.pieces);
                sent += cutter.cornersSent;
                pieces += out.pieces.size();
                static u8 sBind[2048] ATTRIBUTE_ALIGN(32);
                DCInvalidateRange(sBind, sizeof(sBind));
                GX_BeginDispList(sBind, sizeof(sBind));
                bindTexture(out.texture ? &out.texture->object : NULL);
                const u32 size = GX_EndDispList();
                out.bind.data = size ? memalign(32, size) : NULL;
                if(!out.bind.data)
                {
                    free(out.list.data);
                    continue;
                }
                DCInvalidateRange(sBind, sizeof(sBind));
                memcpy(out.bind.data, sBind, size);
                DCFlushRange(out.bind.data, size);
                out.bind.size = size;
            }
#endif
            if(!out.list.data)
                continue;
            bytes += out.list.size;
            mTerrainLists.push_back(out);
        }
#if defined(X360)
        XenosVideo::keepOrder(false);
#if defined(PC)
        XenosVideo::surface(false, 0.0f);
        float sun[3];
        sunWay(sun);
        XenosVideo::finishTrack(mTrackPath, sun);
#endif
#endif
        WiiDebugLog("[GXLIST] track: %u lists, %u vertices, %u bytes, %u without a texture, %u hidden\n",
            static_cast<unsigned int>(mTerrainLists.size()), static_cast<unsigned int>(indexCount),
            static_cast<unsigned int>(bytes), static_cast<unsigned int>(untextured), static_cast<unsigned int>(hidden));
#if !defined(X360)
        WiiDebugLog("[GXLIST] in %u pieces, %u corners\n", static_cast<unsigned int>(pieces), static_cast<unsigned int>(sent));
#endif
        WiiDebugLog("[GXTEX] track textures: %u KB, %u KB of it smaller sizes\n",
            static_cast<unsigned int>(mTextureBytes / 1024u), static_cast<unsigned int>(mMipBytes / 1024u));
    }

    void Renderer::renderTerrainLists()
    {
        if(!mTerrainListsBuilt)
            buildTerrainLists();

        drawTerrainLists(false);
    }

#if !defined(X360)
    // The planes round what each half of the picture shows, in the world: a point is inside where all are positive.
    // Without antialiasing there is one "half", the whole picture.
    void Renderer::findSight()
    {
        const float aspect = (CONF_GetAspectRatio() == CONF_ASPECT_16_9) ? (16.0f / 9.0f) : (4.0f / 3.0f);
        const float up = tanf(mGameFovy * 3.14159265f / 360.0f), across = up * aspect;
        for(int half = 0; half < 2; ++half)
        {
            const float first = half ? kLowerStart - 1.0f : 0.0f;
            const float last = half || !sSmoothNow ? 480.0f : kHalfLines + 1.0f;
            const float top = 1.0f - 2.0f * (first / 480.0f + mSceneShift), bottom = std::max(1.0f - 2.0f * (last / 480.0f + mSceneShift), -1.0f);
            const float planes[5][3] = {{1.0f, 0.0f, -across}, {-1.0f, 0.0f, -across}, {0.0f, -1.0f, -top * up}, {0.0f, 1.0f, bottom * up}, {0.0f, 0.0f, -1.0f}};
            for(int p = 0; p < 5; ++p)
            {
                float* out = mSight[half][p];
                out[3] = 0.0f;
                for(int k = 0; k < 3; ++k)
                {
                    out[k] = planes[p][0] * mGameView[0][k] + planes[p][1] * mGameView[1][k] + planes[p][2] * mGameView[2][k];
                    out[3] += planes[p][k] * mGameView[k][3];
                }
            }
        }
    }

    // In which halves a box may be seen: 1 the upper, 2 the lower.
    u8 Renderer::halvesOf(const float middle[3], const float size[3]) const
    {
        u8 seen = 0;
        for(int half = 0; half < (sSmoothNow ? 2 : 1); ++half)
        {
            bool in = true;
            for(int p = 0; p < 5 && in; ++p)
            {
                const float* n = mSight[half][p];
                in = n[0] * middle[0] + n[1] * middle[1] + n[2] * middle[2] + n[3] +
                    fabsf(n[0]) * size[0] + fabsf(n[1]) * size[1] + fabsf(n[2]) * size[2] >= 0.0f;
            }
            if(in)
                seen |= static_cast<u8>(1u << half);
        }
        return seen;
    }

    static std::vector<std::pair<size_t, u8> > sSeen;
#endif

    void Renderer::drawTerrainLists(bool seeThrough)
    {
#if !defined(X360)
        if(!seeThrough)
            findSight();
#endif
        setStaticVertexFormat();
#if defined(X360)
        if(!seeThrough)
            XenosVideo::shade();
#endif
        applyFog();
        loadPerspective(mGameFovy);
        GX_LoadPosMtxImm(mGameView, GX_PNMTX0);
        GX_SetCurrentMtx(GX_PNMTX0);
        if(seeThrough)
        {
            GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
            GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
        }
#if defined(X360)
        for(size_t i = 0; i < mTerrainLists.size(); ++i)
        {
            GXTexture* texture = mTerrainLists[i].texture;
            if((texture && texture->withAlpha) != seeThrough)
                continue;
            bindTexture(texture ? &texture->object : NULL);
            GX_CallDispList(mTerrainLists[i].list.data, mTerrainLists[i].list.size);
        }
#else
        GXTexture* last = NULL;
        {
            TapePause pause;
            for(size_t i = 0; i < mTerrainLists.size(); ++i)
            {
                const TerrainList& part = mTerrainLists[i];
                if((part.texture && part.texture->withAlpha) != seeThrough)
                    continue;
                u8 any = 0;
                sSeen.clear();
                for(size_t p = 0; p < part.pieces.size(); ++p)
                    if(const u8 halves = halvesOf(part.pieces[p].middle, part.pieces[p].half))
                    {
                        sSeen.push_back(std::make_pair(p, halves));
                        any |= halves;
                    }
                if(!any)
                    continue;
                playList(part.bind.data, part.bind.size, any);
                last = part.texture;
                for(size_t p = 0; p < sSeen.size(); ++p)
                {
                    const TrackPiece& piece = part.pieces[sSeen[p].first];
                    const u8 halves = sSeen[p].second;
                    playList(static_cast<u8*>(part.list.data) + piece.start, piece.size, halves);
                    sCornersDrawn += piece.size / sizeof(TrackCorner) * ((halves & 1u) + (halves >> 1));
                }
            }
        }
        // GX does not know what the lists above have set.
        bindTexture(last ? &last->object : NULL);
#endif
    }

    void Renderer::addCarArm(const std::string& car, int wheel, const float point[3])
    {
        ArmPoint arm;
        memcpy(arm.position, point, sizeof(arm.position));
        arm.wheel = wheel;
        mCars[car].armPoints.push_back(arm);
    }

    void Renderer::uploadCarPart(const std::string& car, int part, Ogre::Mesh* mesh)
    {
        if(part < 0 || part >= 5 || !mesh || !mesh->sharedVertexData ||
           !mesh->sharedVertexData->vertexDeclaration || !mesh->sharedVertexData->vertexBufferBinding)
        {
            WiiDebugLog("[CARMESH] part %d has no mesh\n", part);
            return;
        }
        const Ogre::VertexData* vd = mesh->sharedVertexData;
        const Ogre::VertexElement* posElement = vd->vertexDeclaration->findElementBySemantic(Ogre::VES_POSITION);
        const Ogre::VertexElement* normalElement = vd->vertexDeclaration->findElementBySemantic(Ogre::VES_NORMAL);
        const Ogre::VertexElement* uvElement = vd->vertexDeclaration->findElementBySemantic(Ogre::VES_TEXTURE_COORDINATES);
        Ogre::HardwareVertexBufferSharedPtr vb;
        if(posElement)
            vb = vd->vertexBufferBinding->getBuffer(posElement->getSource());
        const unsigned char* raw = vb ? static_cast<const unsigned char*>(vb->lock(Ogre::HardwareBuffer::HBL_READ_ONLY)) : NULL;
        if(!raw)
        {
            WiiDebugLog("[CARMESH] part %d has no vertices\n", part);
            return;
        }

        const size_t stride = vb->getVertexSize();
        setCarVertexFormat(GX_LIGHTNULL);
        DisplayList& list = mCars[car].parts[part];
        if(list.data)
        {
            waitForGpu();
            GX_FreeDispList(list.data);
        }
        // Triangles that move are kept out of the list and drawn from their corners each frame.
        const std::vector<ArmPoint>& armPoints = mCars[car].armPoints;
        std::vector<ArmVertex>& arms = mCars[car].arms;
        std::vector<u32> fixed;
        fixed.reserve(vd->vertexCount);
        if(part == 0)
            arms.clear();
        float reach = 0.0f;
        for(u32 first = 0; first + 2u < vd->vertexCount; first += 3u)
        {
            ArmVertex corner[3];
            bool moves = false;
            for(u32 c = 0; c < 3u; ++c)
            {
                const unsigned char* base = raw + (first + c) * stride;
                const float* pos = NULL;
                const float* normal = NULL;
                const float* uv = NULL;
                posElement->baseVertexPointerToElement(base, &pos);
                if(normalElement) normalElement->baseVertexPointerToElement(base, &normal);
                if(uvElement) uvElement->baseVertexPointerToElement(base, &uv);
                corner[c].wheel = -1;
                reach = std::max(reach, sqrtf(pos[0] * pos[0] + pos[1] * pos[1] + pos[2] * pos[2]));
                for(int k = 0; k < 3; ++k)
                {
                    corner[c].position[k] = pos[k];
                    corner[c].normal[k] = normal && isFinite(normal[k]) ? static_cast<s8>(Ogre::Math::Clamp(normal[k], -1.0f, 1.0f) * 64.0f) : 0;
                }
                corner[c].uv[0] = uv ? uv[0] : 0.0f;
                corner[c].uv[1] = uv ? uv[1] : 0.0f;
                for(size_t a = 0; part == 0 && a < armPoints.size(); ++a)
                    if(fabsf(armPoints[a].position[0] - pos[0]) < 0.001f && fabsf(armPoints[a].position[1] - pos[1]) < 0.001f &&
                       fabsf(armPoints[a].position[2] - pos[2]) < 0.001f)
                    {
                        corner[c].wheel = static_cast<s8>(armPoints[a].wheel);
                        moves = true;
                    }
            }
            for(u32 c = 0; c < 3u; ++c)
                if(moves)
                    arms.push_back(corner[c]);
                else
                    fixed.push_back(first + c);
        }
#if defined(PC)
        XenosVideo::surface(false, part > 0 ? 0.25f : 0.0f);// wheels are rubber: see shaders/scene.frag
#endif
        list.data = recordTriangles(static_cast<u32>(fixed.size()), [&](u32 n0)
        {
            const u32 i = fixed[n0];
            const unsigned char* base = raw + i * stride;
            const float* pos = NULL;
            const float* normal = NULL;
            const float* uv = NULL;
            posElement->baseVertexPointerToElement(base, &pos);
            if(normalElement) normalElement->baseVertexPointerToElement(base, &normal);
            if(uvElement) uvElement->baseVertexPointerToElement(base, &uv);
            s8 n[3] = {0, 64, 0};
            for(int c = 0; c < 3 && normal; ++c)
                n[c] = isFinite(normal[c]) ? static_cast<s8>(Ogre::Math::Clamp(normal[c], -1.0f, 1.0f) * 64.0f) : 0;
            GX_Position3f32(pos[0], pos[1], pos[2]);
            GX_Normal3s8(n[0], n[1], n[2]);
            GX_TexCoord2f32(uv ? uv[0] : 0.0f, uv ? uv[1] : 0.0f);
        }, list.size, GX_VTXFMT3, kCarVertexBytes);
        vb->unlock();
        mCars[car].reach[part] = reach + 2.0f;// the arms move
        WiiDebugLog("[CARMESH] %s part %d: %u vertices, %u of them move\n", car.c_str(), part,
            static_cast<unsigned int>(vd->vertexCount), static_cast<unsigned int>(part == 0 ? arms.size() : 0u));
    }

    void Renderer::addLight(const float position[3], const float rgb[3], float rangeIn, float rangeOut)
    {
        Light light;
        memcpy(light.position, position, sizeof(light.position));
        memcpy(light.rgb, rgb, sizeof(light.rgb));
        light.rangeIn = rangeIn;
        light.rangeOut = rangeOut;
        mLights.push_back(light);
    }

    void Renderer::lightCar(const float position[3], bool isPlayer, bool fade)
    {
        const int kMax = 6;
        const float kSun = 20000.0f;
        const Light* chosen[kMax];
        float distance[kMax];
        int count = 0;
        const int limit = isPlayer ? kMax : 1;
        // Suns first, then lamps in reach, the nearest first.
        for(size_t i = 0; i < mLights.size(); ++i)
        {
            const Light& light = mLights[i];
            const bool sun = light.rangeOut >= kSun;
            if(!sun && !isPlayer)
                continue;
            const float dx = light.position[0] - position[0];
            const float dy = light.position[1] - position[1];
            const float dz = light.position[2] - position[2];
            const float d2 = dx * dx + dy * dy + dz * dz;
            if(!sun && d2 >= light.rangeOut * light.rangeOut)
                continue;
            const float d = sqrtf(d2);
            int at = count;
            while(at > 0)
            {
                const bool otherSun = chosen[at - 1]->rangeOut >= kSun;
                if(sun ? otherSun : (otherSun || distance[at - 1] <= d))
                    break;
                --at;
            }
            if(at >= limit)
                continue;
            for(int j = (count < limit ? count : limit - 1); j > at; --j)
            {
                chosen[j] = chosen[j - 1];
                distance[j] = distance[j - 1];
            }
            chosen[at] = &light;
            distance[at] = d;
            if(count < limit)
                ++count;
        }

        mCarLightMask = GX_LIGHTNULL;
        for(int i = 0; i < count; ++i)
        {
            const Light& light = *chosen[i];
            float strength = 1.0f;
            if(isPlayer)
            {
                strength = 0.6f;//the PC material's diffuse; the opponents' material has none
                if(fade)
                {
                    const float part = distance[i] / light.rangeOut;
                    float edge = 1.0f;
                    if(light.rangeOut > light.rangeIn)
                        edge = Ogre::Math::Clamp((light.rangeOut - distance[i]) / (light.rangeOut - light.rangeIn), 0.0f, 1.0f);
                    strength *= edge * (part < 1.0f ? 1.0f - part * part : 0.0f);
                }
            }
            GXColor colour;
            colour.r = static_cast<u8>(Ogre::Math::Clamp(light.rgb[0] * strength, 0.0f, 2.0f) * 127.5f);
            colour.g = static_cast<u8>(Ogre::Math::Clamp(light.rgb[1] * strength, 0.0f, 2.0f) * 127.5f);
            colour.b = static_cast<u8>(Ogre::Math::Clamp(light.rgb[2] * strength, 0.0f, 2.0f) * 127.5f);
            colour.a = 255;
            guVector world = {light.position[0], light.position[1], light.position[2]};
            guVector seen;
            guVecMultiply(mGameView, &world, &seen);
            GXLightObj object;
            GX_InitLightPos(&object, seen.x, seen.y, seen.z);
            GX_InitLightDir(&object, 0.0f, -1.0f, 0.0f);
            GX_InitLightAttn(&object, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
            GX_InitLightColor(&object, colour);
            GX_LoadLightObj(&object, static_cast<u8>(GX_LIGHT0 << i));
            mCarLightMask |= static_cast<u8>(GX_LIGHT0 << i);
        }
    }

    void Renderer::uploadCarShadow(const std::string& car, const float* xyz, u32 count)
    {
        mCars[car].shadow.assign(xyz, xyz + count * 3u);
    }

    // Which side of the line a-b the point c is on.
    static float turn(const float* a, const float* b, const float* c)
    {
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
    }

    void Renderer::drawCarShadow(const std::string& car, const float position[3], const float q[4],
        const float ground[3], const float normal[3])
    {
        const u32 kMaxPoints = 64;
        // As the PC shader: 0.3 dark at the camera, nothing left at 100 units.
        const float kDark = 0.3f;
        const float kReach = 100.0f;
#if defined(PC)
        XenosVideo::surface(false, 0.0f);
#endif

        std::map<std::string, CarModel>::const_iterator found = mCars.find(car);
        if(!mGameCameraValid || found == mCars.end() || found->second.shadow.size() < 9u)
            return;
        for(int i = 0; i < 3; ++i)
            if(!isFinite(position[i]) || !isFinite(ground[i]) || !isFinite(normal[i])) return;
        const Light* sun = NULL;
        for(size_t i = 0; i < mLights.size() && !sun; ++i)
            if(mLights[i].rangeOut >= 20000.0f)
                sun = &mLights[i];
        if(!sun)
            return;

        guVector centre = {position[0], position[1], position[2]};
        guVector seen;
        guVecMultiply(mGameView, &centre, &seen);
        const float fade = 1.0f + seen.z / kReach;//z is negative ahead of the camera
        if(fade <= 0.0f || fade > 1.0f)
            return;

        const Ogre::Vector3 n(normal[0], normal[1], normal[2]);
        const Ogre::Vector3 g(ground[0], ground[1], ground[2]);
        const Ogre::Vector3 at(position[0], position[1], position[2]);
        Ogre::Vector3 rays = at - Ogre::Vector3(sun->position[0], sun->position[1], sun->position[2]);
#if defined(PC)
        float way[3];
        sunWay(way);
        rays = Ogre::Vector3(-way[0], -way[1], -way[2]);
#endif
        rays.normalise();
        // A sun very low over this slope would stretch the shadow without end.
        if(rays.dotProduct(n) > -0.35f)
            rays -= n * (0.35f + rays.dotProduct(n));
        const float down = rays.dotProduct(n);
        Ogre::Vector3 across = n.crossProduct(fabsf(n.x) < 0.9f ? Ogre::Vector3::UNIT_X : Ogre::Vector3::UNIT_Z);
        across.normalise();
        const Ogre::Vector3 along = n.crossProduct(across);

        // Each corner slides along the sun's rays to the ground. The outline round them all is drawn as one
        // shape, so that no part of the ground is darkened twice.
        const std::vector<float>& corners = found->second.shadow;
        const Ogre::Quaternion rotation(q[0], q[1], q[2], q[3]);
        float points[kMaxPoints][2];
        u32 count = 0;
        for(size_t i = 0; i + 2u < corners.size() && count < kMaxPoints; i += 3u)
        {
            Ogre::Vector3 p = at + rotation * Ogre::Vector3(corners[i], corners[i + 1u], corners[i + 2u]) - g;
            const float t = -p.dotProduct(n) / down;
            if(t > 0.0f)
                p += rays * t;
            const float x = p.dotProduct(across), y = p.dotProduct(along);
            u32 slot = count++;
            for(; slot > 0u && (points[slot - 1u][0] > x || (points[slot - 1u][0] == x && points[slot - 1u][1] > y)); --slot)
            {
                points[slot][0] = points[slot - 1u][0];
                points[slot][1] = points[slot - 1u][1];
            }
            points[slot][0] = x;
            points[slot][1] = y;
        }

        // Outline of the sorted points: along one side, then back along the other.
        const float* outline[kMaxPoints * 2u];
        u32 size = 0;
        for(u32 i = 0; i < count; ++i)
        {
            while(size >= 2u && turn(outline[size - 2u], outline[size - 1u], points[i]) <= 0.0f)
                --size;
            outline[size++] = points[i];
        }
        const u32 side = size + 1u;
        for(u32 i = count - 1u; i-- > 0u;)
        {
            while(size >= side && turn(outline[size - 2u], outline[size - 1u], points[i]) <= 0.0f)
                --size;
            outline[size++] = points[i];
        }
        --size;//the first point again
        if(size < 3u)
            return;

        setStaticVertexFormat();
        applyFog();
        bindTexture(NULL);
        GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
        GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
        loadPerspective(mGameFovy);
        // A little nearer to the eye: the same place on the screen, but in front of the road.
        Mtx nearer, view;
        guMtxScale(nearer, 0.985f, 0.985f, 0.985f);
        guMtxConcat(nearer, mGameView, view);
        GX_LoadPosMtxImm(view, GX_PNMTX0);
        GX_SetCurrentMtx(GX_PNMTX0);
        const u8 alpha = static_cast<u8>(kDark * fade * 255.0f);
        GX_Begin(GX_TRIANGLEFAN, GX_VTXFMT1, static_cast<u16>(size));
        for(u32 i = 0; i < size; ++i)
        {
            const Ogre::Vector3 p = g + across * outline[i][0] + along * outline[i][1];
            GX_Position3f32(p.x, p.y, p.z);
            GX_Color4u8(0, 0, 0, alpha);
            GX_TexCoord2f32(0.0f, 0.0f);
        }
        GX_End();
    }

#if defined(X360)
    static void concat(float out[3][4], const float a[3][4], const Mtx b)
    {
        for(int row = 0; row < 3; ++row)
            for(int col = 0; col < 4; ++col)
            {
                out[row][col] = col == 3 ? a[row][3] : 0.0f;
                for(int k = 0; k < 3; ++k)
                    out[row][col] += a[row][k] * b[k][col];
            }
    }

    bool Renderer::startCarShadows(const std::string& player, const float position[3])
    {
        const float kAcross = 160.0f, kDeep = 200.0f;// units; shade_*.frag has them too
        const Light* sun = NULL;
        for(size_t i = 0; i < mLights.size() && !sun; ++i)
            if(mLights[i].rangeOut >= 20000.0f)
                sun = &mLights[i];
        if(!sun || !mGameCameraValid || !isFinite(position[0] + position[1] + position[2]))
            return false;
        const Ogre::Vector3 at(position[0], position[1], position[2]);
        Ogre::Vector3 rays = at - Ogre::Vector3(sun->position[0], sun->position[1], sun->position[2]);
#if defined(PC)
        float way[3];
        sunWay(way);
        rays = Ogre::Vector3(-way[0], -way[1], -way[2]);
#endif
        rays.normalise();
        Ogre::Vector3 across = rays.crossProduct(fabsf(rays.x) < 0.9f ? Ogre::Vector3::UNIT_X : Ogre::Vector3::UNIT_Z);
        across.normalise();
        const Ogre::Vector3 axis[3] = {across, rays.crossProduct(across), rays};

        // From the camera's space back to the world.
        Mtx back;
        for(int row = 0; row < 3; ++row)
        {
            back[row][3] = 0.0f;
            for(int k = 0; k < 3; ++k)
            {
                back[row][k] = mGameView[k][row];
                back[row][3] -= mGameView[k][row] * mGameView[k][3];
            }
        }
        // The wide picture lies ahead of the camera: shadows end 140 units from it.
        const Ogre::Vector3 centre(back[0][3] - back[0][2] * 62.0f, back[1][3] - back[1][2] * 62.0f, back[2][3] - back[2][2] * 62.0f);
        for(int row = 0; row < 3; ++row)
        {
            const float size = row == 2 ? kDeep : kAcross;
            for(int k = 0; k < 3; ++k)
                mSunView[row][k] = axis[row][k] / size;
            mSunView[row][3] = 0.5f - axis[row].dotProduct(centre) / size;
        }
        // The fine one takes in the player's car however it is turned.
        float reach = 1.0f;
        const std::vector<float>& corners = mCars[player].shadow;
        for(size_t i = 0; i + 2u < corners.size(); i += 3u)
            reach = std::max(reach, Ogre::Vector3(corners[i], corners[i + 1u], corners[i + 2u]).length());
        reach *= 1.25f;
        float fine[3];
        fine[0] = kAcross / (reach * 2.0f);
        for(int row = 0; row < 2; ++row)
            fine[row + 1] = 0.5f - (axis[row].dotProduct(at - centre) / kAcross + 0.5f) * fine[0];
        float fromCamera[3][4];
        concat(fromCamera, mSunView, back);
        XenosVideo::startShadows(fromCamera, fine);
        static bool told = false;
        if(!told)
        {
            told = true;
            WiiDebugLog("[SHADOW] sun along %.2f %.2f %.2f, player's car reaches %.1f\n", rays.x, rays.y, rays.z, reach / 1.25f);
        }
        return true;
    }

    void Renderer::castCarShadow(const std::string& car, int part, const float position[3], const float q[4])
    {
        std::map<std::string, CarModel>::const_iterator found = mCars.find(car);
        if(part < 0 || part >= 5 || found == mCars.end() || !found->second.parts[part].data || !isFinite(position[0] + position[1] + position[2]))
            return;
        Mtx model;
        makeTransform(model, Ogre::Quaternion(q[0], q[1], q[2], q[3]), Ogre::Vector3(position[0], position[1], position[2]));
        float light[3][4];
        concat(light, mSunView, model);
        XenosVideo::castShadow(found->second.parts[part].data, light);
    }
#endif

    void Renderer::renderCarPart(const std::string& car, int part, const float position[3], const float q[4])
    {
        if(part < 0 || part >= 5 || !mGameCameraValid)
            return;
        std::map<std::string, CarModel>::const_iterator found = mCars.find(car);
        if(found == mCars.end() || !found->second.parts[part].data)
            return;
        const DisplayList& list = found->second.parts[part];
        for(int i = 0; i < 3; ++i)
            if(!isFinite(position[i])) return;

#if !defined(X360)
        const float reach = found->second.reach[part];
        const float round[3] = {reach, reach, reach};
        const u8 halves = halvesOf(position, round);
        if(!halves)
            return;
#endif
        Mtx model, modelView;
        makeTransform(model, Ogre::Quaternion(q[0], q[1], q[2], q[3]), Ogre::Vector3(position[0], position[1], position[2]));
        guMtxConcat(mGameView, model, modelView);

        setCarVertexFormat(mCarLightMask);
#if defined(X360)
        XenosVideo::shade();
#endif
        loadPerspective(mGameFovy);
        GX_LoadPosMtxImm(modelView, GX_PNMTX0);
        GX_LoadNrmMtxImm(modelView, GX_PNMTX0);
        GX_SetCurrentMtx(GX_PNMTX0);
        GXTexture* skin = getTexture(carSkinName(car), true);
        bindTexture(skin ? &skin->object : NULL);
        if(skin)
        {
            GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_TEXC, GX_CC_RASC, GX_CC_ZERO);
            GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_2, GX_TRUE, GX_TEVPREV);
        }
#if defined(X360)
        GX_CallDispList(list.data, list.size);
#else
        {
            TapePause pause;
            playList(list.data, list.size, halves);
        }
#endif

        const std::vector<ArmVertex>& arms = found->second.arms;
        if(part == 0 && !arms.empty())
        {
            GX_Begin(GX_TRIANGLES, GX_VTXFMT3, static_cast<u16>(arms.size()));
            for(size_t i = 0; i < arms.size(); ++i)
            {
                const ArmVertex& v = arms[i];
                GX_Position3f32(v.position[0], v.position[1] - (v.wheel >= 0 ? mCarArms[v.wheel] : 0.0f), v.position[2]);
                GX_Normal3s8(v.normal[0], v.normal[1], v.normal[2]);
                GX_TexCoord2f32(v.uv[0], v.uv[1]);
            }
            GX_End();
        }
    }

    void Renderer::drawArrow(const float q[4])
    {
        std::map<std::string, CarModel>::const_iterator found = mCars.find(arrowName());
        if(found == mCars.end() || !found->second.parts[0].data)
            return;
        for(int i = 0; i < 4; ++i)
            if(!isFinite(q[i])) return;

        // Where the PC version has it: its camera sees 90 degrees up and down and, on a 4:3 screen, as much across,
        // so across is a third more here to be as far from the edge.
        const float kAcross = -0.75f * 4.0f / 3.0f, kUp = 0.55f, kAway = -1.0f, kSize = 0.2f;
        Mtx model;
        makeTransform(model, Ogre::Quaternion(q[0], q[1], q[2], q[3]), Ogre::Vector3(kAcross, kUp, kAway));
        for(int row = 0; row < 3; ++row)
            for(int col = 0; col < 3; ++col)
                model[row][col] *= kSize;

        // All of its light is the texture's own.
        setCarVertexFormat(GX_LIGHTNULL);
        const GXColor white = {255, 255, 255, 255};
        GX_SetChanAmbColor(GX_COLOR0A0, white);
        // Closer than anything of the race can be, so nothing hides it.
        Mtx44 projection;
        const float aspect = (CONF_GetAspectRatio() == CONF_ASPECT_16_9) ? (16.0f / 9.0f) : (4.0f / 3.0f);
        guPerspective(projection, 90.0f, aspect, 0.5f, kFar);
        GX_LoadProjectionMtx(projection, GX_PERSPECTIVE);
        GX_LoadPosMtxImm(model, GX_PNMTX0);
        GX_LoadNrmMtxImm(model, GX_PNMTX0);
        GX_SetCurrentMtx(GX_PNMTX0);
        GXTexture* skin = getTexture("OriginalArrow", true);
        bindTexture(skin ? &skin->object : NULL);
#if defined(X360)
        GX_CallDispList(found->second.parts[0].data, found->second.parts[0].size);
#else
        TapePause pause;
        playList(found->second.parts[0].data, found->second.parts[0].size, 3u);
#endif
    }

    void Renderer::setTerrainTextureName(const std::string& textureName)
    {
        if(textureName.empty())
            return;

        mTerrainTextureName = textureName;
    }

    void Renderer::setTerrainTextureClamp(bool clampTexture)
    {
        mTerrainTextureClamp = clampTexture;
    }

    void Renderer::setTerrainTextureScale(float scaleU, float scaleV)
    {
        mTerrainTextureScaleU = scaleU;
        mTerrainTextureScaleV = scaleV;
    }

    void Renderer::setTerrainChunkColorF32(float r, float g, float b)
    {
        mChunkR = r;
        mChunkG = g;
        mChunkB = b;
    }

    bool Renderer::uploadTerrainIndexedData(const float* vertexPositions, u32 vertexCount, const u32* indices, u32 indexCount)
    {
        if(!vertexPositions || !indices || vertexCount < 3 || indexCount < 3)
            return false;

        const u32 baseVert = static_cast<u32>(mTerrainDirectVertices.size()) / 3;
        const u32 baseIdx = static_cast<u32>(mTerrainDirectIndices.size());
        const u32 uvStart = static_cast<u32>(mTerrainDirectUVByIndex.size() / 2u);
        const u32 floatCount = vertexCount * 3;
        mTerrainDirectVertices.insert(mTerrainDirectVertices.end(), vertexPositions, vertexPositions + floatCount);

        for(u32 i = 0; i < indexCount; ++i)
            mTerrainDirectIndices.push_back(indices[i] + baseVert);

        TerrainChunkBatch batch;
        batch.indexStart = baseIdx;
        batch.indexCount = indexCount;
        batch.uvStart = uvStart;
        batch.textureName = mTerrainTextureName;
        batch.clampTexture = mTerrainTextureClamp;
        batch.textureScaleU = mTerrainTextureScaleU;
        batch.textureScaleV = mTerrainTextureScaleV;
        mTerrainChunkBatches.push_back(batch);

        mTerrainDirectDataValid = true;

        float minX = 1e30f, minY = 1e30f, minZ = 1e30f;
        float maxX = -1e30f, maxY = -1e30f, maxZ = -1e30f;
        for(u32 i = 0; i < vertexCount; ++i)
        {
            const float px = vertexPositions[i * 3 + 0];
            const float py = vertexPositions[i * 3 + 1];
            const float pz = vertexPositions[i * 3 + 2];
            if(px < minX) minX = px; if(px > maxX) maxX = px;
            if(py < minY) minY = py; if(py > maxY) maxY = py;
            if(pz < minZ) minZ = pz; if(pz > maxZ) maxZ = pz;
        }
        WiiDebugLog("[GXDIR] indexed terrain chunk bbox (%.1f,%.1f,%.1f)-(%.1f,%.1f,%.1f) verts=%u idx=%u total=%u\n",
            minX, minY, minZ, maxX, maxY, maxZ, static_cast<unsigned int>(vertexCount), static_cast<unsigned int>(indexCount),
            static_cast<unsigned int>(mTerrainDirectVertices.size() / 3));

        const float cx = (minX + maxX) * 0.5f;
        const float cy = (minY + maxY) * 0.5f;
        const float cz = (minZ + maxZ) * 0.5f;
        if(mTerrainDirectVertices.size() / 3 == vertexCount)
            setTerrainFocusF32(cx, cy, cz);
        return true;
    }

    bool Renderer::uploadTerrainIndexedDataWithUV(const float* vertexPositions, u32 vertexCount, const u32* indices, u32 indexCount, const float* uvByIndexF32,
        const GXColor* colourByIndex)
    {
        if(!uploadTerrainIndexedData(vertexPositions, vertexCount, indices, indexCount))
            return false;

        if(!uvByIndexF32)
            return false;

        const u32 floatCount = indexCount * 2u;
        const u32 uvStart = static_cast<u32>(mTerrainDirectUVByIndex.size() / 2u);
        mTerrainDirectUVByIndex.insert(mTerrainDirectUVByIndex.end(), uvByIndexF32, uvByIndexF32 + floatCount);
        const GXColor white = {255, 255, 255, 255};
        mTerrainDirectColours.resize(uvStart, white);
        if(colourByIndex)
            mTerrainDirectColours.insert(mTerrainDirectColours.end(), colourByIndex, colourByIndex + indexCount);
        else
            mTerrainDirectColours.resize(uvStart + indexCount, white);
        if(!mTerrainChunkBatches.empty())
            mTerrainChunkBatches.back().uvStart = uvStart;
        return true;
    }

    void Renderer::updateCameraFromInput()
    {
        static u32 sPrevHeld = 0;

        // WiiInput::Update() has already scanned this frame. A second scan here
        // would swallow button presses before the game sees them.
        // NOTE: no PAD_ScanPads/PAD_Buttons* here: GameCube PAD was never
        // initialized (no PAD_Init) and PAD_Read jumps through a null SI
        // vector -> ISI at 0x00000000. Debug camera is Wiimote-only.
        // NOTE: camera no longer moves from input. Controls drive the car;
        // the chase camera follows the car yaw/position every frame.
        // Minus cycles the terrain render stage for diagnostics.
        const u32 held = WPAD_ButtonsHeld(0);
        const u32 down = WPAD_ButtonsDown(0);
        const u32 rising = held & ~sPrevHeld;

        mCameraOffsetX = 0.0f;
        mCameraOffsetY = 0.0f;
        mCameraOffsetZ = 0.0f;
        gCameraYawDeg = 0.0f;
        gUseGameplayCameraMode = true;

        if((down & WPAD_BUTTON_MINUS) || (rising & WPAD_BUTTON_MINUS))
        {
            gTerrainPipelineStage = getNextTerrainPipelineStage(gTerrainPipelineStage);
            WiiDebugLog("[TERRAIN_PIPELINE] stage=%d (%s)\n",
                gTerrainPipelineStage,
                getTerrainPipelineStageName(gTerrainPipelineStage));
        }

        sPrevHeld = held;
    }

    void Renderer::renderTerrainBuffer()
    {
        if(gWiiTerrainDiagStage >= 4)
            updateCameraFromInput();

        if(gWiiTerrainDiagStage >= 4 && mGameCameraValid && mTerrainDirectDataValid &&
           gTerrainPipelineStage == TERRAIN_PIPELINE_REAL_TEXTURE)
        {
            renderTerrainLists();
            return;
        }

        if(gWiiTerrainDiagStage == 1)
        {
            Mtx ident;
            Mtx44 ortho;
            guMtxIdentity(ident);
            guOrtho(ortho, 0.0f, 480.0f, 0.0f, 640.0f, 0.0f, 1.0f);
            GX_LoadProjectionMtx(ortho, GX_ORTHOGRAPHIC);
            GX_LoadPosMtxImm(ident, GX_PNMTX0);
            GX_SetCurrentMtx(GX_PNMTX0);

            GX_ClearVtxDesc();
            GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
            GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
            GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
            GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
            GX_SetNumChans(1);
            GX_SetNumTexGens(0);
            GX_SetNumTevStages(1);
            GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
            GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
            GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
            GX_SetCullMode(GX_CULL_NONE);

            GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
            GX_Position3s16(0, 0, 0);     GX_Color4u8(255, 255, 0, 255);
            GX_Position3s16(640, 0, 0);   GX_Color4u8(255, 255, 0, 255);
            GX_Position3s16(640, 480, 0); GX_Color4u8(255, 255, 0, 255);
            GX_Position3s16(0, 480, 0);   GX_Color4u8(255, 255, 0, 255);
            GX_End();

            static int sStage1Log = 0;
            if(sStage1Log < 3)
            {
                WiiDebugLog("[VISDBG] stage1 fullscreen quad drawn\n");
                sStage1Log++;
            }
            return;
        }

        mTerrainProbeRenderCalled = true;

        static int sRenderLogCounter = 0;
        if(sRenderLogCounter < 3)
        {
            WiiDebugLog("[TERRAIN_RENDER] entry dataValid=%d verts=%u indices=%u\n",
                mTerrainDirectDataValid ? 1 : 0,
                static_cast<unsigned int>(mTerrainDirectVertices.size() / 3),
                static_cast<unsigned int>(mTerrainDirectIndices.size()));
            sRenderLogCounter++;
        }

        if(!mTerrainDirectDataValid || mTerrainDirectVertices.empty() || mTerrainDirectIndices.empty())
        {
            static int sEarlyLog = 0;
            if(sEarlyLog < 3)
            {
                WiiDebugLog("[TERRAIN_RENDER] EARLY RETURN: dataValid=%d verts=%u indices=%u\n",
                    mTerrainDirectDataValid ? 1 : 0,
                    static_cast<unsigned int>(mTerrainDirectVertices.size()),
                    static_cast<unsigned int>(mTerrainDirectIndices.size()));
                sEarlyLog++;
            }
            return;
        }

        const u32 indexCount = static_cast<u32>(mTerrainDirectIndices.size());
        const u32 vertexCount = static_cast<u32>(mTerrainDirectVertices.size() / 3);
        mTerrainProbeDrawCount = (indexCount / 3) * 3;

        u32 maxIndex = 0;
        for(u32 i = 0; i < indexCount; ++i)
        {
            if(mTerrainDirectIndices[i] > maxIndex)
                maxIndex = mTerrainDirectIndices[i];
        }
        u32 nonFiniteVerts = 0;
        for(u32 v = 0; v < vertexCount; ++v)
        {
            const float x = mTerrainDirectVertices[v * 3 + 0];
            const float y = mTerrainDirectVertices[v * 3 + 1];
            const float z = mTerrainDirectVertices[v * 3 + 2];
            if(!((x == x) && (y == y) && (z == z)))
                ++nonFiniteVerts;
        }
        static int sContractRenderLogs = 0;
        if(sContractRenderLogs < 16)
        {
            WiiDebugLog("[CONTRACT][RENDER] stage=%d verts=%u idx=%u maxIdx=%u nonFinite=%u\n",
                gWiiTerrainDiagStage,
                static_cast<unsigned int>(vertexCount),
                static_cast<unsigned int>(indexCount),
                static_cast<unsigned int>(maxIndex),
                static_cast<unsigned int>(nonFiniteVerts));
            sContractRenderLogs++;
        }
        if(maxIndex >= vertexCount)
        {
            WiiDebugLog("[CONTRACT][RENDER][FAIL] maxIdx=%u verts=%u\n",
                static_cast<unsigned int>(maxIndex),
                static_cast<unsigned int>(vertexCount));
        }

        const f32 useX = mPlayerValid ? mPlayerX : (mCarStartX != 0.0f ? mCarStartX : mTerrainFocusX);
        const f32 useY = mPlayerValid ? mPlayerY : (mCarStartY != 0.0f ? mCarStartY : mTerrainFocusY);
        const f32 useZ = mPlayerValid ? mPlayerZ : (mCarStartZ != 0.0f ? mCarStartZ : mTerrainFocusZ);

        f32 fwdX = mCarForwardX;
        f32 fwdY = mCarForwardY;
        f32 fwdZ = mCarForwardZ;
        const f32 fwdLenSq = fwdX * fwdX + fwdY * fwdY + fwdZ * fwdZ;
        if(fwdLenSq > 0.0001f)
        {
            const f32 invLen = 1.0f / sqrtf(fwdLenSq);
            fwdX *= invLen;
            fwdY *= invLen;
            fwdZ *= invLen;
        }
        else
        {
            fwdX = 0.0f;
            fwdY = 0.0f;
            fwdZ = -1.0f;
        }

        const f32 cameraBackDist = 65.0f;
        const f32 cameraHeight = 15.0f;
        const f32 lookAheadDist = 120.0f;

        static int sCamLogCounter = 0;
        if(sCamLogCounter < 3)
        {
            WiiDebugLog("[TERRAIN_RENDER] carStart=(%.1f,%.1f,%.1f) terrainFocus=(%.1f,%.1f,%.1f)\n",
                mCarStartX, mCarStartY, mCarStartZ,
                mTerrainFocusX, mTerrainFocusY, mTerrainFocusZ);
            sCamLogCounter++;
        }

        Mtx view;
        Mtx modelView;
        float minX = 1.0e30f, minY = 1.0e30f, minZ = 1.0e30f;
        float maxX = -1.0e30f, maxY = -1.0e30f, maxZ = -1.0e30f;
        for(u32 v = 0; v < vertexCount; ++v)
        {
            const float x = mTerrainDirectVertices[v * 3 + 0];
            const float y = mTerrainDirectVertices[v * 3 + 1];
            const float z = mTerrainDirectVertices[v * 3 + 2];
            if(x < minX) minX = x;
            if(x > maxX) maxX = x;
            if(y < minY) minY = y;
            if(y > maxY) maxY = y;
            if(z < minZ) minZ = z;
            if(z > maxZ) maxZ = z;
        }

        const f32 centerX = (minX + maxX) * 0.5f;
        const f32 centerY = (minY + maxY) * 0.5f;
        const f32 centerZ = (minZ + maxZ) * 0.5f;

        const bool fixedCam = kForceTransformIsolation ? true : (gWiiTerrainDiagStage <= 3);
        const float yawRadCam = gCameraYawDeg * 0.01745329251f;
        float camOffX = 0.0f, camOffZ = 0.0f, lookOffX = 0.0f, lookOffZ = 0.0f;
        WiiGX_RotateXZ(-fwdX * cameraBackDist, -fwdZ * cameraBackDist, yawRadCam, &camOffX, &camOffZ);
        WiiGX_RotateXZ(fwdX * lookAheadDist, fwdZ * lookAheadDist, yawRadCam, &lookOffX, &lookOffZ);
        const f32 focusX = fixedCam ? centerX : (useX + lookOffX + mCameraOffsetX);
        const f32 focusY = fixedCam ? centerY : (useY + 6.0f + mCameraOffsetY);
        const f32 focusZ = fixedCam ? centerZ : (useZ + lookOffZ + mCameraOffsetZ);
        guVector camera = {
            fixedCam ? centerX : (useX + camOffX + mCameraOffsetX),
            fixedCam ? (maxY + 900.0f) : (useY + cameraHeight + mCameraOffsetY),
            fixedCam ? centerZ : (useZ + camOffZ + mCameraOffsetZ)
        };
        guVector up = {0.0f, 1.0f, 0.0f};
        guVector look = {focusX, focusY, focusZ};

        static int sCamActualLogCounter = 0;
        if(sCamActualLogCounter < 3)
        {
            WiiDebugLog("[TERRAIN_RENDER] camera at (%.1f,%.1f,%.1f) looking at (%.1f,%.1f,%.1f) fwd=(%.2f,%.2f,%.2f)\n",
                camera.x, camera.y, camera.z,
                look.x, look.y, look.z,
                fwdX, fwdY, fwdZ);
            WiiDebugLog("[TERRAIN_XFORM] fixedCam=%d forceIsolation=%d\n", fixedCam ? 1 : 0, kForceTransformIsolation ? 1 : 0);
            WiiDebugLog("[TERRAIN_XFORM] bbox=(%.1f,%.1f,%.1f)-(%.1f,%.1f,%.1f) center=(%.1f,%.1f,%.1f)\n",
                minX, minY, minZ, maxX, maxY, maxZ, centerX, centerY, centerZ);
            sCamActualLogCounter++;
        }

        Mtx44 projection;
        const float aspect = (CONF_GetAspectRatio() == CONF_ASPECT_16_9) ? (16.0f / 9.0f) : (4.0f / 3.0f);
        guPerspective(projection, 60.0f, aspect, 1.0f, 20000.0f);
        GX_LoadProjectionMtx(projection, GX_PERSPECTIVE);

        guLookAt(view, &camera, &up, &look);

        guMtxIdentity(modelView);
        guMtxConcat(view, modelView, modelView);
        GX_LoadPosMtxImm(modelView, GX_PNMTX0);
        GX_SetCurrentMtx(GX_PNMTX0);

        GX_SetCullMode(GX_CULL_NONE);
        GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
        GX_ClearVtxDesc();
        GX_SetVtxDesc(GX_VA_POS, GX_INDEX16);
        GX_SetVtxDesc(GX_VA_CLR0, GX_INDEX16);
        GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
        GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
        GX_SetNumChans(1);
        GX_SetNumTexGens(0);
        GX_SetNumTevStages(1);
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);

        if(gWiiTerrainDiagStage == 2)
        {
            Mtx ident;
            guMtxIdentity(ident);
            GX_LoadPosMtxImm(ident, GX_PNMTX0);
            GX_SetCurrentMtx(GX_PNMTX0);

            Mtx44 persp;
            const float aspect2 = (CONF_GetAspectRatio() == CONF_ASPECT_16_9) ? (16.0f / 9.0f) : (4.0f / 3.0f);
            guPerspective(persp, 60.0f, aspect2, 1.0f, 5000.0f);
            GX_LoadProjectionMtx(persp, GX_PERSPECTIVE);

            GX_ClearVtxDesc();
            GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
            GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
            GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
            GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
            GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
            GX_SetCullMode(GX_CULL_NONE);
            GX_SetLineWidth(48, GX_TO_ONE);

            // Big camera-space triangle: should always be visible if 3D transform path works.
            GX_Begin(GX_TRIANGLES, GX_VTXFMT0, 3);
            GX_Position3s16(-300, -180, -700); GX_Color4u8(255, 0, 255, 255);
            GX_Position3s16( 300, -180, -700); GX_Color4u8(255, 0, 255, 255);
            GX_Position3s16(   0,  240, -700); GX_Color4u8(255, 0, 255, 255);
            GX_End();

            // Big camera-space axis lines.
            GX_Begin(GX_LINES, GX_VTXFMT0, 6);
            GX_Position3s16(-500, 0, -700); GX_Color4u8(255, 0, 0, 255);
            GX_Position3s16( 500, 0, -700); GX_Color4u8(255, 0, 0, 255);

            GX_Position3s16(0, -500, -700); GX_Color4u8(0, 255, 0, 255);
            GX_Position3s16(0,  500, -700); GX_Color4u8(0, 255, 0, 255);

            GX_Position3s16(0, 0, -1200); GX_Color4u8(0, 128, 255, 255);
            GX_Position3s16(0, 0,  -200); GX_Color4u8(0, 128, 255, 255);
            GX_End();

            // Draw an indexed terrain subset transformed into camera space.
            if(mTerrainDirectDataValid && vertexCount > 0 && !mTerrainDirectIndices.empty())
            {
                const u32 triVerts = (mTerrainProbeDrawCount > 300u) ? 300u : mTerrainProbeDrawCount;
                u16 lastValid = 0;
                u32 invalid = 0;
                GX_Begin(GX_TRIANGLES, GX_VTXFMT0, triVerts);
                for(u32 i = 0; i < triVerts; ++i)
                {
                    const u32 idxRaw = mTerrainDirectIndices[i];
                    const u32 vi = (idxRaw < vertexCount) ? idxRaw : static_cast<u32>(lastValid);
                    if(idxRaw >= vertexCount)
                        ++invalid;
                    lastValid = static_cast<u16>(vi);

                    const float fx = mTerrainDirectVertices[vi * 3 + 0] - centerX;
                    const float fy = mTerrainDirectVertices[vi * 3 + 1] - centerY;
                    const float fz = mTerrainDirectVertices[vi * 3 + 2] - centerZ - 1200.0f;

                    const s16 sx = (fx < -32768.0f) ? static_cast<s16>(-32768) : ((fx > 32767.0f) ? static_cast<s16>(32767) : static_cast<s16>(fx));
                    const s16 sy = (fy < -32768.0f) ? static_cast<s16>(-32768) : ((fy > 32767.0f) ? static_cast<s16>(32767) : static_cast<s16>(fy));
                    const s16 sz = (fz < -32768.0f) ? static_cast<s16>(-32768) : ((fz > 32767.0f) ? static_cast<s16>(32767) : static_cast<s16>(fz));

                    GX_Position3s16(sx, sy, sz);
                    GX_Color4u8(0, 255, 255, 255);
                }
                GX_End();

                static int sStage2SubsetLog = 0;
                if(sStage2SubsetLog < 3)
                {
                    WiiDebugLog("[VISDBG] stage2 indexed terrain subset drawn verts=%u invalid=%u\n",
                        static_cast<unsigned int>(triVerts),
                        static_cast<unsigned int>(invalid));
                    sStage2SubsetLog++;
                }
            }

            static int sStage2Log = 0;
            if(sStage2Log < 3)
            {
                WiiDebugLog("[VISDBG] stage2 camera-space 3D primitives + terrain subset drawn\n");
                sStage2Log++;
            }
            return;
        }

        // Stable baseline path: draw terrain in centered camera-space.
        if(gWiiTerrainDiagStage >= 4)
        {
            static u16 sCheckerTex565[128 * 128] ATTRIBUTE_ALIGN(32);
            static GXTexObj sTerrainTexObj;
            static GXTexObj sCheckerTexObj;
            static bool sTerrainTexReady = false;
            static bool sCheckerTexReady = false;
            static std::string sLoadedTerrainTextureName;
            static std::string sLoadedTerrainTextureSource;
            static bool sLoadedTerrainTextureClamp = false;
            static std::map<std::string, TerrainTextureCacheEntry> sTerrainTex565Cache;
            static int sTexNotReadyLogs = 0;
            const char* kPinnedTerrainTextureAlt = "roadsection2.tga";
            const float kTerrainPlanarTextureScale = 10.0f;

            const u32 drawCountStable = (mTerrainProbeDrawCount < indexCount) ? mTerrainProbeDrawCount : indexCount;
            const bool hasInlineUV = mTerrainDirectUVByIndex.size() >= (static_cast<size_t>(drawCountStable) * 2u);

            GX_LoadPosMtxImm(mGameCameraValid ? mGameView : view, GX_PNMTX0);
            GX_SetCurrentMtx(GX_PNMTX0);

            Mtx44 persp;
            const float aspect2 = (CONF_GetAspectRatio() == CONF_ASPECT_16_9) ? (16.0f / 9.0f) : (4.0f / 3.0f);
            guPerspective(persp, mGameCameraValid ? mGameFovy : 60.0f, aspect2, 1.0f, 20000.0f);
            GX_LoadProjectionMtx(persp, GX_PERSPECTIVE);

            const bool textureModeRequested = (gTerrainPipelineStage == TERRAIN_PIPELINE_UV_CHECKER) ||
                                              (gTerrainPipelineStage == TERRAIN_PIPELINE_REAL_TEXTURE);
            if(gTerrainPipelineStage == TERRAIN_PIPELINE_UV_CHECKER && !sCheckerTexReady)
            {
                buildCheckerTextureRGB565(sCheckerTex565, 128u, 128u);
                DCFlushRange(sCheckerTex565, sizeof(sCheckerTex565));
                GX_InitTexObj(&sCheckerTexObj, sCheckerTex565, 128, 128, GX_TF_RGB565, GX_REPEAT, GX_REPEAT, GX_FALSE);
                GX_InitTexObjLOD(&sCheckerTexObj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
                sCheckerTexReady = true;
            }
            GX_ClearVtxDesc();
            GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
            GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
            if(textureModeRequested)
                GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
            GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
            GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
            if(textureModeRequested)
                GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
            GX_SetNumChans(1);
            GX_SetNumTexGens(textureModeRequested ? 1 : 0);
            GX_SetNumTevStages(1);
            if(textureModeRequested)
                GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
            GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
            GX_SetCullMode(GX_CULL_NONE);

            const float yawRad = gCameraYawDeg * 0.01745329251f;
            const float cYaw = cosf(yawRad);
            const float sYaw = sinf(yawRad);

            std::vector<TerrainChunkBatch> drawBatches;
            if(!mTerrainChunkBatches.empty())
                drawBatches = mTerrainChunkBatches;
            else
            {
                TerrainChunkBatch single;
                single.indexStart = 0;
                single.indexCount = drawCountStable;
                single.uvStart = 0;
                single.textureName = mTerrainTextureName;
                single.clampTexture = mTerrainTextureClamp;
                single.textureScaleU = mTerrainTextureScaleU;
                single.textureScaleV = mTerrainTextureScaleV;
                drawBatches.push_back(single);
            }

            unsigned int frameBatchCount = 0;
            unsigned int frameNoUVBatchCount = 0;

            for(size_t bi = 0; bi < drawBatches.size(); ++bi)
            {
                TerrainChunkBatch batch = drawBatches[bi];
                if(batch.indexStart >= drawCountStable)
                    continue;
                if(batch.indexStart + batch.indexCount > drawCountStable)
                    batch.indexCount = drawCountStable - batch.indexStart;
                if(batch.indexCount == 0)
                    continue;

                bool useTerrainTexture = false;
                bool batchHasUV = false;
                u32 uvStart = batch.uvStart;

                if(textureModeRequested)
                {
                    std::string requestedTexture = batch.textureName;
                    if(requestedTexture.empty())
                    {
                        continue;
                    }
                    std::string cacheKey = requestedTexture;
                    cacheKey += batch.clampTexture ? "|clamp" : "|wrap";

                    if(sLoadedTerrainTextureName != requestedTexture || sLoadedTerrainTextureClamp != batch.clampTexture)
                        sTerrainTexReady = false;

                    Ogre::TexturePtr resolvedTex;
                    std::string resolvedName;
                    {
                        std::vector<std::string> candidates;
                        candidates.push_back(requestedTexture);

                        const size_t dot = requestedTexture.find_last_of('.');
                        const std::string base = (dot == std::string::npos) ? requestedTexture : requestedTexture.substr(0, dot);
                        if(!base.empty())
                        {
                            candidates.push_back(base + "_m_1.tex");
                            candidates.push_back(base + "_m_2.tex");
                            candidates.push_back(base + "_m_3.tex");
                            candidates.push_back(base + ".tga");
                            candidates.push_back(base + ".png");
                        }

                        for(size_t ci = 0; ci < candidates.size(); ++ci)
                        {
                            Ogre::TexturePtr probe = Ogre::TextureManager::getSingleton().getByName(candidates[ci], "tempRes");
                            const Ogre::Texture* p = probe.get();
                            if(p && p->getRawData() && p->getWidth() > 0 && p->getHeight() > 0)
                            {
                                resolvedTex = probe;
                                resolvedName = candidates[ci];
                                break;
                            }
                        }
                    }

                    bool textureResolvedForBatch = false;

                    if(!sTerrainTexReady)
                    {
                        const char* requestedName = requestedTexture.c_str();
                        Ogre::TexturePtr tex = resolvedTex;
                        if(!tex.get())
                            tex = Ogre::TextureManager::getSingleton().getByName(requestedName, "tempRes");
                        const Ogre::Texture* texPtr = tex.get();
                        const unsigned char* src = texPtr ? texPtr->getRawData() : 0;
                        unsigned int srcW = texPtr ? texPtr->getWidth() : 0;
                        unsigned int srcH = texPtr ? texPtr->getHeight() : 0;
                        Ogre::PixelFormat srcFmt = texPtr ? texPtr->getFormat() : Ogre::PF_UNKNOWN;
                        std::string srcName = resolvedName.empty() ? std::string(requestedName) : resolvedName;

                        if(!(src && srcW > 0 && srcH > 0) && requestedTexture.empty())
                        {
                            Ogre::TexturePtr texAlt = Ogre::TextureManager::getSingleton().getByName(kPinnedTerrainTextureAlt, "tempRes");
                            const Ogre::Texture* texAltPtr = texAlt.get();
                            if(texAltPtr && texAltPtr->getRawData() && texAltPtr->getWidth() > 0 && texAltPtr->getHeight() > 0)
                            {
                                src = texAltPtr->getRawData();
                                srcW = texAltPtr->getWidth();
                                srcH = texAltPtr->getHeight();
                                srcFmt = texAltPtr->getFormat();
                                srcName = kPinnedTerrainTextureAlt;
                            }
                        }

                        if(!(src && srcW > 0 && srcH > 0) && requestedTexture.empty())
                        {
                            Ogre::String fallbackName;
                            Ogre::TexturePtr fallback = Ogre::TextureManager::getSingleton().getFirstPopulatedTexture(&fallbackName);
                            const Ogre::Texture* fallbackPtr = fallback.get();
                            if(fallbackPtr && fallbackPtr->getRawData() && fallbackPtr->getWidth() > 0 && fallbackPtr->getHeight() > 0)
                            {
                                src = fallbackPtr->getRawData();
                                srcW = fallbackPtr->getWidth();
                                srcH = fallbackPtr->getHeight();
                                srcFmt = fallbackPtr->getFormat();
                                srcName = fallbackName;
                            }
                        }

                        if(src && srcW > 0 && srcH > 0)
                        {
                            std::map<std::string, TerrainTextureCacheEntry>::iterator cachedTex = sTerrainTex565Cache.find(cacheKey);
                            if(cachedTex != sTerrainTex565Cache.end() &&
                               cachedTex->second.width == srcW &&
                               cachedTex->second.height == srcH &&
                               cachedTex->second.pixels.size() == static_cast<size_t>(srcW) * static_cast<size_t>(srcH))
                            {
                                DCFlushRange(&cachedTex->second.pixels[0], cachedTex->second.pixels.size() * sizeof(u16));
                                const u8 wrapMode = batch.clampTexture ? GX_CLAMP : GX_REPEAT;
                                GX_InitTexObj(&sTerrainTexObj, &cachedTex->second.pixels[0], cachedTex->second.width, cachedTex->second.height, GX_TF_RGB565, wrapMode, wrapMode, GX_FALSE);
                                GX_InitTexObjLOD(&sTerrainTexObj, GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
                                sTerrainTexReady = true;
                                sLoadedTerrainTextureName = requestedTexture;
                                sLoadedTerrainTextureSource = srcName;
                                sLoadedTerrainTextureClamp = batch.clampTexture;
                                textureResolvedForBatch = true;
                            }
                            else
                            {
                                TerrainTextureCacheEntry cached;
                                cached.width = srcW;
                                cached.height = srcH;
                                cached.pixels.resize(static_cast<size_t>(srcW) * static_cast<size_t>(srcH));
                                buildTiledTextureRGB565(&cached.pixels[0], srcW, srcH, src, srcFmt);
                                sTerrainTex565Cache[cacheKey] = cached;
                                TerrainTextureCacheEntry& cacheRef = sTerrainTex565Cache[cacheKey];
                                DCFlushRange(&cacheRef.pixels[0], cacheRef.pixels.size() * sizeof(u16));
                                const u8 wrapMode = batch.clampTexture ? GX_CLAMP : GX_REPEAT;
                                GX_InitTexObj(&sTerrainTexObj, &cacheRef.pixels[0], cacheRef.width, cacheRef.height, GX_TF_RGB565, wrapMode, wrapMode, GX_FALSE);
                                GX_InitTexObjLOD(&sTerrainTexObj, GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
                                sTerrainTexReady = true;
                                sLoadedTerrainTextureName = requestedTexture;
                                sLoadedTerrainTextureSource = srcName;
                                sLoadedTerrainTextureClamp = batch.clampTexture;
                                textureResolvedForBatch = true;
                            }
                        }
                        else if(sTexNotReadyLogs < 32)
                        {
                            WiiDebugLog("[TEX_BIND] texture not ready requested='%s'\n", requestedName);
                            sTexNotReadyLogs++;
                        }
                    }
                    else
                    {
                        textureResolvedForBatch = true;
                    }

                    if(!textureResolvedForBatch)
                    {
                        continue;
                    }

                    useTerrainTexture = sTerrainTexReady;
                    batchHasUV = hasInlineUV && (mTerrainDirectUVByIndex.size() >= (static_cast<size_t>(uvStart + batch.indexCount) * 2u));
                    frameBatchCount++;
                    if(!batchHasUV)
                        frameNoUVBatchCount++;
                }

                if(gTerrainPipelineStage == TERRAIN_PIPELINE_UV_CHECKER)
                {
                    GX_LoadTexObj(&sCheckerTexObj, GX_TEXMAP0);
                    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
                    GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
                }
                else if(useTerrainTexture)
                {
                    GX_LoadTexObj(&sTerrainTexObj, GX_TEXMAP0);
                    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
                    GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
                }
                else
                {
                    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
                    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
                }

                u16 lastValid = 0;
                u32 invalid = 0;
                u32 invalidUV = 0;
                float minU = 1.0e30f;
                float minV = 1.0e30f;
                float maxU = -1.0e30f;
                float maxV = -1.0e30f;

                GX_Begin(GX_TRIANGLES, GX_VTXFMT0, batch.indexCount);
                for(u32 localI = 0; localI < batch.indexCount; ++localI)
                {
                    const u32 globalI = batch.indexStart + localI;
                    const u32 idxRaw = mTerrainDirectIndices[globalI];
                    const u32 vi = (idxRaw < vertexCount) ? idxRaw : static_cast<u32>(lastValid);
                    if(idxRaw >= vertexCount)
                        ++invalid;
                    lastValid = static_cast<u16>(vi);

                    const float rx = mTerrainDirectVertices[vi * 3 + 0];
                    const float fy = mTerrainDirectVertices[vi * 3 + 1];
                    const float rz = mTerrainDirectVertices[vi * 3 + 2];
                    const float fx = rx;
                    const float fz = rz;
                    const float wy = mTerrainDirectVertices[vi * 3 + 1];

                    const s16 sx = (fx < -32768.0f) ? static_cast<s16>(-32768) : ((fx > 32767.0f) ? static_cast<s16>(32767) : static_cast<s16>(fx));
                    const s16 sy = (fy < -32768.0f) ? static_cast<s16>(-32768) : ((fy > 32767.0f) ? static_cast<s16>(32767) : static_cast<s16>(fy));
                    const s16 sz = (fz < -32768.0f) ? static_cast<s16>(-32768) : ((fz > 32767.0f) ? static_cast<s16>(32767) : static_cast<s16>(fz));

                    const float yRange = (maxY > minY) ? (maxY - minY) : 1.0f;
                    float t = (wy - minY) / yRange;
                    if(t < 0.0f) t = 0.0f;
                    if(t > 1.0f) t = 1.0f;
                    const u8 cR = static_cast<u8>(20.0f + 110.0f * t);
                    const u8 cG = static_cast<u8>(90.0f + 150.0f * t);
                    const u8 cB = static_cast<u8>(120.0f + 120.0f * t);

                    GX_Position3s16(sx, sy, sz);
                    if(gTerrainPipelineStage == TERRAIN_PIPELINE_REAL_TEXTURE)
                    {
                        GX_Color4u8(255, 255, 255, 255);
                    }
                    else if(gTerrainPipelineStage == TERRAIN_PIPELINE_UV_CHECKER)
                    {
                        GX_Color4u8(255, 255, 255, 255);
                    }
                    else if(gTerrainPipelineStage == TERRAIN_PIPELINE_TEXTURE_ID)
                    {
                        u8 idR, idG, idB;
                        getTextureIdColor(batch.textureName, idR, idG, idB);
                        GX_Color4u8(idR, idG, idB, 255);
                    }
                    else
                    {
                        GX_Color4u8(cR, cG, cB, 255);
                    }

                    if(textureModeRequested)
                    {
                        float outU = 0.0f;
                        float outV = 0.0f;
                        bool haveResolvedUV = false;
                        if(batchHasUV)
                        {
                            const size_t uvIdx = static_cast<size_t>(uvStart + localI) * 2u;
                            const float inU = mTerrainDirectUVByIndex[uvIdx + 0];
                            const float inV = mTerrainDirectUVByIndex[uvIdx + 1];
                            if((inU == inU) && (inV == inV))
                            {
                                outU = inU;
                                outV = (gTerrainPipelineStage == TERRAIN_PIPELINE_UV_CHECKER) ? (1.0f - inV) : inV;
                                outU *= batch.textureScaleU;
                                outV *= batch.textureScaleV;
                                haveResolvedUV = true;
                            }
                            else
                            {
                                ++invalidUV;
                            }
                        }
                        if(!haveResolvedUV && !batchHasUV)
                        {
                            const float worldX = mTerrainDirectVertices[vi * 3 + 0];
                            const float worldZ = mTerrainDirectVertices[vi * 3 + 2];
                            outU = worldX / kTerrainPlanarTextureScale;
                            outV = worldZ / kTerrainPlanarTextureScale;
                        }
                        if(outU < minU) minU = outU;
                        if(outU > maxU) maxU = outU;
                        if(outV < minV) minV = outV;
                        if(outV > maxV) maxV = outV;
                        GX_TexCoord2f32(outU, outV);
                    }
                }
                GX_End();

                (void)invalid;
                (void)invalidUV;
                (void)frameBatchCount;
                (void)frameNoUVBatchCount;
            }
            return;
        }

        static s16 terrainVerts[WIIGX_MAX_TERRAIN_VERTICES * 3] ATTRIBUTE_ALIGN(32);
        static u8 terrainColors[WIIGX_MAX_TERRAIN_VERTICES * 4] ATTRIBUTE_ALIGN(32);

        if(vertexCount == 0)
            return;

        for(u32 v = 0; v < vertexCount; ++v)
        {
            const float fx = mTerrainDirectVertices[v * 3 + 0];
            const float fy = mTerrainDirectVertices[v * 3 + 1];
            const float fz = mTerrainDirectVertices[v * 3 + 2];

            const s16 sx = (fx < -32768.0f) ? static_cast<s16>(-32768) : ((fx > 32767.0f) ? static_cast<s16>(32767) : static_cast<s16>(fx));
            const s16 sy = (fy < -32768.0f) ? static_cast<s16>(-32768) : ((fy > 32767.0f) ? static_cast<s16>(32767) : static_cast<s16>(fy));
            const s16 sz = (fz < -32768.0f) ? static_cast<s16>(-32768) : ((fz > 32767.0f) ? static_cast<s16>(32767) : static_cast<s16>(fz));

            terrainVerts[v * 3 + 0] = sx;
            terrainVerts[v * 3 + 1] = sy;
            terrainVerts[v * 3 + 2] = sz;

            terrainColors[v * 4 + 0] = static_cast<u8>(mChunkR * 255.0f);
            terrainColors[v * 4 + 1] = static_cast<u8>(mChunkG * 255.0f);
            terrainColors[v * 4 + 2] = static_cast<u8>(mChunkB * 255.0f);
            terrainColors[v * 4 + 3] = 255;
        }

        DCFlushRange(terrainVerts, vertexCount * 3 * sizeof(s16));
        DCFlushRange(terrainColors, vertexCount * 4 * sizeof(u8));

        GX_SetArray(GX_VA_POS, terrainVerts, 3 * sizeof(s16));
        GX_SetArray(GX_VA_CLR0, terrainColors, 4 * sizeof(u8));

        static int sDrawLogCounter = 0;
        if(sDrawLogCounter < 3)
        {
            WiiDebugLog("[TERRAIN_RENDER] drawing %u triangles, first vert=(%.1f,%.1f,%.1f)\n",
                mTerrainProbeDrawCount,
                mTerrainDirectVertices[0],
                mTerrainDirectVertices[1],
                mTerrainDirectVertices[2]);
            WiiDebugLog("[TERRAIN_RENDER] verts[0]=(%.2f,%.2f,%.2f) verts[1]=(%.2f,%.2f,%.2f) verts[2]=(%.2f,%.2f,%.2f)\n",
                mTerrainDirectVertices[0], mTerrainDirectVertices[1], mTerrainDirectVertices[2],
                mTerrainDirectVertices[3], mTerrainDirectVertices[4], mTerrainDirectVertices[5],
                mTerrainDirectVertices[6], mTerrainDirectVertices[7], mTerrainDirectVertices[8]);
            sDrawLogCounter++;
        }

        static s16 testVerts[9] ATTRIBUTE_ALIGN(32) = {
            -80, 30, -220,
             80, 30, -220,
              0, 130, -220
        };
        static u8 testColors[12] ATTRIBUTE_ALIGN(32) = {
            255, 255, 0, 255,
            255, 255, 0, 255,
            255, 255, 0, 255
        };
        DCFlushRange(testVerts, sizeof(testVerts));
        DCFlushRange(testColors, sizeof(testColors));
        if(gWiiTerrainDiagStage >= 1)
        {
            GX_SetArray(GX_VA_POS, testVerts, 3 * sizeof(s16));
            GX_SetArray(GX_VA_CLR0, testColors, 4 * sizeof(u8));
            GX_Begin(GX_TRIANGLES, GX_VTXFMT0, 3);
            GX_Position1x16(0); GX_Color1x16(0);
            GX_Position1x16(1); GX_Color1x16(1);
            GX_Position1x16(2); GX_Color1x16(2);
            GX_End();
        }

        if(gWiiTerrainDiagStage == 1)
            return;

        GX_SetArray(GX_VA_POS, terrainVerts, 3 * sizeof(s16));
        GX_SetArray(GX_VA_CLR0, terrainColors, 4 * sizeof(u8));

        const u32 drawCount =
            (gWiiTerrainDiagStage == 2) ? ((mTerrainProbeDrawCount > 900u) ? 900u : mTerrainProbeDrawCount) :
            (gWiiTerrainDiagStage == 3) ? ((mTerrainProbeDrawCount > 4500u) ? 4500u : mTerrainProbeDrawCount) :
            mTerrainProbeDrawCount;
        const bool wireframeDiag = kForceTransformIsolation ? false : (gWiiTerrainDiagStage <= 3);
        u32 maxDrawnIndex = 0;
        for(u32 i = 0; i < drawCount; ++i)
        {
            if(mTerrainDirectIndices[i] > maxDrawnIndex)
                maxDrawnIndex = mTerrainDirectIndices[i];
        }

        u32 invalidIndexCount = 0;
        u16 lastValidIdx = 0;

        static int sSubmitVertexLogCounter = 0;
        if(sSubmitVertexLogCounter < 3 && drawCount >= 3)
        {
            for(u32 i = 0; i < 3; ++i)
            {
                const u32 viRaw = mTerrainDirectIndices[i];
                const u16 vi = (viRaw < vertexCount) ? static_cast<u16>(viRaw) : static_cast<u16>(0);
                const s16 sx = terrainVerts[vi * 3 + 0];
                const s16 sy = terrainVerts[vi * 3 + 1];
                const s16 sz = terrainVerts[vi * 3 + 2];
                const float fx = mTerrainDirectVertices[vi * 3 + 0];
                const float fy = mTerrainDirectVertices[vi * 3 + 1];
                const float fz = mTerrainDirectVertices[vi * 3 + 2];
                OSReport("[TERRAIN_VTX] submit[%u] idx=%u pos_s16=(%d,%d,%d) pos_f32=(%.2f,%.2f,%.2f)\n",
                    static_cast<unsigned int>(i),
                    static_cast<unsigned int>(vi),
                    static_cast<int>(sx),
                    static_cast<int>(sy),
                    static_cast<int>(sz),
                    fx, fy, fz);
                WiiDebugLog("[TERRAIN_VTX] submit[%u] idx=%u pos_s16=(%d,%d,%d) pos_f32=(%.2f,%.2f,%.2f)\n",
                    static_cast<unsigned int>(i),
                    static_cast<unsigned int>(vi),
                    static_cast<int>(sx),
                    static_cast<int>(sy),
                    static_cast<int>(sz),
                    fx, fy, fz);
            }
            sSubmitVertexLogCounter++;
        }

        if(!wireframeDiag)
        {
            GX_Begin(GX_TRIANGLES, GX_VTXFMT0, drawCount);
            for(u32 i = 0; i < drawCount; ++i)
            {
                const u32 vi = mTerrainDirectIndices[i];
                u16 idx = lastValidIdx;
                if(vi < vertexCount)
                {
                    idx = static_cast<u16>(vi);
                    lastValidIdx = idx;
                }
                else
                {
                    ++invalidIndexCount;
                }

                GX_Position1x16(idx);
                GX_Color1x16(idx);
            }
            GX_End();
        }
        else
        {
            const u32 triCount = drawCount / 3;
            GX_Begin(GX_LINES, GX_VTXFMT0, triCount * 6);
            for(u32 t = 0; t < triCount; ++t)
            {
                const u32 iaRaw = mTerrainDirectIndices[t * 3 + 0];
                const u32 ibRaw = mTerrainDirectIndices[t * 3 + 1];
                const u32 icRaw = mTerrainDirectIndices[t * 3 + 2];

                const u16 ia = (iaRaw < vertexCount) ? static_cast<u16>(iaRaw) : lastValidIdx;
                const u16 ib = (ibRaw < vertexCount) ? static_cast<u16>(ibRaw) : lastValidIdx;
                const u16 ic = (icRaw < vertexCount) ? static_cast<u16>(icRaw) : lastValidIdx;

                if(iaRaw >= vertexCount) ++invalidIndexCount;
                if(ibRaw >= vertexCount) ++invalidIndexCount;
                if(icRaw >= vertexCount) ++invalidIndexCount;

                lastValidIdx = ia;

                GX_Position1x16(ia); GX_Color1x16(ia);
                GX_Position1x16(ib); GX_Color1x16(ib);

                GX_Position1x16(ib); GX_Color1x16(ib);
                GX_Position1x16(ic); GX_Color1x16(ic);

                GX_Position1x16(ic); GX_Color1x16(ic);
                GX_Position1x16(ia); GX_Color1x16(ia);
            }
            GX_End();
        }

        static int sTopologyLogCounter = 0;
        if(sTopologyLogCounter < 5)
        {
            WiiDebugLog("[TERRAIN_RENDER] indexed topology drawCount=%u vertexCount=%u indexCount=%u invalid=%u maxDrawnIndex=%u wire=%d\n",
                static_cast<unsigned int>(drawCount),
                static_cast<unsigned int>(vertexCount),
                static_cast<unsigned int>(indexCount),
                static_cast<unsigned int>(invalidIndexCount),
                static_cast<unsigned int>(maxDrawnIndex),
                wireframeDiag ? 1 : 0);
            sTopologyLogCounter++;
        }

        static int sDoneLogCounter = 0;
        if(sDoneLogCounter < 3)
        {
            WiiDebugLog("[TERRAIN_RENDER] draw complete\n");
            sDoneLogCounter++;
        }
    }
    
}
