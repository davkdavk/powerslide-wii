// Start up, the window, files, log and messages for Windows, Linux and macOS.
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

    bool sOwnPointer = false, sTesting = false;
    int sLookNote = 0;// for how many more pictures the name of the look is shown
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
            if(key == SDLK_F10)
            {
                XenosVideo::setClassic(!XenosVideo::classic());
                sLookNote = 120;
            }
            if(key == SDLK_F12)
                sSavePicture = true;
        }
        pcInputEvent(event);
    }
}

bool pcLookNote() { return sLookNote > 0 && sLookNote-- > 0; }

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
        if(!sTesting)
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Powerslide", message, NULL);
        exit(1);
    }
}

/////////////////////////////////////////////////////////////////////////////

#if defined(__APPLE__)
// The program is a folder of its own here, PowerslideRT.app. The game's files lie beside it, or in a folder called Powerslide
// at home: a downloaded program is started from a copy somewhere else until it has been moved, and then sees nothing beside it.
static void goToGame(bool test)
{
    std::string inside, beside;
    if(char* const base = SDL_GetBasePath())
    {
        inside = base;
        SDL_free(base);
    }
    const size_t app = inside.rfind(".app/");
    if(app != std::string::npos)
    {
        beside = inside.substr(0, inside.rfind('/', app) + 1);
        // Vulkan on a Mac is MoltenVK, which comes with the program. Ray tracing is still an experiment there, if it has it at all.
        setenv("MVK_CONFIG_ENABLE_EXPERIMENTAL_RAY_TRACING", "1", 0);
        setenv("MVK_CONFIG_LOG_LEVEL", "1", 0);
        const std::string vulkan = inside.substr(0, app + 5) + "Contents/Frameworks/libMoltenVK.dylib";
        if(SDL_Vulkan_LoadLibrary(vulkan.c_str()) != 0)
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Powerslide", SDL_GetError(), NULL);
    }
    else
        beside = inside;
    const std::string home = std::string(getenv("HOME") ? getenv("HOME") : "") + "/Powerslide/";
    const std::string all[] = {beside, beside + "Powerslide/", home};
    struct stat info;
    for(size_t i = 0; i < sizeof(all) / sizeof(all[0]); ++i)
        if(stat((all[i] + "data.pf").c_str(), &info) == 0 && chdir(all[i].c_str()) == 0)
            return;
    if(test)
        return;
    mkdir(home.c_str(), 0755);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Powerslide",
        "Copy the files of your Powerslide game (data.pf and the other .pf files) into the folder \"Powerslide\" in your home folder, then start this again. The folder opens now.", NULL);
    system("open \"$HOME/Powerslide\"");
    exit(0);
}
#endif

extern int powerslide_main();

int main(int count, char** words)
{
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    if(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0 && SDL_Init(SDL_INIT_VIDEO) != 0)
    {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Powerslide", SDL_GetError(), NULL);
        return 1;
    }
#if defined(__APPLE__)
    goToGame(count > 1 && !strcmp(words[1], "-selftest"));
#else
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
#endif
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
    const bool test = sTesting = count > 1 && !strcmp(words[1], "-selftest");
    if(test)
        sFull = false;
    if(!XenosVideo::open())
        XenosVideo::stop("This version needs a graphics card and driver with Vulkan 1.3. Updating the driver may help.");
    if(test)
    {
        XenosVideo::selfTest();
        return 0;
    }
    return powerslide_main();
}
