
#include "MultiPlayerMode.h"

#include "../InputHandler.h"

#include "../customs/CustomTrayManager.h"

#include "../tools/OgreTools.h"

#include "../ui/UIRace.h"
#include "../ui/UIRaceMulti.h"

#include "../physics/PhysicsVehicle.h"

#include "../cheats/Cheats.h"

#if defined(WII_NATIVE_ASSET_PIPELINE)
#include "WiiFrontEnd.h"
#endif

class MultiplayerAILapFinishController : public LapUtils::Events
{
public:

    MultiplayerAILapFinishController(GameState& gameState, MultiPlayerMode * multiPlayerMode, PSAICar& aiCar) : 
      mGameState(gameState),
      mMultiPlayerMode(multiPlayerMode),
      mAICar(aiCar){}

    void onLapFinished()override;

private:

    GameState& mGameState;

    MultiPlayerMode * mMultiPlayerMode;

    PSAICar& mAICar;
};


void MultiplayerAILapFinishController::onLapFinished()
{
    size_t lap = mAICar.getLapUtils().getCurrentLap() - 1;

    //race finished by AI
    if(lap == mGameState.getLapsCount())
    {
        mMultiPlayerMode->onRaceFinishedByAI(mAICar);
    }
}

MultiPlayerMode::MultiPlayerMode(const ModeContext& modeContext, const CommonIncludes::shared_ptr<MultiplayerController>& controller) :
    BaseRaceMode(modeContext),
    mIsSessionStarted(false),
    mIsSelfFinished(false),
    mIsBurn(false),
    mIsBomb(false),
    mIsNitro(false),
    mSelfTotalRaceTime(0.0f)
{

#if !defined(WII_NATIVE_ASSET_PIPELINE)//no overlays or keyboard there
    mUIRaceMulti = std::make_shared<UIRaceMulti>(modeContext, this);
#endif

    assert(controller.get());

    mMultiplayerController = controller;
    if(mMultiplayerController.get())
        mMultiplayerController->setEvents(this);
}

void MultiPlayerMode::initCamera()
{

    BaseRaceMode::initCamera();

    Ogre::int32 aiCamIndex = mLuaManager.ReadScalarInt("Scene.AICamIndex", mModeContext.mPipeline);
    bool isCamToAI = mLuaManager.ReadScalarBool("Scene.IsCamToAI", mModeContext.mPipeline);

    if(isCamToAI)
        mModeContext.mGameState.getMultiplayerCarAI(aiCamIndex).setCameraMan(mCameraMan.get());
}

void MultiPlayerMode::frameStarted(const Ogre::FrameEvent &evt)
{
#if defined(WII_NATIVE_ASSET_PIPELINE)
    // Not within the physics step as below: a player who leaves takes a car out of the lists that it goes through.
    exchangeData();
    BaseRaceMode::frameStarted(evt);
#else
    BaseRaceMode::frameStarted(evt);
    mUIRaceMulti->frameStarted(evt);
#endif
}

void MultiPlayerMode::showMessage(const std::string& text, const Ogre::ColourValue& col)
{
    mUIRace->addMiscPanelText(text, col);
#if defined(WII_NATIVE_ASSET_PIPELINE)
    WiiFrontEnd::message(text);
#endif
}

void MultiPlayerMode::keyUp(MyGUI::KeyCode _key, wchar_t _char)
{
    if(mUIRaceMulti.get())
        mUIRaceMulti->keyUp(_key, _char);
}

void MultiPlayerMode::createBurnByPlayer()
{
    BaseRaceMode::createBurnByPlayer();
    mIsBurn = true;
}

void MultiPlayerMode::createBombByPlayer()
{
    BaseRaceMode::createBombByPlayer();
    mIsBomb = true;
}

void MultiPlayerMode::nitroByPlayer()
{
    BaseRaceMode::nitroByPlayer();
    mIsNitro = true;
}

void MultiPlayerMode::onLapFinished()
{
    size_t lap = mModeContext.mGameState.getPlayerCar().getLapUtils().getCurrentLap() - 1;

    if(lap <= mModeContext.mGameState.getLapsCount())
    {
        Ogre::Real lastLapTime = mModeContext.mGameState.getPlayerCar().getLapUtils().getLastLapTime();
        std::string time = Tools::SecondsToString(lastLapTime);
        std::string lapS = Conversions::DMToString(lap);
        showMessage("Lap finished " + Ogre::String(lapS) + ": [" + Ogre::String(time) + "]", mModeContext.mGameState.getSTRPowerslide().getTrackTimeTrialColor(mModeContext.mGameState.getTrackName()));
    }

    //final self lap finished
    if(lap == mModeContext.mGameState.getLapsCount())
    {

#if !defined(WII_NATIVE_ASSET_PIPELINE)//there the table is for time trials
        //update hiscores
        {
            bool isBestBeaten = mModeContext.getGameState().updateHiscores(
                mModeContext.getGameState().getPlayerCar().getCharacterName(),
                mModeContext.getGameState().getPlayerName(),
                mModeContext.getGameState().getPlayerCar().getLapUtils().getBestLapTime());

            if(isBestBeaten)
            {
                std::string bestTime = Tools::SecondsToString(mModeContext.mGameState.getPlayerCar().getLapUtils().getBestLapTime());
                showMessage("Track record updated: [" + bestTime + "]", Ogre::ColourValue::Red);
            }
        }
#endif


        mSelfTotalRaceTime = mModeContext.mGameState.getPlayerCar().getLapUtils().getTotalTime();

        MultiplayerLobbyData multiplayerLobbyData(lobbyDataRaceTime, 
            mSelfTotalRaceTime, 
            mModeContext.mGameState.getPlayerCar().getLapUtils().getBestLapTime(),
            mModeContext.getGameState().getPlayerCar().getCharacterName());

        bool success = mMultiplayerController->sendLobbyMessage(multiplayerLobbyData, false, 10);

        if(success)
        {
            std::string totalTime = Tools::SecondsToString(mSelfTotalRaceTime);
            showMessage("Final lap finished: [" + Ogre::String(totalTime) + "]", mModeContext.mGameState.getSTRPowerslide().getTrackTimeTrialColor(mModeContext.mGameState.getTrackName()));

            //check all other humans as well
            mIsSelfFinished = true;
#if defined(WII_NATIVE_ASSET_PIPELINE)
            WiiFrontEnd::onlineFinish(mSelfTotalRaceTime);
#endif
            checkRaceFinished();
        }
        else
        {
            showMessage("Error sending finish data!!!", Ogre::ColourValue::Red);
        }
    }
}

