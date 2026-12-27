#ifndef WIIPROFILE_H
#define WIIPROFILE_H

// Where the time goes, for test builds (make TESTS=1). Without WII_PROFILE all of
// this compiles to nothing.
//
// One section is current at any time and the clock is read once at each change, so
// the sections do not overlap: the time a wheel spends in collision code is counted
// as collision only.
namespace WiiProfile
{
    enum Section
    {
        Outside,//everything not below; includes the wait for the next frame
        Physics,//cars against cars, integration, engine
        Collision,//cars against the track
        Wheels,
        AI,
        Listeners,//laps, positions, sounds
        Render,
        Hud,
        SectionCount
    };

    enum Counter
    {
        Steps,
        TreeNodes,//boxes of the collision tree compared
        Triangles,//triangles the tree search returned
        SphereTests,//sphere against triangle
        RayNodes,//boxes compared for the camera
        CounterCount
    };

#if defined(WII_PROFILE)
    extern unsigned int counters[CounterCount];

    Section enter(Section section);
    // Once per race frame; prints averages every 600.
    void frame();
    // Time since the previous mark, for loading.
    void mark(const char* what);

    class Scope
    {
    public:
        explicit Scope(Section section) : mPrevious(enter(section)) {}
        ~Scope() { enter(mPrevious); }
    private:
        Section mPrevious;
    };

    inline void count(Counter counter, unsigned int amount = 1) { counters[counter] += amount; }
#else
    inline void frame() {}
    inline void mark(const char*) {}
    struct Scope { explicit Scope(Section) {} ~Scope() {} };
    inline void count(Counter, unsigned int = 1) {}
#endif
}

#endif
