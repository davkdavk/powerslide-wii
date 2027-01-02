// Start up, the window, files, log and messages for Windows and Linux.
#include "../x360/xenos_video.h"
#include "pc.h"

#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <string>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dirent.h>
#include <signal.h>
#include <strings.h>
#include <unistd.h>
#endif

#include <SDL.h>
#include <SDL_vulkan.h>

/////////////////////////////////////////////////////////////////////////////
// Files

// The game names its files as on the Wii's SD card. Here they are beside the program, which is where main() goes first.
static std::string here(const char* path)
{
    std::string at = path ? path : "";
    if(!SDL_strncasecmp(at.c_str(), "sd:/powerslide/", 15))
        at.erase(0, 15);
    else if(!SDL_strncasecmp(at.c_str(), "sd:/", 4))
        at.erase(0, 4);
#if !defined(_WIN32)
    // DATA.PF, as it is on some discs, is data.pf too.
    struct stat info;
    if(at.empty() || at[0] == '/' || lstat(at.c_str(), &info) == 0)
        return at;
    std::string done;
    for(size_t from = 0; from <= at.size();)
    {
        const size_t slash = std::min(at.find('/', from), at.size());
        std::string part = at.substr(from, slash - from);
        if(lstat((done + part).c_str(), &info) != 0)
            if(DIR* const folder = opendir(done.empty() ? "." : done.c_str()))
            {
                while(const struct dirent* const entry = readdir(folder))
                    if(!strcasecmp(entry->d_name, part.c_str()))
                    {
                        part = entry->d_name;
                        break;
                    }
                closedir(folder);
            }
        done += part;
        if(slash < at.size())
            done += '/';
        from = slash + 1;
    }
    return done;
#else
    return at;
#endif
}

namespace pc
{
    FILE* openFile(const char* path, const char* mode) { return ::fopen(here(path).c_str(), mode); }
#if defined(_WIN32)
    int openToRead(const char* path) { return ::_open(here(path).c_str(), O_RDONLY | O_BINARY); }
#else
    int openToRead(const char* path) { return ::open(here(path).c_str(), O_RDONLY); }
#endif
    bool exists(const char* path)
    {
        struct stat info;
        return ::stat(here(path).c_str(), &info) == 0;
    }
}

/////////////////////////////////////////////////////////////////////////////
// Log

