// The game's files are named as on the Wii's SD card; these find them beside the program. Read before every source of the
// game (-include in the Makefile).
#pragma once
#if defined(__cplusplus)
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <fcntl.h>
namespace pc
{
    std::FILE* openFile(const char* path, const char* mode);
    int openToRead(const char* path);
    bool exists(const char* path);
}
namespace std { inline FILE* pcOpenFile(const char* path, const char* mode) { return pc::openFile(path, mode); } }
using std::pcOpenFile;
#define fopen pcOpenFile
#endif
#if defined(_WIN32) || defined(__APPLE__)
#include <malloc.h>// on a Mac the one in pc/mac
static inline void* memalign(size_t, size_t bytes) { return malloc(bytes); }// nothing here needs more than 16
struct mallinfo { int uordblks; };// only written to the log
static inline struct mallinfo mallinfo(void) { struct mallinfo none = {0}; return none; }
#endif
