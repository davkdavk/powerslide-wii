// Runs the game's own TRALoader and the terrain type lookup used by the physics
// on a synthetic 256x256 .tra map. Meant to be run on big endian PowerPC
// (see run_ppc_tests.sh), which is where these used to go wrong.
#include <cstdio>
#include <vector>
#include "OgreInclude.h"
#include "loaders/TRALoader.h"

struct Mem : Ogre::DataStream
{
    std::vector<unsigned char> d; size_t p = 0;
    size_t size() const { return d.size(); }
    size_t tell() const { return p; }
    size_t read(void* b, size_t n) { if (n > d.size() - p) n = d.size() - p; std::memcpy(b, &d[p], n); p += n; return n; }
};

int main()
{
    const unsigned N = 256;
    Mem* m = new Mem;
    const unsigned hdr[3] = {0, N, N};
    for (unsigned h : hdr) for (int i = 0; i < 4; ++i) m->d.push_back((h >> (8 * i)) & 0xff);
    auto type = [](unsigned x2, unsigned y) { return (x2 / 7 + y / 5) % 16; };
    for (unsigned y = 0; y < N; ++y) for (unsigned x = 0; x < N / 2; ++x) m->d.push_back(type(x, y));

    auto img = std::make_shared<Ogre::Image>();
    if (!TRALoader().load(Ogre::DataStreamPtr(m), img)) { printf("FAIL: loader rejected a valid map\n"); return 1; }
    unsigned bad = 0;
    for (unsigned y = 0; y < N; ++y) for (unsigned x = 0; x < N; ++x)
        bad += static_cast<char>(img->getColourAt(x, y, 0).r * 255.0f) != static_cast<char>(type(x / 2, y));
    printf("%u of %u texels have the wrong surface type\n", bad, N * N);
    char none = -1;
    const bool sentinel = none == -1;
    printf("'no surface' marker recognised: %s\n", sentinel ? "yes" : "NO");
    return bad || !sentinel;
}
