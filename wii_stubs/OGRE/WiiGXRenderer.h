#ifndef WiiGXRenderer_H
#define WiiGXRenderer_H

#include <gccore.h>
#include <ogc/gx.h>
#include <ogc/gu.h>
#include <vector>
#include <map>
#include <map>
#include <string>
#include <vector>
#include <string.h>

#if !defined(X360)
// The Xbox 360 keeps lists and textures in memory of the GPU's own (x360/gx_xenos.cpp).
static inline void GX_FreeDispList(void* list) { free(list); }
static inline void GX_FreeTexObj(GXTexObj* object) { (void)object; }
#endif

namespace Ogre
{
    class Entity;
    class SceneNode;
    class Mesh;
}

#define WIIGX_MAX_VERTICES 10000
#define WIIGX_MAX_TERRAIN_VERTICES 65535
#define WIIGX_MAX_MESHES 100
#define WIIGX_FRAMERATE 60

#if !defined(X360)
#include "WiiTrackPieces.h"
#endif

namespace WiiGX
{
    struct Vec3 {
        float x, y, z;
        Vec3() : x(0), y(0), z(0) {}
        Vec3(float _x, float _y, float _z) : x(_x), y(_y), z(_z) {}
    };
    
    struct Vec4 {
        float x, y, z, w;
        Vec4() : x(0), y(0), z(0), w(1) {}
        Vec4(float _x, float _y, float _z, float _w) : x(_x), y(_y), z(_z), w(_w) {}
    };
    
    struct Color {
        u8 r, g, b, a;
        Color() : r(255), g(255), b(255), a(255) {}
        Color(u8 _r, u8 _g, u8 _b) : r(_r), g(_g), b(_b), a(255) {}
        Color(u8 _r, u8 _g, u8 _b, u8 _a = 255) : r(_r), g(_g), b(_b), a(_a) {}
        Color(int _r, int _g, int _b) : r((u8)_r), g((u8)_g), b((u8)_b), a(255) {}
        Color(int _r, int _g, int _b, int _a) : r((u8)_r), g((u8)_g), b((u8)_b), a((u8)_a) {}
    };
    
    struct Vertex {
        Vec3 position;
        Vec3 normal;
        Color color;
        float tu, tv;
    };
    
    struct Material {
        Color ambient;
        Color diffuse;
        Color specular;
        float shininess;
        bool wireframe;
        Material() : ambient(50,50,50), diffuse(200,200,200), specular(255,255,255), shininess(0), wireframe(false) {}
    };
    
    struct Matrix4x4 {
        float m[16];
        Matrix4x4() { memset(m, 0, sizeof(m)); m[0]=m[5]=m[10]=m[15]=1.0f; }
        static Matrix4x4 identity() { Matrix4x4 r; memset(r.m, 0, sizeof(r.m)); r.m[0]=r.m[5]=r.m[10]=r.m[15]=1.0f; return r; }
    };
    
    class Renderer
    {
    public:
        static Renderer& getInstance();
        
        void init();
        void shutdown();
        void beginFrame();
        void endFrame();
        // Before what the GPU may still be reading is freed.
        static void waitForGpu();
        void setFramePresentEnabled(bool enable);
        // How many times the TV has started a new picture. The clock for the game's steps.
        static u32 retraces();
        
#if !defined(X360)
        // Antialiasing in races, from the next frame.
        static void setSmooth(bool on);
        static bool smooth();
#endif

        void setClearColor(u8 r, u8 g, u8 b, u8 a);
        void presentProbeColor(u8 r, u8 g, u8 b, u8 a = 255);
        void clearBuffers();
        // Shows plain text and waits. HOME, Start or the console's own buttons quit.
        void stopWithMessage(const std::string& message);
        // Moves the 3D picture up by this part of the screen's height, to clear the dashboard.
        void setSceneShift(float shift) { mSceneShift = shift; }
        void useSceneViewport();
        void useFullViewport();
        // Fog of the 3D scene, by distance from the camera, until clearScene().
        void setFog(float start, float stop, u8 r, u8 g, u8 b);
        // Call after the last car: draws the see-through parts of the track and the dust, then stops the fog, which the 2D
        // display must not have.
        void endScene();
        // Forgets the track, cars and textures of the last race.
        void clearScene();
        
        void setProjection(const Matrix4x4& proj);
        void setView(const Matrix4x4& view);
        void setWorld(const Matrix4x4& world);
        
        void setMaterial(const Material& mat);
        
        void drawPrimitives(int type, const Vertex* vertices, u32 count);
        void drawIndexedPrimitives(int type, const Vertex* vertices, u32 vcount, const u16* indices, u32 icount);
        
        void enableDepthTest(bool enable);
        void enableDepthWrite(bool enable);
        void enableBlend(bool enable);
        
