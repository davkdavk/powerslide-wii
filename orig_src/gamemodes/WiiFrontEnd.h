// The Wii's own menu, race display, pause screen and results, drawn with the
// original artwork. Replaces the overlay based UI, which needs OGRE and a mouse.
#ifndef WIIFRONTEND_H
#define WIIFRONTEND_H

#if defined(WII_NATIVE_ASSET_PIPELINE)

#include <string>
#include <vector>

#include "../GameState.h"
#include "../gamelogic/FinishBoard.h"

class StaticMeshProcesser;

namespace WiiFrontEnd
{
    enum Action { Nothing, Restart, BackToMenu };

    // Shows the menu until a race is chosen, and puts the choices in gameState.
    void menu(GameState& gameState);
    void loading(const GameState& gameState, float done);

    // Stops with an explanation if the files for this race are not on the card.
    void checkFiles(const GameState& gameState);

    void raceStarting(const GameState& gameState);
    // Once per frame, after the race itself is drawn.
    void raceFrame(GameState& gameState, int position, int cars, const StaticMeshProcesser& track);
    // A line of text over the race for a few seconds.
    void message(const std::string& text);
    void raceEnded();

    // What the player chose in the pause screen, or after the finish.
    Action takeAction();
    Action results(const GameState& gameState, const finishBoardVec& board);
}

#endif

#endif