extern "C" void SYS_Report(const char* format, ...)
{
    static FILE* const file = ::fopen("powerslide.log", "w");
    char text[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    size_t n = strlen(text);
    while(n && text[n - 1] == '\n')
        --n;
    if(file)
    {
        fprintf(file, "%8.2f  %.*s\n", SDL_GetTicks() / 1000.0, static_cast<int>(n), text);
        fflush(file);
    }
}

/////////////////////////////////////////////////////////////////////////////
// The window

namespace
{
    const char* const kSettings = "window.txt";
    SDL_Window* sWindow = NULL;
    bool sFull = true, sSavePicture = false;
    int sWidth = 1280, sHeight = 720;

    bool sOwnPointer = false;
    void showPointer() { SDL_ShowCursor(sFull || sOwnPointer ? SDL_DISABLE : SDL_ENABLE); }

    void saveWindow()
    {
        if(FILE* const f = ::fopen(kSettings, "w"))
        {
            fprintf(f, "fullscreen %d\nwindow %d %d\n", sFull ? 1 : 0, sWidth, sHeight);
            fclose(f);
        }
    }

    void setFull(bool on)
    {
        if(on == sFull)
            return;
        sFull = on;
        SDL_SetWindowFullscreen(sWindow, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
        showPointer();
        saveWindow();
    }
}

void pcPointer(bool drawn)
{
    if(drawn == sOwnPointer)
        return;
    sOwnPointer = drawn;
    showPointer();
}

SDL_Window* pcOpenWindow(bool& inStep)
{
    sWindow = SDL_CreateWindow("Powerslide", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, sWidth, sHeight,
        SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (sFull ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
    if(!sWindow)
    {
        SYS_Report("video: %s", SDL_GetError());
        return NULL;
    }
    SDL_SetWindowMinimumSize(sWindow, 480, 270);
    showPointer();
    SDL_DisplayMode mode = {};
    SDL_GetCurrentDisplayMode(std::max(SDL_GetWindowDisplayIndex(sWindow), 0), &mode);
    inStep = mode.refresh_rate >= 59 && mode.refresh_rate <= 61;
    return sWindow;
}

void pcEvents()
{
    SDL_Event event;
    while(SDL_PollEvent(&event))
    {
        if(event.type == SDL_QUIT)
            exit(0);
        if(event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED && !sFull &&
            !(SDL_GetWindowFlags(sWindow) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN)))
        {
            sWidth = event.window.data1;
            sHeight = event.window.data2;
            saveWindow();
        }
        if(event.type == SDL_KEYDOWN && !event.key.repeat)
        {
            const SDL_Keycode key = event.key.keysym.sym;
            if(key == SDLK_F11 || (key == SDLK_RETURN && (event.key.keysym.mod & KMOD_ALT)))
            {
                setFull(!sFull);
                continue;
            }
            if(key == SDLK_F10 && XenosVideo::canTrace())
                XenosVideo::setRays((XenosVideo::rays() + 1) % 3);
            if(key == SDLK_F12)
                sSavePicture = true;
        }
        pcInputEvent(event);
    }
}

bool pcWantsPicture() { return sSavePicture; }

void pcSavePicture(const void* rgba, int width, int height)
{
    sSavePicture = false;
    SDL_Surface* const picture = SDL_CreateRGBSurfaceWithFormat(0, width, height, 24, SDL_PIXELFORMAT_RGB24);
    if(!picture)
        return;
    for(int y = 0; y < height; ++y)
    {
        const u8* from = static_cast<const u8*>(rgba) + static_cast<size_t>(y) * width * 4u;
        u8* to = static_cast<u8*>(picture->pixels) + y * picture->pitch;
        for(int x = 0; x < width; ++x, from += 4, to += 3)
            memcpy(to, from, 3);
    }
    char name[32];
    for(int i = 1; i < 1000; ++i)
    {
        snprintf(name, sizeof(name), "picture%03d.bmp", i);
        if(!pc::exists(name))
        {
            SDL_SaveBMP(picture, name);
            break;
        }
    }
    SDL_FreeSurface(picture);
}

namespace XenosVideo
{
    void stop(const char* message)
    {
        SYS_Report("stop: %s", message);
        if(sWindow)
            SDL_HideWindow(sWindow);
        SDL_ShowCursor(SDL_ENABLE);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Powerslide", message, NULL);
        exit(1);
    }
}

/////////////////////////////////////////////////////////////////////////////

extern int powerslide_main();

int main(int count, char** words)
{
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    if(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0 && SDL_Init(SDL_INIT_VIDEO) != 0)
    {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Powerslide", SDL_GetError(), NULL);
        return 1;
    }
    if(char* const base = SDL_GetBasePath())
    {
#if defined(_WIN32)
        wchar_t wide[2048];
        if(MultiByteToWideChar(CP_UTF8, 0, base, -1, wide, 2048))
            SetCurrentDirectoryW(wide);
#else
        if(chdir(base) != 0)
            fprintf(stderr, "cannot go to %s\n", base);
#endif
        SDL_free(base);
    }
#if !defined(_WIN32)
    signal(SIGPIPE, SIG_IGN);// a server that goes away is no reason to stop
#endif
    atexit(SDL_Quit);

    if(FILE* const f = ::fopen(kSettings, "r"))
    {
        int full = 1, w = 0, h = 0;
        if(fscanf(f, " fullscreen %d window %d %d", &full, &w, &h) == 3 && w >= 320 && h >= 180)
        {
            sFull = full != 0;
            sWidth = w;
            sHeight = h;
        }
        fclose(f);
    }
    for(int i = 1; i < count; ++i)
        if(!strcmp(words[i], "-window"))
            sFull = false;
    if(!XenosVideo::open())
        XenosVideo::stop("This version needs a graphics card and driver with Vulkan 1.3. Updating the driver may help.");
    return powerslide_main();
}
