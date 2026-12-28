
#include "GameModeSwitcher.h"

#include <cassert>

#include <memory>

#include "../gamemodes/MenuMode.h"
#include "../gamemodes/MenuMultiMode.h"
#include "../gamemodes/SinglePlayerMode.h"
#include "../gamemodes/MultiPlayerMode.h"

#include "../customs/CustomTrayManager.h"

#include "../multiplayer/MultiplayerController.h"

#include "../InputHandler.h"

#include "../gamemodes/WiiFrontEnd.h"
#include "../WiiDebugLog.h"
#include <malloc.h>
#if defined(LEAKCHECK)
void leakReport();
#endif

GameModeSwitcher::GameModeSwitcher(const ModeContext& modeContext)
    : mContext(modeContext),
    mGameMode(ModeMenu), mIsSwitchMode(false),
    mIsInitialLoadPassed(false),
    mIsLoadPassed(true),
    mUIBackground(mContext, modeContext.getGameState().getPFLoaderGameshell(), "data/gameshell", "em.bmp"),
    mIsRecreate(false)
{
#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(0, 224, 255, 255);
#endif

    mContext.setGameModeSwitcher(this);

#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(0, 192, 255, 255);
#endif

    mMenuMode = std::make_shared<MenuMode>(mContext, ModeMenu, State_Options_Name);

#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(0, 160, 255, 255);
#endif

#if defined(WII) || defined(__wii__)
    // Wii bring-up: skip full menu bootstrap and go straight to race init path.
#else
    mUIBackground.show();

#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(0, 128, 255, 255);
#endif

    mUILoader = std::make_shared<UIBackgroundLoaderProgressTracks>(mContext, modeContext.getGameState().getPFLoaderData(), "data/misc/loading", "background.tga", 381.0f, 399.0f, 85.0f, 555.0f);

#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(0, 96, 255, 255);
#endif

    mUILoaderChampionship = std::make_shared<UIBackgroundLoaderProgressTracksChampionship>(mContext, modeContext.getGameState().getPFLoaderData(), "data/misc/loading", "background.tga", 381.0f, 399.0f, 85.0f, 555.0f);

#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(0, 64, 255, 255);
#endif

    mUIUnloader = std::make_shared<UIBackgroundLoaderProgress>(mContext, modeContext.getGameState().getPFLoaderData(), "data/misc/loading/interface", "background.tga", 414.0f, 430.0f, 65.0f, 570.0f);

#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(0, 32, 255, 255);
#endif

    mMenuMode->initData(this);

#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(0, 16, 255, 255);
#endif

    mUIBackground.hide();

#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(32, 0, 255, 255);
#endif

    mMenuMode->initCamera();

#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(64, 0, 255, 255);
#endif
#endif

    mIsInitialLoadPassed = true;

#if defined(WII) || defined(__wii__)
    mMenuMode.reset();
    startWiiRace(WiiFrontEnd::menu(mContext.getGameState()));
#endif
}

#if defined(WII_NATIVE_ASSET_PIPELINE)
void GameModeSwitcher::startWiiRace(GameMode mode)
{
    GameState& gameState = mContext.getGameState();
    mGameMode = mode;
    mGameModeNext = mode;
    mIsSwitchMode = false;
    if(mode == ModeRaceChampionship)
    {
        const std::vector<std::string> availTracks = gameState.getSTRPowerslide().getArrayValue("", "available tracks");
        gameState.setRaceParameters(availTracks[gameState.getChampionship().getCurrentTrack()], gameState.getAIStrength());
        gameState.setAICountInRace(gameState.getAICount());
        WiiFrontEnd::checkFiles(gameState);
    }
    gameState.clearMultiplayerCarsHuman();
    gameState.setMultiplayerCountAI(0);
#if defined(POWERSLIDE_ONLINE)
    if(mode == ModeRaceMulti)
    {
        const CommonIncludes::shared_ptr<MultiPlayerMode> race = std::make_shared<MultiPlayerMode>(mContext, WiiFrontEnd::onlineController());
        mPlayerMode = race;
        race->initData(this);
        race->initCamera();
        race->prepareDataForSession(WiiFrontEnd::onlineRace());
        WiiFrontEnd::raceStarting(gameState);
        return;
    }
#endif
    mPlayerMode = std::make_shared<SinglePlayerMode>(mContext);
    mPlayerMode->initData(this);
    mPlayerMode->initCamera();
    WiiDebugLog("[HEAP] race loaded: %u KB in use\n", static_cast<unsigned int>(mallinfo().uordblks / 1024));
}

