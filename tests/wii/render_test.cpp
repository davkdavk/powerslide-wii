// Draws a made-up track and car through the real renderer, so the camera, the
// textures and the display lists can be checked in Dolphin without game files.
// Built by build_render_test.sh. The car is a box with a blue nose, a red tail
// and a yellow roof; it drives in a circle with the camera behind it.
#include <gccore.h>
#include <cmath>
#include <ogc/lwp_watchdog.h>
#include "OGRE/Ogre.h"
#include "OGRE/WiiGXRenderer.h"

extern "C" { __attribute__((weak)) struct __argv* __system_argv; }

static void makeTexture(const char* name, int kind)
{
    const unsigned N = 64;
    Ogre::uchar* d = new Ogre::uchar[N * N * 4];
    for(unsigned y = 0; y < N; ++y) for(unsigned x = 0; x < N; ++x)
    {
        Ogre::uchar r, g, b;
        if(kind == 0) { const bool c = ((x / 8) ^ (y / 8)) & 1; r = c ? 190 : 120; g = c ? 150 : 90; b = c ? 90 : 50; }
        else if(kind == 1) { const bool line = x > 29 && x < 35 && (y / 16) % 2; r = g = b = line ? 255 : 70; }
        else { r = y < 21 ? 230 : 40; g = y >= 42 ? 220 : (y < 21 ? 30 : 90); b = y < 21 ? 30 : (y < 42 ? 230 : 40); if(y >= 42) r = 230; }
        Ogre::uchar* p = d + (y * N + x) * 4; p[0] = b; p[1] = g; p[2] = r; p[3] = 255;
    }
    Ogre::Image img; img.loadDynamicImage(d, N, N, 1, Ogre::PF_BYTE_BGRA, true);
    Ogre::TextureManager::getSingleton().loadImage(name, "tempRes", img, Ogre::TEX_TYPE_2D);
}

static const float R = 200.0f;
static float height(float x, float z) { const float d = std::sqrt(x * x + z * z) - R; return std::fabs(d) < 25.0f ? 0.0f : 0.004f * (std::fabs(d) - 25.0f) * (std::fabs(d) - 25.0f); }

static void strip(float r0, float r1, int rings, int segs, const char* tex)
{
    std::vector<float> v, uv; std::vector<u32> idx;
    for(int i = 0; i < rings; ++i) for(int s = 0; s < segs; ++s)
    {
        const int c[6][2] = {{0,0},{1,0},{1,1},{0,0},{1,1},{0,1}};
        for(int k = 0; k < 6; ++k)
        {
            const float r = r0 + (r1 - r0) * (i + c[k][0]) / rings, a = 6.2831853f * (s + c[k][1]) / segs;
            const float x = r * std::cos(a), z = r * std::sin(a);
            idx.push_back(v.size() / 3); v.push_back(x); v.push_back(height(x, z)); v.push_back(z);
            uv.push_back(float(i + c[k][0]) / rings * (rings > 1 ? rings : 1)); uv.push_back(float(s + c[k][1]));
        }
    }
    WiiGX::Renderer& gx = WiiGX::Renderer::getInstance();
    gx.setTerrainTextureName(tex); gx.setTerrainTextureClamp(false); gx.setTerrainTextureScale(1, 1);
    gx.uploadTerrainIndexedDataWithUV(&v[0], v.size() / 3, &idx[0], idx.size(), &uv[0]);
}