void MultiPlayerMode::onRaceFinishedByAI(PSAICar& aiCar)
{
    Ogre::Real aiTotalRaceTime = aiCar.getLapUtils().getTotalTime();

    MultiplayerLobbyData multiplayerLobbyData(lobbyDataRaceTimeAI, aiTotalRaceTime, aiCar.getLapUtils().getBestLapTime(), aiCar.getCharacterName());

    bool success = mMultiplayerController->sendLobbyMessage(multiplayerLobbyData, true, 10);
}

void MultiPlayerMode::customInitScene()
{
    if(!mModeContext.mGameState.isMultiplayerMaster())
    {
        mModeContext.mGameState.setAICountInRace(0);
    }
}

void MultiPlayerMode::customClearScene()
{
    //AI
    for(size_t q = 0; q < mModeContext.mGameState.getMultiplayerCountAI(); ++q)
    {
        mModeContext.mGameState.getMultiplayerCarAI(q).clear();
        mModeContext.mGameState.getMultiplayerCarAI(q).deinitSounds();
    }

    //human
    std::vector<std::string> playerNames = mModeContext.mGameState.getMultiplayerCarHumanNames();
    for(size_t q = 0; q < playerNames.size(); ++q)
    {
        mModeContext.mGameState.getMultiplayerCarHuman(playerNames[q]).clear();
        mModeContext.mGameState.getMultiplayerCarHuman(playerNames[q]).deinitSounds();
    }
}

void MultiPlayerMode::customInitUI()
{
    if(mUIRaceMulti.get())
        mUIRaceMulti->load(mModeContext.mTrayMgr, mModeContext.mGameState);
}

void MultiPlayerMode::customClearUI()
{
}

void MultiPlayerMode::customProcessCollision(int triIndex)
{
}

void MultiPlayerMode::customUnloadResources()
{
    //AI
    for(size_t q = 0; q < mModeContext.mGameState.getMultiplayerCountAI(); ++q)
        mModeContext.mGameState.getMultiplayerCarAI(q).deinitSounds();

    //human
    std::vector<std::string> playerNames = mModeContext.mGameState.getMultiplayerCarHumanNames();
    for(size_t q = 0; q < playerNames.size(); ++q)
    {
        mModeContext.mGameState.getMultiplayerCarHuman(playerNames[q]).deinitSounds();
    }
}

void MultiPlayerMode::customFrameStartedDoProcessFrameBeforePhysics()
{
    if(mIsSessionStarted)
    {
        //AI
        for(size_t q = 0; q < mModeContext.mGameState.getMultiplayerCountAI(); ++q)
        {
            mModeContext.mGameState.getMultiplayerCarAI(q).processFrameBeforePhysics(mStaticMeshProcesser, mModeContext.mGameState.getRaceStarted());

            if(!mModeContext.mGameState.getRaceFinished())
                mModeContext.mGameState.getMultiplayerCarAI(q).getLapUtils().checkCheckPoints(mModeContext.mGameState.getMultiplayerCarAI(q).getModelNode()->getPosition(), false);
        }

        //human
        std::vector<std::string> playerNames = mModeContext.mGameState.getMultiplayerCarHumanNames();
        for(size_t q = 0; q < playerNames.size(); ++q)
        {
            if(!mModeContext.mGameState.getRaceFinished())
                mModeContext.mGameState.getMultiplayerCarHuman(playerNames[q]).getLapUtils().checkCheckPoints(mModeContext.mGameState.getMultiplayerCarHuman(playerNames[q]).getModelNode()->getPosition(), false);

            mModeContext.mGameState.getMultiplayerCarHuman(playerNames[q]).processFrameBeforePhysics(mStaticMeshProcesser, mModeContext.mGameState.getRaceStarted());
        }
    }
}

void MultiPlayerMode::customFrameStartedDoProcessFrameAfterPhysics()
{
#if !defined(WII_NATIVE_ASSET_PIPELINE)
    exchangeData();
#endif
}