void GameModeSwitcher::wiiFrameEnded()
{
    const WiiFrontEnd::Action action = WiiFrontEnd::takeAction();
    if(action == WiiFrontEnd::Nothing)
        return;

    GameState& gameState = mContext.getGameState();
    const GameMode mode = mGameMode;
#if defined(POWERSLIDE_ONLINE)
    if(mode == ModeRaceMulti)
    {
        const MultiPlayerMode* const race = static_cast<MultiPlayerMode*>(mPlayerMode.get());
        std::vector<WiiFrontEnd::OnlineResult> results;
        if(race->isSelfFinished() || gameState.getRaceFinished())
            results = race->getResults();
        // The others see this car go as soon as the session is closed.
        WiiFrontEnd::onlineController()->setEvents(NULL);
        WiiFrontEnd::onlineController()->clearSession();
        clear();
        if(action == WiiFrontEnd::QuitGame)
            exit(0);
        if(action != WiiFrontEnd::BackToMenu && WiiFrontEnd::onlineRoom(gameState, results))
            startWiiRace(ModeRaceMulti);
        else
        {
            WiiFrontEnd::leaveOnline();
            startWiiRace(WiiFrontEnd::menu(gameState));
        }
        return;
    }
#endif
    const float bestLap = gameState.getPlayerCar().getLapUtils().getBestLapTime();
    // Leaving a championship race early counts as coming last, as on the PC.
    const bool finished = gameState.getRaceFinished() || (mode == ModeRaceChampionship && action == WiiFrontEnd::LeaveRace);
    if(finished)
    {
        mContext.setLapController(mPlayerMode->getLapController());
        mContext.setFinishBoard(FinishBoard::prepareFinishBoard(mContext));
    }
    clear();
    WiiDebugLog("[HEAP] race cleared: %u KB in use\n", static_cast<unsigned int>(mallinfo().uordblks / 1024));
#if defined(LEAKCHECK)
    leakReport();
#endif

    if(mode == ModeRaceTimetrial)
        gameState.updateHiscores(gameState.getPlayerCar().getCharacterName(), gameState.getPlayerName(), bestLap);
    if(mode == ModeRaceSingle)
        wiiHotLap(bestLap);
    if(action == WiiFrontEnd::QuitGame)
        exit(0);

    bool raceOn = action == WiiFrontEnd::Restart;
    if(mode == ModeRaceTimetrial && !raceOn)
        raceOn = WiiFrontEnd::trialRecords(gameState, bestLap);
    else if(mode == ModeRaceChampionship && finished)
        raceOn = wiiChampionshipRaceOver(bestLap);
    else if(mode == ModeRaceChampionship && !raceOn)
        WiiFrontEnd::keepChampionship(gameState, false);//given up
    else if(finished)
        raceOn = WiiFrontEnd::results(gameState, mContext.getFinishBoard(), false);

    startWiiRace(raceOn ? mode : WiiFrontEnd::menu(gameState));
}

// A lap under Ratbag's own time earns a trophy once per track.
void GameModeSwitcher::wiiHotLap(float bestLap)
{
    size_t trackIndex;
    if(!Championship::checkEmergentGunBeaten(mContext, bestLap, trackIndex))
        return;
    mContext.getGameState().getPlayerData().fruit[trackIndex + Championship::mBeatEmergentGunFruitOffset] = true;
    WiiFrontEnd::saveProgress(mContext.getGameState());
    WiiFrontEnd::awards(true, std::vector<std::string>(1, Championship::getAwardString(10, mContext, 0, trackIndex)), false);
}