static void box(int part, float hx, float hy, float hz)
{
    static const float n[6][3] = {{0,0,-1},{0,0,1},{0,1,0},{0,-1,0},{1,0,0},{-1,0,0}};
    std::vector<float> d;
    for(int f = 0; f < 6; ++f)
    {
        const Ogre::Vector3 N(n[f][0], n[f][1], n[f][2]); const Ogre::Vector3 U(N.y, N.z, N.x), V = N.crossProduct(U);
        const float c[6][2] = {{-1,-1},{1,-1},{1,1},{-1,-1},{1,1},{-1,1}};
        const float tv = part ? 0.1f : (f == 0 ? 0.5f : f == 1 ? 0.15f : 0.85f);
        for(int k = 0; k < 6; ++k)
        {
            const Ogre::Vector3 p = N + U * c[k][0] + V * c[k][1];
            const float w[10] = {p.x * hx, p.y * hy, p.z * hz, N.x, N.y, N.z, 0.5f, tv, 0, 0};
            d.insert(d.end(), w, w + 10);
        }
    }
    Ogre::MeshPtr m = Ogre::MeshManager::getSingleton().createManual(part ? "wheel" : "body", "g");
    m->sharedVertexData = new Ogre::VertexData(); m->sharedVertexData->vertexCount = d.size() / 10;
    Ogre::VertexDeclaration* decl = m->sharedVertexData->vertexDeclaration;
    decl->addElement(0, 0, Ogre::VET_FLOAT3, Ogre::VES_POSITION);
    decl->addElement(0, 12, Ogre::VET_FLOAT3, Ogre::VES_NORMAL);
    decl->addElement(0, 24, Ogre::VET_FLOAT3, Ogre::VES_TEXTURE_COORDINATES);
    Ogre::HardwareVertexBufferSharedPtr vb = Ogre::HardwareBufferManager::getSingleton().createVertexBuffer(40, d.size() / 10, Ogre::HardwareBuffer::HBU_STATIC);
    vb->writeData(0, d.size() * 4, &d[0], true);
    m->sharedVertexData->vertexBufferBinding->setBinding(0, vb);
    WiiGX::Renderer::getInstance().uploadCarPart("test", part, m.get());
}

int main()
{
    WiiGX::Renderer& gx = WiiGX::Renderer::getInstance();
    gx.init(); gx.setClearColor(120, 170, 230, 255);
    makeTexture("sand.tex", 0); makeTexture("road.tex", 1); makeTexture(WiiGX::Renderer::carSkinName("test"), 2);
    strip(R - 20, R + 20, 1, 120, "road.tex");
    strip(R + 20, R + 260, 24, 200, "sand.tex");
    strip(20, R - 20, 18, 200, "sand.tex");
    box(0, 4, 2, 8); for(int i = 1; i < 5; ++i) box(i, 1, 1.5f, 1.5f);

    u64 busy = 0;
    for(int frame = 0; ; ++frame)
    {
        const float a = frame * 0.01f;
        const Ogre::Vector3 pos(R * std::cos(a), 3.0f, R * std::sin(a));
        const Ogre::Vector3 fwd(-std::sin(a), 0, std::cos(a));
        Ogre::Quaternion rot, lean(Ogre::Degree(12.0f), Ogre::Vector3::UNIT_Z);
        rot.FromAxes(fwd.crossProduct(Ogre::Vector3::UNIT_Y), Ogre::Vector3::UNIT_Y, -fwd);
        const Ogre::Vector3 cam = pos - fwd * 32.0f + Ogre::Vector3(0, 12, 0);
        Ogre::Vector3 back = (cam - pos).normalisedCopy(), right = Ogre::Vector3::UNIT_Y.crossProduct(back).normalisedCopy();
        Ogre::Quaternion cr; cr.FromAxes(right, back.crossProduct(right), back);
        const float cp[3] = {cam.x, cam.y, cam.z}, cq[4] = {cr.w, cr.x, cr.y, cr.z};
        const u64 t0 = gettime();
        gx.setGameCamera(cp, cq, 60.0f);
        gx.beginFrame(); gx.renderTerrainBuffer();
        const Ogre::Quaternion body = rot * lean;
        for(int part = 0; part < 5; ++part)
        {
            const Ogre::Vector3 o = part ? rot * Ogre::Vector3((part & 1) ? 4.5f : -4.5f, -1.5f, part < 3 ? 5.0f : -5.0f) : Ogre::Vector3::ZERO;
            const Ogre::Quaternion& q = part ? rot : body;
            const float p[3] = {pos.x + o.x, pos.y + o.y, pos.z + o.z}, r[4] = {q.w, q.x, q.y, q.z};
            gx.renderCarPart("test", part, p, r);
        }
        busy += gettime() - t0;
        gx.endFrame();
        if(frame % 60 == 59) { SYS_Report("[TEST] frame %d, CPU per frame %u us\n", frame + 1, (unsigned)(ticks_to_microsecs(busy) / 60)); busy = 0; }
    }
}