void MultiPlayerMode::exchangeData()
{

    if(mMultiplayerController.get())
    {

        if(mIsBurn)
        {
            mIsBurn = false;

            MultiplayerLobbyData multiplayerLobbyData(lobbyDataCheats, 10.0f, 0.0f, "");
            bool success = mMultiplayerController->sendLobbyMessage(multiplayerLobbyData, false, 10);
        }
        if(mIsBomb)
        {
            mIsBomb = false;

            MultiplayerLobbyData multiplayerLobbyData(lobbyDataCheats, 11.0f, 0.0f, "");
            bool success = mMultiplayerController->sendLobbyMessage(multiplayerLobbyData, false, 10);
        }
        if(mIsNitro)
        {
            mIsNitro = false;

            MultiplayerLobbyData multiplayerLobbyData(lobbyDataCheats, 12.0f, 0.0f, "");
            bool success = mMultiplayerController->sendLobbyMessage(multiplayerLobbyData, false, 10);
        }

        mMultiplayerController->receiveData();

#if defined(POWERSLIDE_ONLINE)
        // Whoever has been silent this long is gone, though word of it was lost.
        if(mMultiplayerController->getStartAge() > 15000)
        {
            const std::vector<std::string> names = mModeContext.mGameState.getMultiplayerCarHumanNames();
            for(size_t q = 0; q < names.size(); ++q)
                if(mSinceHeard[names[q]].getMilliseconds() > 25000)
                    onPlayerQuitSession(names[q], false);
        }
        if(!mMultiplayerController->isInRoom() || mMultiplayerController->isSessionFailed())
            WiiFrontEnd::onlineLost();
#endif

        if(mIsSessionStarted)
        {
            Ogre::Vector3 playerPos = mModeContext.mGameState.getPlayerCar().getPhysicsVehicle()->getVehicleSetup().mCarGlobalPos;

            Ogre::Vector3 playerVel = mModeContext.mGameState.getPlayerCar().getLinearImpulse();
            Ogre::Vector3 playerAngVel = mModeContext.mGameState.getPlayerCar().getAngularImpulse();
            Ogre::Quaternion playerRot = mModeContext.mGameState.getPlayerCar().getPhysicsVehicle()->getVehicleSetup().mCarRot;

            MultiplayerSessionData data;
            data.pos = playerPos;
            data.rot = playerRot;
            data.vel = playerVel;
            data.velang = playerAngVel;
            data.isAcc = mModeContext.mGameState.getPlayerCar().getAcceleration();
            data.isBrake = mModeContext.mGameState.getPlayerCar().getBrake();
            data.steering = mModeContext.mGameState.getPlayerCar().getPhysicsVehicle()->getOriginalSteering();
            data.currentLap = mModeContext.mGameState.getPlayerCar().getLapUtils().getCurrentLap();
            data.lapPosition = mModeContext.mGameState.getPlayerCar().getLapUtils().getLapPosition();

            std::vector<MultiplayerSessionData> dataAI;
            for(size_t q = 0; q < mModeContext.mGameState.getAICountInRace(); ++q)
            {
                Ogre::Vector3 aiVel = mModeContext.mGameState.getAICar(q).getLinearImpulse();
                Ogre::Vector3 aiAngVel = mModeContext.mGameState.getAICar(q).getAngularImpulse();
                Ogre::Quaternion aiRot = mModeContext.mGameState.getAICar(q).getPhysicsVehicle()->getVehicleSetup().mCarRot;
                Ogre::Vector3 aiPos = mModeContext.mGameState.getAICar(q).getPhysicsVehicle()->getVehicleSetup().mCarGlobalPos;

                MultiplayerSessionData aiData;
                aiData.pos = aiPos;
                aiData.rot = aiRot;
                aiData.vel = aiVel;
                aiData.velang = aiAngVel;

                aiData.isAcc = mModeContext.mGameState.getAICar(q).getAcceleration();
                aiData.isBrake = mModeContext.mGameState.getAICar(q).getBrake();
                aiData.steering = mModeContext.mGameState.getAICar(q).getPhysicsVehicle()->getOriginalSteering();

                aiData.currentLap = mModeContext.mGameState.getAICar(q).getLapUtils().getCurrentLap();
                aiData.lapPosition = mModeContext.mGameState.getAICar(q).getLapUtils().getLapPosition();

                dataAI.push_back(aiData);
            }

            mMultiplayerController->updateSessionData(data, dataAI);
        }
    }
}

void MultiPlayerMode::customFrameRenderingQueuedDoBegining()
{
    if(mMultiplayerController.get())
    {
        if(!mMultiplayerController->getStartHappen())
        {
            mModeContext.mGameState.resetBeforeStartTimer();
        }
#if defined(POWERSLIDE_ONLINE)
        else if(!mIsCountdown)
        {
            // Whoever was still loading joins the countdown where the others are.
            mIsCountdown = true;
            mModeContext.mGameState.resetBeforeStartTimer(mMultiplayerController->getStartAge());
        }
#endif

        mUIRace->setShowMiscText(true);
        size_t pingSession = mMultiplayerController->getSessionPing();
        size_t ping = mMultiplayerController->getLobbyPing();
        mUIRace->setMiscText(Conversions::DMToString(ping) + "/" + Conversions::DMToString(pingSession), pingToColor(pingSession));
    }
}

void MultiPlayerMode::customFrameRenderingQueuedDoRaceStarted()
{
    //AI
    for(size_t q = 0; q < mModeContext.mGameState.getMultiplayerCountAI(); ++q)
    {
        mModeContext.mGameState.getMultiplayerCarAI(q).raceStarted();
    }

    //human
    std::vector<std::string> playerNames = mModeContext.mGameState.getMultiplayerCarHumanNames();
    for(size_t q = 0; q < playerNames.size(); ++q)
    {
        mModeContext.mGameState.getMultiplayerCarHuman(playerNames[q]).raceStarted();
    }

#if defined(WII_NATIVE_ASSET_PIPELINE)
    for(size_t q = 0; q < mModeContext.mGameState.getRivalCount(); ++q)
        if(PSControllableCar* car = mModeContext.mGameState.getRival(q))
            car->getLapUtils().resetLapTimer();
#endif
}

void MultiPlayerMode::customFrameRenderingQueuedDo2DUI()
{
    size_t currentPlayerLap = mModeContext.mGameState.getPlayerCar().getLapUtils().getCurrentLap();
    Ogre::Real currentPlayerLapPos = mModeContext.mGameState.getPlayerCar().getLapUtils().getLapPosition();

    //AI
    for(size_t q = 0; q < mModeContext.mGameState.getMultiplayerCountAI(); ++q)
    {
        mUIRace->setAIDashBoardSkin(mModeContext.mGameState, mModeContext.mGameState.getAICountInRace() + q, mModeContext.mGameState.getMultiplayerCarAI(q).getCharacterName());
        mUIRace->setDashCarPos(mModeContext.mGameState.getAICountInRace() + q, currentPlayerLap, currentPlayerLapPos, mModeContext.mGameState.getMultiplayerCarAI(q).getCurrentLap(), mModeContext.mGameState.getMultiplayerCarAI(q).getLapUtils().getLapPosition());
    }

    //human
    std::vector<std::string> playerNames = mModeContext.mGameState.getMultiplayerCarHumanNames();
    for(size_t q = 0; q < playerNames.size(); ++q)
    {
        mUIRace->setAIDashBoardSkin(mModeContext.mGameState, mModeContext.mGameState.getAICountInRace() + mModeContext.mGameState.getMultiplayerCountAI() + q, mModeContext.mGameState.getMultiplayerCarHuman(playerNames[q]).getCharacterName());
        mUIRace->setDashCarPos(mModeContext.mGameState.getAICountInRace() + mModeContext.mGameState.getMultiplayerCountAI() + q, currentPlayerLap, currentPlayerLapPos, mModeContext.mGameState.getMultiplayerCarHuman(playerNames[q]).getCurrentLap(), mModeContext.mGameState.getMultiplayerCarHuman(playerNames[q]).getLapUtils().getLapPosition());
    }
}

