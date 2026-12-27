#include "WiiParticles.h"
#include "../../orig_src/WiiDebugLog.h"

#include <gccore.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace
{
    const int kSurfaces = 16;
    const int kCurve = 10;
    // A pool each, so that the opponents never use up the player's.
    const int kPool = 96;
    // Near the camera a sprite could cover the screen, so it fades out between these distances. All sprites of
    // a frame together may cover this many pixels, about four screens, to spare the graphics chip.
    const float kGone = 8.0f, kFull = 20.0f;
    const float kMaxPixels = 1200000.0f;
    const float kStep = 1.0f / 60.0f;
    // The file counts in its own steps. At 30 a second its GRAVITY of about -0.11 is the -100 units/s2
    // that the PC version uses.
    const float kFileRate = 30.0f;
    const float kSpeed = 20.0f;//the PC emitter's velocity

    struct Surface
    {
        u8 rgb[3];
        int row;            //of sprites, 0-3
        float ageStep, ageVary;
        float drag;         //of speed, in a physics step
        float gravity;      //in units/s2
        float alpha[kCurve];//over the particle's life
        float size[kCurve];
    };

    struct Particle
    {
        float x, y, z;
        float vx, vy, vz;
        float age, ageStep; //gone at 1
        u8 surface, column;
    };

    Surface sSurfaces[kSurfaces];
    bool sLoaded = false;
    Particle sPool[2][kPool];
    int sNext[2] = {0, 0};
    u32 sSeed = 1;

    // The top left quarter of the picture: four rows of four sprites, 32 texels each.
    const u32 kSheet = 128;
    u8 sSheet[kSheet * kSheet] ATTRIBUTE_ALIGN(32);
    GXTexObj sSheetObject;

    float random01()
    {
        sSeed = sSeed * 1664525u + 1013904223u;
        return static_cast<float>(sSeed >> 16) * (1.0f / 65536.0f);
    }

    float curve(const float* values, float age)
    {
        const float at = age * (kCurve - 1);
        const int i = static_cast<int>(at);
        if(i >= kCurve - 1)
            return values[kCurve - 1];
        return values[i] + (values[i + 1] - values[i]) * (at - i);
    }

    // "ALPHA3 400.000 1.000 ...": the editor's scale first, then the ten points.
    bool readCurve(const char* line, const char* name, float* out)
    {
        const size_t n = strlen(name);
        if(strncmp(line, name, n) != 0 || !isdigit(static_cast<unsigned char>(line[n])))
            return false;
        float v[kCurve + 1];
        if(sscanf(line + n, "%*d %f %f %f %f %f %f %f %f %f %f %f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5],
            &v[6], &v[7], &v[8], &v[9], &v[10]) != kCurve + 1)
            return false;
        memcpy(out, v + 1, kCurve * sizeof(float));
        return true;
    }
}

namespace WiiParticles
{
    void clear()
    {
        // Slots at the end of their life are free.
        for(int p = 0; p < 2; ++p)
        {
            for(int i = 0; i < kPool; ++i)
                sPool[p][i].age = 1.0f;
            sNext[p] = 0;
        }
        sLoaded = false;
    }