// The same steps as for the PC in frameEnded() and UIMainMenu::switchState().
bool GameModeSwitcher::wiiChampionshipRaceOver(float bestLap)
{
    GameState& gameState = mContext.getGameState();
    Championship& championship = gameState.getChampionship();
    championship.trackFinished(mContext, bestLap);

    std::vector<std::string> lines;
    if(championship.isFinished() && championship.isFruitsAvailable())
    {
        const std::vector<size_t> fruits = championship.getAvailableFruits();
        STRPlayerSettings::PlayerData& playerData = gameState.getPlayerData();
        const bool unlocked = fruits[0] < Championship::mEveryWinnerFruitOffset;
        if(unlocked)
            playerData.level = static_cast<AIStrength>(Ogre::Math::Clamp(playerData.level + 1, 0, 3));
        for(size_t q = 0; q < fruits.size(); ++q)
        {
            const size_t fruit = fruits[q];
            playerData.fruit[fruit] = true;
            // Awards 0-7 have a line each; the others share one per kind and name the car or track.
            if(fruit < Championship::mExpertCarFruitOffset)
                lines.push_back(Championship::getAwardString(fruit, mContext, 0));
            else if(fruit < Championship::mInsaneCarFruitOffset)
                lines.push_back(Championship::getAwardString(8, mContext, fruit - Championship::mExpertCarFruitOffset));
            else if(fruit < Championship::mBeatEmergentGunFruitOffset)
                lines.push_back(Championship::getAwardString(9, mContext, fruit - Championship::mInsaneCarFruitOffset));
            else if(fruit < static_cast<size_t>(Championship::mBrusselFruitOffset))
                lines.push_back(Championship::getAwardString(10, mContext, 0, fruit - Championship::mBeatEmergentGunFruitOffset));
            else
                lines.push_back(Championship::getAwardString(11, mContext, 0));
            if(q == 0 && unlocked)
                lines.push_back(Championship::getUnlockedString(fruit));
        }
    }
    // Saved before any screen, in case the console is switched off there.
    WiiFrontEnd::keepChampionship(gameState, !championship.isFinished());
    WiiDebugLog("[CHAMP] race %u done, finished=%d level=%d awards=%u\n", static_cast<unsigned int>(championship.getCurrentTrack()),
        championship.isFinished() ? 1 : 0, static_cast<int>(gameState.getPlayerData().level), static_cast<unsigned int>(lines.size()));

    WiiFrontEnd::results(gameState, mContext.getFinishBoard(), true);
    const finishBoardVec leaderboard = championship.getLeaderboard();
    const bool raceOn = WiiFrontEnd::standings(gameState, leaderboard);
    if(!championship.isFinished())
        return raceOn;

    const bool won = leaderboard[0].mIsPlayer;
    if(!WiiFrontEnd::awards(won, lines, !won))
        return false;
    championship.init();
    WiiFrontEnd::keepChampionship(gameState, true);
    return true;
}
#endif

GameModeSwitcher::~GameModeSwitcher()
{
    clear();
}

void GameModeSwitcher::frameStarted(const Ogre::FrameEvent &evt)
{
    if(mMenuMode.get())
        mMenuMode->frameStarted(evt);

    if(mMenuMultiMode.get())
        mMenuMultiMode->frameStarted(evt);

    if(mPlayerMode.get())
        mPlayerMode->frameStarted(evt);
}

void GameModeSwitcher::frameRenderingQueued(const Ogre::FrameEvent &evt)
{
    if(mMenuMode.get())
        mMenuMode->frameRenderingQueued(evt);

    if(mMenuMultiMode.get())
        mMenuMultiMode->frameRenderingQueued(evt);

    if(mPlayerMode.get())
        mPlayerMode->frameRenderingQueued(evt);
}

/**
 * Main switchng logic goes here
 */
