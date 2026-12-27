// The part of the Wii's libogc that the game uses, for the Xbox 360. The graphics calls (GX) are drawn by gx_xenos.cpp;
// the sizes and address modes that only the test pictures use are left out and draw nothing.
#ifndef X360_GCCORE_H
#define X360_GCCORE_H

#include <malloc.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/types.h>
#undef quad	// an old name for a 64 bit number there, a function in WiiUI.h

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;
typedef float f32;
typedef double f64;
typedef volatile u32 vu32;
typedef volatile s32 vs32;

#define ATTRIBUTE_ALIGN(n) __attribute__((aligned(n)))

typedef f32 Mtx[3][4];
typedef f32 Mtx44[4][4];
typedef struct { f32 x, y, z; } guVector;
typedef struct { u8 r, g, b, a; } GXColor;

#ifdef __cplusplus
extern "C" {
#endif

void SYS_Report(const char* format, ...);
u64 gettime(void);// in microseconds here
#define ticks_to_microsecs(t) ((u64)(t))
#define ticks_to_millisecs(t) ((u64)(t) / 1000)

// Memory is one and the same for the processor and the caches here; what the GPU reads is copied.
static inline void DCFlushRange(const void* p, u32 n) { (void)p; (void)n; }
static inline void DCInvalidateRange(const void* p, u32 n) { (void)p; (void)n; }

#define CONF_ASPECT_16_9 1
static inline int CONF_GetAspectRatio(void) { return CONF_ASPECT_16_9; }

void guMtxIdentity(Mtx m);
void guMtxConcat(const Mtx a, const Mtx b, Mtx out);
#define c_guMtxConcat guMtxConcat
void guMtxTransApply(const Mtx in, Mtx out, f32 x, f32 y, f32 z);
void guMtxScale(Mtx m, f32 x, f32 y, f32 z);
void guVecMultiply(const Mtx m, const guVector* in, guVector* out);
void guLookAt(Mtx m, const guVector* camera, const guVector* up, const guVector* at);
void guPerspective(Mtx44 m, f32 fovy, f32 aspect, f32 n, f32 f);
void guOrtho(Mtx44 m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 f);

enum { GX_FALSE, GX_TRUE };
enum { GX_DISABLE, GX_ENABLE };
enum { GX_NONE, GX_DIRECT, GX_INDEX8, GX_INDEX16 };
enum { GX_VA_POS = 9, GX_VA_NRM, GX_VA_CLR0, GX_VA_CLR1, GX_VA_TEX0 };
enum { GX_POS_XY, GX_POS_XYZ };
enum { GX_NRM_XYZ };
enum { GX_CLR_RGB, GX_CLR_RGBA };
enum { GX_TEX_S, GX_TEX_ST };
enum { GX_U8, GX_S8, GX_U16, GX_S16, GX_F32, GX_RGBA8 };
enum { GX_VTXFMT0, GX_VTXFMT1, GX_VTXFMT2, GX_VTXFMT3, GX_VTXFMT4 };
enum { GX_QUADS = 0x80, GX_TRIANGLES = 0x90, GX_TRIANGLESTRIP = 0x98, GX_TRIANGLEFAN = 0xA0, GX_LINES = 0xA8, GX_LINESTRIP = 0xB0 };
enum { GX_NEVER, GX_LESS, GX_EQUAL, GX_LEQUAL, GX_GREATER, GX_NEQUAL, GX_GEQUAL, GX_ALWAYS };
enum { GX_BM_NONE, GX_BM_BLEND };
enum { GX_BL_ZERO, GX_BL_ONE, GX_BL_SRCCLR, GX_BL_INVSRCCLR, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA };
enum { GX_LO_CLEAR };
enum { GX_CULL_NONE, GX_CULL_FRONT, GX_CULL_BACK };
enum { GX_PERSPECTIVE, GX_ORTHOGRAPHIC };
enum { GX_PNMTX0 = 0, GX_IDENTITY = 60 };
enum { GX_TF_I4, GX_TF_I8, GX_TF_RGB565 = 4, GX_TF_RGB5A3, GX_TF_RGBA8 };
enum { GX_CLAMP, GX_REPEAT, GX_MIRROR };
enum { GX_NEAR, GX_LINEAR, GX_NEAR_MIP_NEAR, GX_LIN_MIP_NEAR, GX_NEAR_MIP_LIN, GX_LIN_MIP_LIN };
enum { GX_ANISO_1, GX_ANISO_2, GX_ANISO_4 };
enum { GX_TEVSTAGE0 };
enum { GX_TEXCOORD0, GX_TEXCOORDNULL = 0xFF };
enum { GX_TEXMAP0, GX_TEXMAP_NULL = 0xFF };
enum { GX_COLOR0, GX_COLOR1, GX_ALPHA0, GX_ALPHA1, GX_COLOR0A0 };
enum { GX_MODULATE, GX_DECAL, GX_BLEND, GX_REPLACE, GX_PASSCLR };
enum { GX_CC_TEXC = 8, GX_CC_RASC = 10, GX_CC_ZERO = 15 };
enum { GX_CA_TEXA = 4, GX_CA_RASA = 5, GX_CA_ZERO = 7 };
enum { GX_TEV_ADD, GX_TEV_SUB };
enum { GX_TB_ZERO };
enum { GX_CS_SCALE_1, GX_CS_SCALE_2 };
enum { GX_TEVPREV };
enum { GX_SRC_REG, GX_SRC_VTX };
enum { GX_DF_NONE, GX_DF_SIGNED, GX_DF_CLAMP };
enum { GX_AF_NONE = 2 };
enum { GX_LIGHTNULL = 0, GX_LIGHT0 = 1 };
enum { GX_TG_MTX2x4 = 1 };
enum { GX_TG_TEX0 = 4 };
enum { GX_FOG_NONE, GX_FOG_PERSP_LIN = 2 };
enum { GX_TO_ZERO, GX_TO_ONE = 5 };

// Holds a texture in GPU memory. Zero bytes are one that holds nothing yet.
typedef struct { void* xenos; } GXTexObj;
typedef struct { f32 position[3]; GXColor colour; } GXLightObj;

void GX_ClearVtxDesc(void);
static inline void GX_SetVtxDesc(u32 a, u32 t) { (void)a; (void)t; }
static inline void GX_SetVtxAttrFmt(u32 f, u32 a, u32 t, u32 s, u32 b) { (void)f; (void)a; (void)t; (void)s; (void)b; }
static inline void GX_SetArray(u32 a, const void* p, u32 s) { (void)a; (void)p; (void)s; }
static inline void GX_InvVtxCache(void) {}
static inline void GX_InvalidateTexAll(void) {}

void GX_Begin(u8 primitive, u8 format, u16 count);
void GX_End(void);
void GX_Position3f32(f32 x, f32 y, f32 z);
static inline void GX_Position2f32(f32 x, f32 y) { GX_Position3f32(x, y, 0.0f); }
static inline void GX_Position3s16(s16 x, s16 y, s16 z) { GX_Position3f32(x, y, z); }
void GX_Color1u32(u32 rgba);
static inline void GX_Color4u8(u8 r, u8 g, u8 b, u8 a) { GX_Color1u32((u32)r << 24 | (u32)g << 16 | (u32)b << 8 | a); }
void GX_Normal3s8(s8 x, s8 y, s8 z);
void GX_TexCoord2f32(f32 u, f32 v);
static inline void GX_TexCoord2u8(u8 u, u8 v) { GX_TexCoord2f32(u * 0.25f, v * 0.25f); }// the dust's, in quarters
static inline void GX_Position1x8(u8 i) { (void)i; }
static inline void GX_Position1x16(u16 i) { (void)i; }
static inline void GX_Color1x8(u8 i) { (void)i; }
static inline void GX_Color1x16(u16 i) { (void)i; }

// What is drawn between these two is kept in GPU memory until GX_FreeDispList(list).
void GX_BeginDispList(void* list, u32 size);
u32 GX_EndDispList(void);
void GX_CallDispList(const void* list, u32 size);
void GX_FreeDispList(void* list);

void GX_LoadProjectionMtx(const Mtx44 m, u8 type);
void GX_LoadPosMtxImm(const Mtx m, u32 id);
static inline void GX_LoadNrmMtxImm(const Mtx m, u32 id) { (void)m; (void)id; }
static inline void GX_SetCurrentMtx(u32 id) { (void)id; }
void GX_SetViewport(f32 x, f32 y, f32 w, f32 h, f32 n, f32 f);

void GX_SetZMode(u8 on, u8 compare, u8 write);
void GX_SetBlendMode(u8 type, u8 source, u8 dest, u8 op);
static inline void GX_SetCullMode(u8 mode) { (void)mode; }
static inline void GX_SetLineWidth(u8 w, u8 o) { (void)w; (void)o; }
void GX_SetFog(u8 type, f32 start, f32 stop, f32 n, f32 f, GXColor colour);

static inline void GX_SetNumChans(u8 n) { (void)n; }
static inline void GX_SetNumTexGens(u32 n) { (void)n; }
static inline void GX_SetTexCoordGen(u16 c, u32 t, u32 s, u32 m) { (void)c; (void)t; (void)s; (void)m; }
static inline void GX_SetNumTevStages(u8 n) { (void)n; }
static inline void GX_SetTevOrder(u8 s, u8 c, u32 m, u8 k) { (void)s; (void)c; (void)m; (void)k; }
void GX_SetTevOp(u8 stage, u8 mode);
void GX_SetTevColorIn(u8 stage, u8 a, u8 b, u8 c, u8 d);
void GX_SetTevColorOp(u8 stage, u8 op, u8 bias, u8 scale, u8 clamp, u8 out);
static inline void GX_SetTevAlphaIn(u8 s, u8 a, u8 b, u8 c, u8 d) { (void)s; (void)a; (void)b; (void)c; (void)d; }
static inline void GX_SetTevAlphaOp(u8 s, u8 op, u8 b, u8 c, u8 k, u8 o) { (void)s; (void)op; (void)b; (void)c; (void)k; (void)o; }

void GX_SetChanCtrl(s32 channel, u8 on, u8 ambient, u8 material, u8 lights, u8 diffuse, u8 attenuation);
void GX_SetChanAmbColor(s32 channel, GXColor colour);
static inline void GX_SetChanMatColor(s32 channel, GXColor colour) { (void)channel; (void)colour; }
void GX_InitLightPos(GXLightObj* light, f32 x, f32 y, f32 z);
void GX_InitLightColor(GXLightObj* light, GXColor colour);
static inline void GX_InitLightDir(GXLightObj* l, f32 x, f32 y, f32 z) { (void)l; (void)x; (void)y; (void)z; }
static inline void GX_InitLightAttn(GXLightObj* l, f32 a0, f32 a1, f32 a2, f32 k0, f32 k1, f32 k2)
{ (void)l; (void)a0; (void)a1; (void)a2; (void)k0; (void)k1; (void)k2; }
void GX_LoadLightObj(const GXLightObj* light, u8 id);

// Copies the texels, which are in the Wii's order of blocks, to GPU memory.
void GX_InitTexObj(GXTexObj* object, const void* texels, u16 w, u16 h, u8 format, u8 wrapS, u8 wrapT, u8 mipmaps);
void GX_InitTexObjLOD(GXTexObj* object, u8 smaller, u8 larger, f32 minLod, f32 maxLod, f32 bias, u8 biasClamp, u8 edge, u8 aniso);
void GX_LoadTexObj(const GXTexObj* object, u8 map);
void GX_FreeTexObj(GXTexObj* object);

// Nothing here has to wait: what the GPU may still read is kept until it is done.
static inline void GX_DrawDone(void) {}
void VIDEO_WaitVSync(void);

#ifdef __cplusplus
}
#endif

#endif