        void setViewport(int x, int y, int w, int h);

        bool uploadTrackBufferBE(const void* beXYZS16, u32 vertexCount);
        void renderTrackBuffer();
        void clearTerrainBuffer();
        bool uploadTerrainBufferF32(const float* xyzF32, u32 vertexCount);
        void renderTerrainBuffer();
        void setTerrainBuildProbe(u32 triCount);
        void setTerrainFocusF32(float x, float y, float z);
        void setCarStartPositionF32(float x, float y, float z);
        void setCarForwardDirF32(float x, float y, float z);
        void setPlayerPosF32(float x, float y, float z);
        // Each car is known by its driver's name. Its skin is the texture carSkinName(car).
        static const char* arrowName() { return "-arrow"; }
        static std::string carSkinName(const std::string& car) { return "WiiCarSkin " + car; }
        void uploadCarPart(const std::string& car, int part, Ogre::Mesh* mesh);
        // Camera used for the track and the cars. Orientation is w, x, y, z.
        void setGameCamera(const float position[3], const float orientation[4], float fovyDegrees);
        // Where the race shows a point, on the 640 x 480 screen of WiiUI. False if it is behind the camera.
        bool whereOnScreen(const float point[3], float& x, float& y, float& away) const;
        // The track's lamps. One with a range of 20000 is the sun or moon. Kept until clearScene().
        void addLight(const float position[3], const float rgb[3], float rangeIn, float rangeOut);
        // Sets the light for the car drawn next. As on the PC, the player's car gets the six nearest lamps and
        // the others only the first sun; fade is false on the track where the PC does not weaken light by distance.
        void lightCar(const float position[3], bool isPlayer, bool fade);
        // The corners of the car's shadow.de2, in the body's space.
        void uploadCarShadow(const std::string& car, const float* xyz, u32 count);
        // Call after the track and before the cars. The ground is the plane through a point with a normal, up.
        void drawCarShadow(const std::string& car, const float position[3], const float orientation[4],
            const float ground[3], const float normal[3]);
#if defined(X360)
        // Shadows in the cars' own shape, instead of drawCarShadow(). After setGameCamera() and before the frame's
        // first drawing; false if the track has no sun. The player's car gets the finest.
        bool startCarShadows(const std::string& player, const float position[3]);
        void castCarShadow(const std::string& car, int part, const float position[3], const float orientation[4]);
#endif
        // A corner of the body that moves with a wheel (back right, back left, front right, front left).
        // Call before uploadCarPart().
        void addCarArm(const std::string& car, int wheel, const float point[3]);
        // How far down each wheel is, for the car drawn next.
        void setCarArms(const float down[4]) { memcpy(mCarArms, down, sizeof(mCarArms)); }
        // The red arrow at the top left that points along the track. Its skin is the texture "OriginalArrow".
        void uploadArrow(Ogre::Mesh* mesh) { uploadCarPart(arrowName(), 0, mesh); }
        void drawArrow(const float orientation[4]);
        // Part 0 is the body, 1..4 the wheels.
        void renderCarPart(const std::string& car, int part, const float position[3], const float orientation[4]);
        void setTerrainTextureName(const std::string& textureName);
        void setTerrainTextureClamp(bool clampTexture);
        void setTerrainTextureScale(float scaleU, float scaleV);
        void updateCameraFromInput();
        void setTerrainChunkColorF32(float r, float g, float b);
        bool uploadTerrainIndexedData(const float* vertexPositions, u32 vertexCount, const u32* indices, u32 indexCount);
        bool uploadTerrainIndexedDataWithUV(const float* vertexPositions, u32 vertexCount, const u32* indices, u32 indexCount, const float* uvByIndexF32,
            const GXColor* colourByIndex = NULL);
        
        float getFPS() const { return mFPS; }
        float getDeltaTime() const { return mDeltaTime; }
        
    private:
        struct TerrainChunkBatch
        {
            u32 indexStart;
            u32 indexCount;
            u32 uvStart;
            std::string textureName;
            bool clampTexture;
            float textureScaleU;
            float textureScaleV;
        };

        Renderer();
        ~Renderer();
        
#if !defined(X360)
        void setupGX(GXRModeObj* rmode);
#endif
        void uploadVertices(const Vertex* vertices, u32 count);
        
        u8 mClearColor[4];
        void* mXfb;
        Matrix4x4 mProjection;
        Matrix4x4 mViewMatrix;
        Matrix4x4 mWorldMatrix;
        Material mCurrentMaterial;
        
        Vertex mVertexBuffer[WIIGX_MAX_VERTICES];
        u32 mVertexCount;
        
        float mFPS;
        float mDeltaTime;
        u32 mFrameCount;
        u64 mLastFrameTime;
        
        float mRotation;
        
