// The game's data files, from one of two places on the SD card:
//   sd:/powerslide/wii_data/...                       unpacked by wii_baker.py, used if it is there
//   sd:/powerslide/data.pf, store.pf, gameshell.pf    straight from the PC game
#ifndef WIIFILES_H
#define WIIFILES_H

#include <stddef.h>
#include <string>

namespace WiiFiles
{
    // path is inside the game's data, such as "data/tracks/dam/dam.de2". Upper and lower case are the same.
    bool find(const std::string& path, size_t& size);
    // size as given by find().
    bool read(const std::string& path, void* to, size_t size);
    // The first file that is missing for the game to start, or empty if all are there.
    std::string missing();
}

#endif
