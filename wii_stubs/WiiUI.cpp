#include "WiiUI.h"
#include "WiiFiles.h"
#include "WiiFontData.h"
#include "OGRE/WiiGXRenderer.h"
#include "../orig_src/WiiDebugLog.h"

#include <malloc.h>
#include <map>
#include <stdio.h>
#include <string.h>
#include <vector>

namespace WiiUI
{
    struct Image
    {
        GXTexObj object;
        void* texels;
        int w, h;
        bool mask;
    };

    namespace
    {
        std::map<std::string, Image*> sImages;

        typedef std::vector<u8> Bytes;

        u32 le32(const u8* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<u32>(p[3]) << 24); }
        u32 le16(const u8* p) { return p[0] | (p[1] << 8); }

        bool readFile(const std::string& path, Bytes& out)
        {
            size_t size = 0;
            if(!WiiFiles::find(path, size) || size == 0)
                return false;
            out.resize(size);
            return WiiFiles::read(path, &out[0], size);
        }

        bool sizeOk(u32 w, u32 h) { return w > 0 && h > 0 && w <= 1024 && h <= 1024; }

        // All decoders give top-down R, G, B, A.
        bool decodeTex(const Bytes& in, int& w, int& h, Bytes& out, bool& alpha)
        {
            if(in.size() < 32)
                return false;
            const u32 ww = le32(&in[20]), hh = le32(&in[24]), depth = le32(&in[28]);
            const u32 bpp = depth == 16 ? 2 : 4;
            if(!sizeOk(ww, hh) || in.size() < 32 + ww * hh * bpp)
                return false;
            w = ww; h = hh;
            alpha = bpp == 4;
            out.resize(ww * hh * 4);
            const u8* s = &in[32];
            for(u32 i = 0; i < ww * hh; ++i, s += bpp)
            {
                u8* d = &out[i * 4];
                if(bpp == 2)
                {
                    const u32 v = le16(s);
                    d[0] = (v >> 11) * 255 / 31; d[1] = ((v >> 5) & 63) * 255 / 63; d[2] = (v & 31) * 255 / 31; d[3] = 255;
                }
                else
                {
                    d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = s[3];
                }
            }
            return true;
        }

        bool decodeBmp(const Bytes& in, int& w, int& h, Bytes& out)
        {
            if(in.size() < 54 || in[0] != 'B' || in[1] != 'M')
                return false;
            const u32 start = le32(&in[10]), ww = le32(&in[18]), bits = le16(&in[28]);
            const s32 rows = static_cast<s32>(le32(&in[22]));
            const u32 hh = rows < 0 ? -rows : rows;
            if(!sizeOk(ww, hh) || (bits != 24 && bits != 8) || le32(&in[30]) != 0)
                return false;
            const u32 stride = (ww * bits / 8 + 3) & ~3u;
            const u32 palette = 14 + le32(&in[14]);
            if(in.size() < start + stride * (hh - 1) + ww * bits / 8 || (bits == 8 && in.size() < palette + 1024 && start < palette))
                return false;
            w = ww; h = hh;
            out.resize(ww * hh * 4);
            for(u32 y = 0; y < hh; ++y)
            {
                const u8* s = &in[start + stride * (rows < 0 ? y : hh - 1 - y)];
                u8* d = &out[y * ww * 4];
                for(u32 x = 0; x < ww; ++x, d += 4)
                {
                    const u8* p = bits == 24 ? s + x * 3 : &in[palette + s[x] * 4];
                    d[0] = p[2]; d[1] = p[1]; d[2] = p[0]; d[3] = 255;
                }
            }
            return true;
        }

