#ifndef SERVERFINDER_H
#define SERVERFINDER_H

#include <string>

/**
 * The address of the server, so that nobody has to type one.
 */
namespace ServerFinder
{
    /** Ask everybody on the home network. Empty if no server answers in time. */
    std::string findOnLAN(unsigned short port, int milliseconds);

    /** Does a server answer there? A number or a name. */
    bool isThere(const std::string& address, unsigned short port, int milliseconds);

    /** The one that was used last, kept in online_server.txt. */
    std::string getSaved();
    void save(const std::string& address);

    /** The one to put into the box: the last one if it is up, one at home, the last one after all. */
    std::string find(unsigned short port);
}

#endif
