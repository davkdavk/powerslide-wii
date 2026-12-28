#include "GameFolder.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

#ifdef _WIN32
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
    #include <direct.h>
#elif !defined(__ANDROID__)
    #include <dirent.h>
    #include <strings.h>
    #include <unistd.h>
    #include <sys/wait.h>
#endif

#if defined(__ANDROID__)

bool GameFolder::enter() { return true; }
std::string GameFolder::real(const std::string& fileName) { return fileName; }
std::string GameFolder::music(size_t) { return ""; }
std::string GameFolder::userName() { return "Rasputin"; }
void GameFolder::say(const std::string&) {}

#else

namespace
{
#ifdef _WIN32
    const char slash = '\\';

    std::vector<std::string> list(const std::string& folder)
    {
        std::vector<std::string> names;
        WIN32_FIND_DATAA data;
        HANDLE find = FindFirstFileA((folder + "\\*").c_str(), &data);
        if(find == INVALID_HANDLE_VALUE)
            return names;
        do
            names.push_back(data.cFileName);
        while(FindNextFileA(find, &data));
        FindClose(find);
        return names;
    }

    bool same(const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) == 0; }
    bool go(const std::string& folder) { return SetCurrentDirectoryA(folder.c_str()) != 0; }

    std::string programFolder()
    {
        char path[MAX_PATH * 4] = {0};
        GetModuleFileNameA(NULL, path, sizeof(path) - 1);
        std::string folder(path);
        const size_t end = folder.find_last_of("\\/");
        return end == std::string::npos ? "." : folder.substr(0, end);
    }

    std::string registry(HKEY root, const char* key, const char* name)
    {
        char value[1024] = {0};
        DWORD size = sizeof(value) - 1;
        HKEY opened;
        const REGSAM views[] = {KEY_WOW64_32KEY, KEY_WOW64_64KEY};
        for(int q = 0; q < 2; ++q)
        {
            if(RegOpenKeyExA(root, key, 0, KEY_READ | views[q], &opened) != ERROR_SUCCESS)
                continue;
            size = sizeof(value) - 1;
            const LONG result = RegQueryValueExA(opened, name, NULL, NULL, reinterpret_cast<BYTE*>(value), &size);
            RegCloseKey(opened);
            if(result == ERROR_SUCCESS && value[0])
                return value;
        }
        return "";
    }
#else
    const char slash = '/';

    std::vector<std::string> list(const std::string& folder)
    {
        std::vector<std::string> names;
        DIR* dir = opendir(folder.c_str());
        if(!dir)
            return names;
        while(dirent* entry = readdir(dir))
            names.push_back(entry->d_name);
        closedir(dir);
        return names;
    }

    bool same(const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) == 0; }
    bool go(const std::string& folder) { return chdir(folder.c_str()) == 0; }

    std::string programFolder()
    {
        char path[4096] = {0};
        if(readlink("/proc/self/exe", path, sizeof(path) - 1) <= 0)
            return ".";
        std::string folder(path);
        return folder.substr(0, folder.rfind('/'));
    }
#endif

    std::string find(const std::string& folder, const std::string& name)
    {
        const std::vector<std::string> names = list(folder);
        for(size_t q = 0; q < names.size(); ++q)
            if(names[q] == name)
                return name;
        for(size_t q = 0; q < names.size(); ++q)
            if(same(names[q], name))
                return names[q];
        return "";
    }

    bool hasGame(const std::string& folder)
    {
        return !folder.empty() && !find(folder, "data.pf").empty() && !find(folder, "store.pf").empty() &&
               !find(folder, "gameshell.pf").empty();
    }

    // The folder itself, or one of those in it.
    bool lookIn(const std::string& folder, std::string& found)
    {
        if(folder.empty())
            return false;
        if(hasGame(folder))
        {
            found = folder;
            return true;
        }
        const std::vector<std::string> names = list(folder);
        for(size_t q = 0; q < names.size() && q < 200; ++q)
        {
            if(names[q][0] != '.' && hasGame(folder + slash + names[q]))
            {
                found = folder + slash + names[q];
                return true;
            }
        }
        return false;
    }

    // Every folder that Steam keeps games in, from its own list.
    void addSteam(const std::string& steam, std::vector<std::string>& places)
    {
        if(steam.empty())
            return;
        std::vector<std::string> libraries(1, steam);
        std::ifstream file((steam + slash + "steamapps" + slash + "libraryfolders.vdf").c_str());
        std::string line;
        while(std::getline(file, line))
        {
            const size_t key = line.find("\"path\"");
            if(key == std::string::npos)
                continue;
            const size_t from = line.find('"', key + 6), to = line.rfind('"');
            if(from == std::string::npos || to <= from)
                continue;
            std::string path = line.substr(from + 1, to - from - 1);
            for(size_t q = path.find("\\\\"); q != std::string::npos; q = path.find("\\\\", q + 1))
                path.erase(q, 1);
            libraries.push_back(path);
        }
        for(size_t q = 0; q < libraries.size(); ++q)
            places.push_back(libraries[q] + slash + "steamapps" + slash + "common" + slash + "Powerslide");
    }
}

