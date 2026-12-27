// Build with -DLEAKCHECK to find memory that outlives a race. Every operator new
// and malloc is remembered with its caller; leakReport() lists what is left since the
// last call. Also needs -Wl,--wrap=malloc,--wrap=memalign,--wrap=free when linking.
#if defined(LEAKCHECK)
#include <stdlib.h>
#include <new>
#include "../orig_src/WiiDebugLog.h"

extern "C" void* __real_malloc(size_t);
extern "C" void* __real_memalign(size_t, size_t);
extern "C" void __real_free(void*);

namespace
{
    struct Entry { void* p; void* caller; unsigned int size, round; };
    const unsigned int kSlots = 1u << 18;
    Entry* sTable = NULL;
    unsigned int sRound = 1;
    unsigned int slot(void* p) { return ((reinterpret_cast<unsigned int>(p) >> 3) * 2654435761u) >> 14; }

    void* keep(void* p, size_t n, void* caller)
    {
        if(!p)
            return p;
        if(!sTable)
            sTable = static_cast<Entry*>(calloc(kSlots, sizeof(Entry)));
        for(unsigned int i = slot(p), k = 0; k < 4096; ++k, i = (i + 1) & (kSlots - 1))
            if(!sTable[i].p || sTable[i].p == reinterpret_cast<void*>(1))
            {
                sTable[i].p = p; sTable[i].caller = caller; sTable[i].size = n; sTable[i].round = sRound;
                break;
            }
        return p;
    }
    void* take(size_t n, void* caller) { return keep(__real_malloc(n ? n : 1), n, caller); }

    void give(void* p)
    {
        if(p && sTable)
            for(unsigned int i = slot(p), k = 0; k < 4096 && sTable[i].p; ++k, i = (i + 1) & (kSlots - 1))
                if(sTable[i].p == p) { sTable[i].p = reinterpret_cast<void*>(1); break; }
        __real_free(p);
    }
}
extern "C" void* __wrap_malloc(size_t n) { return take(n, __builtin_return_address(0)); }
extern "C" void* __wrap_memalign(size_t a, size_t n) { return keep(__real_memalign(a, n), n, __builtin_return_address(0)); }
extern "C" void __wrap_free(void* p) { give(p); }
void* operator new(size_t n) { return take(n, __builtin_return_address(0)); }
void* operator new[](size_t n) { return take(n, __builtin_return_address(0)); }
void operator delete(void* p) noexcept { give(p); }
void operator delete[](void* p) noexcept { give(p); }
void operator delete(void* p, size_t) noexcept { give(p); }
void operator delete[](void* p, size_t) noexcept { give(p); }

void leakReport()
{
    static struct { void* caller; unsigned int bytes, count; } top[4096];
    unsigned int used = 0;
    for(unsigned int i = 0; i < kSlots && sTable; ++i)
    {
        if(!sTable[i].p || sTable[i].p == reinterpret_cast<void*>(1) || sTable[i].round != sRound)
            continue;
        unsigned int t = 0;
        while(t < used && top[t].caller != sTable[i].caller) ++t;
        if(t == used)
        {
            if(used == 4096) continue;
            top[used].caller = sTable[i].caller; top[used].bytes = top[used].count = 0; ++used;
        }
        top[t].bytes += sTable[i].size; ++top[t].count;
    }
    for(int n = 0; n < 40; ++n)
    {
        unsigned int best = 0;
        for(unsigned int t = 1; t < used; ++t) if(top[t].bytes > top[best].bytes) best = t;
        if(!used || top[best].bytes < 2048) break;
        WiiDebugLog("[LEAK] round %u: %u bytes in %u from %p\n", sRound, top[best].bytes, top[best].count, top[best].caller);
        top[best].bytes = 0;
    }
    ++sRound;
}
#endif