void GameModeSwitcher::frameEnded()
{
#if defined(WII_NATIVE_ASSET_PIPELINE)
    wiiFrameEnded();
    return;
#endif

    bool modeRace = mGameMode == ModeRaceSingle || mGameMode == ModeRaceChampionship || mGameMode == ModeRaceTimetrial ||mGameMode == ModeRaceMulti;
    bool modeRaceNext = mGameModeNext == ModeRaceSingle || mGameModeNext == ModeRaceChampionship || mGameModeNext == ModeRaceTimetrial || mGameModeNext == ModeRaceMulti;


    if(mIsRecreate)
    {
        ++mRecreateFramesCount;
        if(mRecreateFramesCount > 1)//mRecreateFramesCount - to make sure OverlayManager changed
        {
            mIsInitialLoadPassed = false;//to disable unloader progress
            clear();
            mGameMode = ModeMenu;
            mMenuMode = std::make_shared<MenuMode>(mContext, ModeMenu, State_SingleMulti);
            mMenuMode->initData(this);
            mMenuMode->initCamera();
            mIsInitialLoadPassed = true;
            mIsRecreate = false;
            return;
        }
    }

    //exit on time
    const unsigned long afterFinishTimeThreshold = 10000; // ms
    bool raceOverAndReadyToQuit =   modeRace                                &&
                                    mContext.mGameState.getRaceFinished()   &&
                                    mContext.mGameState.getAfterFinishTimerTime() > afterFinishTimeThreshold;

#if defined(WII) || defined(__wii__)
    // Wii bring-up: prevent race-over switch when player physics is null
    // (race "finishes" immediately without physics, causing infinite loop)
    raceOverAndReadyToQuit = false;
#endif

    if(mIsSwitchMode || raceOverAndReadyToQuit)
    {
        Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[GameModeSwitcher::frameEnded]: game mode switching started [" + Conversions::DMToString(mGameMode) + "-" + Conversions::DMToString(mGameModeNext) + "]");

        mContext.getGameState().setSpeedCheatUsed(false);

        MultiplayerSessionStartInfo multiplayerSessionStartInfo;
        CommonIncludes::shared_ptr<MultiplayerController> controller;

        //store multiplayer controller (switch from multiplayer race to main menu multi)
        if(mGameMode == ModeRaceMulti && mGameModeNext == ModeMenuMulti || raceOverAndReadyToQuit)
        {
            if(mPlayerMode.get() && mGameMode == ModeRaceMulti)
            {
                MultiPlayerMode * mode = static_cast<MultiPlayerMode *>(mPlayerMode.get());
                controller = mode->getMultiplayerController();
                multiplayerSessionStartInfo = mode->getMultiplayerSessionStartInfo();
                assert(controller.get());
                controller->setEvents(NULL);
                controller->clearSession();
            }
        }

        //store multiplayer controller (switch from main menu multi to multiplayer race)
        if(mGameMode == ModeMenuMulti && mGameModeNext == ModeRaceMulti)
        {
            if(mMenuMultiMode.get())
            {
                controller = mMenuMultiMode->getMultiplayerController();
                assert(controller.get());
                controller->setEvents(NULL);
                multiplayerSessionStartInfo = mMenuMultiMode->getMultiplayerSessionStartInfo();
            }
        }

        //extract lap data after race
        if(mGameMode == ModeRaceSingle && mGameModeNext == ModeMenu || raceOverAndReadyToQuit && mGameMode == ModeRaceSingle)
        {
            mContext.setLapController(mPlayerMode->getLapController());
            mContext.setFinishBoard(FinishBoard::prepareFinishBoard(mContext));

            //check emergent gun
            {
                Ogre::Real bestLap = mContext.getGameState().getPlayerCar().getLapUtils().getBestLapTime();
                size_t trackIndex;
                if(Championship::checkEmergentGunBeaten(mContext, bestLap, trackIndex))
                {
                    STRPlayerSettings::PlayerData& playerData = mContext.getGameState().getPlayerData();
                    playerData.fruit[trackIndex + Championship::mBeatEmergentGunFruitOffset] = true;
                    mContext.getGameState().savePlayerData();
                }
            }
        }
        //extract lap data after championship race, save progress
        if(mGameMode == ModeRaceChampionship && mGameModeNext == ModeMenuChampionship || raceOverAndReadyToQuit && mGameMode == ModeRaceChampionship)
        {
            mContext.setLapController(mPlayerMode->getLapController());
            mContext.setFinishBoard(FinishBoard::prepareFinishBoard(mContext));

            Ogre::Real bestLap = mContext.getGameState().getPlayerCar().getLapUtils().getBestLapTime();

            mContext.getGameState().getChampionship().trackFinished(mContext, bestLap);

            if(mContext.getGameState().getChampionship().isFinished())
            {
                if(mContext.getGameState().getChampionship().isFruitsAvailable())
                {
                    std::vector<size_t> fruitsIndexes = mContext.getGameState().getChampionship().getAvailableFruits();

                    STRPlayerSettings::PlayerData& playerData = mContext.getGameState().getPlayerData();

                    if(fruitsIndexes[0] < Championship::mEveryWinnerFruitOffset)//unlock happened
                    {
                        playerData.level = static_cast<AIStrength>(Ogre::Math::Clamp(playerData.level + 1, 0, 3));
                    }

                    for(size_t q = 0; q < fruitsIndexes.size(); ++q)
                    {
                        playerData.fruit[fruitsIndexes[q]] = true;
                    }

                    mContext.getGameState().savePlayerData();
                }
            }
        }
        //update hiscores after time trial
        if(mGameMode == ModeRaceTimetrial && mGameModeNext == ModeMenuTimetrial)
        {
            mContext.getGameState().setGhostVisibility(true);// reset ghost setting

            mContext.getGameState().updateHiscores(
                mContext.getGameState().getPlayerCar().getCharacterName(),
                mContext.getGameState().getPlayerName(),
                mContext.getGameState().getPlayerCar().getLapUtils().getBestLapTime());
        }
        if(mGameMode == ModeRaceMulti && mGameModeNext == ModeMenuMulti || raceOverAndReadyToQuit && mGameMode == ModeRaceMulti)
        {
            mContext.setLapController(mPlayerMode->getLapController());
        }

        //in case of switch from menu championship to menu keep mMenuMode
        if(
            mGameMode == ModeMenuChampionship && mGameModeNext == ModeMenu
            )
        {
        }
        else
        {
            //clear all modes
            clear();
        }

        //race -> main menu (single | multi)
        if(modeRace && mIsSwitchMode || raceOverAndReadyToQuit)
        {
            mIsSwitchMode = false;

            //race -> single main menu
            if(mGameMode == ModeRaceSingle)
            {
                mGameMode = ModeMenu;

                //mContext.mTrayMgr->showCursor();

                mMenuMode = std::make_shared<MenuMode>(mContext, ModeMenu, State_Podium);
                mIsLoadPassed = false;
                if(mUIUnloader)
                    mUIUnloader->show();
                mMenuMode->initData(this);
                if(mUIUnloader)
                    mUIUnloader->hide();
                mIsLoadPassed = true;
                mMenuMode->initCamera();
            }

            //championship -> single main menu (championship)
            if(mGameMode == ModeRaceChampionship)
            {
                mGameMode = ModeMenuChampionship;

                SinglePlayerMenuStates state = State_Podium;
                if(mContext.getGameState().getChampionship().isFinished())
                {
                    if(mContext.getGameState().getChampionship().isFruitsAvailable())
                    {
                        state = State_FinishChampionship;
                    }
                    else
                    {
                        mGameMode = ModeMenu;
                        state = State_SingleMulti;
                    }
                }

                mMenuMode = std::make_shared<MenuMode>(mContext, mGameMode, state);
                mIsLoadPassed = false;
                if(mUIUnloader)
                    mUIUnloader->show();
                mMenuMode->initData(this);
                if(mUIUnloader)
                    mUIUnloader->hide();
                mIsLoadPassed = true;
                mMenuMode->initCamera();
            }

            //timetrial race -> single main menu
            if(mGameMode == ModeRaceTimetrial)
            {
                mGameMode = ModeMenu;

                mMenuMode = std::make_shared<MenuMode>(mContext, ModeMenuTimetrial, State_Track);
                mIsLoadPassed = false;
                if(mUIUnloader)
                    mUIUnloader->show();
                mMenuMode->initData(this);
                if(mUIUnloader)
                    mUIUnloader->hide();
                mIsLoadPassed = true;
                mMenuMode->initCamera();
            }

            //race -> multi main menu
            if(mGameMode == ModeRaceMulti)
            {
                mGameMode = ModeMenuMulti;

                //mContext.mTrayMgr->showCursor();

                mMenuMultiMode = std::make_shared<MenuMultiMode>(mContext, controller, multiplayerSessionStartInfo);
                mIsLoadPassed = false;
                if(mUIUnloader)
                    mUIUnloader->show();
                mMenuMultiMode->initData(this);
                if(mUIUnloader)
                    mUIUnloader->hide();
                mIsLoadPassed = true;
                mMenuMultiMode->initCamera();
            }
        }

        //main menu single -> race single
        if(mGameMode == ModeMenu && mIsSwitchMode && mGameModeNext == ModeRaceSingle)
        {
            mIsSwitchMode = false;

            mGameMode = mGameModeNext;

            //mContext.mTrayMgr->hideCursor();

            mPlayerMode = std::make_shared<SinglePlayerMode>(mContext);
            mIsLoadPassed = false;
            if(mUILoader)
                mUILoader->show(mContext, true);
            mPlayerMode->initData(this);
            if(mUILoader)
                mUILoader->hide();
            mIsLoadPassed = true;
            mPlayerMode->initCamera();
        }

        //main menu single (championship) -> race championship
        if((mGameMode == ModeMenu || mGameMode == ModeMenuChampionship) && mIsSwitchMode && mGameModeNext == ModeRaceChampionship)
        {
            mIsSwitchMode = false;

            mGameMode = mGameModeNext;

            size_t championshipTrack = mContext.getGameState().getChampionship().getCurrentTrack();

            const STRPowerslide& strPowerslide = mContext.getGameState().getSTRPowerslide();
            std::vector<std::string> availTracks = strPowerslide.getArrayValue("", "available tracks");
            mContext.getGameState().setRaceParameters(availTracks[championshipTrack], mContext.getGameState().getAIStrength());

            mPlayerMode = std::make_shared<SinglePlayerMode>(mContext);
            mIsLoadPassed = false;
            if(mUILoaderChampionship)
                mUILoaderChampionship->show(championshipTrack, mContext, true);
            mPlayerMode->initData(this);
            if(mUILoaderChampionship)
                mUILoaderChampionship->hide();
            mIsLoadPassed = true;
            mPlayerMode->initCamera();
        }

        //main menu single (timetrial) -> race timetrial
        if(mGameMode == ModeMenu && mIsSwitchMode && mGameModeNext == ModeRaceTimetrial)
        {
            mIsSwitchMode = false;

            mGameMode = mGameModeNext;

            //mContext.mTrayMgr->hideCursor();

            mPlayerMode = std::make_shared<SinglePlayerMode>(mContext);
            mIsLoadPassed = false;
            if(mUILoader)
                mUILoader->show(mContext, false);
            mPlayerMode->initData(this);
            if(mUILoader)
                mUILoader->hide();
            mIsLoadPassed = true;
            mPlayerMode->initCamera();
        }

        //main menu championship -> main menu single
        if(mGameMode == ModeMenuChampionship && mIsSwitchMode && mGameModeNext == ModeMenu)
        {
            mIsSwitchMode = false;

            mGameMode = mGameModeNext;

            mIsLoadPassed = false;
            mIsLoadPassed = true;
        }

        //main menu multi -> race multi
        if(mGameMode == ModeMenuMulti && mIsSwitchMode && mGameModeNext == ModeRaceMulti)
        {
            mIsSwitchMode = false;

            mGameMode = mGameModeNext;

            //mContext.mTrayMgr->hideCursor();

            mPlayerMode = std::make_shared<MultiPlayerMode>(mContext, controller);
            mIsLoadPassed = false;
            if(mUILoader)
                mUILoader->show(mContext, true);
            mPlayerMode->initData(this);
            if(mUILoader)
                mUILoader->hide();
            mIsLoadPassed = true;
            mPlayerMode->initCamera();
            static_cast<MultiPlayerMode *>(mPlayerMode.get())->prepareDataForSession(multiplayerSessionStartInfo);
        }

        //main menu multi -> main menu single
        if(mGameMode == ModeMenuMulti && mIsSwitchMode && mGameModeNext == ModeMenu)
        {
            mIsSwitchMode = false;

            mGameMode = mGameModeNext;

            //mContext.mTrayMgr->hideCursor();

            mContext.getGameState().setRaceParameters("desert track", mContext.getGameState().getAIStrength());
            mContext.getGameState().setAICountInRace(mContext.getGameState().getAICount());

            mIsInitialLoadPassed = false;//to disable unloader progress
            mMenuMode = std::make_shared<MenuMode>(mContext, ModeMenu, State_SingleMulti);
            mMenuMode->initData(this);
            mMenuMode->initCamera();
            mIsInitialLoadPassed = true;
        }

        //main menu single -> multi main menu
        if(mGameMode == ModeMenu && mIsSwitchMode && mGameModeNext == ModeMenuMulti)
        {
            mIsSwitchMode = false;

            mGameMode = mGameModeNext;

            mIsInitialLoadPassed = false;//to disable unloader progress
            mMenuMultiMode = std::make_shared<MenuMultiMode>(mContext);
            mMenuMultiMode->initData(this);
            mMenuMultiMode->initCamera();

            //unable to enter to lobby
            //recreate main menu single
            if(!mMenuMultiMode->getIsLobbyEntered())
            {
                clear();
                mGameMode = ModeMenu;
                mMenuMode = std::make_shared<MenuMode>(mContext, ModeMenu, State_Multi);
                mMenuMode->initData(this);
                mMenuMode->initCamera();
            }
            mIsInitialLoadPassed = true;
        }
    }
}

