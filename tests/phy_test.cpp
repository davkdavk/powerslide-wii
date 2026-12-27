// Feeds PHYLoader a start position file in both byte orders it can meet on an
// SD card: original (little endian), and as swapped by older wii_baker.py runs.
#define GAMESTATE
#define PFLOADER_H
#include <cstdio>
#include <vector>
#include "OgreInclude.h"
#include "CommonIncludes.h"
#include "physics/InitialVehicleSetup.h"

static bool gSwapped;
struct Mem : Ogre::DataStream
{
    std::vector<unsigned char> d; size_t p = 0;
    size_t read(void* b, size_t n) { if (n > d.size() - p) n = d.size() - p; std::memcpy(b, &d[p], n); p += n; return n; }
};
struct FakePF
{
    Ogre::DataStreamPtr getFile(const std::string&, const std::string&) const
    {
        Mem* m = new Mem;
        std::vector<float> v = {0,  0.6f, 0, 0.8f,  0, 1, 0,  -0.8f, 0, 0.6f,  120.5f, -7.25f, 340.f};
        while (v.size() < 1 + 8 * 3 + 3) v.push_back(0.5f);
        for (int w = 0; w < 4; ++w) { v.push_back(10.f + w); v.push_back(20.f + w); v.push_back(30.f + w); v.push_back(0); v.push_back(0); }
        for (float f : v) { unsigned u; std::memcpy(&u, &f, 4); for (int i = 0; i < 4; ++i) m->d.push_back((u >> (8 * (gSwapped ? 3 - i : i))) & 0xff); }
        return Ogre::DataStreamPtr(m);
    }
};
struct FakeSTR { std::string getBaseDir(const std::string&) const { return ""; } };
class GameState
{
public:
    enum { mAIMax = 1 };
    std::vector<InitialVehicleSetup> s; FakePF pf; FakeSTR str;
    std::vector<InitialVehicleSetup>& getInitialVehicleSetup() { return s; }
    FakePF& getPFLoaderData() { return pf; }
    FakeSTR& getSTRPowerslide() { return str; }
    std::string getTrackName() const { return ""; }
};
#include "loaders/PHYLoader.cpp"
int main()
{
    int bad = 0;
    for (int k = 0; k < 2; ++k)
    {
        gSwapped = k; GameState g; PHYLoader().load(g);
        const Ogre::Matrix4& t = g.s[0].mTrackPosition;
        const bool ok = t[0][0] == 0.6f && t[2][0] == 0.8f && t[0][3] == 120.5f && t[1][3] == -7.25f && t[2][3] == -340.f &&
                        g.s[0].mSuspensionDataWheel[3].x == 10.f && g.s[0].mSuspensionDataWheel[0].z == 33.f;
        printf("start position, %s file: %s\n", k ? "byte swapped" : "original", ok ? "ok" : "WRONG"); bad += !ok;
    }
    return bad;
}
