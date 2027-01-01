#include "WiiFiles.h"
#include "../orig_src/WiiDebugLog.h"

#include <algorithm>
#include <ctype.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace WiiFiles
{
    namespace
    {
        const char* const kLoose = "sd:/powerslide/wii_data/";
        const char* const kPacks[] = {"data.pf", "store.pf", "gameshell.pf"};
        const int kPackCount = 3;
        const char* const kFolders[] = {"sd:/powerslide/", "sd:/apps/powerslide/", "sd:/"};
        const size_t kNone = 0xFFFFFFFFu;

#if defined(PC)
        int openToRead(const std::string& path) { return pc::openToRead(path.c_str()); }
        bool exists(const std::string& path) { return pc::exists(path.c_str()); }
#else
        int openToRead(const std::string& path) { return ::open(path.c_str(), O_RDONLY); }
        bool exists(const std::string& path)
        {
            struct stat info;
            return ::stat(path.c_str(), &info) == 0;
        }
#endif

        struct Entry
        {
            size_t name;// in sNames
            size_t offset;
            size_t length;
            int pack;
        };

        bool sStarted = false;
        bool sLoose = false;
        int sPack[kPackCount] = {-1, -1, -1};
        std::vector<char> sNames;
        std::vector<Entry> sEntries;

        struct ByName
        {
            bool operator()(const Entry& a, const Entry& b) const { return strcmp(&sNames[a.name], &sNames[b.name]) < 0; }
            bool operator()(const Entry& a, const char* b) const { return strcmp(&sNames[a.name], b) < 0; }
        };

        std::string tidy(const std::string& path)
        {
            std::string out;
            for(size_t i = 0; i < path.size(); ++i)
            {
                const char c = path[i] == '\\' ? '/' : static_cast<char>(tolower(static_cast<unsigned char>(path[i])));
                if(c == '/' && (out.empty() || out[out.size() - 1] == '/'))
                    continue;
                out += c;
            }
            return out;
        }

        bool readAt(int fd, size_t offset, void* to, size_t size)
        {
            if(::lseek(fd, static_cast<off_t>(offset), SEEK_SET) != static_cast<off_t>(offset))
                return false;
            size_t got = 0;
            while(got < size)
            {
                const ssize_t part = ::read(fd, static_cast<char*>(to) + got, size - got);
                if(part <= 0)
                    return false;
                got += part;
            }
            return true;
        }

        size_t le32(const unsigned char* p)
        {
            return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<size_t>(p[3]) << 24);
        }

        struct Item
        {
            const char* name;
            size_t next;
            size_t folder;// kNone for a file
            size_t offset;
            size_t length;
        };

        // The list of files at the end of a pack: a tree of folders, each a chain of items.
        bool addPack(int pack)
        {
            struct stat info;
            unsigned char word[4];
            const int fd = sPack[pack];
            if(::fstat(fd, &info) != 0 || info.st_size < 16)
                return false;
            const size_t end = static_cast<size_t>(info.st_size) - 4;
            if(!readAt(fd, end, word, 4))
                return false;
            const size_t start = le32(word);
            if(start >= end || end - start < 8 || end - start > 4u * 1024 * 1024)
                return false;
            std::vector<unsigned char> list(end - start);
            if(!readAt(fd, start, &list[0], list.size()))
                return false;

            std::vector<Item> items;
            for(size_t at = 4; at < list.size();)
            {
                const void* zero = memchr(&list[at], 0, list.size() - at);
                if(!zero)
                    break;
                Item item = {reinterpret_cast<const char*>(&list[at]), 0, 0, 0, 0};
                at = static_cast<const unsigned char*>(zero) - &list[0] + 1;
                if(list.size() - at < 8)
                    break;
                item.next = le32(&list[at]);
                item.folder = le32(&list[at + 4]);
                at += 8;
                if(item.folder == kNone)
                {
                    if(list.size() - at < 10)
                        break;
                    item.offset = le32(&list[at]);
                    item.length = le32(&list[at + 4]);
                    at += 10;
                }
                items.push_back(item);
            }
            if(items.empty())
                return false;

            struct Folder { size_t head; std::string path; };
            std::vector<Folder> todo(1);
            todo[0].head = strcmp(items[0].name, ".") == 0 ? items[0].next : 0;
            // Each item belongs to one folder; a damaged file could loop for ever.
            std::vector<bool> seen(items.size(), false);
            while(!todo.empty())
            {
                const Folder folder = todo.back();
                todo.pop_back();
                for(size_t i = folder.head; i < items.size() && !seen[i]; i = items[i].next)
                {
                    seen[i] = true;
                    const Item& item = items[i];
                    const std::string path = tidy(folder.path + item.name);
                    if(item.folder != kNone)
                    {
                        if(strcmp(item.name, ".") != 0 && strcmp(item.name, "..") != 0)
                        {
                            Folder inner = {item.folder, path + "/"};
                            todo.push_back(inner);
                        }
                        continue;
                    }
                    if(item.offset > start || item.length > start - item.offset)
                        continue;
                    Entry entry = {sNames.size(), item.offset, item.length, pack};
                    sNames.insert(sNames.end(), path.c_str(), path.c_str() + path.size() + 1);
                    sEntries.push_back(entry);
                }
            }
            return true;
        }

        void start()
        {
            if(sStarted)
                return;
            sStarted = true;
            struct stat info;
            sLoose = ::stat((std::string(kLoose) + "powerslide.str").c_str(), &info) == 0;
            if(sLoose)
            {
                WiiDebugLog("[FILES] unpacked files in %s\n", kLoose);
                return;
            }
            for(int pack = 0; pack < kPackCount; ++pack)
            {
                for(size_t folder = 0; folder < sizeof(kFolders) / sizeof(kFolders[0]) && sPack[pack] < 0; ++folder)
                    sPack[pack] = openToRead(std::string(kFolders[folder]) + kPacks[pack]);
                if(sPack[pack] >= 0 && !addPack(pack))
                {
                    WiiDebugLog("[FILES] fail: %s cannot be read\n", kPacks[pack]);
                    ::close(sPack[pack]);
                    sPack[pack] = -1;
                }
            }
            std::stable_sort(sEntries.begin(), sEntries.end(), ByName());
            WiiDebugLog("[FILES] %u files in data.pf %s, store.pf %s, gameshell.pf %s\n", static_cast<unsigned int>(sEntries.size()),
                sPack[0] >= 0 ? "ok" : "missing", sPack[1] >= 0 ? "ok" : "missing", sPack[2] >= 0 ? "ok" : "missing");
        }

        const Entry* lookUp(const std::string& path)
        {
            const std::string name = tidy(path);
            const std::vector<Entry>::const_iterator found = std::lower_bound(sEntries.begin(), sEntries.end(), name.c_str(), ByName());
            return found != sEntries.end() && name == &sNames[found->name] ? &*found : NULL;
        }

        bool endsWith(const std::string& text, const char* end)
        {
            const size_t size = strlen(end);
            return text.size() >= size && text.compare(text.size() - size, size, end) == 0;
        }

        // What wii_baker.py does to the files it unpacks.
        void toBigEndian(const std::string& path, unsigned char* data, size_t size)
        {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
            return;
#endif
            const std::string name = tidy(path);
            if(endsWith(name, ".vtx") || endsWith(name, ".msh"))
                for(size_t i = 0; i + 4 <= size; i += 4)
                {
                    std::swap(data[i], data[i + 3]);
                    std::swap(data[i + 1], data[i + 2]);
                }
            else if(endsWith(name, ".idx"))
                for(size_t i = 0; i + 2 <= size; i += 2)
                    std::swap(data[i], data[i + 1]);
        }
    }

    bool find(const std::string& path, size_t& size)
    {
        start();
        size = 0;
        if(sLoose)
        {
            struct stat info;
            if(::stat((kLoose + path).c_str(), &info) != 0)
                return false;
            size = static_cast<size_t>(info.st_size);
            return true;
        }
        const Entry* entry = lookUp(path);
        if(entry)
            size = entry->length;
        return entry != NULL;
    }

    bool read(const std::string& path, void* to, size_t size)
    {
        start();
        // Straight from the card into place, in one read: stdio would copy the file
        // through a small buffer of its own.
        if(sLoose)
        {
            const int fd = openToRead(kLoose + path);
            if(fd < 0)
                return false;
            const bool ok = readAt(fd, 0, to, size);
            ::close(fd);
            return ok;
        }
        const Entry* entry = lookUp(path);
        if(!entry || size > entry->length || !readAt(sPack[entry->pack], entry->offset, to, size))
            return false;
        toBigEndian(path, static_cast<unsigned char*>(to), size);
        return true;
    }

    std::string missing()
    {
        start();
        if(!sLoose)
            for(int pack = 0; pack < kPackCount; ++pack)
                if(sPack[pack] < 0)
                    return kPacks[pack];
        return std::string();
    }
}