void GameModeSwitcher::switchMode(GameMode nextMode)
{
    mGameModeNext = nextMode;
    mIsSwitchMode = true;
}

void GameModeSwitcher::recreateMenu()
{
    mIsRecreate = true;
    mRecreateFramesCount = 0;
}

void GameModeSwitcher::restartRace()
{
    if(mPlayerMode.get())
        mPlayerMode->restart();
}

void GameModeSwitcher::createBurnByPlayer()
{
    if(mPlayerMode.get())
        mPlayerMode->createBurnByPlayer();
}

void GameModeSwitcher::createBombByPlayer()
{
    if(mPlayerMode.get())
        mPlayerMode->createBombByPlayer();
}

void GameModeSwitcher::nitroByPlayer()
{
    if(mPlayerMode.get())
        mPlayerMode->nitroByPlayer();
}

void GameModeSwitcher::cheatByPlayer(bool isEnabled, InputKeyMapping cheat)
{
    if(mPlayerMode.get())
        mPlayerMode->cheatByPlayer(isEnabled, cheat);
}

void GameModeSwitcher::tabPressed()
{
    if(mGameMode == ModeRaceMulti)
    {
        static_cast<MultiPlayerMode *>(mPlayerMode.get())->tabPressed();
    }
}

void GameModeSwitcher::keyUp(MyGUI::KeyCode _key, wchar_t _char )
{
    if(mMenuMode.get())
        mMenuMode->keyUp(_key, _char);

    if(mMenuMultiMode.get())
        mMenuMultiMode->keyUp(_key, _char);

    if(mGameMode == ModeRaceMulti)
    {
        static_cast<MultiPlayerMode *>(mPlayerMode.get())->keyUp(_key, _char);
    }
}