void MultiPlayerMode::onPlayerEjected(const std::string& player)
{
    showMessage("Player ejected: [" + player + "]", Ogre::ColourValue::Red);
}

void MultiPlayerMode::onPlayerJoined(const std::string& player)
{
    showMessage("Player joined lobby: [" + player + "]", Ogre::ColourValue::Blue);
}

void MultiPlayerMode::onPlayerLeft(const std::string& player)
{
    showMessage("Player left lobby: [" + player + "]", Ogre::ColourValue::Red);
}

void MultiPlayerMode::onNewHost(const std::string& player)
{
    showMessage("New host: [" + player + "]", Ogre::ColourValue::Red);
}

void MultiPlayerMode::onRoomClosed(const std::string& player)
{
    showMessage("Room closed: [" + player + "]", Ogre::ColourValue::Red);
}

void MultiPlayerMode::onLobbyMessage(const std::string& player, const MultiplayerLobbyData& data)
{
    if(data.mDataType == lobbyDataRegular)
    {
        if(!data.mPlayerMessage.empty())
            showMessage(player + ": " + data.mPlayerMessage, Ogre::ColourValue::Green);
    }

    //check other players finished all laps
    if(data.mDataType == lobbyDataRaceTime)
    {
        std::string time = Tools::SecondsToString(data.mRaceTotalTime);
        showMessage("Race finished by [" + player + "]: " + Ogre::String(time), mModeContext.mGameState.getSTRPowerslide().getTrackTimeTrialColor(mModeContext.mGameState.getTrackName()));

#if defined(WII_NATIVE_ASSET_PIPELINE)
        mBestLapByHuman[player] = data.mRaceBestTime;
#else
        //update hiscores
        {
            bool isBestBeaten = mModeContext.getGameState().updateHiscores(
                data.mCharacterName,
                player,
                data.mRaceBestTime);

            if(isBestBeaten)
            {
                std::string bestTime = Tools::SecondsToString(data.mRaceBestTime);
                showMessage("Track record updated: [" + bestTime + "] by " + player, Ogre::ColourValue::Red);
            }
        }
#endif

        mIsRaceFinishedByHuman[player] = true;
        mRaceTimeByHuman[player] = data.mRaceTotalTime;
        checkRaceFinished();
    }

    if(data.mDataType == lobbyDataRaceTimeAI)
    {
        std::string time = Tools::SecondsToString(data.mRaceTotalTime);
        showMessage("Race finished by AI: " + Ogre::String(time), mModeContext.mGameState.getSTRPowerslide().getTrackTimeTrialColor(mModeContext.mGameState.getTrackName()));
        mRaceTimeByAI.push_back(data.mRaceTotalTime);
#if defined(WII_NATIVE_ASSET_PIPELINE)
        WiiFrontEnd::OnlineResult result;
        result.driver = data.mCharacterName;
        result.total = data.mRaceTotalTime;
        result.best = data.mRaceBestTime;
        result.me = false;
        mResultsAI.push_back(result);
#endif
    }

    if(data.mDataType == lobbyDataCheats)
    {
        if(data.mRaceTotalTime == 10.0f)
            mIsOtherBurn.insert(player);
        if(data.mRaceTotalTime == 11.0f)
            mIsOtherBomb.insert(player);
        if(data.mRaceTotalTime == 12.0f)
            mIsOtherNitro.insert(player);
    }
}

void MultiPlayerMode::onPlayerAddedToSession(const std::string& player)
{
    showMessage("Player added to session: [" + player + "]");
}

void MultiPlayerMode::onPlayerQuitSession(const std::string& player, bool isHost)
{
    //isHost - true if remote player was host (not current host!!!)

#if defined(WII_NATIVE_ASSET_PIPELINE)
    // The room may have its new host already, and this may be told while the track still loads.
    if(!mIsSessionStarted || player != mHostName)
        isHost = false;
    else
        isHost = true;
    mGone.insert(player);
#endif

    //if(player != mModeContext.mGameState.getMultiplayerUserName())//if not self
    {
        if(!isHost)
            showMessage("Player quit session: [" + player + "]", Ogre::ColourValue::Red);
        else
            showMessage("Host player quit session: [" + player + "]", Ogre::ColourValue::Red);
        
        //remove human
        std::vector<std::string>multiplayerNames = mModeContext.mGameState.getMultiplayerCarHumanNames();
        if(std::find(multiplayerNames.begin(), multiplayerNames.end(), player) != multiplayerNames.end())
        {
            PSMultiplayerCar& carHuman = mModeContext.mGameState.getMultiplayerCarHuman(player);
            mLapController.removeCar(&carHuman);
            carHuman.removeFromScene(mSceneMgr);
            carHuman.deinitSounds();

            //remove PSMultiplayerCar object
            mModeContext.mGameState.removeMultiplayerCarHuman(player);
        }

        //remove ai
        if(isHost)
        {
            for(size_t q = 0; q < mModeContext.mGameState.getMultiplayerCountAI(); ++q)
            {
                PSMultiplayerCar& carAI = mModeContext.mGameState.getMultiplayerCarAI(q);
                mLapController.removeCar(&carAI);
                carAI.removeFromScene(mSceneMgr);
                carAI.deinitSounds();
            }
            mModeContext.mGameState.setMultiplayerCountAI(0);

            //mRaceTimeByAI.clear();
        }
    }

    if(!mIsRaceFinishedByHuman[player])
    {
        mIsRaceFinishedByHuman.erase(player);
        mRaceTimeByHuman.erase(player);
    }
    checkRaceFinished();
}

