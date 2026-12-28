#ifndef GAMEFOLDER_H
#define GAMEFOLDER_H

#include <string>

/**
 * Where the original game is.
 *
 * The program is one file: what it needs of its own is inside it, everything
 * else comes from the .pf files of the original game (Steam, GOG or the CD).
 */
namespace GameFolder
{
    /** Go to the folder with data.pf: the one of this program, one near it, or
     *  where Steam and GOG put the game. False if it is nowhere to be found. */
    bool enter();

    /** The name as it is on the disk, which for old games is often in capitals. */
    std::string real(const std::string& fileName);

    /** The music of the game, by the number it has on the CD. Empty if there is none. */
    std::string music(size_t cdTrack);

    /** What this computer calls its user, for a start. */
    std::string userName();

    /** Tell the player in a window. */
    void say(const std::string& text);
}

#endif
