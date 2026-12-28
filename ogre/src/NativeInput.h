#ifndef NATIVEINPUT_H
#define NATIVEINPUT_H

#include "includes/OISInclude.h"

#include <cstddef>

/**
 * Keyboard and mouse straight from the window (X11 or Win32).
 *
 * Only the interfaces of OIS are used, its own drivers are not. They grab the
 * pointer and count how far it moved, so on some desktops the game's cursor and
 * the real one part company and nothing in the menus can be hovered or clicked.
 * Here the pointer is always where the desktop says it is.
 */
namespace NativeInput
{
    void open(size_t window, OIS::Keyboard*& keyboard, OIS::Mouse*& mouse);
    void close();

    /** Lines of the desktop, 0 if that is not known. */
    int desktopHeight();
}

#endif