void MultiPlayerMode::prepareDataForSession(const MultiplayerSessionStartInfo& sessionStartInfo)
{
    mSessionStartInfo = sessionStartInfo;
#if defined(POWERSLIDE_ONLINE)
    mHostName = mMultiplayerController->getDriverName();
    if(mGone.count(mHostName))
        mSessionStartInfo.mAISkins.clear();//they left with it
#endif

    //hack to enable correct steering
    InputType originalInput = mModeContext.mGameState.getInputType();
    mModeContext.mGameState.setInputType(itMouse);

    const size_t aiCount = sessionStartInfo.mAISkins.size();
    const size_t aiCars = mSessionStartInfo.mAISkins.size();//none if their host has gone while the track was loading

    //playerIndex should start from 0
    mModeContext.mGameState.getPlayerCar().repositionVehicle(mModeContext.mGameState.getInitialVehicleSetup()[aiCount + sessionStartInfo.mPlayerIndex].mTrackPosition);

    mModeContext.mGameState.clearMultiplayerCarsHuman();
    mModeContext.mGameState.setMultiplayerCountAI(0);

    Ogre::int32 aiCamIndex = mLuaManager.ReadScalarInt("Scene.AICamIndex", mModeContext.mPipeline);
    bool isCamToAI = mLuaManager.ReadScalarBool("Scene.IsCamToAI", mModeContext.mPipeline);

    if(sessionStartInfo.mIsHost)
    {
        //only human cars
        for(size_t q = 0; q < sessionStartInfo.mPlayers.size(); ++q)
        {
            if(q != sessionStartInfo.mPlayerIndex && !mGone.count(sessionStartInfo.mPlayers[q]))// minus self
            {
                std::string humanCharacter = "frantic";
                std::map<std::string, std::string>::const_iterator foundPlayerSkin = sessionStartInfo.mPlayersSkins.find(sessionStartInfo.mPlayers[q]);
                if(foundPlayerSkin != sessionStartInfo.mPlayersSkins.end())
                {
                    humanCharacter = (*foundPlayerSkin).second;
                }

                mModeContext.mGameState.addMultiplayerCarHuman(sessionStartInfo.mPlayers[q]);

                PSMultiplayerCar& humanCar = mModeContext.mGameState.getMultiplayerCarHuman(sessionStartInfo.mPlayers[q]);

                humanCar.setCharacterName(humanCharacter);

                humanCar.initModel(mModeContext.mPipeline, mModeContext.mGameState, mSceneMgr, mMainNode, &mModelsPool, mWorld.get(), humanCharacter, 
                    mModeContext.mGameState.getInitialVehicleSetup()[q], 
                    false, sessionStartInfo.mPlayers[q], true);
                humanCar.initSounds(mModeContext.mPipeline, mModeContext.mGameState);

                humanCar.repositionVehicle(mModeContext.mGameState.getInitialVehicleSetup()[aiCount + q].mTrackPosition);

                mLapController.addCar(&humanCar);

                mIsRaceFinishedByHuman.insert(std::make_pair(sessionStartInfo.mPlayers[q], false));
                mRaceTimeByHuman.insert(std::make_pair(sessionStartInfo.mPlayers[q], 0.0f));
            }
        }

        //add AI cars laps listener
        for(size_t q = 0; q < mModeContext.mGameState.getAICountInRace(); ++q)
        {
            PSAICar& aiCar = mModeContext.mGameState.getAICar(q);
            CommonIncludes::shared_ptr<MultiplayerAILapFinishController> humanLapsController(std::make_shared<MultiplayerAILapFinishController>(mModeContext.mGameState, this, aiCar));
            mAILapsController.push_back(humanLapsController);
            aiCar.getLapUtils().setEvents(humanLapsController.get());
        }

    }
    else
    {
        //human
        for(size_t q = 0; q < sessionStartInfo.mPlayers.size(); ++q)
        {
            if(q != sessionStartInfo.mPlayerIndex && !mGone.count(sessionStartInfo.mPlayers[q]))// minus self
            {
                std::string humanCharacter = "frantic";
                std::map<std::string, std::string>::const_iterator foundPlayerSkin = sessionStartInfo.mPlayersSkins.find(sessionStartInfo.mPlayers[q]);
                if(foundPlayerSkin != sessionStartInfo.mPlayersSkins.end())
                {
                    humanCharacter = (*foundPlayerSkin).second;
                }

                mModeContext.mGameState.addMultiplayerCarHuman(sessionStartInfo.mPlayers[q]);

                PSMultiplayerCar& humanCar = mModeContext.mGameState.getMultiplayerCarHuman(sessionStartInfo.mPlayers[q]);

                humanCar.setCharacterName(humanCharacter);

                humanCar.initModel(mModeContext.mPipeline, mModeContext.mGameState, mSceneMgr, mMainNode, &mModelsPool, mWorld.get(), humanCharacter, 
                    mModeContext.mGameState.getInitialVehicleSetup()[q], 
                    !isCamToAI, sessionStartInfo.mPlayers[q], true);
                humanCar.initSounds(mModeContext.mPipeline, mModeContext.mGameState);

                humanCar.repositionVehicle(mModeContext.mGameState.getInitialVehicleSetup()[aiCount + q].mTrackPosition);

                mLapController.addCar(&humanCar);

                mIsRaceFinishedByHuman.insert(std::make_pair(sessionStartInfo.mPlayers[q], false));
                mRaceTimeByHuman.insert(std::make_pair(sessionStartInfo.mPlayers[q], 0.0f));
            }
        }

        //AI
        mModeContext.mGameState.setMultiplayerCountAI(aiCars);

        for(size_t q = 0; q < aiCars; ++q)
        {
            std::string aiCharacter = "frantic";
            if(sessionStartInfo.mAISkins.size() > q)
            {
                aiCharacter = sessionStartInfo.mAISkins[q];
            }

            mModeContext.mGameState.getMultiplayerCarAI(q).setCharacterName(aiCharacter);

            bool isCam = (q == aiCamIndex);
            if(!isCamToAI)
                isCam = false;

            mModeContext.mGameState.getMultiplayerCarAI(q).initModel(mModeContext.mPipeline, mModeContext.mGameState, mSceneMgr, mMainNode, &mModelsPool, mWorld.get(), aiCharacter, 
                mModeContext.mGameState.getInitialVehicleSetup()[q], 
                isCam, "", false);

            mModeContext.mGameState.getMultiplayerCarAI(q).initSounds(mModeContext.mPipeline, mModeContext.mGameState);

            mModeContext.mGameState.getMultiplayerCarAI(q).repositionVehicle(mModeContext.mGameState.getInitialVehicleSetup()[q].mTrackPosition);

            mLapController.addCar(&mModeContext.mGameState.getMultiplayerCarAI(q));
        }
    }

    //hack to enable correct steering
    mModeContext.mGameState.setInputType(originalInput);

    mIsSessionStarted = true;
}

