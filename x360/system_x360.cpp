// Start up, files, log and messages for the Xbox 360.
#include "xenos_video.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <xsdk/kernel.h>
#include <xsdk/log.h>
#include <xsdk/xam.h>

// The game names its files as on the Wii's SD card. Here they are beside the program, which is the folder that names
// without a drive start from. The link sends every one of these calls here first (--wrap in the Makefile).
static const char* here(const char* path)
{
    if(path && !strncasecmp(path, "sd:/powerslide/", 15))
        return path + 15;
    return path && !strncasecmp(path, "sd:/", 4) ? path + 4 : path;
}

extern "C"
{
    FILE* __real_fopen(const char*, const char*);
    int __real_open(const char*, int, ...);
    int __real_stat(const char*, struct stat*);
    int __real_remove(const char*);
    FILE* __wrap_fopen(const char* path, const char* mode) { return __real_fopen(here(path), mode); }
    int __wrap_open(const char* path, int flags, ...) { return __real_open(here(path), flags, 0666); }
    int __wrap_stat(const char* path, struct stat* info) { return __real_stat(here(path), info); }
    int __wrap_remove(const char* path) { return __real_remove(here(path)); }

    void SYS_Report(const char* format, ...)
    {
        char text[1024];
        va_list args;
        va_start(args, format);
        vsnprintf(text, sizeof(text), format, args);
        va_end(args);
        size_t n = strlen(text);
        while(n && text[n - 1] == '\n')
            --n;
        xsdk_log_write("%.*s", static_cast<int>(n), text);
    }
}

namespace XenosVideo
{
    void stop(const char* message)
    {
        static uint16_t title[16], text[512], ok[4];
        static const uint16_t* const buttons[1] = {ok};
        static XAM_OVERLAPPED call;
        uint32_t pressed;
        const char* const name = "Powerslide";
        for(int i = 0; name[i]; ++i) title[i] = name[i];
        for(int i = 0; message[i] && i < 511; ++i) text[i] = message[i];
        ok[0] = 'O'; ok[1] = 'K';
        xsdk_log_write("stop: %s", message);
        if(open())
            show(0, 0, 0);
        if(xsdk_xam_message_box(0, title, text, buttons, 1, &pressed, &call) == ERROR_IO_PENDING)
            xsdk_xam_wait(&call, 60000, NULL);
        exit(1);
    }
}

extern int powerslide_main();

int main()
{
    if(!XenosVideo::open())
        XenosVideo::stop("The display could not be opened.");
    return powerslide_main();
}