bool GameFolder::enter()
{
    const std::string program = programFolder();
    std::vector<std::string> places;
    places.push_back(program);
    places.push_back(program + slash + "..");
    places.push_back(".");

#ifdef _WIN32
    addSteam(registry(HKEY_CURRENT_USER, "Software\\Valve\\Steam", "SteamPath"), places);
    addSteam(registry(HKEY_LOCAL_MACHINE, "Software\\Valve\\Steam", "InstallPath"), places);
    places.push_back(registry(HKEY_LOCAL_MACHINE, "Software\\GOG.com\\Games\\1207659116", "path"));
    places.push_back("C:\\GOG Games\\Powerslide");
    places.push_back("C:\\Program Files (x86)\\GOG Galaxy\\Games\\Powerslide");
#else
    const char* home = getenv("HOME");
    if(home)
    {
        const std::string user(home);
        addSteam(user + "/.local/share/Steam", places);
        addSteam(user + "/.steam/steam", places);
        addSteam(user + "/.var/app/com.valvesoftware.Steam/.local/share/Steam", places);
        addSteam(user + "/snap/steam/common/.local/share/Steam", places);
        places.push_back(user + "/GOG Games/Powerslide");
        places.push_back(user + "/Games/Heroic/Powerslide");
        places.push_back(user + "/Games/powerslide-gog/drive_c/GOG Games/Powerslide");
        places.push_back(user + "/.wine/drive_c/GOG Games/Powerslide");
    }
#endif

    std::string found;
    for(size_t q = 0; q < places.size(); ++q)
    {
        // Next to the program only that very folder counts, so that a copy put on
        // a desktop does not take the first thing it comes across.
        if(q < 3 ? hasGame(places[q]) && (found = places[q], true) : lookIn(places[q], found))
            return go(found);
    }
    go(program);
    return false;
}

std::string GameFolder::real(const std::string& fileName)
{
    const std::string found = find(".", fileName);
    return found.empty() ? fileName : found;
}

std::string GameFolder::music(size_t cdTrack)
{
    char names[3][32];
    sprintf(names[0], "track_%d.ogg", static_cast<int>(cdTrack));
    sprintf(names[1], "Track%02d.ogg", static_cast<int>(cdTrack));
    sprintf(names[2], "Track%d.ogg", static_cast<int>(cdTrack));

    const std::string folders[] = {".", find(".", "music")};
    for(int folder = 0; folder < 2; ++folder)
    {
        if(folders[folder].empty())
            continue;
        for(int name = 0; name < 3; ++name)
        {
            const std::string found = find(folders[folder], names[name]);
            if(!found.empty())
                return folders[folder] + "/" + found;
        }
    }
    return "";
}

std::string GameFolder::userName()
{
    const char* name = getenv("USERNAME");
    if(!name || !*name)
        name = getenv("USER");
    std::string result;
    for(; name && *name && result.size() < 16; ++name)
        if(*name > 31 && *name < 127 && *name != '"' && *name != '\\')
            result += *name;
    if(result.empty() || result == "root" || result == "deck")
        return "Rasputin";
    result[0] = static_cast<char>(toupper(result[0]));
    return result;
}

void GameFolder::say(const std::string& text)
{
    fprintf(stderr, "%s\n", text.c_str());
#ifdef _WIN32
    MessageBoxA(NULL, text.c_str(), "Powerslide Online", MB_OK | MB_ICONINFORMATION);
#else
    const char* const windows[][5] = {
        {"zenity", "--info", "--no-markup", "--title=Powerslide Online", "--text"},
        {"kdialog", "--title", "Powerslide Online", "--msgbox", NULL},
        {"xmessage", "-center", NULL, NULL, NULL}
    };
    for(int q = 0; q < 3; ++q)
    {
        const pid_t child = fork();
        if(child < 0)
            return;
        if(child == 0)
        {
            std::vector<char*> arguments;
            for(int w = 0; w < 5 && windows[q][w]; ++w)
                arguments.push_back(const_cast<char*>(windows[q][w]));
            arguments.push_back(const_cast<char*>(text.c_str()));
            arguments.push_back(NULL);
            execvp(arguments[0], &arguments[0]);
            _exit(127);
        }
        int status = 0;
        waitpid(child, &status, 0);
        if(!WIFEXITED(status) || WEXITSTATUS(status) != 127)
            return;
    }
#endif
}

#endif