void GameModeSwitcher::mousePressed(const Ogre::Vector2& pos)
{
    if(mMenuMode.get())
        mMenuMode->mousePressed(pos);

    if(mMenuMultiMode.get())
        mMenuMultiMode->mousePressed(pos);

    if(mPlayerMode.get())
        mPlayerMode->mousePressed(pos);
}

void GameModeSwitcher::mouseReleased(const Ogre::Vector2& pos, OIS::MouseButtonID id)
{
    if(mMenuMode.get())
        mMenuMode->mouseReleased(pos, id);

    if(mMenuMultiMode.get())
        mMenuMultiMode->mouseReleased(pos, id);

    if(mPlayerMode.get())
        mPlayerMode->mouseReleased(pos);
}

void GameModeSwitcher::mouseMoved(const Ogre::Vector2& pos)
{
    if(mMenuMode.get())
        mMenuMode->mouseMoved(pos);

    if(mMenuMultiMode.get())
        mMenuMultiMode->mouseMoved(pos);

    if(mPlayerMode.get())
        mPlayerMode->mouseMoved(pos);
}

#if defined(__ANDROID__)
void GameModeSwitcher::reloadTextures()
{
    mUILoader->reloadTextures(mContext.getGameState().getPFLoaderData(), "data/misc/loading", "background.tga");
    mUILoaderChampionship->reloadTextures(mContext.getGameState().getPFLoaderData(), "data/misc/loading", "background.tga");
    mUIUnloader->reloadTextures(mContext.getGameState().getPFLoaderData(), "data/misc/loading/interface", "background.tga");

    if(mMenuMode.get())
        mMenuMode->reloadTextures();

    if(mMenuMultiMode.get())
        mMenuMultiMode->reloadTextures();

    if(mPlayerMode.get())
        mPlayerMode->reloadTextures();
}
#endif