        bool decodeTga(const Bytes& in, int& w, int& h, Bytes& out, bool& alpha)
        {
            if(in.size() < 18)
                return false;
            const u32 type = in[2], ww = le16(&in[12]), hh = le16(&in[14]), bits = in[16];
            if(!sizeOk(ww, hh) || (type != 2 && type != 10) || (bits != 24 && bits != 32))
                return false;
            const u32 bpp = bits / 8, count = ww * hh;
            size_t pos = 18 + in[0] + (in[1] ? le16(&in[5]) * ((in[7] + 7) / 8) : 0);
            Bytes raw(count * bpp);
            if(type == 2)
            {
                if(in.size() < pos + raw.size())
                    return false;
                memcpy(&raw[0], &in[pos], raw.size());
            }
            else
            {
                u32 i = 0;
                while(i < count && pos < in.size())
                {
                    const u32 head = in[pos++], n = (head & 127) + 1;
                    const bool run = (head & 128) != 0;
                    if(pos + (run ? 1 : n) * bpp > in.size())
                        return false;
                    for(u32 k = 0; k < n && i < count; ++k, ++i)
                        memcpy(&raw[i * bpp], &in[pos + (run ? 0 : k * bpp)], bpp);
                    pos += (run ? 1 : n) * bpp;
                }
            }
            w = ww; h = hh;
            alpha = bpp == 4;
            const bool topDown = (in[17] & 0x20) != 0;
            out.resize(count * 4);
            for(u32 y = 0; y < hh; ++y)
            {
                const u8* s = &raw[(topDown ? y : hh - 1 - y) * ww * bpp];
                u8* d = &out[y * ww * 4];
                for(u32 x = 0; x < ww; ++x, s += bpp, d += 4)
                {
                    d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = alpha ? s[3] : 255;
                }
            }
            return true;
        }

        const u8* pixel(const Bytes& src, int w, int h, int x, int y)
        {
            if(x >= w) x = w - 1;
            if(y >= h) y = h - 1;
            return &src[(y * w + x) * 4];
        }

        void setObject(Image* image, u8 format, bool smooth = true)
        {
            GX_InitTexObj(&image->object, image->texels, image->w, image->h, format, GX_CLAMP, GX_CLAMP, GX_FALSE);
            const u8 filter = smooth ? GX_LINEAR : GX_NEAR;
            GX_InitTexObjLOD(&image->object, filter, filter, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
        }

        Image* upload(const Bytes& src, int w, int h, bool alpha, bool mask)
        {
#if defined(PC)
            alpha = true;// all the colours there are
#endif
            Image* image = new Image();
            image->w = w;
            image->h = h;
            image->mask = mask;
            const int blockW = mask ? 8 : 4;
            const int tw = (w + blockW - 1) & ~(blockW - 1), th = (h + 3) & ~3;
            const u32 bytes = (static_cast<u32>(tw) * th * (mask ? 1 : alpha ? 4 : 2) + 31) & ~31u;
            u8* d = static_cast<u8*>(memalign(32, bytes));
            image->texels = d;
            if(!d)
            {
                delete image;
                return NULL;
            }
            for(int ty = 0; ty < th; ty += 4)
                for(int tx = 0; tx < tw; tx += blockW)
                {
                    if(alpha && !mask)
                    {
                        for(int i = 0; i < 16; ++i, d += 2)
                        {
                            const u8* p = pixel(src, w, h, tx + (i & 3), ty + (i >> 2));
                            d[0] = p[3]; d[1] = p[0];
                            d[32] = p[1]; d[33] = p[2];
                        }
                        d += 32;
                        continue;
                    }
                    for(int y = 0; y < 4; ++y)
                        for(int x = 0; x < blockW; ++x)
                        {
                            const u8* p = pixel(src, w, h, tx + x, ty + y);
                            if(mask)
                            {
                                *d++ = (p[0] * 77 + p[1] * 150 + p[2] * 29) >> 8;
                                continue;
                            }
                            const u16 v = ((p[0] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[2] >> 3);
                            *d++ = v >> 8;
                            *d++ = v & 255;
                        }
                }
            DCFlushRange(image->texels, bytes);
            setObject(image, mask ? GX_TF_I8 : alpha ? GX_TF_RGBA8 : GX_TF_RGB565);
            GX_InvalidateTexAll();
            return image;
        }

        // Fonts are compiled in and never freed.
        struct FontInfo { Image image; const WiiGlyph* glyphs; int line, cap; };
        FontInfo& fontInfo(Font font)
        {
            static FontInfo fonts[2];
            static bool ready = false;
            if(!ready)
            {
                ready = true;
                fonts[Big].image.texels = const_cast<unsigned char*>(kBigTexels);
                fonts[Big].image.w = kBigW; fonts[Big].image.h = kBigH;
                fonts[Big].glyphs = kBigGlyphs; fonts[Big].line = kBigLine; fonts[Big].cap = kBigCap;
                fonts[Small].image.texels = const_cast<unsigned char*>(kSmallTexels);
                fonts[Small].image.w = kSmallW; fonts[Small].image.h = kSmallH;
                fonts[Small].glyphs = kSmallGlyphs; fonts[Small].line = kSmallLine; fonts[Small].cap = kSmallCap;
                for(int i = 0; i < 2; ++i)
                {
                    fonts[i].image.mask = true;
                    DCFlushRange(fonts[i].image.texels, fonts[i].image.w * fonts[i].image.h);
                    setObject(&fonts[i].image, GX_TF_I8);
                }
            }
            return fonts[font];
        }

        void bind(const Image* image)
        {
            if(!image)
            {
                GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
                GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
                return;
            }
            GX_LoadTexObj(const_cast<GXTexObj*>(&image->object), GX_TEXMAP0);
            GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
            GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
            if(image->mask)
            {
                // Colour from the vertex, only the opacity from the texture.
                GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
                GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_RASA, GX_CA_ZERO);
            }
        }

        void corner(float x, float y, float u, float v, u32 colour)
        {
            GX_Position2f32(x, y);
            GX_Color1u32(colour);
            GX_TexCoord2f32(u, v);
        }
    }