void MultiPlayerMode::tabPressed()
{
    if(mUIRaceMulti.get())
        mUIRaceMulti->switchVisibleMessageWidget();
}

void MultiPlayerMode::clearData()
{
    if(mUIRaceMulti.get())
        mUIRaceMulti->destroy(mModeContext.mTrayMgr);
    BaseRaceMode::clearData();
}

#if defined(__ANDROID__)
void MultiPlayerMode::reloadTextures()
{
    BaseRaceMode::reloadTextures();

    for(size_t q = 0; q < mModeContext.mGameState.getMultiplayerCountAI(); ++q)
    {
        mModeContext.mGameState.getMultiplayerCarAI(q).reloadTextures(mModeContext.mGameState);
    }

    mUIRaceMulti->reloadTextures(mModeContext.mGameState);
}
#endif

void MultiPlayerMode::onSessionUpdate(const playerToData& otherPlayersSessionData, const std::vector<MultiplayerSessionData>& aiPlayersSessionData, bool isHost)
{
#if defined(WII_NATIVE_ASSET_PIPELINE)
    if(!mIsSessionStarted)
        return;
    GameState& gs = mModeContext.mGameState;
    if(!isHost && gs.getMultiplayerCountAI() == aiPlayersSessionData.size())
        for(size_t q = 0; q < aiPlayersSessionData.size(); ++q)
            follow(gs.getMultiplayerCarAI(q), aiPlayersSessionData[q]);
    const std::vector<std::string> names = gs.getMultiplayerCarHumanNames();
    for(size_t q = 0; q < names.size(); ++q)
    {
        const playerToData::const_iterator found = otherPlayersSessionData.find(names[q]);
        if(found != otherPlayersSessionData.end() && follow(gs.getMultiplayerCarHuman(names[q]), found->second))
            mSinceHeard[names[q]].reset();
        // Of the PC version's cheats only this one is a matter of physics.
        if(mIsOtherNitro.erase(names[q]))
            gs.getMultiplayerCarHuman(names[q]).getPhysicsVehicle()->enableNitro();
    }
    return;
#endif

    const float posDiffMax = 100.0f;

    if(!isHost)
    {
        //AI
        if(mModeContext.mGameState.getMultiplayerCountAI() == aiPlayersSessionData.size())
        {
            for(size_t q = 0; q < aiPlayersSessionData.size(); ++q)
            {
                PSMultiplayerCar& aiCar = mModeContext.mGameState.getMultiplayerCarAI(q);

                if(aiCar.getLastTimeOfUpdate() < aiPlayersSessionData[q].dataUpdateTimestamp)
                {
                    const Ogre::Real carMass = aiCar.getPhysicsVehicle()->getVehicleSetup().mChassisMass;

                    aiCar.setLastTimeOfUpdate(aiPlayersSessionData[q].dataUpdateTimestamp);

                    Ogre::Vector3 aiPos = aiCar.getPhysicsVehicle()->getVehicleSetup().mCarGlobalPos;

                    if(aiPos.distance(aiPlayersSessionData[q].pos) > posDiffMax)
                    {
                        aiCar.repositionVehicle(aiPlayersSessionData[q].pos, aiPlayersSessionData[q].rot);
                        aiCar.setModelImpulse(aiPlayersSessionData[q].vel, aiPlayersSessionData[q].velang);
                    }
                    else
                    {
                        Ogre::Vector3 posDiff = aiPlayersSessionData[q].pos - aiPos;
                        posDiff.z = -posDiff.z;//original data is left hand
                        Ogre::Vector3 velocityAddition = posDiff / (mModeContext.mGameState.getMultiplayerBroadcastInterval() / 1000.0f);

                        Ogre::Vector3 angleDiff = GetAngleBetweenQuaternions(aiCar.getPhysicsVehicle()->getVehicleSetup().mCarRot, aiPlayersSessionData[q].rot);
                        angleDiff.z = -angleDiff.z;//original data is left hand
                        Ogre::Vector3 angularVelocityAddition = angleDiff / (mModeContext.mGameState.getMultiplayerBroadcastInterval() / 1000.0f);

                        //aiCar.setModelImpulse(aiPlayersSessionData[q].vel + velocityAddition * carMass, aiPlayersSessionData[q].velang + angularVelocityAddition * carMass);
                        //aiCar.setModelImpulse(aiPlayersSessionData[q].vel + velocityAddition * carMass, aiPlayersSessionData[q].velang);
                        aiCar.setModelImpulse(aiPlayersSessionData[q].vel + velocityAddition, aiPlayersSessionData[q].velang + angularVelocityAddition * carMass);
                        //aiCar.setModelImpulse(aiPlayersSessionData[q].vel, aiPlayersSessionData[q].velang);
                        //aiCar.setModelImpulse(aiPlayersSessionData[q].vel + aiPlayersSessionData[q].linImpInc, aiPlayersSessionData[q].velang + aiPlayersSessionData[q].angImpInc);
                    }

                    aiCar.setAcceleration(aiPlayersSessionData[q].isAcc);
                    aiCar.setBrake(aiPlayersSessionData[q].isBrake);
                    aiCar.getPhysicsVehicle()->setSteering(aiPlayersSessionData[q].steering);
                    aiCar.setCurrentLap(aiPlayersSessionData[q].currentLap);
                    aiCar.setLapPosition(aiPlayersSessionData[q].lapPosition);
                }
            }
        }


        //human
        for(playerToData::const_iterator i = otherPlayersSessionData.begin(), j = otherPlayersSessionData.end(); 
            i != j; ++i)
        {
            PSMultiplayerCar& humanCar = mModeContext.mGameState.getMultiplayerCarHuman((*i).first);

            if(humanCar.getLastTimeOfUpdate() < (*i).second.dataUpdateTimestamp)
            {
                bool isBurn = false;
                bool isBomb = false;
                bool isNitro = false;
                if(mIsOtherBurn.find((*i).first) != mIsOtherBurn.end())
                {
                    mIsOtherBurn.erase((*i).first);
                    isBurn = true;
                }

                if(mIsOtherBomb.find((*i).first) != mIsOtherBomb.end())
                {
                    mIsOtherBomb.erase((*i).first);
                    isBomb = true;
                }

                if(mIsOtherNitro.find((*i).first) != mIsOtherNitro.end())
                {
                    mIsOtherNitro.erase((*i).first);
                    isNitro = true;
                }

                const Ogre::Real carMass = humanCar.getPhysicsVehicle()->getVehicleSetup().mChassisMass;

                humanCar.setLastTimeOfUpdate((*i).second.dataUpdateTimestamp);

                Ogre::Vector3 humanPos = humanCar.getPhysicsVehicle()->getVehicleSetup().mCarGlobalPos;

                if(humanPos.distance((*i).second.pos) > posDiffMax || isBurn || isBomb || isNitro)
                {
                    humanCar.repositionVehicle((*i).second.pos, (*i).second.rot);
                    humanCar.setModelImpulse((*i).second.vel, (*i).second.velang);

                    if(isBurn)
                        mCheats->createBurnByPlayer(humanCar.getPhysicsVehicle());

                    if(isBomb)
                        mCheats->createBombByPlayer(humanCar.getPhysicsVehicle());

                    if(isNitro)
                        humanCar.getPhysicsVehicle()->enableNitro();
                }
                else
                {
                    Ogre::Vector3 posDiff = (*i).second.pos - humanPos;
                    posDiff.z = -posDiff.z;//original data is left hand
                    Ogre::Vector3 velocityAddition = posDiff / (mModeContext.mGameState.getMultiplayerBroadcastInterval() / 1000.0f);

                    Ogre::Vector3 angleDiff = GetAngleBetweenQuaternions(humanCar.getPhysicsVehicle()->getVehicleSetup().mCarRot, (*i).second.rot);
                    angleDiff.z = -angleDiff.z;//original data is left hand
                    Ogre::Vector3 angularVelocityAddition = angleDiff / (mModeContext.mGameState.getMultiplayerBroadcastInterval() / 1000.0f);

                    //humanCar.setModelImpulse((*i).second.vel + velocityAddition * carMass, (*i).second.velang + angularVelocityAddition * carMass);
                    humanCar.setModelImpulse((*i).second.vel + velocityAddition, (*i).second.velang + angularVelocityAddition * carMass);
                    //humanCar.setModelImpulse((*i).second.vel, (*i).second.velang);
                    //humanCar.setModelImpulse((*i).second.vel + (*i).second.linImpInc, (*i).second.velang + (*i).second.angImpInc);
                }

                humanCar.setAcceleration((*i).second.isAcc);
                humanCar.setBrake((*i).second.isBrake);
                humanCar.getPhysicsVehicle()->setSteering((*i).second.steering);
                humanCar.setCurrentLap((*i).second.currentLap);
                humanCar.setLapPosition((*i).second.lapPosition);
            }
        }
    }
    else
    {
        //human only
        for(playerToData::const_iterator i = otherPlayersSessionData.begin(), j = otherPlayersSessionData.end(); 
            i != j; ++i)
        {
            PSMultiplayerCar& humanCar = mModeContext.mGameState.getMultiplayerCarHuman((*i).first);

            if(humanCar.getLastTimeOfUpdate() < (*i).second.dataUpdateTimestamp)
            {
                bool isBurn = false;
                bool isBomb = false;
                bool isNitro = false;

                if(mIsOtherBurn.find((*i).first) != mIsOtherBurn.end())
                {
                    mIsOtherBurn.erase((*i).first);
                    isBurn = true;
                }

                if(mIsOtherBomb.find((*i).first) != mIsOtherBomb.end())
                {
                    mIsOtherBomb.erase((*i).first);
                    isBomb = true;
                }

                if(mIsOtherNitro.find((*i).first) != mIsOtherNitro.end())
                {
                    mIsOtherNitro.erase((*i).first);
                    isNitro = true;
                }

                const Ogre::Real carMass = humanCar.getPhysicsVehicle()->getVehicleSetup().mChassisMass;

                humanCar.setLastTimeOfUpdate((*i).second.dataUpdateTimestamp);

                Ogre::Vector3 humanPos = humanCar.getPhysicsVehicle()->getVehicleSetup().mCarGlobalPos;

                if(humanPos.distance((*i).second.pos) > posDiffMax || isBurn || isBomb || isNitro)
                {
                    humanCar.repositionVehicle((*i).second.pos, (*i).second.rot);
                    humanCar.setModelImpulse((*i).second.vel, (*i).second.velang);

                    if(isBurn)
                        mCheats->createBurnByPlayer(humanCar.getPhysicsVehicle());

                    if(isBomb)
                        mCheats->createBombByPlayer(humanCar.getPhysicsVehicle());

                    if(isNitro)
                        humanCar.getPhysicsVehicle()->enableNitro();
                }
                else
                {
                    Ogre::Vector3 posDiff = (*i).second.pos - humanPos;
                    posDiff.z = -posDiff.z;//original data is left hand
                    Ogre::Vector3 velocityAddition = posDiff / (mModeContext.mGameState.getMultiplayerBroadcastInterval() / 1000.0f);

                    Ogre::Vector3 angleDiff = GetAngleBetweenQuaternions(humanCar.getPhysicsVehicle()->getVehicleSetup().mCarRot, (*i).second.rot);
                    angleDiff.z = -angleDiff.z;//original data is left hand
                    Ogre::Vector3 angularVelocityAddition = angleDiff / (mModeContext.mGameState.getMultiplayerBroadcastInterval() / 1000.0f);

                    //humanCar.setModelImpulse((*i).second.vel + velocityAddition * carMass, (*i).second.velang + angularVelocityAddition * carMass);
                    humanCar.setModelImpulse((*i).second.vel + velocityAddition, (*i).second.velang + angularVelocityAddition * carMass);
                    //humanCar.setModelImpulse((*i).second.vel, (*i).second.velang);
                    //humanCar.setModelImpulse((*i).second.vel + (*i).second.linImpInc, (*i).second.velang + (*i).second.angImpInc);
                }

                humanCar.setAcceleration((*i).second.isAcc);
                humanCar.setBrake((*i).second.isBrake);
                humanCar.getPhysicsVehicle()->setSteering((*i).second.steering);
                humanCar.setCurrentLap((*i).second.currentLap);
                humanCar.setLapPosition((*i).second.lapPosition);
            }
        }
    }
}

