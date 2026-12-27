#ifndef WII_DEBUG_LOG_H
#define WII_DEBUG_LOG_H

// Goes to the console and to debug.log on the card. During a race the lines for the
// card are collected in memory: opening and writing a file takes longer than a frame.
void WiiDebugLog(const char* fmt, ...);

// On while a race is running. Off writes what was collected.
void WiiDebugLogHold(bool hold);

// Step by step messages, only in builds with -DWII_VERBOSE_LOG (make VERBOSE=1).
#if defined(WII_VERBOSE_LOG)
#define WiiTraceLog(...) WiiDebugLog(__VA_ARGS__)
#else
#define WiiTraceLog(...) ((void)0)
#endif

#endif