    Image* load(const std::string& path, LoadMode mode)
    {
        const std::string key = path + (mode == Plain ? "" : mode == Mask ? "|mask" : mode == CornerKey ? "|corner" : "|key");
        std::map<std::string, Image*>::iterator found = sImages.find(key);
        if(found != sImages.end())
            return found->second;

        Bytes file, rgba;
        int w = 0, h = 0;
        bool alpha = false, ok = false;
        if(readFile("data/" + path, file))
        {
            const std::string ext = path.size() > 4 ? path.substr(path.size() - 4) : "";
            ok = strcasecmp(ext.c_str(), ".tex") == 0 ? decodeTex(file, w, h, rgba, alpha)
               : strcasecmp(ext.c_str(), ".tga") == 0 ? decodeTga(file, w, h, rgba, alpha)
               : decodeBmp(file, w, h, rgba);
        }
        if(!ok)
            WiiDebugLog("[UI] cannot load '%s'\n", path.c_str());
        if(ok && mode == BlackKey)
        {
            alpha = true;
            for(size_t i = 0; i < rgba.size(); i += 4)
                if(rgba[i] < 4 && rgba[i + 1] < 4 && rgba[i + 2] < 4)
                    rgba[i + 3] = 0;
        }
        if(ok && mode == CornerKey && rgba.size() >= 4)
        {
            alpha = true;
            const u8 key[3] = {rgba[0], rgba[1], rgba[2]};
            for(size_t i = 0; i < rgba.size(); i += 4)
                if(rgba[i] == key[0] && rgba[i + 1] == key[1] && rgba[i + 2] == key[2])
                    rgba[i] = rgba[i + 1] = rgba[i + 2] = rgba[i + 3] = 0;
        }
        Image* image = ok ? upload(rgba, w, h, alpha, mode == Mask) : NULL;
        sImages[key] = image;
        return image;
    }

    void freeImages()
    {
        WiiGX::Renderer::waitForGpu();
        for(std::map<std::string, Image*>::iterator i = sImages.begin(); i != sImages.end(); ++i)
            if(i->second)
            {
                GX_FreeTexObj(&i->second->object);
                free(i->second->texels);
                delete i->second;
            }
        sImages.clear();
    }

    int width(const Image* image) { return image ? image->w : 0; }
    int height(const Image* image) { return image ? image->h : 0; }