#if defined(WII_NATIVE_ASSET_PIPELINE)
bool MultiPlayerMode::follow(PSMultiplayerCar& car, const MultiplayerSessionData& data)
{
    if(car.getLastTimeOfUpdate() >= data.dataUpdateTimestamp || !car.getPhysicsVehicle())
        return false;
    car.follow(data.pos, data.rot, data.vel, data.velang, data.dataUpdateTimestamp);
    car.setAcceleration(data.isAcc);
    car.setBrake(data.isBrake);
    car.getPhysicsVehicle()->setSteering(Ogre::Math::Clamp(data.steering, -1.0f, 1.0f));
    car.setCurrentLap(data.currentLap);
    car.setLapPosition(data.lapPosition);
    return true;
}

std::vector<WiiFrontEnd::OnlineResult> MultiPlayerMode::getResults()const
{
    std::vector<WiiFrontEnd::OnlineResult> all = mResultsAI;
    for(size_t q = 0; q < mSessionStartInfo.mPlayers.size(); ++q)
    {
        WiiFrontEnd::OnlineResult r;
        r.name = mSessionStartInfo.mPlayers[q];
        r.me = q == mSessionStartInfo.mPlayerIndex;
        r.driver = mModeContext.mGameState.getPlayerCar().getCharacterName();
        r.total = mIsSelfFinished ? mSelfTotalRaceTime : 0.0f;
        r.best = mModeContext.mGameState.getPlayerCar().getLapUtils().getBestLapTime();
        if(!r.me)
        {
            const std::map<std::string, std::string>::const_iterator skin = mSessionStartInfo.mPlayersSkins.find(r.name);
            const std::map<std::string, Ogre::Real>::const_iterator time = mRaceTimeByHuman.find(r.name), best = mBestLapByHuman.find(r.name);
            r.driver = skin != mSessionStartInfo.mPlayersSkins.end() ? skin->second : "frantic";
            r.total = time != mRaceTimeByHuman.end() ? time->second : 0.0f;
            r.best = best != mBestLapByHuman.end() ? best->second : 0.0f;
        }
        all.push_back(r);
    }
    return all;
}
#endif

