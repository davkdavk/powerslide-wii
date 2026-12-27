#include "WiiProfile.h"

#if defined(WII_PROFILE)

#include <gccore.h>
#include <ogc/lwp_watchdog.h>

#include "WiiDebugLog.h"

namespace WiiProfile
{
    unsigned int counters[CounterCount];

    namespace
    {
        const unsigned int kFrames = 600;
        u64 sTime[SectionCount], sLast = 0, sMark = 0, sWorst = 0, sPhysicsBefore = 0;
        unsigned int sFrames = 0;
        Section sCurrent = Outside;

        unsigned int average(u64 ticks) { return static_cast<unsigned int>(ticks_to_microsecs(ticks) / kFrames); }
    }

    Section enter(Section section)
    {
        const u64 now = gettime();
        sTime[sCurrent] += now - sLast;
        sLast = now;
        const Section previous = sCurrent;
        sCurrent = section;
        return previous;
    }

    void frame()
    {
        const u64 work = sTime[Physics] + sTime[Collision] + sTime[Wheels] + sTime[AI] + sTime[Listeners] + sTime[Render] + sTime[Hud];
        if(sFrames && work - sPhysicsBefore > sWorst)
            sWorst = work - sPhysicsBefore;
        sPhysicsBefore = work;
        if(++sFrames < kFrames)
            return;

        WiiDebugLog("[PROF] us/frame: total=%u collision=%u wheels=%u ai=%u physics=%u listeners=%u render=%u hud=%u worst=%u\n",
            average(work), average(sTime[Collision]), average(sTime[Wheels]), average(sTime[AI]), average(sTime[Physics]),
            average(sTime[Listeners]), average(sTime[Render]), average(sTime[Hud]), static_cast<unsigned int>(ticks_to_microsecs(sWorst)));
        WiiDebugLog("[PROF] per frame: steps=%.2f nodes=%.1f triangles=%.1f spheretests=%.1f raynodes=%.1f\n",
            counters[Steps] / float(kFrames), counters[TreeNodes] / float(kFrames), counters[Triangles] / float(kFrames),
            counters[SphereTests] / float(kFrames), counters[RayNodes] / float(kFrames));

        for(int q = 0; q < SectionCount; ++q)
            sTime[q] = 0;
        for(int q = 0; q < CounterCount; ++q)
            counters[q] = 0;
        sFrames = 0;
        sWorst = 0;
        sPhysicsBefore = 0;
    }

    void mark(const char* what)
    {
        const u64 now = gettime();
        if(sMark)
            WiiDebugLog("[LOAD] %s: %u ms\n", what, static_cast<unsigned int>(ticks_to_millisecs(now - sMark)));
        sMark = gettime();
    }
}

#endif
