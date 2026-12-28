// The Wii's own menu, race display, pause screen and results, drawn with the
// original artwork. Replaces the overlay based UI, which needs OGRE and a mouse.
#ifndef WIIFRONTEND_H
#define WIIFRONTEND_H

#if defined(WII_NATIVE_ASSET_PIPELINE)

#include <memory>
#include <string>
#include <vector>

#include "../GameState.h"
#include "../gamelogic/FinishBoard.h"

class StaticMeshProcesser;
class MultiplayerController;
struct MultiplayerSessionStartInfo;

namespace WiiFrontEnd
{
    enum Action
    {
        Nothing, Restart, BackToMenu,
        LeaveRace,  // championship: this race is lost, the next one follows
        GiveUp,     // championship: over
        QuitGame
    };

    // Shows the menus until a race is chosen, and puts the choices in gameState.
    // Returns ModeRaceSingle, ModeRaceTimetrial or ModeRaceChampionship.
    GameMode menu(GameState& gameState);
    void loading(GameState& gameState, float done);

    // Stops with an explanation if the files for this race are not on the card.
    void checkFiles(const GameState& gameState);

    void raceStarting(const GameState& gameState);
    bool raceMenuOpen();// the race goes on behind it, which only happens in a network game
    // Once per frame, after the race itself is drawn.
    void raceFrame(GameState& gameState, int position, int cars, const StaticMeshProcesser& track);
    // A line of text over the race for a few seconds.
    void message(const std::string& text);
    void raceEnded();

    // A race over the network. The screens before and after it are in WiiOnline.inl.
    struct OnlineResult
    {
        std::string name, driver;// no name: a computer's car
        float total, best;
        bool me;
    };
    void onlineFinish(float time);// this player's, others may still be driving
    void onlineRaceOver(int position, int cars);
    void onlineLost();// the server or its race is gone
#if defined(POWERSLIDE_ONLINE)
    std::shared_ptr<MultiplayerController> onlineController();
    const MultiplayerSessionStartInfo& onlineRace();
    // Back to the room, with a table if there are results. True when the next race starts.
    void leaveOnline();
    bool onlineRoom(GameState& gameState, const std::vector<OnlineResult>& results);
#endif

    // What the player chose in the pause screen, or after the finish.
    Action takeAction();

    // These return true if the player wants to race on, false for the menu.
    bool results(const GameState& gameState, const finishBoardVec& board, bool championship);
    bool standings(GameState& gameState, const finishBoardVec& board);
    bool trialRecords(GameState& gameState, float bestLap);
    // The end of a championship, or a trophy.
    bool awards(bool won, const std::vector<std::string>& lines, bool offerRetry);

    // Level, trophies and the championship under way are kept in wii_progress.txt.
    // player.str belongs to the PC game and is only read.
    void saveProgress(GameState& gameState);
    void keepChampionship(GameState& gameState, bool running);
}

#endif

#endif
