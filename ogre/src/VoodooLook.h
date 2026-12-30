#ifndef VOODOOLOOK_H
#define VOODOOLOOK_H

#include "includes/OgreInclude.h"

/**
 * The picture as a 3dfx Voodoo 2 sent it to the monitor: dithered down to 16 bits,
 * smoothed over four pixels in a row on the way out, brightened by the card's gamma,
 * and optionally drawn with as many pixels as such a card had.
 *
 * It goes over the finished frame, menus and dashboard included, as it did there.
 */
class VoodooLook : public Ogre::RenderTargetListener
{
public:
    enum Mode { Off, On, Lines480, ModesCount };

    static const char* getTitle(int mode);

    VoodooLook();

    void setMode(int mode) { mMode = mode; }

    void postRenderTargetUpdate(const Ogre::RenderTargetEvent& evt);

private:
    int mMode;
    bool mIsBroken;
    unsigned int mProgram;
    unsigned int mPicture;
    int mWidth, mHeight;

    bool prepare(int width, int height);
};

#endif
