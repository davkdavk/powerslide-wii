#ifndef WiiParticles_H
#define WiiParticles_H

#include "Ogre.h"
#include <ogc/gu.h>

// Dust and mud thrown up by the driven wheels. PSControllableCar decides when, as on the PC;
// the look of each surface comes from the track's own partgraph.txt.
// All memory is fixed: nothing is allocated while racing.
namespace WiiParticles
{
    // Reads the 16 surfaces of partgraph.txt and the sprites (texture "OriginalParticle").
    void load(const Ogre::DataStreamPtr& partgraph, const Ogre::TexturePtr& sprites);
    void clear();

    // Call for each wheel and physics step while it throws up dust. perSecond as the PC emitter's rate.
    void emit(bool isPlayer, int surface, const Ogre::Vector3& position, const Ogre::Vector3& direction, float perSecond);
    // One physics step, 1/60 s. Not called while the game is paused.
    void step();

    // Draws over the finished scene, seen through the given view matrix.
    void draw(const Mtx view);
}

#endif