void MultiPlayerMode::onError(const std::string& message)
{
    showMessage("Error: [" + message + "]");
}

void MultiPlayerMode::checkRaceFinished()
{
    bool allFinished = mIsSelfFinished;

    if(mIsSelfFinished)
    {
        for(std::map<std::string, bool>::const_iterator i = mIsRaceFinishedByHuman.begin(), j = mIsRaceFinishedByHuman.end();
            i != j; ++i)
        {
            if(!(*i).second)
            {
                allFinished = false;
                break;
            }
        }
    }

    if(allFinished && !mModeContext.mGameState.getRaceFinished())
    {
        mModeContext.mGameState.resetAfterFinishTimer();

        Ogre::Real raceTime = mSelfTotalRaceTime;

        std::vector<std::pair<Ogre::Real, bool> > timeToSelf;
        timeToSelf.push_back(std::make_pair(mSelfTotalRaceTime, true));

        //take whole race time as slowest human player
        for(std::map<std::string, Ogre::Real>::const_iterator i = mRaceTimeByHuman.begin(), j = mRaceTimeByHuman.end();
            i != j; ++i)
        {
            Ogre::Real otherRaceTime = (*i).second;
            if(otherRaceTime > raceTime)raceTime = otherRaceTime;

            timeToSelf.push_back(std::make_pair(otherRaceTime, false));
        }

        //add AI times
        for(size_t q = 0; q < mRaceTimeByAI.size(); ++q)
        {
            timeToSelf.push_back(std::make_pair(mRaceTimeByAI[q], false));
        }

        std::sort(timeToSelf.begin(), timeToSelf.end());

        size_t selfPosition = 0;
        for(size_t q = 0; q < timeToSelf.size(); ++q)
        {
            if(timeToSelf[q].second)
            {
                selfPosition = q;
                break;
            }
        }

        std::string totalTime = Tools::SecondsToString(raceTime);
        showMessage("Race finished: [" + Ogre::String(totalTime) + "]", mModeContext.mGameState.getSTRPowerslide().getTrackTimeTrialColor(mModeContext.mGameState.getTrackName()));

        mModeContext.mGameState.getPlayerCar().setDisableMouse(false);
        mCamera->setPosition(mModeContext.mGameState.getSTRPowerslide().getFinishCameraPos(mModeContext.mGameState.getTrackName()));
        mUIRace->setRearViewMirrorPanelShow(false);
        mUIRace->setVisibleFinishSign(true, selfPosition + 1);
#if defined(WII_NATIVE_ASSET_PIPELINE)
        WiiFrontEnd::onlineRaceOver(static_cast<int>(selfPosition + 1), static_cast<int>(timeToSelf.size()));
#endif

        mModeContext.mGameState.setRaceFinished(true);
    }
}