SinglePlayerMenuStates GameModeSwitcher::getSubmenuState() const
{
    SinglePlayerMenuStates state(State_SingleMulti);

    if(mMenuMode.get())
        state = mMenuMode->getSubmenuState();

    return state;
}

bool GameModeSwitcher::isExitSubmenu()const
{
    bool ret = true;

    if(mMenuMode.get())
        ret = mMenuMode->isExitSubmenu();

    if(mMenuMultiMode.get())
        ret = mMenuMultiMode->isExitSubmenu();

    return ret;
}

void GameModeSwitcher::setSubmenu(const std::string& title)
{
    if(mMenuMode.get())
        mMenuMode->setSubmenu(title);

    if(mMenuMultiMode.get())
        mMenuMultiMode->setSubmenu(title);
}

void GameModeSwitcher::setTopmostSubmenu()
{
    if(mMenuMode.get())
        mMenuMode->setTopmostSubmenu();

    if(mMenuMultiMode.get())
        mMenuMultiMode->setTopmostSubmenu();
}

void GameModeSwitcher::setDefaultBackground(bool isSwitchState)
{
    if(mMenuMode.get())
        mMenuMode->setDefaultBackground(isSwitchState);

    if(mMenuMultiMode.get())
        mMenuMultiMode->setDefaultBackground(isSwitchState);
}

