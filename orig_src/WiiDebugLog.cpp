#include "WiiDebugLog.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#if defined(WII) || defined(__wii__)
#include <ogc/system.h>

namespace
{
    char sHeld[16 * 1024];
    size_t sHeldSize = 0;
    bool sHold = false;

    void writeToCard(const char* text, size_t size)
    {
        std::FILE* logFile = std::fopen("sd:/powerslide/debug.log", "a");
        if(!logFile)
            logFile = std::fopen("sd:/debug.log", "a");
        if(!logFile)
            logFile = std::fopen("debug.log", "a");

        if(logFile)
        {
            std::fwrite(text, 1, size, logFile);
            std::fclose(logFile);
        }
    }

    void writeHeld()
    {
        if(sHeldSize)
            writeToCard(sHeld, sHeldSize);
        sHeldSize = 0;
    }

#if !defined(WII_VERBOSE_LOG)
    // Printed for every part of the track or every step of loading. Failures have
    // other tags or say so.
    bool isStepByStep(const char* fmt)
    {
        static const char* const kTags[] = {"[MESH]", "[MESH_PROBE]", "[SUBMESH_TEXMAP]", "[GXDIR] indexed", "[CONTRACT][MESH] "};
        if(std::strstr(fmt, "fail") || std::strstr(fmt, "FAIL"))
            return false;
        for(size_t q = 0; q < sizeof(kTags) / sizeof(kTags[0]); ++q)
            if(std::strncmp(fmt, kTags[q], std::strlen(kTags[q])) == 0)
                return true;
        return false;
    }
#endif
}
#endif

void WiiDebugLog(const char* fmt, ...)
{
#if defined(WII) || defined(__wii__)
    if(!fmt)
        return;
#if !defined(WII_VERBOSE_LOG)
    if(isStepByStep(fmt))
        return;
#endif

    char buffer[1024];

    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    buffer[sizeof(buffer) - 1] = '\0';

    SYS_Report("%s", buffer);
#if !defined(PC)// where that is the file

    const size_t size = std::strlen(buffer);
    if(sHeldSize + size > sizeof(sHeld))
        writeHeld();
    std::memcpy(sHeld + sHeldSize, buffer, size);
    sHeldSize += size;
    // After [STOP] nothing runs any more.
    if(!sHold || std::strncmp(fmt, "[STOP]", 6) == 0)
        writeHeld();
#endif
#else
    (void)fmt;
#endif
}

void WiiDebugLogHold(bool hold)
{
#if defined(WII) || defined(__wii__)
    sHold = hold;
    if(!hold)
        writeHeld();
#else
    (void)hold;
#endif
}