        bool mDepthTestEnabled;
        bool mDepthWriteEnabled;
        bool mBlendEnabled;
        
        int mViewport[4];

        s16* mTrackVertices;
        u32 mTrackVertexCount;
        s16* mTerrainVertices;
        u32 mTerrainVertexCount;
        bool mTerrainProbeCreateMeshSeen;
        u32 mTerrainProbeTriCount;
        bool mTerrainProbeUploadOk;
        u32 mTerrainProbeUploadVerts;
        bool mTerrainProbeRenderCalled;
        u32 mTerrainProbeDrawCount;
        float mTerrainFocusX;
        float mTerrainFocusY;
        float mTerrainFocusZ;
        float mCarStartX;
        float mCarStartY;
        float mCarStartZ;
        float mCarForwardX;
        float mCarForwardY;
        float mCarForwardZ;
        float mPlayerX;
        float mPlayerY;
        float mPlayerZ;
        bool mPlayerValid;
        float mCameraOffsetX;
        float mCameraOffsetY;
        float mCameraOffsetZ;
        float mChunkR;
        float mChunkG;
        float mChunkB;
        std::vector<float> mTerrainDirectVertices;
        std::vector<u32> mTerrainDirectIndices;
        std::vector<float> mTerrainDirectUVByIndex;
        std::vector<GXColor> mTerrainDirectColours;//one for each pair in mTerrainDirectUVByIndex
        std::vector<TerrainChunkBatch> mTerrainChunkBatches;
        std::string mTerrainTextureName;
        bool mTerrainTextureClamp;
        float mTerrainTextureScaleU;
        float mTerrainTextureScaleV;
        bool mTerrainDirectDataValid;
        bool mFramePresentEnabled;

        struct DisplayList
        {
            void* data;
            u32 size;
            DisplayList() : data(NULL), size(0) {}
        };
        struct GXTexture;
        struct TerrainList
        {
            DisplayList list;
            GXTexture* texture;
#if !defined(X360)
            std::vector<TrackPiece> pieces;
            DisplayList bind;// sets the texture
#endif
        };

        GXTexture* getTexture(const std::string& name, bool clamp);
        void buildTerrainLists();
#if defined(PC)
        std::vector<float> mTrackPath;
    public:
        void setTrackPath(const std::vector<float>& path) { mTrackPath = path; }// before the track is first drawn
    private:
#endif
        void freeTerrainLists();
        void renderTerrainLists();
        void drawTerrainLists(bool seeThrough);

        void applyFog();
#if !defined(X360)
        void findSight();
        u8 halvesOf(const float middle[3], const float size[3]) const;
        float mSight[2][5][4];
#endif

        float mSceneShift;
        struct Light { float position[3]; float rgb[3]; float rangeIn, rangeOut; };
        std::vector<Light> mLights;
        u8 mCarLightMask;
        float mCarArms[4];
        bool mFogEnabled;
        float mFogStart;
        float mFogStop;
        GXColor mFogColor;
        Mtx mGameView;
        float mGameFovy;
        bool mGameCameraValid;
        bool mTerrainListsBuilt;
        u32 mTextureBytes;//all textures held for GX, and how much of that is their smaller sizes
        u32 mMipBytes;
        std::vector<TerrainList> mTerrainLists;
        std::map<std::string, GXTexture*> mTextures;
        struct ArmPoint { float position[3]; int wheel; };
        // Wheel is -1 for a corner that stays where it is.
        struct ArmVertex { float position[3]; float uv[2]; s8 normal[3]; s8 wheel; };
        struct CarModel
        {
            DisplayList parts[5];
            float reach[5];// from the middle to the furthest corner
            std::vector<float> shadow;
            std::vector<ArmPoint> armPoints;
            std::vector<ArmVertex> arms;//triangles of the body with a corner that moves
        };
        std::map<std::string, CarModel> mCars;
#if defined(X360)
#if defined(PC)
        void sunWay(float to[3]) const;// towards the sun, wherever one stands
        void drawSun();
#endif
        float mSunView[3][4];// from the world to what the sun sees, 0 to 1 across, down and deep
#endif
    };
    
    class Timer
    {
    public:
        Timer() : mStart(0), mFrequency(0) {
            mFrequency = getFrequency();
            mStart = getTicks();
        }
        
        float getElapsed() const {
            return (float)(getTicks() - mStart) / (float)mFrequency;
        }
        
        void reset() { mStart = getTicks(); }
        
    private:
        u64 mStart;
        u64 mFrequency;
        
        u64 getTicks() const {
            u64 ticks;
            __asm__ volatile("mftbl %0" : "=r"(ticks));
            return ticks;
        }
        
        u64 getFrequency() const {
            return 243000000 * 4 / 4;
        }
    };
}

#endif