    void load(const Ogre::DataStreamPtr& partgraph, const Ogre::TexturePtr& sprites)
    {
        clear();
        const Ogre::Texture* tex = sprites.get();
        const unsigned char* texels = tex ? tex->getRawData() : NULL;
        if(!texels || tex->getFormat() != Ogre::PF_BYTE_BGRA || tex->getWidth() < kSheet || tex->getHeight() < kSheet ||
           !partgraph.get() || !partgraph->isReadable())
        {
            WiiDebugLog("[DUST] no sprites or no partgraph.txt, no dust\n");
            return;
        }

        int count = -1;
        int plainLines = 0;//colours, sprite row and one more number stand before the named lines
        char line[1025];
        memset(sSurfaces, 0, sizeof(sSurfaces));
        while(partgraph->tell() < partgraph->size())
        {
            line[0] = 0;
            partgraph->readLine(line, 1024);
            if(isdigit(static_cast<unsigned char>(line[0])))
            {
                if(plainLines == 0 && ++count >= kSurfaces)
                    break;
                int a = 0, b = 0, c = 0;
                sscanf(line, "%d %d %d", &a, &b, &c);
                if(plainLines == 0)
                {
                    sSurfaces[count].rgb[0] = static_cast<u8>(a);
                    sSurfaces[count].rgb[1] = static_cast<u8>(b);
                    sSurfaces[count].rgb[2] = static_cast<u8>(c);
                }
                else if(plainLines == 1)
                    sSurfaces[count].row = a & 3;
                ++plainLines;
                continue;
            }
            if(count < 0 || !line[0])
                continue;
            plainLines = 0;
            Surface& s = sSurfaces[count];
            float value = 0.0f;
            if(sscanf(line, "AGESTEP %f %f", &s.ageStep, &s.ageVary) == 2)
                continue;
            if(sscanf(line, "DRAG %f", &value) == 1)
                s.drag = powf(value, kFileRate * kStep);
            else if(sscanf(line, "GRAVITY %f", &value) == 1)
                s.gravity = value * kFileRate * kFileRate;
            else if(!readCurve(line, "ALPHA", s.alpha))
                readCurve(line, "SIZE", s.size);
        }

        // Only the alpha of the picture matters; the colour comes from the surface.
        // Some sprites spill over into the next one, which shows as straight edges in the dust, so the
        // outermost texels of each are left empty.
        // GX_TF_I8 is stored in blocks 8 wide and 4 high.
        u8* out = sSheet;
        const u32 pitch = tex->getWidth() * 4u;
        for(u32 blockY = 0; blockY < kSheet; blockY += 4u)
            for(u32 blockX = 0; blockX < kSheet; blockX += 8u)
                for(u32 y = 0; y < 4u; ++y)
                    for(u32 x = 0; x < 8u; ++x)
                    {
                        const u32 inX = (blockX + x) & 31u, inY = (blockY + y) & 31u;
                        const bool edge = inX == 0u || inX == 31u || inY == 0u || inY == 31u;
                        *out++ = edge ? 0 : texels[(blockY + y) * pitch + (blockX + x) * 4u + 3u];
                    }
        DCFlushRange(sSheet, sizeof(sSheet));
        GX_InitTexObj(&sSheetObject, sSheet, kSheet, kSheet, GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
        sLoaded = true;
        WiiDebugLog("[DUST] %d surfaces, %u bytes, fixed\n", count < kSurfaces ? count + 1 : kSurfaces,
            static_cast<unsigned int>(sizeof(sPool) + sizeof(sSheet)));
    }

    void emit(bool isPlayer, int surface, const Ogre::Vector3& position, const Ogre::Vector3& direction, float perSecond)
    {
        if(!sLoaded || surface < 0 || surface >= kSurfaces || sSurfaces[surface].ageStep <= 0.0f)
            return;
        // On average the right number for this step.
        int count = static_cast<int>(perSecond * kStep);
        if(random01() < perSecond * kStep - count)
            ++count;
        const int p = isPlayer ? 0 : 1;
        const Surface& s = sSurfaces[surface];
        for(int i = 0; i < count; ++i)
        {
            Particle& part = sPool[p][sNext[p]];//the oldest one, when all are in use
            sNext[p] = (sNext[p] + 1) % kPool;
            // The PC emitter's angle is 90 degrees: any way that is not against its direction.
            Ogre::Vector3 v;
            float length;
            do
            {
                v = Ogre::Vector3(random01() * 2.0f - 1.0f, random01() * 2.0f - 1.0f, random01() * 2.0f - 1.0f);
                length = v.length();
            }
            while(length > 1.0f || length < 0.1f);
            const float speed = (v.dotProduct(direction) < 0.0f ? -kSpeed : kSpeed) / length;
            part.x = position.x;
            part.y = position.y;
            part.z = position.z;
            part.vx = v.x * speed;
            part.vy = v.y * speed;
            part.vz = v.z * speed;
            part.age = 0.0f;
            part.ageStep = (s.ageStep + s.ageVary * (random01() * 2.0f - 1.0f)) * kFileRate * kStep;
            part.surface = static_cast<u8>(surface);
            part.column = static_cast<u8>(random01() * 4.0f);
        }
    }

    void step()
    {
        if(!sLoaded)
            return;
        for(int p = 0; p < 2; ++p)
            for(int i = 0; i < kPool; ++i)
            {
                Particle& part = sPool[p][i];
                if(part.age >= 1.0f)
                    continue;
                const Surface& s = sSurfaces[part.surface];
                part.age += part.ageStep;
                part.vx *= s.drag;
                part.vz *= s.drag;
                part.vy = part.vy * s.drag + s.gravity * kStep;
                part.x += part.vx * kStep;
                part.y += part.vy * kStep;
                part.z += part.vz * kStep;
            }
    }

    void draw(const Mtx view)
    {
        if(!sLoaded)
            return;

        GX_ClearVtxDesc();
        GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
        GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
        GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
        GX_SetVtxAttrFmt(GX_VTXFMT4, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
        GX_SetVtxAttrFmt(GX_VTXFMT4, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
        GX_SetVtxAttrFmt(GX_VTXFMT4, GX_VA_TEX0, GX_TEX_ST, GX_U8, 2);//quarters of the sheet
        GX_SetNumChans(1);
        GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
        GX_SetNumTexGens(1);
        GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        GX_SetNumTevStages(1);
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        // The surface's colour, with the sprite only as its alpha.
        GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
        GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_RASA, GX_CA_ZERO);
        GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GX_LoadTexObj(&sSheetObject, GX_TEXMAP0);
        GX_SetCullMode(GX_CULL_NONE);
        GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
        GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);

        // The corners are placed in view space, so that the quads face the camera.
        Mtx identity;
        guMtxIdentity(identity);
        GX_LoadPosMtxImm(identity, GX_PNMTX0);
        GX_SetCurrentMtx(GX_PNMTX0);

        float pixels = 0.0f;
        for(int p = 0; p < 2; ++p)
            for(int i = 0; i < kPool; ++i)
            {
                const Particle& part = sPool[p][i];
                if(part.age >= 1.0f)
                    continue;
                const float z = view[2][0] * part.x + view[2][1] * part.y + view[2][2] * part.z + view[2][3];
                if(z > -kGone)
                    continue;//too near, or behind the camera
                const float x = view[0][0] * part.x + view[0][1] * part.y + view[0][2] * part.z + view[0][3];
                const float y = view[1][0] * part.x + view[1][1] * part.y + view[1][2] * part.z + view[1][3];
                const Surface& s = sSurfaces[part.surface];
                const float r = curve(s.size, part.age);
                const float across = 480.0f * r / -z;//in pixels, at the usual 90 degrees of view
                pixels += across * across;
                if(pixels > kMaxPixels)
                    break;
                const float near = z < -kFull ? 1.0f : (-z - kGone) / (kFull - kGone);
                const u8 alpha = static_cast<u8>(curve(s.alpha, part.age) * near * 255.0f);
                const u8 u = part.column, v = static_cast<u8>(s.row);
                GX_Begin(GX_QUADS, GX_VTXFMT4, 4);
                GX_Position3f32(x - r, y + r, z); GX_Color4u8(s.rgb[0], s.rgb[1], s.rgb[2], alpha); GX_TexCoord2u8(u, v);
                GX_Position3f32(x + r, y + r, z); GX_Color4u8(s.rgb[0], s.rgb[1], s.rgb[2], alpha); GX_TexCoord2u8(u + 1, v);
                GX_Position3f32(x + r, y - r, z); GX_Color4u8(s.rgb[0], s.rgb[1], s.rgb[2], alpha); GX_TexCoord2u8(u + 1, v + 1);
                GX_Position3f32(x - r, y - r, z); GX_Color4u8(s.rgb[0], s.rgb[1], s.rgb[2], alpha); GX_TexCoord2u8(u, v + 1);
                GX_End();
            }

        GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
        GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    }
}