void GameModeSwitcher::setPodiumSubmenu()
{
    if(mMenuMode.get())
        mMenuMode->setPodiumSubmenu();
}

void GameModeSwitcher::clear()
{
    if(mMenuMode.get())
        mMenuMode->clearData();
    mMenuMode.reset();

    if(mMenuMultiMode.get())
        mMenuMultiMode->clearData();
    mMenuMultiMode.reset();

    if(mPlayerMode.get())
        mPlayerMode->clearData();
    mPlayerMode.reset();
}

void GameModeSwitcher::loadState(float percent, const std::string& info)
{
#if defined(WII) || defined(__wii__)
    WiiFrontEnd::loading(mContext.getGameState(), percent);
    return;
#endif

    //consume input events
    if(mIsInitialLoadPassed)
        mContext.mInputHandler->capture();

    if(mGameMode == ModeRaceSingle || mGameMode == ModeRaceTimetrial || mGameMode == ModeRaceMulti)
    {
        if(mUILoader)
            mUILoader->setPercent(percent, info);
    }

    if(mGameMode == ModeRaceChampionship)
    {
        if(mUILoaderChampionship)
            mUILoaderChampionship->setPercent(percent, info);
    }

    if(mGameMode == ModeMenu || mGameMode == ModeMenuChampionship || mGameMode == ModeMenuTimetrial || mGameMode == ModeMenuMulti)
    {
        if(mIsInitialLoadPassed && mUIUnloader)
            mUIUnloader->setPercent(percent, info);
    }
}