    void begin()
    {
        WiiGX::Renderer::getInstance().useFullViewport();
        Mtx44 projection;
        Mtx identity;
        guOrtho(projection, 0.0f, 480.0f, 0.0f, 640.0f, -1.0f, 1.0f);
        GX_LoadProjectionMtx(projection, GX_ORTHOGRAPHIC);
        guMtxIdentity(identity);
        GX_LoadPosMtxImm(identity, GX_PNMTX0);
        GX_SetCurrentMtx(GX_PNMTX0);

        GX_ClearVtxDesc();
        GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
        GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
        GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
        GX_SetVtxAttrFmt(GX_VTXFMT2, GX_VA_POS, GX_POS_XY, GX_F32, 0);
        GX_SetVtxAttrFmt(GX_VTXFMT2, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
        GX_SetVtxAttrFmt(GX_VTXFMT2, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
        GX_SetNumChans(1);
        GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
        GX_SetNumTexGens(1);
        GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        GX_SetNumTevStages(1);
        GX_SetCullMode(GX_CULL_NONE);
        GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
        GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    }

    void quad(const Image* image, const float xy[8], const float uv[8], u32 colour)
    {
        if(!image)
            return;
        bind(image);
        GX_Begin(GX_QUADS, GX_VTXFMT2, 4);
        for(int i = 0; i < 4; ++i)
            corner(xy[i * 2], xy[i * 2 + 1], uv[i * 2], uv[i * 2 + 1], colour);
        GX_End();
    }

    void part(const Image* image, float x, float y, float w, float h, float u0, float v0, float u1, float v1, u32 colour)
    {
        const float xy[8] = {x, y, x + w, y, x + w, y + h, x, y + h};
        const float uv[8] = {u0, v0, u1, v0, u1, v1, u0, v1};
        quad(image, xy, uv, colour);
    }

    void image(const Image* image, float x, float y, float w, float h, u32 colour)
    {
        part(image, x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, colour);
    }

    void rect(float x, float y, float w, float h, u32 colour)
    {
        bind(NULL);
        GX_Begin(GX_QUADS, GX_VTXFMT2, 4);
        corner(x, y, 0, 0, colour);
        corner(x + w, y, 0, 0, colour);
        corner(x + w, y + h, 0, 0, colour);
        corner(x, y + h, 0, 0, colour);
        GX_End();
    }

    float textWidth(Font font, const std::string& text, float size)
    {
        const FontInfo& info = fontInfo(font);
        int total = 0;
        for(size_t i = 0; i < text.size(); ++i)
            if(text[i] >= 32 && text[i] < 127)
                total += info.glyphs[text[i] - 32].advance;
        return total * size / info.cap;
    }

    void text(Font font, float x, float y, float size, const std::string& text, u32 colour, Align align)
    {
        const FontInfo& info = fontInfo(font);
        const float scale = size / info.cap;
        if(align != Left)
            x -= textWidth(font, text, size) * (align == Center ? 0.5f : 1.0f);
        int count = 0;
        for(size_t i = 0; i < text.size(); ++i)
            if(text[i] > 32 && text[i] < 127)
                ++count;
        if(count == 0)
            return;
        bind(&info.image);
        GX_Begin(GX_QUADS, GX_VTXFMT2, count * 4);
        for(size_t i = 0; i < text.size(); ++i)
        {
            if(text[i] < 32 || text[i] >= 127)
                continue;
            const WiiGlyph& g = info.glyphs[text[i] - 32];
            if(text[i] != 32)
            {
                const float left = x + g.left * scale, right = left + g.w * scale, bottom = y + info.line * scale;
                const float u0 = static_cast<float>(g.x) / info.image.w, u1 = static_cast<float>(g.x + g.w) / info.image.w;
                const float v0 = static_cast<float>(g.y) / info.image.h, v1 = static_cast<float>(g.y + info.line) / info.image.h;
                corner(left, y, u0, v0, colour);
                corner(right, y, u1, v0, colour);
                corner(right, bottom, u1, v1, colour);
                corner(left, bottom, u0, v1, colour);
            }
            x += g.advance * scale;
        }
        GX_End();
    }
}
