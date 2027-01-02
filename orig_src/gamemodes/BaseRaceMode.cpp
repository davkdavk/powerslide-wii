
#include "BaseRaceMode.h"

#include "../CameraMan.h"
#include "../InputHandler.h"

#include "../tools/Randomizer.h"

#include "../customs/CustomTrayManager.h"
#include "../customs/CustomOverlaySystem.h"

#include "../loaders/ExclusionLoader.h"
#include "../loaders/LLTLoader.h"
#include "../loaders/PHYLoader.h"
#include "../loaders/AILoader.h"
#include "WiiFrontEnd.h"
#include "../gamelogic/RacingGridGeneration.h"
#include "../loaders/TerrainLoader.h"
#include "../loaders/ParticlesLoader.h"
#include "../loaders/TEXLoader.h"
#include "../loaders/TextureLoader.h"

#if defined(WII) || defined(__wii__)
#include "../WiiDebugLog.h"
#include "../WiiProfile.h"
#include "../WiiMemoryBudget.h"
#include "../../wii_stubs/OGRE/WiiGXRenderer.h"
#include "../../wii_stubs/OGRE/WiiParticles.h"
#include "../../wii_stubs/WiiInput.h"
#include <malloc.h>
#endif

#include "../physics/Physics.h"
#include "../physics/PhysicsVehicle.h"

#include "../listeners/LoaderListener.h"

#include "../gamelogic/GameModeSwitcher.h"

#include "../cheats/Cheats.h"

#include "../ui/UIRace.h"
#if defined(X360)
#include "xenos_video.h"
#endif

#if defined(__ANDROID__)
    #include <android/log.h>

    #define LOGI(...) ((void)__android_log_write(ANDROID_LOG_INFO, "OGRE", __VA_ARGS__))
    #define LOGE(...) ((void)__android_log_write(ANDROID_LOG_ERROR, "OGRE", __VA_ARGS__)) 
#endif

BaseRaceMode::BaseRaceMode(const ModeContext& modeContext) :
    BaseMode(modeContext),
    mShadowLightDistanceFromCar(40.0f),
    mIsGlobalReset(true),
    mRearCamera(0),
    mUIRace(std::make_shared<UIRace>(modeContext)),
    mLoaderListener(NULL)
#if SHOW_DETAILS_PANEL
    ,mDetailsPanel(0)
#endif
{
    mFOVNitro.addPoint(0, 90.0f);
    mFOVNitro.addPoint(PhysicsVehicle::mNitroFrames / 2.0f, 120.0f);
    mFOVNitro.addPoint(PhysicsVehicle::mNitroFrames, 90.0f);
}

BaseRaceMode::~BaseRaceMode()
{
    mModeContext.mWindow->removeListener(this);//for arrow
}

void BaseRaceMode::initData(LoaderListener* loaderListener)
{
    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::initData]: Enter");
    WiiProfile::mark("menu");
#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(192, 0, 0, 255);
#endif

    mLuaManager.CallFunction_0_0("main", mModeContext.mPipeline);
#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(192, 32, 0, 255);
#endif

    initScene(loaderListener);
#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(192, 64, 0, 255);
#endif

    mLoaderListener = loaderListener;

    //LUTs
    if(mModeContext.mGameState.getDoUpscale())
    {
        bool lutsLoadSuccess = mModeContext.mGameState.loadLUTs();
        mModeContext.mGameState.setDoUpscale(lutsLoadSuccess);
    }

    if(loaderListener)
        loaderListener->loadState(0.2f, "scene inited");
    WiiProfile::mark("scene, laps, AI");

    loadResources();
#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(192, 96, 0, 255);
#endif

    if(loaderListener)
        loaderListener->loadState(0.3f, "terrain loading");

#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(192, 104, 0, 255);
#endif

    initTerrain(loaderListener);
    WiiProfile::mark("track");
#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(192, 128, 0, 255);
#endif

    if(loaderListener)
        loaderListener->loadState(0.8f, "models loading");

    initModel(loaderListener);
    WiiProfile::mark("cars");
#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(192, 160, 0, 255);
#endif

    if(loaderListener)
        loaderListener->loadState(0.9f, "misc loading");

    initMisc();
#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(192, 192, 0, 255);
#endif

    if(loaderListener)
        loaderListener->loadState(0.95f, "light list loading");

    initLightLists();
#if defined(WII) || defined(__wii__)
    {
        const Ogre::ColourValue sky = mModeContext.mGameState.getSTRPowerslide().getTrackSkyColor(mModeContext.mGameState.getTrackName());
        WiiGX::Renderer::getInstance().setClearColor(static_cast<u8>(Ogre::Math::Clamp(sky.r, 0.0f, 1.0f) * 255.0f),
            static_cast<u8>(Ogre::Math::Clamp(sky.g, 0.0f, 1.0f) * 255.0f), static_cast<u8>(Ogre::Math::Clamp(sky.b, 0.0f, 1.0f) * 255.0f), 255);
        // The files say 1000000 for no fog.
        const Ogre::Vector2 fog = mModeContext.mGameState.getSTRPowerslide().getFogStartEnd(mModeContext.mGameState.getTrackName());
        if(fog.x < 1000000.0f && fog.y > fog.x)
            WiiGX::Renderer::getInstance().setFog(fog.x, fog.y, static_cast<u8>(Ogre::Math::Clamp(sky.r, 0.0f, 1.0f) * 255.0f),
                static_cast<u8>(Ogre::Math::Clamp(sky.g, 0.0f, 1.0f) * 255.0f), static_cast<u8>(Ogre::Math::Clamp(sky.b, 0.0f, 1.0f) * 255.0f));
        WiiDebugLog("[FOG] %s start=%.0f stop=%.0f\n", mModeContext.mGameState.getTrackName().c_str(), fog.x, fog.y);
    }
#endif
#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(192, 224, 0, 255);
#endif

    if(loaderListener)
        loaderListener->loadState(1.0f, "all loaded");
    WiiProfile::mark("rest");

#if defined(WII_NATIVE_ASSET_PIPELINE)
    if(mModeContext.getGameModeSwitcher()->getMode() != ModeRaceMulti)//there the other cars are still to come
        WiiFrontEnd::raceStarting(mModeContext.mGameState);
    mFramesShown = 0;
    mModeContext.mGameState.resetBeforeStartTimer();
#endif

#ifndef NO_OPENAL
    const STRPowerslide& strPowerslide = mModeContext.getGameState().getSTRPowerslide();
    size_t cdTrack = strPowerslide.getCDTrack(mModeContext.getGameState().getTrackName());
    mModeContext.mMusicProcessor.initTrack("track_" + Conversions::DMToString(cdTrack) + ".ogg", mModeContext.getGameState().isStuntTrack());
    mModeContext.mMusicProcessor.play();
#endif

#if SHOW_DETAILS_PANEL
    // create a params panel for displaying sample details
    Ogre::StringVector items;
    //items.push_back("cam.pX");
    //items.push_back("cam.pY");
    //items.push_back("cam.pZ");
    items.push_back("car.pX");
    items.push_back("car.pY");
    items.push_back("car.pZ");
    items.push_back("");
    items.push_back("carSpeedLinear");
    items.push_back("carSpeedProj");
    items.push_back("carSpeedLateral");
    items.push_back("");
    items.push_back("FrontL");
    items.push_back("FrontR");
    items.push_back("BackL");
    items.push_back("BackR");
    items.push_back("");
    items.push_back("FrontL");
    items.push_back("FrontR");
    items.push_back("BackL");
    items.push_back("BackR");
    items.push_back("");
    items.push_back("FrontL");
    items.push_back("FrontR");
    items.push_back("BackL");
    items.push_back("BackR");
    items.push_back("");
    items.push_back("LapPosition");
    items.push_back("LapTime");
    items.push_back("Time");
    items.push_back("Lap");
    items.push_back("Position");
    items.push_back("Gear");
    items.push_back("RPM");
    //items.push_back("Filtering");
    //items.push_back("Poly Mode");

    mDetailsPanel = mModeContext.mTrayMgr->createParamsPanel(OgreBites::TL_LEFT, "DetailsPanel", 200, items);
    //mDetailsPanel->hide();
#endif

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::initData]: Exit");
}


void BaseRaceMode::initCamera()
{

    const Ogre::int32 actualWidth = mModeContext.mWindow->getWidth();
    const Ogre::int32 actualHeight = mModeContext.mWindow->getHeight();

    mCamera = mSceneMgr->createCamera("PlayerCam");
    mCamera->setNearClipDistance(0.5f);

    Ogre::Real viewportYShift = (actualHeight / 4.73f / 1.7f) / actualHeight;//see dashHeight
    mViewPortScene = mModeContext.mWindow->addViewport(mCamera, 0, 0.0f, -viewportYShift, 1.0f, 1.0f);

    mViewPortScene->setBackgroundColour(mModeContext.mGameState.getBackgroundColor());
    mViewPortScene->setOverlaysEnabled(true);
    mModeContext.mWindow->addListener(this);//for arrow
    mCamera->setAspectRatio(1.0f * Ogre::Real(actualWidth) / Ogre::Real(actualHeight) / (640.0f / 480.0f));
    mCamera->setFOVy(Ogre::Degree(90.0f));

    mCameraMan = std::make_shared<CameraMan>(mCamera, mStaticMeshProcesser, mModeContext.getGameState().getCameraPositionType());
    mModeContext.mInputHandler->resetCameraMenPointer(mCameraMan.get());

    Ogre::int32 aiCamIndex = mLuaManager.ReadScalarInt("Scene.AICamIndex", mModeContext.mPipeline);
    bool isCamToAI = mLuaManager.ReadScalarBool("Scene.IsCamToAI", mModeContext.mPipeline);

    if(!isCamToAI)
        mModeContext.mGameState.getPlayerCar().setCameraMan(mCameraMan.get());
    else
        mModeContext.mGameState.getAICar(aiCamIndex).setCameraMan(mCameraMan.get());

    //http://www.ogre3d.org/forums/viewtopic.php?p=331138
    //http://www.ogre3d.org/forums/viewtopic.php?f=2&t=79581
    //for tacho needle
    if(mModeContext.mRoot)
    {
        mSceneMgrCarUI = mModeContext.mRoot->createSceneManager(Ogre::ST_GENERIC);
    }
    else
    {
        WiiDebugLog("[CAM] WARNING: mRoot is null, reusing main SceneManager for UI\n");
        mSceneMgrCarUI = mSceneMgr;
    }

    if(!mSceneMgrCarUI)
    {
        WiiDebugLog("[CAM] ERROR: no SceneManager available for UI camera, skipping UI camera init\n");
        return;
    }

    mSceneMgrCarUI->addRenderQueueListener(mModeContext.mOverlaySystem);
    Ogre::Camera * cameraCarUI = mSceneMgrCarUI->createCamera("PlayerUICam");
    cameraCarUI->setProjectionType(Ogre::PT_ORTHOGRAPHIC);
    cameraCarUI->setOrthoWindow(static_cast<float>(actualWidth), static_cast<float>(actualHeight));
    cameraCarUI->setNearClipDistance(0.5f);
    cameraCarUI->setFarClipDistance(10000.0f);
    mViewPortCarUI = mModeContext.mWindow->addViewport(cameraCarUI, 1);
    mViewPortCarUI->setClearEveryFrame(true, Ogre::FBT_DEPTH);
    mViewPortCarUI->setOverlaysEnabled(true);
    mViewPortCarUI->setSkiesEnabled(false);
    cameraCarUI->setAspectRatio(static_cast<float>(actualWidth) / static_cast<float>(actualHeight));
    cameraCarUI->setFOVy(Ogre::Degree(45.0f));
    cameraCarUI->setPosition(0.0f, 0.0f, 100.0f);
    cameraCarUI->lookAt(Ogre::Vector3::ZERO);

    mModeContext.mTrayMgr->hideCursor();

    //init misc
#if !defined(WII_NATIVE_ASSET_PIPELINE)
    if(mModeContext.mGameState.getMirrorEnabled())
    {
        mRearCamera = mSceneMgr->createCamera("RearViewCamera");
        mRearCamera->setNearClipDistance(0.5f);
        Ogre::Viewport *v = mUIRace->rearViewMirrorPanelTextureAddViewport(mRearCamera);
        v->setOverlaysEnabled(false);
        v->setClearEveryFrame(true);
        v->setBackgroundColour(mModeContext.mGameState.getBackgroundColor());
        mRearCamera->setAspectRatio(mLuaManager.ReadScalarFloat("Scene.Mirror.Aspect", mModeContext.mPipeline));
        mRearCamera->setFOVy(Ogre::Degree(mLuaManager.ReadScalarFloat("Scene.Mirror.FOV", mModeContext.mPipeline)));
    }

    mCameraMan->setRearCamera(mRearCamera);
#else
    mRearCamera = NULL;
    mCameraMan->setRearCamera(NULL);
#endif
    //init misc end

#if defined(WII_NATIVE_ASSET_PIPELINE)
    WiiDebugLog("[CAM] WII_NATIVE_ASSET_PIPELINE: skipping race HUD init (tacho/mirror panels)\n");
#else
    mUIRace->initTachoNeedleAndPointer(mSceneMgrCarUI, mModeContext.mGameState);
    mUIRace->createRearViewMirrorPanel(mModeContext.mTrayMgr, mModeContext.mGameState.getMirrorEnabled());
    mUIRace->load(mModeContext.mTrayMgr, mModeContext.mGameState);
    mUIRace->setShowMiscTextRight(true);
#endif

    customInitUI();
}

void BaseRaceMode::clearData()
{
#if SHOW_DETAILS_PANEL
    mModeContext.mTrayMgr->destroyWidget(mDetailsPanel);
#endif

    customClearUI();

    clearScene();

    unloadResources();

    mModeContext.mInputHandler->resetCameraMenPointer(NULL);
    mCameraMan.reset();

    mUIRace->destroy(mModeContext.mTrayMgr);
}

void BaseRaceMode::restart()
{
    //d.polubotko: TODO - implement restart
#if 0
    clearScene();
    mLuaManager.CallFunction_0_0("main", mModeContext.mPipeline);
    initScene(NULL);
    initTerrain(NULL);
    initModel(NULL);
    initMisc();

    initLightLists();
#endif
}

void BaseRaceMode::createBurnByPlayer()
{
    mCheats->createBurnByPlayer(mWorld->getVehicle(&mModeContext.mGameState.getPlayerCar()));

#ifndef NO_OPENAL
    mModeContext.getSoundsProcesser().playCheatBurn();
#endif
}

void BaseRaceMode::createBombByPlayer()
{
    mCheats->createBombByPlayer(mWorld->getVehicle(&mModeContext.mGameState.getPlayerCar()));

#ifndef NO_OPENAL
    mModeContext.getSoundsProcesser().playCheatBomb();
#endif
}

void BaseRaceMode::cheatByPlayer(bool isEnabled, InputKeyMapping cheat)
{
    mUIRace->setVisibleCheat(isEnabled, cheat);
}

void BaseRaceMode::mousePressed(const Ogre::Vector2& pos)
{
    mUIRace->mousePressed(pos);
}

void BaseRaceMode::mouseReleased(const Ogre::Vector2& pos)
{
    mUIRace->mouseReleased(pos);
}

void BaseRaceMode::mouseMoved(const Ogre::Vector2& pos)
{
    mUIRace->mouseMoved(pos);
}

void BaseRaceMode::initScene(LoaderListener* loaderListener)
{
#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(255, 0, 255, 255);
#endif

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::initScene]: Enter");

    mShadowLightDistanceFromCar = mLuaManager.ReadScalarFloat("Model.ShadowLightDistance", mModeContext.mPipeline);

    if(mModeContext.mRoot)
    {
        mSceneMgr = mModeContext.mRoot->createSceneManager(Ogre::ST_GENERIC);
    }

#if defined(WII) || defined(__wii__)
    if(!mSceneMgr)
    {
        WiiDebugLog("[RACE] ERROR: cannot create primary SceneManager, abort initScene\n");
        return;
    }
#endif

#ifndef NO_OPENAL
    mModeContext.mSoundsProcesser.initSounds(mModeContext.mGameState.getPFLoaderData());
    mModeContext.mSoundsProcesser.setVolume(mModeContext.mGameState.getSoundsGain());
    mModeContext.mMusicProcessor.stop();
#endif

    //migration from 1.8.1 to 1.9.0
    //http://www.ogre3d.org/forums/viewtopic.php?f=2&t=78278
    mSceneMgr->addRenderQueueListener(mModeContext.mOverlaySystem);

    mSceneMgr->setAmbientLight(Ogre::ColourValue(1.0, 1.0, 1.0));

    mMainNode = mSceneMgr->getRootSceneNode()->createChildSceneNode();

    initWorld();

    if(loaderListener)
        loaderListener->loadState(0.1f, "world inited");

    //load data
    {
        bool isDebugLLT = true;
        LLTLoader().load(mModeContext.mGameState, mSceneMgr, isDebugLLT);
    }

    if(loaderListener)
        loaderListener->loadState(0.12f, "LLT loaded");

    {
        bool isDebugExclusion = mLuaManager.ReadScalarBool("Terrain.Scene.IsDebugExclusion", mModeContext.mPipeline);
        ExclusionLoader().load(mModeContext.mGameState, mSceneMgr, isDebugExclusion);
    }

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] exclusion stage done\n");
#endif

    if(loaderListener)
        loaderListener->loadState(0.13f, "Exclusions loaded");

    PHYLoader().load(mModeContext.mGameState);

#if defined(WII) || defined(__wii__)
    {
        std::vector<InitialVehicleSetup>& setups = mModeContext.mGameState.getInitialVehicleSetup();
        if(!setups.empty())
        {
            const Ogre::Matrix4& mat = setups[0].mTrackPosition;
            const float carStartX = mat[0][3];
            const float carStartY = mat[1][3];
            const float carStartZ = mat[2][3];
            const float carForwardX = mat[0][2];
            const float carForwardY = mat[1][2];
            const float carForwardZ = mat[2][2];
            WiiGX::Renderer::getInstance().setCarStartPositionF32(carStartX, carStartY, carStartZ);
            WiiGX::Renderer::getInstance().setCarForwardDirF32(carForwardX, carForwardY, carForwardZ);
            WiiDebugLog("[RACE] car start pos=(%f,%f,%f) fwd=(%f,%f,%f)\n",
                carStartX, carStartY, carStartZ, carForwardX, carForwardY, carForwardZ);
        }
    }
    WiiDebugLog("[RACE] phy stage done\n");
#endif

    if(loaderListener)
        loaderListener->loadState(0.14f, "PHY loaded");

#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(255, 255, 0, 255);
#endif

    //init multiplayer (before AILoader().load due to getAICountInRace dependance)
    {
        customInitScene();
    }

    {
        bool isDebugAI = mLuaManager.ReadScalarBool("Terrain.Scene.IsDebugAI", mModeContext.mPipeline);

#if defined(WII_NATIVE_ASSET_PIPELINE)
        // The menu normally picks the opponents. There is no menu yet. In a network game the host has picked them.
        if(mModeContext.getGameModeSwitcher()->getMode() != ModeRaceMulti)
        {
            GameState& gs = mModeContext.mGameState;
            std::vector<std::string> players(1, gs.getPlayerCar().getCharacterName());
            std::vector<size_t> slots;
            const std::vector<std::string> drivers = RacingGridGeneration().generate(gs, players, slots);
            gs.setAICharacters(drivers);
            for(size_t q = 0; q < gs.getAICountInRace(); ++q)
            {
                gs.getAICar(q).setCharacterName(drivers[q]);
                gs.getAICar(q).setSlotIndex(slots[q]);
                WiiDebugLog("[RACE] opponent %u: %s, AI slot %u\n", static_cast<unsigned int>(q), drivers[q].c_str(), static_cast<unsigned int>(slots[q]));
            }
        }
#endif

        AILoader().load(mModeContext.mGameState, mSceneMgr, isDebugAI);

        if(loaderListener)
            loaderListener->loadState(0.18f, "AI loaded");
    }

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] ai stage done\n");
#endif

    ParticlesLoader().load(mModeContext.mGameState);

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] particles stage done\n");
#endif

#if defined(WII) || defined(__wii__)
    WiiGX::Renderer::getInstance().presentProbeColor(0, 255, 255, 255);
    WiiDebugLog("[RACE] initScene exit\n");
#endif

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::initScene]: Exit");
}


void BaseRaceMode::clearScene()
{
#if defined(WII_NATIVE_ASSET_PIPELINE)
    if(mModeContext.getGameModeSwitcher()->getMode() == ModeRaceTimetrial)
        mTrialGhost.saveIfNew(mModeContext.getGameState().getDataDir());
#endif

    mUIRace->clearMiscPanelText();
    mUIRace->setVisibleFinishSign(false);
    mUIRace->setVisibleCheat(false, kmEmpty);

    mModeContext.mGameState.resetGamePaused();
    mModeContext.mGameState.setRaceStarted(false);
    mModeContext.mGameState.setRaceFinished(false);

    //deinit sounds of system

    //clear sounds of cars as well
    mModeContext.mGameState.getPlayerCar().clear();
    mModeContext.mGameState.getPlayerCar().deinitSounds();
    for(size_t q = 0; q < mModeContext.mGameState.getAICountInRace(); ++q)
    {
        mModeContext.mGameState.getAICar(q).clear();
        mModeContext.mGameState.getAICar(q).deinitSounds();
    }

    customClearScene();

    deInitWorld();

#ifndef NO_OPENAL
    mModeContext.mSoundsProcesser.stopSounds();
    mModeContext.mMusicProcessor.stop();
    mModeContext.mSoundsProcesser.setListenerGain(1.0f);//restore after pause
#endif

    mModeContext.mGameState.setGlobalLight(NULL);
    mModeContext.mGameState.setShadowLight(NULL);

    mModeContext.mInputHandler->resetCameraMenPointer(NULL);
    mCameraMan.reset();

    mModeContext.mTrayMgr->getTraysLayer()->remove3D(mModeContext.mGameState.getArrowNode());

#if defined(WII_NATIVE_ASSET_PIPELINE)
    WiiFrontEnd::raceEnded();
    // The OGRE layer has a single scene manager, so there is only one to delete.
    mModeContext.mWindow->removeAllViewports();
    mModeContext.mRoot->destroySceneManager(mSceneMgr);
    mSceneMgr = NULL;
    mSceneMgrCarUI = NULL;
    WiiGX::Renderer::getInstance().clearScene();
    Ogre::TextureManager::getSingleton().clear();
    Ogre::MeshManager::getSingleton().clear();
    Ogre::MaterialManager::getSingleton().clear();
    return;
#endif

    mSceneMgr->clearScene();
    mModeContext.mWindow->removeAllViewports();
    mSceneMgr->destroyAllCameras();
    mModeContext.mRoot->destroySceneManager(mSceneMgr);
    mSceneMgrCarUI->clearScene();
    mSceneMgrCarUI->destroyAllCameras();
    mModeContext.mRoot->destroySceneManager(mSceneMgrCarUI);

#ifndef NO_OPENAL
    mModeContext.mMusicProcessor.initTrack("track_0.ogg", true);
    mModeContext.mMusicProcessor.play();
#endif
}

void BaseRaceMode::initLightLists()
{
    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::initLightLists]: Enter");

    //d.polubotko: make sure light lists created during loading
    mStaticMeshProcesser.queryLights();

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::initLightLists]: Exit");
}

void BaseRaceMode::initTerrain(LoaderListener* loaderListener)
{
    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::initTerrain]: Enter");

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] initTerrain enter\n");
#if defined(WII_NATIVE_ASSET_PIPELINE)
    if(!mIsGlobalReset)
    {
        WiiDebugLog("[RACE] forcing mIsGlobalReset=true before initParts\n");
        mIsGlobalReset = true;
    }
#endif
#endif

    mStaticMeshProcesser.initParts( mModeContext.mPipeline, mSceneMgr, mMainNode, mIsGlobalReset, 
                                    mModeContext.mGameState, mWorld.get(),
                                    loaderListener);

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] terrain initParts done\n");
#endif

    mStaticMeshProcesser.loadTerrainMaps(mModeContext.mGameState);

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] terrain maps loaded\n");
#endif

    //load terrain params
    TerrainLoader terrainLoader;
    terrainLoader.load(mModeContext.mGameState);

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] terrain loader done\n");
#endif

    mStaticMeshProcesser.setTerrainData(terrainLoader.getTerrainData());

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] terrain data assigned\n");
#endif

#ifndef NO_OPENAL
    mModeContext.mSoundsProcesser.setTerrainData(terrainLoader.getTerrainData());
#endif

    //particle (before loading cars)
    {
        //Ogre::TexturePtr particle = TextureLoader().load(mModeContext.mGameState.getPFLoaderData(), "data/deii", "particle.tga", "OriginalParticle");
        Ogre::TexturePtr particle = TEXLoader().load(mModeContext.mGameState.getPFLoaderData(), "data/deii", "d3d2display1_m_1.tex", "OriginalParticle", mModeContext.mGameState.getX2LUTs(), mModeContext.mGameState.getX4LUTs());

#if defined(WII) || defined(__wii__)
        WiiDebugLog("[RACE] particle tex loaded\n");
#endif
#if defined(WII_NATIVE_ASSET_PIPELINE)
        WiiParticles::load(mModeContext.mGameState.getPFLoaderData().getFile("data/tracks/" +
            mModeContext.mGameState.getSTRPowerslide().getBaseDir(mModeContext.mGameState.getTrackName()) + "/graphst", "partgraph.txt"), particle);
#endif

        Ogre::MaterialManager& materialManager = Ogre::MaterialManager::getSingleton();
        auto getOrCreateMaterial = [&materialManager](const Ogre::String& materialName) -> Ogre::MaterialPtr
        {
            Ogre::MaterialPtr material = materialManager.getByName(materialName);
            if(material.isNull())
            {
                Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL,
                    "[BaseRaceMode::initTerrain]: Missing material, creating fallback: " + materialName);
                material = materialManager.create(materialName, TEMP_RESOURCE_GROUP_NAME);
            }
            return material;
        };

        Ogre::MaterialPtr particleMat = getOrCreateMaterial("Test/Particle");
        particleMat->getTechnique(0)->getPass(0)->getTextureUnitState(0)->setTexture(particle);

#if defined(WII) || defined(__wii__)
        WiiDebugLog("[RACE] particle mat assigned\n");
#endif

        Ogre::MaterialPtr particleMatAlpha = getOrCreateMaterial("Test/ParticleAlpha");
        particleMatAlpha->getTechnique(0)->getPass(0)->getTextureUnitState(0)->setTexture(particle);

        Ogre::MaterialPtr particleMatFog = getOrCreateMaterial("Test/ParticleFog");
        particleMatFog->getTechnique(0)->getPass(0)->getTextureUnitState(0)->setTexture(particle);

        Ogre::MaterialPtr particleMatFogAlpha = getOrCreateMaterial("Test/ParticleFogAlpha");
        particleMatFogAlpha->getTechnique(0)->getPass(0)->getTextureUnitState(0)->setTexture(particle);

#if defined(WII) || defined(__wii__)
        WiiDebugLog("[RACE] particle fog alpha assigned\n");
#endif
    }

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::initTerrain]: Exit");

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] initTerrain exit\n");
#endif
}

void BaseRaceMode::initModel(LoaderListener* loaderListener)
{

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::initModel]: Enter");

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] initModel enter\n");
#endif

    //arrow (before loading models)
    {
#if defined(WII) || defined(__wii__)
        WiiDebugLog("[RACE] before arrow texture load\n");
#endif
        TEXLoader().load(mModeContext.mGameState.getPFLoaderData(), "data/misc", "arrow_m_3.tex", "OriginalArrow", mModeContext.mGameState.getX2LUTs(), mModeContext.mGameState.getX4LUTs());
#if defined(WII) || defined(__wii__)
        WiiDebugLog("[RACE] after arrow texture load\n");
#endif
    }

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] before set player prev velocity\n");
#endif
    mModeContext.mGameState.setPLayerCarPrevVel(Ogre::Vector3::ZERO);

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] before read ai camera lua values\n");
#endif

    Ogre::int32 aiCamIndex = mLuaManager.ReadScalarInt("Scene.AICamIndex", mModeContext.mPipeline);
    bool isCamToAI = mLuaManager.ReadScalarBool("Scene.IsCamToAI", mModeContext.mPipeline);

    mLapController.clear();
#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] before lapController add player\n");
#endif
    mLapController.addCar(&mModeContext.mGameState.getPlayerCar());//should be first
    mModeContext.mGameState.getPlayerCar().getLapUtils().setEvents(this);

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] before models pool init\n");
#endif
    mModelsPool.initModels(mSceneMgr, mModeContext.mGameState);

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] models pool initialized\n");

#if defined(WII_NATIVE_ASSET_PIPELINE)
    WiiDebugLog("[RACE] WII_NATIVE_ASSET_PIPELINE active: player-only vehicle init\n");
    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::initModel]: player-only init for Wii M4");
    if(loaderListener)
        loaderListener->loadState(0.9f, "player vehicle init");
#endif
#endif

    std::vector<InitialVehicleSetup>& initialSetups = mModeContext.mGameState.getInitialVehicleSetup();
    InitialVehicleSetup fallbackSetup = InitialVehicleSetup();
    const size_t playerSetupIndex = mModeContext.mGameState.getAICountInRace();
    InitialVehicleSetup* playerSetup = &fallbackSetup;
    if(playerSetupIndex < initialSetups.size())
    {
        playerSetup = &initialSetups[playerSetupIndex];
    }
    else
    {
        Ogre::LogManager::getSingleton().logMessage(Ogre::LML_CRITICAL, "[BaseRaceMode::initModel]: missing player PHY setup, using fallback");
    }

#if defined(WII) || defined(__wii__)
    {
        for(size_t s = 0; s < initialSetups.size() && s < 12; ++s)
        {
            const Ogre::Vector3 st = initialSetups[s].mTrackPosition.getTrans();
            WiiDebugLog("[RACE] grid slot %u trans=%.1f,%.1f,%.1f\n",
                (unsigned)s, st.x, st.y, st.z);
        }
        const Ogre::Vector3 t = playerSetup->mTrackPosition.getTrans();
        WiiDebugLog("[RACE] player setup idx=%u of %u trans=%.1f,%.1f,%.1f\n",
            (unsigned)playerSetupIndex, (unsigned)initialSetups.size(), t.x, t.y, t.z);
        const bool finiteT = (t.x == t.x) && (t.y == t.y) && (t.z == t.z);
        if(finiteT)
        {
            float surfaceY = t.y;
            float surfaceX = t.x;
            float surfaceZ = t.z;
            const std::vector<Ogre::Vector3>& trackPts = mModeContext.mGameState.getPlayerCar().getLapUtils().getTrackPositionsDebug();
            if(!trackPts.empty())
            {
                float best = 1e30f;
                for(size_t ti = 0; ti < trackPts.size(); ++ti)
                {
                    const float dx = trackPts[ti].x - t.x;
                    const float dz = trackPts[ti].z - t.z;
                    const float d2 = dx * dx + dz * dz;
                    if(d2 < best) { best = d2; surfaceY = trackPts[ti].y; surfaceX = trackPts[ti].x; surfaceZ = trackPts[ti].z; }
                }
                WiiDebugLog("[RACE] Wii centerline snap dist=%.1f\n", sqrtf(best));
            }
            // A real grid slot sits on the road next to the racing line. Anything
            // further away means the .phy file was missing or unreadable.
            const float offX = surfaceX - t.x, offZ = surfaceZ - t.z;
            // The stunt, luge and Foxnhound maps are open, so there it says nothing.
            const bool unread = t.x == 0.0f && t.y == 0.0f && t.z == 0.0f;
            if(unread || (mModeContext.mGameState.isAITrack() && offX * offX + offZ * offZ > 150.0f * 150.0f))
            {
                playerSetup->mTrackPosition.setTrans(Ogre::Vector3(surfaceX, surfaceY + 3.0f, surfaceZ));
                playerSetup->mInitialImpulseLinear = Ogre::Vector3::ZERO;
                playerSetup->mInitialImpulseLinearInc = Ogre::Vector3::ZERO;
                playerSetup->mInitialImpulseRot = Ogre::Vector3::ZERO;
                playerSetup->mInitialImpulseRotInc = Ogre::Vector3::ZERO;
                WiiDebugLog("[RACE] start position unusable, placed on the racing line\n");
            }
        }
    }
#endif

    if(loaderListener)
        loaderListener->loadState(0.8f, "player model loading");

    mModeContext.mGameState.getPlayerCar().initModel(mModeContext.mPipeline, mModeContext.mGameState, mSceneMgr, mMainNode, &mModelsPool, mWorld.get(), mModeContext.mGameState.getPlayerCar().getCharacterName(), 
        *playerSetup,
        !isCamToAI);

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] player model initialized\n");
#endif

    mModeContext.mGameState.getPlayerCar().initSounds(mModeContext.mPipeline, mModeContext.mGameState);

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] player sounds initialized\n");
#endif

    PhysicsVehicle* playerPhysics = mModeContext.mGameState.getPlayerCar().getPhysicsVehicle();
    if(playerPhysics)
    {
        playerPhysics->getCarEngine().setTransmissionType(mModeContext.mGameState.getTransmissionType());
    }
    else
    {
        Ogre::LogManager::getSingleton().logMessage(Ogre::LML_CRITICAL, "[BaseRaceMode::initModel]: player physics vehicle is null");
    }

    if(loaderListener)
        loaderListener->loadState(0.81f, "player model loaded");

    //ghost
    if(mModeContext.getGameModeSwitcher()->getMode() == ModeRaceTimetrial)
    {
#if defined(WII) || defined(__wii__)
        const std::string player = mModeContext.getGameState().getPlayerCar().getCharacterName();
        mTrialGhost.init(mModeContext.getGameState().getDataDir(), mModeContext.getGameState().getTrackNameAsOriginal(), player);
        // The renderer draws cars by driver, so all the ghost needs is its driver's car loaded.
        if(mTrialGhost.isVisible() && mTrialGhost.getCharacterName() != player)
        {
            Ogre::Entity* parts[5];
            mModelsPool.getCopyOfVehicle(mModeContext.getGameState(), mTrialGhost.getCharacterName(), parts);
        }
        WiiDebugLog("[GHOST] stored=%d driver=%s\n", mTrialGhost.isVisible() ? 1 : 0, mTrialGhost.getCharacterName().c_str());
#else
        mTrialGhost.init(mModeContext.getGameState().getDataDir(), mModeContext.getGameState().getTrackNameAsOriginal(), mModeContext.getGameState().getPlayerCar().getCharacterName());

        if(mModeContext.getGameState().getGhostEnabled())
        {
            InitialVehicleSetup vehSetup = fallbackSetup;
            if(!initialSetups.empty())
                vehSetup = initialSetups[0];
            else
                Ogre::LogManager::getSingleton().logMessage(Ogre::LML_CRITICAL, "[BaseRaceMode::initModel]: missing ghost PHY setup, using fallback");

            const InitialVehicleSetup& ghostUserSetup = !initialSetups.empty() ? initialSetups[0] : fallbackSetup;
            //setup suspension for non user ghost
            {
                std::string carName = mModeContext.getGameState().getSTRPowerslide().getCarFromCharacter(mTrialGhost.getCharacterName());
                mGhost.setCharacterName(mTrialGhost.getCharacterName());
                std::string carPath = mGhost.getCarPath(mModeContext.getGameState());
                STRSettings carSettings;
                carSettings.parse(mModeContext.getGameState().getPFLoaderStore(), "data/cars/" + carPath + "/data/default", "params.str");
                vehSetup.mCOG = -carSettings.getArray3Value("", "centre of gravity");
                vehSetup.mCOG.z = -vehSetup.mCOG.z;
                {
                        vehSetup.mConnectionPointWheel[0] = carSettings.getArray3Value("", "wheelbase back");
                        vehSetup.mConnectionPointWheel[0].z = -vehSetup.mConnectionPointWheel[0].z;

                        vehSetup.mConnectionPointWheel[1] = vehSetup.mConnectionPointWheel[0];
                        vehSetup.mConnectionPointWheel[1].x = -vehSetup.mConnectionPointWheel[1].x;

                        vehSetup.mConnectionPointWheel[0] += vehSetup.mCOG;
                        vehSetup.mConnectionPointWheel[1] += vehSetup.mCOG;

                        vehSetup.mConnectionPointWheel[2] = carSettings.getArray3Value("", "wheelbase front");
                        vehSetup.mConnectionPointWheel[2].z = -vehSetup.mConnectionPointWheel[2].z;

                        vehSetup.mConnectionPointWheel[3] = vehSetup.mConnectionPointWheel[2];
                        vehSetup.mConnectionPointWheel[3].x = -vehSetup.mConnectionPointWheel[3].x;

                        vehSetup.mConnectionPointWheel[2] += vehSetup.mCOG;
                        vehSetup.mConnectionPointWheel[3] += vehSetup.mCOG;

                    }
            }

            mGhost.initGraphicsModel(mModeContext.mPipeline, mModeContext.mGameState, mSceneMgr, mMainNode, &mModelsPool, mTrialGhost.getCharacterName(), vehSetup, mModeContext.getGameState().getAdvancedLightingPlayer());
            mGhost.setVisibility(mTrialGhost.isVisible());
            mGhostVisible = mTrialGhost.isVisible();

            mGhostUser.initGraphicsModel(mModeContext.mPipeline, mModeContext.mGameState, mSceneMgr, mMainNode, &mModelsPool, mModeContext.mGameState.getPlayerCar().getCharacterName(), ghostUserSetup, mModeContext.getGameState().getAdvancedLightingPlayer());
            mGhostUser.setVisibility(false);
            mGhostUserVisible = false;

#if defined(WII) || defined(__wii__)
            WiiDebugLog("[RACE] ghost models initialized\n");
#endif
        }
#endif
    }

    std::vector<std::string> aiCharacters = mModeContext.getGameState().getAICharacters();

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] before AI init loop\n");
#endif

    for(size_t q = 0; q < mModeContext.mGameState.getAICountInRace(); ++q)
    {
        PSAICar& aiCar = mModeContext.mGameState.getAICar(q);

        bool isCam = (q == aiCamIndex);
        if(!isCamToAI)
            isCam = false;

        InitialVehicleSetup* aiSetup = &fallbackSetup;
        if(q < initialSetups.size())
        {
            aiSetup = &initialSetups[q];
        }
        else
        {
            Ogre::LogManager::getSingleton().logMessage(Ogre::LML_CRITICAL, "[BaseRaceMode::initModel]: missing AI PHY setup, using fallback");
        }

        aiCar.initModel(mModeContext.mPipeline, mModeContext.mGameState, mSceneMgr, mMainNode, &mModelsPool, mWorld.get(), aiCharacters[q], 
            *aiSetup,
            isCam);

#if defined(WII) || defined(__wii__)
        WiiDebugLog("[RACE] ai model initialized idx=%u\n", static_cast<unsigned int>(q));
#endif

        aiCar.initSounds(mModeContext.mPipeline, mModeContext.mGameState);

#if defined(WII) || defined(__wii__)
        WiiDebugLog("[RACE] ai sounds initialized idx=%u\n", static_cast<unsigned int>(q));

        if(!aiCar.getPhysicsVehicle())
        {
            WiiDebugLog("[RACE] ai idx=%u has no physics vehicle, skip lap/event registration\n", static_cast<unsigned int>(q));
            continue;
        }
#endif

        mLapController.addCar(&aiCar);

        aiCar.getLapUtils().setEvents(NULL);

        if(loaderListener)
            loaderListener->loadState(0.81f + 0.09f * static_cast<float>(q) / static_cast<float>(mModeContext.mGameState.getAICountInRace()), "ai model loaded");
    }

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] after AI init loop\n");
#endif

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::initModel]: Exit");

#if defined(WII) || defined(__wii__)
    WiiDebugLog("[RACE] initModel exit\n");
#endif

}

void BaseRaceMode::initMisc()
{

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::initMisc]: Enter");

    //rear mirror camera
    mRearCamera = NULL;

    if(mModeContext.mGameState.getMirrorEnabled())
    {
#if defined(WII_NATIVE_ASSET_PIPELINE)
        mUIRace->setRearViewMirrorPanelShow(false);
#else

        //rear mirror texture
        //http://www.ogre3d.org/tikiwiki/tiki-index.php?page=Basic+Tutorial+7
        if(mIsGlobalReset)
        {
            int mirrorSizeW = mLuaManager.ReadScalarInt("Scene.Mirror.RTTSize.w", mModeContext.mPipeline);
            int mirrorSizeH = mLuaManager.ReadScalarInt("Scene.Mirror.RTTSize.h", mModeContext.mPipeline);

            //add this as listener
            mUIRace->createRearViewMirrorPanelTexture(this, mModeContext.mRoot, mirrorSizeW, mirrorSizeH);
            mUIRace->setRearViewMirrorPanelMaterial("Test/RearViewMirror");
        }
        else
        {
            mUIRace->rearViewMirrorPanelTextureRemoveAllViewports();
        }


        mUIRace->setRearViewMirrorPanelShow(true);
#endif
    }
    else
    {
        mUIRace->setRearViewMirrorPanelShow(false);
    }

    //as long as last procedure before draw started
    mModeContext.mGameState.resetBeforeStartTimer();

    //arrow
    {
        Ogre::Entity * arrowEntity = mModelsPool.getArrow();
        if(!arrowEntity)
        {
#if defined(WII) || defined(__wii__)
            WiiDebugLog("[RACE] arrow model missing, skipping arrow node\n");
#endif
            return;
        }
        mModeContext.mGameState.setArrowNode(mSceneMgr->createSceneNode(arrowEntity->getName()));
        mModeContext.mGameState.getArrowNode()->attachObject(arrowEntity);
        mModeContext.mTrayMgr->getTraysLayer()->add3D(mModeContext.mGameState.getArrowNode());
        mModeContext.mGameState.getArrowNode()->setPosition(-0.75f, 0.55f, -1.0f);
        mModeContext.mGameState.getArrowNode()->setScale(0.20f, 0.20f, 0.20f);
        if (!mModeContext.mGameState.isStuntTrack() &&
            !mModeContext.mGameState.isFoxnhound1Track() &&
            !mModeContext.mGameState.isFoxnhound2Track()
            )
            mModeContext.mGameState.getArrowNode()->setVisible(true);
        else
            mModeContext.mGameState.getArrowNode()->setVisible(false);
    }


#if defined(__ANDROID__)
    //arrow helpers
    {
        {
            Ogre::Entity * arrowEntity = mModelsPool.getArrow();
            Ogre::MeshPtr msh = arrowEntity->getMesh();
            Ogre::MeshPtr cloned = msh->clone(msh->getName() + "_helperLeft", TEMP_RESOURCE_GROUP_NAME);
            Ogre::Entity * clonedArrow = mSceneMgr->createEntity(msh->getName() + "_helperLeft", msh->getName() + "_helperLeft", TEMP_RESOURCE_GROUP_NAME);
            clonedArrow->setCastShadows(false);
            mModeContext.mGameState.setArrowNodeHelperLeft(mSceneMgr->createSceneNode(clonedArrow->getName()));
            mModeContext.mGameState.getArrowNodeHelperLeft()->attachObject(clonedArrow);
            mModeContext.mTrayMgr->getTraysLayer()->add3D(mModeContext.mGameState.getArrowNodeHelperLeft());
            Ogre::Quaternion rot;
            Ogre::Quaternion rotA;
            rotA.FromAngleAxis(Ogre::Degree(-90.0f), Ogre::Vector3::UNIT_Z);
            rot.FromAngleAxis(Ogre::Degree(90.0f), Ogre::Vector3::UNIT_Y);
            rot = rot * rotA;
            mModeContext.mGameState.getArrowNodeHelperLeft()->setOrientation(rot);
            mModeContext.mGameState.getArrowNodeHelperLeft()->setPosition(-0.75f, -0.2f, -1.0f);
            mModeContext.mGameState.getArrowNodeHelperLeft()->setScale(0.20f, 0.20f, 0.20f);
            mModeContext.mGameState.getArrowNodeHelperLeft()->setVisible(true);
        }
        {
            Ogre::Entity * arrowEntity = mModelsPool.getArrow();
            Ogre::MeshPtr msh = arrowEntity->getMesh();
            Ogre::MeshPtr cloned = msh->clone(msh->getName() + "_helperRight", TEMP_RESOURCE_GROUP_NAME);
            Ogre::Entity * clonedArrow = mSceneMgr->createEntity(msh->getName() + "_helperRight", msh->getName() + "_helperLeft", TEMP_RESOURCE_GROUP_NAME);
            clonedArrow->setCastShadows(false);
            mModeContext.mGameState.setArrowNodeHelperRight(mSceneMgr->createSceneNode(clonedArrow->getName()));
            mModeContext.mGameState.getArrowNodeHelperRight()->attachObject(clonedArrow);
            mModeContext.mTrayMgr->getTraysLayer()->add3D(mModeContext.mGameState.getArrowNodeHelperRight());
            Ogre::Quaternion rot;
            Ogre::Quaternion rotA;
            rotA.FromAngleAxis(Ogre::Degree(-90.0f), Ogre::Vector3::UNIT_Z);
            rot.FromAngleAxis(Ogre::Degree(-90.0f), Ogre::Vector3::UNIT_Y);
            rot = rot * rotA;
            mModeContext.mGameState.getArrowNodeHelperRight()->setOrientation(rot);
            mModeContext.mGameState.getArrowNodeHelperRight()->setPosition(0.75f, -0.2f, -1.0f);
            mModeContext.mGameState.getArrowNodeHelperRight()->setScale(0.20f, 0.20f, 0.20f);
            mModeContext.mGameState.getArrowNodeHelperRight()->setVisible(true);
        }
        {
            Ogre::Entity * arrowEntity = mModelsPool.getArrow();
            Ogre::MeshPtr msh = arrowEntity->getMesh();
            Ogre::MeshPtr cloned = msh->clone(msh->getName() + "_helperBottom", TEMP_RESOURCE_GROUP_NAME);
            Ogre::Entity * clonedArrow = mSceneMgr->createEntity(msh->getName() + "_helperBottom", msh->getName() + "_helperLeft", TEMP_RESOURCE_GROUP_NAME);
            clonedArrow->setCastShadows(false);
            mModeContext.mGameState.setArrowNodeHelperBottom(mSceneMgr->createSceneNode(clonedArrow->getName()));
            mModeContext.mGameState.getArrowNodeHelperBottom()->attachObject(clonedArrow);
            mModeContext.mTrayMgr->getTraysLayer()->add3D(mModeContext.mGameState.getArrowNodeHelperBottom());
            Ogre::Quaternion rot;
            rot.FromAngleAxis(Ogre::Degree(-90.0f), Ogre::Vector3::UNIT_X);
            rot = rot;
            mModeContext.mGameState.getArrowNodeHelperBottom()->setOrientation(rot);
            mModeContext.mGameState.getArrowNodeHelperBottom()->setPosition(0.0f, -0.75f, -1.0f);
            mModeContext.mGameState.getArrowNodeHelperBottom()->setScale(0.20f, 0.20f, 0.20f);
            mModeContext.mGameState.getArrowNodeHelperBottom()->setVisible(true);
        }
    }
#endif

    mIsGlobalReset = false;

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::initMisc]: Exit");
}



void BaseRaceMode::initWorld()
{
    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::initWorld]: Enter");

    const Ogre::Vector2& fogStartEnd = mModeContext.mGameState.getSTRPowerslide().getFogStartEnd(mModeContext.mGameState.getTrackName());
    bool isFogEnabled = fogStartEnd.x >= 1000000.0f ? false : true;

    mWorld = std::make_shared<Physics>(&mStaticMeshProcesser);
    mWorld->addListener(this);

    mCheats = std::make_shared<Cheats>(&mStaticMeshProcesser, mSceneMgr, mWorld.get(), isFogEnabled
#ifndef NO_OPENAL
        , &mModeContext.getSoundsProcesser()
#endif
        );

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::initWorld]: Exit");
}

void BaseRaceMode::deInitWorld()
{
    mCheats.reset();

    mStaticMeshProcesser.deinit();

    mWorld.reset();
}

void BaseRaceMode::frameStarted(const Ogre::FrameEvent &evt)
{

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_TRIVIAL, "[BaseRaceMode::frameStarted]: Enter");

#if (defined(WII) || defined(__wii__)) && !defined(X360)
    static unsigned int sWiiMemLogFrame = 0;
    ++sWiiMemLogFrame;
    if((sWiiMemLogFrame % 120u) == 0u)
    {
        const unsigned int arenaLo = reinterpret_cast<unsigned int>(SYS_GetArena2Lo());
        const unsigned int arenaHi = reinterpret_cast<unsigned int>(SYS_GetArena2Hi());
        const unsigned int arenaFree = (arenaHi > arenaLo) ? (arenaHi - arenaLo) : 0u;
        const unsigned int tracked = static_cast<unsigned int>(Wii_GetAllocatedBytes());
        WiiDebugLog("[MEM] frame=%u tracked=%u arena2_free=%u lo=%08X hi=%08X\n",
            sWiiMemLogFrame,
            tracked,
            arenaFree,
            arenaLo,
            arenaHi);
    }
#endif

    PhysicsVehicle* playerPhysics = mModeContext.mGameState.getPlayerCar().getPhysicsVehicle();
    if(!playerPhysics)
    {
#if defined(WII) || defined(__wii__)
        static bool sTrackOverlayUploaded = false;
        static size_t sTrackOverlayPoints = 0;
        if(!sTrackOverlayUploaded)
        {
            const std::vector<Ogre::Vector3>& trackPts = mModeContext.mGameState.getPlayerCar().getLapUtils().getTrackPositionsDebug();
            sTrackOverlayPoints = trackPts.size();
            if(sTrackOverlayPoints >= 2)
            {
                std::vector<unsigned char> be;
                be.resize(sTrackOverlayPoints * 6);
                for(size_t i = 0; i < sTrackOverlayPoints; ++i)
                {
                    const Ogre::Vector3& p = trackPts[i];
                    const short sx = static_cast<short>(p.x);
                    const short sy = static_cast<short>(p.y + 20.0f);
                    const short sz = static_cast<short>(p.z);
                    const size_t o = i * 6;
                    be[o + 0] = static_cast<unsigned char>((sx >> 8) & 0xFF);
                    be[o + 1] = static_cast<unsigned char>(sx & 0xFF);
                    be[o + 2] = static_cast<unsigned char>((sy >> 8) & 0xFF);
                    be[o + 3] = static_cast<unsigned char>(sy & 0xFF);
                    be[o + 4] = static_cast<unsigned char>((sz >> 8) & 0xFF);
                    be[o + 5] = static_cast<unsigned char>(sz & 0xFF);
                }

                if(WiiGX::Renderer::getInstance().uploadTrackBufferBE(be.data(), static_cast<u32>(sTrackOverlayPoints)))
                {
                    sTrackOverlayUploaded = true;
                    WiiDebugLog("[GXDBG] uploaded track overlay points=%u\n", static_cast<unsigned int>(sTrackOverlayPoints));
                }
                else
                {
                    WiiDebugLog("[GXDBG] failed upload track overlay points=%u\n", static_cast<unsigned int>(sTrackOverlayPoints));
                }
            }
            else
            {
                WiiDebugLog("[GXDBG] insufficient track points for overlay=%u\n", static_cast<unsigned int>(sTrackOverlayPoints));
            }
        }

        #if defined(WII_NATIVE_ASSET_PIPELINE)
        WiiInput::Update();
        WiiGX::Renderer& gx = WiiGX::Renderer::getInstance();
        gx.setSceneShift(0.1244f);//the height of the dashboard
        gx.setFramePresentEnabled(true);
        gx.beginFrame();
        gx.renderTerrainBuffer();
        gx.endFrame();
        gx.setFramePresentEnabled(false);
        // Do not log every frame: each WiiDebugLog() call opens, appends to and
        // closes a file on the SD card.
        static bool sFallbackLogged = false;
        if(!sFallbackLogged)
        {
            sFallbackLogged = true;
            WiiDebugLog("[RACE] frameStarted: player physics is null, fallback terrain render presented\n");
        }
        return;
        #else
        if(sTrackOverlayUploaded)
            WiiGX::Renderer::getInstance().renderTrackBuffer();
        WiiDebugLog("[RACE] frameStarted: player physics is null, skipping frame\n");
        return;
        #endif
#endif
    }

    if(playerPhysics->isNitro())
    {
        //mModeContext.mGameState.getPlayerCar().getAlignedVelocitySpeedometer()
        mCamera->setFOVy(Ogre::Degree(mFOVNitro.getVal(playerPhysics->getNitroFrames())));
    }
    else
    {
        mCamera->setFOVy(Ogre::Degree(90.0f));
    }

#if !defined(WII_NATIVE_ASSET_PIPELINE)
    mUIRace->setPointerPosition(playerPhysics->getOriginalSteering(), mModeContext.mGameState.getPlayerCar().getBrake());
#endif

#if defined(WII_NATIVE_ASSET_PIPELINE)
    WiiInput::Update();
    {
        static bool sAutoDriveChecked = false;
        static bool sAutoDrive = false;
        if(!sAutoDriveChecked)
        {
            sAutoDriveChecked = true;
            FILE* probe = fopen("sd:/autodrive.txt", "rb");
            if(probe)
            {
                sAutoDrive = true;
                fclose(probe);
            }
            WiiDebugLog("[WII_AUTO] autodrive=%d\n", sAutoDrive ? 1 : 0);
        }
        // The lights change at 0.2, 4.2 and 6.2 seconds. A time trial has none.
        const bool trial = mModeContext.getGameModeSwitcher()->getMode() == ModeRaceTimetrial;
        if(!mModeContext.mGameState.getRaceStarted() && !mModeContext.mGameState.isGamePaused() &&
            (trial || mModeContext.mGameState.getBeforeStartTimerTime() > 6200))
        {
            mModeContext.mGameState.getPlayerCar().raceStarted();
            mModeContext.mGameState.getPlayerCar().getLapUtils().resetLapTimer();
            for(size_t q = 0; q < mModeContext.mGameState.getAICountInRace(); ++q)
            {
                PSAICar& aiCar = mModeContext.mGameState.getAICar(q);
                if(!aiCar.getPhysicsVehicle())
                    continue;
                aiCar.raceStarted();
                aiCar.getLapUtils().resetLapTimer();
            }
            customFrameRenderingQueuedDoRaceStarted();
            mModeContext.mGameState.setRaceStarted(true);
            WiiDebugLog("[WII_RACE] started\n");
        }
        const WiiInput::Controls& controls = WiiInput::getControls();
        const bool finished = mModeContext.mGameState.getRaceFinished();
        if(controls.gearUp)
            playerPhysics->gearUp();
        if(controls.gearDown)
            playerPhysics->gearDown();
        float steer = controls.steer;
        bool autoThrottle = true;
        if(sAutoDrive)
        {
            // Test mode: follow the line recorded for the first AI car, which
            // goes round the posts and rocks. It is stored in physics space.
            PSPlayerCar& car = mModeContext.mGameState.getPlayerCar();
            static std::vector<Ogre::Vector3> sLine;
            static std::string sLineTrack;
            static unsigned int sFrame = 0;
            if(sLine.empty() || sLineTrack != mModeContext.mGameState.getTrackName())
            {
                sLine.clear();
                sLineTrack = mModeContext.mGameState.getTrackName();
                const std::vector<AIData>& data = mModeContext.mGameState.getAICar(0).getAIData().aiData;
                for(size_t q = 0; q < data.size(); ++q)
                    sLine.push_back(Ogre::Vector3(data[q].pos.x, data[q].pos.y, -data[q].pos.z));
                // No opponents are loaded in a time trial; the lap markers will do.
                if(data.empty() || trial)
                    sLine = car.getLapUtils().getTrackPositionsDebug();
            }
            if(car.getModelNode() && sLine.size() > 2)
            {
                const Ogre::Vector3 pos = car.getModelNode()->getPosition();
                const float speed = playerPhysics->getLinearImpulse().length() * playerPhysics->getVehicleSetup().mChassisInvMass * 60.0f;
                // Closest place on the line, then a target some way ahead of it.
                size_t seg = 0;
                float best = 1e30f, bestT = 0.0f;
                for(size_t q = 0; q < sLine.size(); ++q)
                {
                    const Ogre::Vector3 d = sLine[(q + 1) % sLine.size()] - sLine[q];
                    const float t = Ogre::Math::Clamp((pos - sLine[q]).dotProduct(d) / std::max(d.squaredLength(), 1e-3f), 0.0f, 1.0f);
                    const float dist = (sLine[q] + d * t).squaredDistance(pos);
                    if(dist < best) { best = dist; bestT = t; seg = q; }
                }
                float left = 25.0f + speed * 0.45f;
                size_t q = seg;
                float t = bestT;
                Ogre::Vector3 target = sLine[q];
                for(size_t guard = 0; guard < sLine.size(); ++guard)
                {
                    const Ogre::Vector3 d = sLine[(q + 1) % sLine.size()] - sLine[q];
                    const float len = std::max(d.length(), 1e-3f);
                    if(len * (1.0f - t) >= left) { target = sLine[q] + d * (t + left / len); break; }
                    left -= len * (1.0f - t);
                    t = 0.0f;
                    q = (q + 1) % sLine.size();
                }
                const Ogre::Vector3 to = target - pos;
                const Ogre::Vector3 fwd = car.getForwardAxis();
                const float side = fwd.x * to.z - fwd.z * to.x;//positive: target is to the right
                const float ahead = fwd.x * to.x + fwd.z * to.z;
                const float angle = std::atan2(side, ahead);
                steer = Ogre::Math::Clamp(angle * 1.5f, -1.0f, 1.0f);
                autoThrottle = speed < 45.0f || std::fabs(angle) < 0.25f;
                if((sFrame++ % 60u) == 0u && sFrame < 60u * 300u)
                    WiiDebugLog("[AUTO] seg=%u of %u off=%.0f pos=%.0f,%.1f,%.0f speed=%.1f steer=%.2f\n",
                        static_cast<unsigned int>(seg), static_cast<unsigned int>(sLine.size()), std::sqrt(best), pos.x, pos.y, pos.z,
                        speed, steer);
            }
        }
        // In the physics code a left turn is positive.
        playerPhysics->setSteering(WiiFrontEnd::raceMenuOpen() ? 0.0f : -steer);
        const bool menuOpen = WiiFrontEnd::raceMenuOpen();//in a network game the race goes on behind it
        const bool accel = !finished && !menuOpen && ((sAutoDrive && autoThrottle) || controls.accelerate);
        const bool brake = finished || (controls.brake && !menuOpen);
        mModeContext.mGameState.getPlayerCar().setAcceleration(accel);
        mModeContext.mGameState.getPlayerCar().setBrake(brake);
        playerPhysics->setThrottle(accel ? 1.0f : 0.0f);
        playerPhysics->setBrakes(brake ? 1.0f : 0.0f);
        static int sInputLog = 0;
        if(sInputLog < 5)
        {
            WiiDebugLog("[WII_INPUT] steer=%.2f accel=%d brake=%d\n", steer, accel ? 1 : 0, brake ? 1 : 0);
            ++sInputLog;
        }
    }
#endif

    mWorld->timeStep(mModeContext.mGameState);

#if defined(WII_NATIVE_ASSET_PIPELINE)
    {
        WiiGX::Renderer& gx = WiiGX::Renderer::getInstance();
        Ogre::SceneNode* playerNode = mModeContext.mGameState.getPlayerCar().getModelNode();
        Ogre::Vector3 carPos = Ogre::Vector3::ZERO;
        bool haveCar = false;
        if(playerNode)
        {
            carPos = playerNode->getPosition();
            if(carPos.x == carPos.x && carPos.y == carPos.y && carPos.z == carPos.z)
            {
                haveCar = true;
                gx.setPlayerPosF32(carPos.x, carPos.y, carPos.z);
            }
            static int sCarLog = 0;
            if(sCarLog < 10)
            {
                WiiDebugLog("[WII_CAR] pos=%.1f,%.1f,%.1f\n", carPos.x, carPos.y, carPos.z);
                if(sCarLog == 0)
                {
                    const DE2::AABB& cbox = mStaticMeshProcesser.getBoundingBoxAABB();
                    WiiDebugLog("[WII_SPACE] colbox=(%.1f,%.1f,%.1f)-(%.1f,%.1f,%.1f)\n",
                        cbox.min.x, cbox.min.y, cbox.min.z,
                        cbox.max.x, cbox.max.y, cbox.max.z);
                    const std::vector<Ogre::Vector3>& tp = mModeContext.mGameState.getPlayerCar().getLapUtils().getTrackPositionsDebug();
                    if(!tp.empty())
                    {
                        Ogre::Vector3 tmin = tp[0], tmax = tp[0];
                        for(size_t ti = 1; ti < tp.size(); ++ti)
                        {
                            if(tp[ti].x < tmin.x) tmin.x = tp[ti].x; if(tp[ti].x > tmax.x) tmax.x = tp[ti].x;
                            if(tp[ti].y < tmin.y) tmin.y = tp[ti].y; if(tp[ti].y > tmax.y) tmax.y = tp[ti].y;
                            if(tp[ti].z < tmin.z) tmin.z = tp[ti].z; if(tp[ti].z > tmax.z) tmax.z = tp[ti].z;
                        }
                        WiiDebugLog("[WII_SPACE] trackbox=(%.1f,%.1f,%.1f)-(%.1f,%.1f,%.1f)\n",
                            tmin.x, tmin.y, tmin.z, tmax.x, tmax.y, tmax.z);
                    }
                }
                Ogre::Ray downRay(Ogre::Vector3(carPos.x, carPos.y + 50.0f, carPos.z), Ogre::Vector3(0.0f, -1.0f, 0.0f));
                Ogre::Vector3 hitPt = Ogre::Vector3::ZERO;
                short hitPart = -1, hitTri = -1;
                const bool hit = mStaticMeshProcesser.performPointCollisionDetection(downRay, hitPt, hitPart, hitTri);
                WiiDebugLog("[WII_GROUNDTRUTH] hit=%d y=%.1f part=%d tri=%d\n", hit ? 1 : 0, hitPt.y, (int)hitPart, (int)hitTri);
                PhysicsVehicle* pv = mModeContext.mGameState.getPlayerCar().getPhysicsVehicle();
                if(pv)
                {
                    WiiDebugLog("[WII_WHEEL] bl_col=%d br_col=%d bl_sus=%.2f br_sus=%.2f bl_terr=%d br_terr=%d\n",
                        pv->getWheelBackLCollision() ? 1 : 0, pv->getWheelBackRCollision() ? 1 : 0,
                        pv->getSuspensionHeight(1), pv->getSuspensionHeight(0),
                        (int)pv->getWheelBackLTerrainIndex(), (int)pv->getWheelBackRTerrainIndex());
                }
                const std::vector<Ogre::Vector3>& trackPts = mModeContext.mGameState.getPlayerCar().getLapUtils().getTrackPositionsDebug();
                if(!trackPts.empty())
                {
                    float best = 1e30f;
                    float bestY = 0.0f;
                    for(size_t ti = 0; ti < trackPts.size(); ++ti)
                    {
                        const float dx = trackPts[ti].x - carPos.x;
                        const float dz = trackPts[ti].z - carPos.z;
                        const float d2 = dx * dx + dz * dz;
                        if(d2 < best) { best = d2; bestY = trackPts[ti].y; }
                    }
                    WiiDebugLog("[WII_TRACK] pts=%u nearest=%.1f@%.1f\n", (unsigned)trackPts.size(), bestY, sqrtf(best));
                }
                else
                {
                    WiiDebugLog("[WII_TRACK] no centerline points\n");
                }
                ++sCarLog;
            }
        }
        // The game's own chase camera, updated by the physics step above.
        if(haveCar && mCamera)
        {
            if(mModeContext.mGameState.getRaceFinished())
            {
                // Watch from beside the finish line.
                Ogre::Vector3 back = mCamera->getPosition() - carPos;
                if(back.length() > 1.0f)
                {
                    back.normalise();
                    Ogre::Vector3 side = Ogre::Vector3::UNIT_Y.crossProduct(back);
                    side.normalise();
                    Ogre::Quaternion look;
                    look.FromAxes(side, back.crossProduct(side), back);
                    mCamera->setOrientation(look);
                }
            }
            const Ogre::Vector3& cp = mCamera->getPosition();
            const Ogre::Quaternion& cq = mCamera->getOrientation();
            const float camPos[3] = {cp.x, cp.y, cp.z};
            const float camRot[4] = {cq.w, cq.x, cq.y, cq.z};
            gx.setGameCamera(camPos, camRot, mCamera->getFOVyDegrees());
            static int sCamLog = 0;
            if(sCamLog < 5)
            {
                WiiDebugLog("[WII_CAM] pos=%.1f,%.1f,%.1f rot=%.2f,%.2f,%.2f,%.2f fov=%.0f\n",
                    cp.x, cp.y, cp.z, cq.w, cq.x, cq.y, cq.z, mCamera->getFOVyDegrees());
                ++sCamLog;
            }
        }
        gx.setSceneShift(0.1244f);//the height of the dashboard
        gx.setFramePresentEnabled(true);
        {
        WiiProfile::Scope profile(WiiProfile::Render);
        bool flatShadows = true;
#if defined(X360)
#if defined(PC)
        const bool sunWanted = XenosVideo::realShadows() || (XenosVideo::canTrace() && XenosVideo::rays());
#else
        const bool sunWanted = XenosVideo::realShadows();
#endif
        if(haveCar && mCamera && sunWanted)
        {
            const Ogre::Vector3 pp = carPos;
            const float playerAt[3] = {pp.x, pp.y, pp.z};
            flatShadows = !gx.startCarShadows(mModeContext.mGameState.getPlayerCar().getCharacterName(), playerAt);
            const size_t others = mModeContext.mGameState.getRivalCount();
            for(size_t q = 0; q <= others && !flatShadows; ++q)
            {
                PSBaseCar* car = &mModeContext.mGameState.getPlayerCar();
                if(q < others)
                    car = mModeContext.mGameState.getRival(q);
                if(!car || !car->getModelNode() || car->getModelNode()->getPosition().squaredDistance(mCamera->getPosition()) > 160.0f * 160.0f)
                    continue;
                for(int part = 0; part < 5; ++part)
                    if(const Ogre::SceneNode* node = part == 0 ? car->getModelNode() : car->getWheelNode(part - 1))
                    {
                        const Ogre::Vector3 np = node->_getDerivedPosition();
                        const Ogre::Quaternion nq = node->_getDerivedOrientation();
                        const float partPos[3] = {np.x, np.y, np.z};
                        const float partRot[4] = {nq.w, nq.x, nq.y, nq.z};
                        gx.castCarShadow(car->getCharacterName(), part, partPos, partRot);
                    }
            }
        }
#endif
#if defined(PC)
        if(XenosVideo::canTrace() && XenosVideo::rays())
            flatShadows = false;
        if(haveCar)
        {
            const std::vector<Ogre::Vector3>& points = mModeContext.mGameState.getPlayerCar().getLapUtils().getTrackPositionsDebug();
            std::vector<float> path;
            for(size_t i = 0; i < points.size(); ++i)
            {
                path.push_back(points[i].x);
                path.push_back(points[i].y);
                path.push_back(points[i].z);
            }
            gx.setTrackPath(path);
            XenosVideo::setDaylight(mModeContext.mGameState.getTrackName().c_str());
        }
#endif
        gx.beginFrame();
        gx.renderTerrainBuffer();
        if(haveCar)
        {
            const size_t opponents = mModeContext.mGameState.getRivalCount();
            for(size_t q = 0; flatShadows && q <= opponents; ++q)
            {
                PSBaseCar* car = &mModeContext.mGameState.getPlayerCar();
                if(q < opponents)
                    car = mModeContext.mGameState.getRival(q);
                const PhysicsVehicle* vehicle = car ? car->getPhysicsVehicle() : NULL;
                // Shadows fade out at 100 units from the camera.
                if(!vehicle || !car->getModelNode() || !mCamera ||
                    car->getModelNode()->getPosition().squaredDistance(mCamera->getPosition()) > 110.0f * 110.0f)
                    continue;
                const Ogre::Vector3 bp = car->getModelNode()->getPosition();
                const Ogre::Quaternion bq = car->getModelNode()->getOrientation();
                Ogre::Vector3 ground = Ogre::Vector3::ZERO;
                Ogre::Vector3 normal = Ogre::Vector3::UNIT_Y;
                bool found = false;
                if(vehicle->getFrontCollision() && vehicle->getBackCollision())
                {
                    // The wheels stand on the road, which is smoother than looking for it.
                    Ogre::Vector3 foot[4];
                    found = true;
                    for(int w = 0; w < 4 && found; ++w)
                    {
                        const Ogre::SceneNode* wheel = car->getWheelNode(w);
                        found = wheel != NULL;
                        if(found)
                            foot[w] = wheel->getPosition() - car->getUpAxis() * vehicle->getVehicleSetup().mWheelRadius[w];
                    }
                    ground = (foot[0] + foot[1] + foot[2] + foot[3]) * 0.25f;
                    normal = (foot[0] - foot[3]).crossProduct(foot[1] - foot[2]);
                }
                else
                {
                    //original data is left hand
                    const Ogre::Ray below(Ogre::Vector3(bp.x, bp.y + 2.0f, -bp.z), Ogre::Vector3(0.0f, -200.0f, 0.0f));
                    short part = -1, triangle = -1;
                    found = mStaticMeshProcesser.performPointCollisionDetection(below, ground, part, triangle);
                    if(found)
                    {
                        Ogre::Vector3 a, b, c;
                        mStaticMeshProcesser.getGeoverts(part, triangle, a, c, b);
                        normal = (b - a).crossProduct(c - a);
                        normal.z = -normal.z;
                        ground.z = -ground.z;
                    }
                }
                if(!found || normal.normalise() < 0.0001f)
                    continue;
                if(normal.y < 0.0f)
                    normal = -normal;
                const float body[3] = {bp.x, bp.y, bp.z};
                const float turned[4] = {bq.w, bq.x, bq.y, bq.z};
                const float at[3] = {ground.x, ground.y, ground.z};
                const float up[3] = {normal.x, normal.y, normal.z};
                gx.drawCarShadow(car->getCharacterName(), body, turned, at, up);
            }
            for(size_t q = 0; q <= opponents; ++q)
            {
                PSBaseCar* car = &mModeContext.mGameState.getPlayerCar();
                if(q < opponents)
                    car = mModeContext.mGameState.getRival(q);
                if(!car)
                    continue;
                if(const Ogre::SceneNode* body = car->getModelNode())
                {
                    const Ogre::Vector3 bp = body->_getDerivedPosition();
                    const float carAt[3] = {bp.x, bp.y, bp.z};
                    gx.lightCar(carAt, q == opponents, !mModeContext.mGameState.isSandblasterTrack());
                }
                {
                    const PhysicsVehicle* vehicle = car->getPhysicsVehicle();
                    float arms[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                    for(int w = 0; vehicle && w < 4; ++w)
                        arms[w] = vehicle->getSuspensionHeight(w);
                    gx.setCarArms(arms);
                }
                for(int part = 0; part < 5; ++part)
                {
                    const Ogre::SceneNode* node = part == 0 ? car->getModelNode() : car->getWheelNode(part - 1);
                    if(!node)
                        continue;
                    const Ogre::Vector3 np = node->_getDerivedPosition();
                    const Ogre::Quaternion nq = node->_getDerivedOrientation();
                    const float partPos[3] = {np.x, np.y, np.z};
                    const float partRot[4] = {nq.w, nq.x, nq.y, nq.z};
                    gx.renderCarPart(car->getCharacterName(), part, partPos, partRot);
                }
            }
            if(mModeContext.getGameModeSwitcher()->getMode() == ModeRaceTimetrial && mTrialGhost.isVisible() && mModeContext.mGameState.getRaceStarted())
            {
                const float ghostAt[3] = {mGhostPoint.chassisPos.x, mGhostPoint.chassisPos.y, mGhostPoint.chassisPos.z};
                gx.lightCar(ghostAt, false, !mModeContext.mGameState.isSandblasterTrack());
                const float level[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                gx.setCarArms(level);
                for(int part = 0; part < 5; ++part)
                {
                    const Ogre::Vector3& gp = part == 0 ? mGhostPoint.chassisPos : mGhostPoint.wheelPos[part - 1];
                    const Ogre::Quaternion& gq = part == 0 ? mGhostPoint.chassisRot : mGhostPoint.wheelRot[part - 1];
                    const float partPos[3] = {gp.x, gp.y, gp.z};
                    const float partRot[4] = {gq.w, gq.x, gq.y, gq.z};
                    gx.renderCarPart(mTrialGhost.getCharacterName(), part, partPos, partRot);
                }
            }
            static unsigned int sRaceFrame = 0;
            if((++sRaceFrame % 300u) == 0u && sRaceFrame < 300u * 60u)
                for(size_t q = 0; q <= opponents; ++q)
                {
                    PSControllableCar* car = &mModeContext.mGameState.getPlayerCar();
                    if(q < opponents)
                        car = mModeContext.mGameState.getRival(q);
                    if(!car || !car->getModelNode())
                        continue;
                    const Ogre::Vector3 p = car->getModelNode()->getPosition();
                    WiiDebugLog("[FIELD] frame=%u %s pos=%.0f,%.0f,%.0f lap=%u lappos=%.3f\n", sRaceFrame,
                        car->getCharacterName().c_str(), p.x, p.y, p.z,
                        static_cast<unsigned int>(car->getCurrentLap()), static_cast<float>(car->getLapPosition()));
                }
        }
        gx.endScene();
        Ogre::SceneNode* arrow = mModeContext.mGameState.getArrowNode();
        if(arrow && !mModeContext.mGameState.getRaceFinished() && !mModeContext.mGameState.isStuntTrack() &&
           !mModeContext.mGameState.isFoxnhound1Track() && !mModeContext.mGameState.isFoxnhound2Track())
        {
            const Ogre::Quaternion& way = arrow->getOrientation();
            const float turn[4] = {way.w, way.x, way.y, way.z};
            gx.drawArrow(turn);
        }
        }
        {
        WiiProfile::Scope profile(WiiProfile::Hud);
        WiiFrontEnd::raceFrame(mModeContext.mGameState, static_cast<int>(mLapController.getTotalPosition(0)),
            static_cast<int>(mLapController.getTotalCars()), mStaticMeshProcesser);
        }
        WiiProfile::frame();
        gx.endFrame();
        gx.setFramePresentEnabled(false);
        // The first pictures of a track take long, as it is made ready for the card then. The countdown waits for that.
        if(mFramesShown < 4)
        {
            ++mFramesShown;
            if(mModeContext.getGameModeSwitcher()->getMode() != ModeRaceMulti)
                mModeContext.mGameState.resetBeforeStartTimer();
        }
    }
#endif

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_TRIVIAL, "[BaseRaceMode::frameStarted]: Exit");
}

void BaseRaceMode::frameRenderingQueued(const Ogre::FrameEvent& evt)
{

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_TRIVIAL, "[BaseRaceMode::frameRenderingQueued]: Enter");

#if !defined(WII_NATIVE_ASSET_PIPELINE)
    mUIRace->setMiscTextRight(Conversions::DMToString(static_cast<size_t>(mModeContext.mWindow->getAverageFPS())));
#endif

    customFrameRenderingQueuedDoBegining();

#if !defined(WII_NATIVE_ASSET_PIPELINE)
    if(mModeContext.getGameModeSwitcher()->getMode() != ModeRaceTimetrial)
    {
        beforeStartSequence();
    }
    else
    {
        if(!mModeContext.mGameState.getRaceStarted() && !mModeContext.mGameState.isGamePaused())
        {
            mModeContext.mGameState.getPlayerCar().raceStarted();
            mModeContext.mGameState.getPlayerCar().getLapUtils().resetLapTimer();
            mModeContext.mGameState.setRaceStarted(true);
        }
    }
#endif

#if defined(__ANDROID__)
    //arrow helpers
    if (mModeContext.mGameState.getBeforeStartTimerTime() > mModeContext.mGameState.getSTRRacecrud().getFloatValue("on-grid parameters", "set left start") * 1000.0f)
    {
        mUIRace->hideAllHelpers();
        mModeContext.mGameState.getArrowNodeHelperLeft()->setVisible(false);
        mModeContext.mGameState.getArrowNodeHelperRight()->setVisible(false);
        mModeContext.mGameState.getArrowNodeHelperBottom()->setVisible(false);
    }
#endif

    mModeContext.mInputHandler->capture();

    mModeContext.mTrayMgr->frameRenderingQueued(evt);

#if !defined(WII_NATIVE_ASSET_PIPELINE)
    mUIRace->setShowPausedPanel(mModeContext.mGameState.isGamePaused());
#endif

    if (!mModeContext.mTrayMgr->isDialogVisible())
    {
#if !defined(WII_NATIVE_ASSET_PIPELINE)
        if(!mModeContext.mGameState.isGamePaused())
            mUIRace->setEngineRPM(mWorld->getVehicle(&mModeContext.mGameState.getPlayerCar())->getCarEngine().getEngineRPM());
        mUIRace->setCarSpeed(mModeContext.mGameState.getPlayerCar().getAlignedVelocitySpeedometer());
        mUIRace->setCurrentLap(static_cast<unsigned short>(mModeContext.mGameState.getPlayerCar().getLapUtils().getCurrentLap()), static_cast<unsigned short>(mModeContext.mGameState.getLapsCount()));
        if(mModeContext.mGameState.getRaceStarted())
        {
            mUIRace->setCarGear(static_cast<unsigned char>(mWorld->getVehicle(&mModeContext.mGameState.getPlayerCar())->getCarEngine().getCurrentGear()));
        }
        else
        {
            mUIRace->setCarGear(1);
        }
        mUIRace->setCarPos(static_cast<unsigned char>(mLapController.getTotalPosition(0)), static_cast<unsigned char>(mLapController.getTotalCars()));

        mUIRace->hideAIDashboardCars();
        size_t currentPlayerLap = mModeContext.mGameState.getPlayerCar().getLapUtils().getCurrentLap();
        Ogre::Real currentPlayerLapPos = mModeContext.mGameState.getPlayerCar().getLapUtils().getLapPosition();
        mUIRace->setPlayerDashBoardSkin(mModeContext.mGameState);
        for(size_t q = 0; q < mModeContext.mGameState.getAICountInRace(); ++q)
        {
            mUIRace->setAIDashBoardSkin(mModeContext.mGameState, q, mModeContext.mGameState.getAICar(q).getCharacterName());
            mUIRace->setDashCarPos(q, currentPlayerLap, currentPlayerLapPos, mModeContext.mGameState.getAICar(q).getLapUtils().getCurrentLap(), mModeContext.mGameState.getAICar(q).getLapUtils().getLapPosition());
        }

        customFrameRenderingQueuedDo2DUI();

        if(mModeContext.mGameState.getRaceStarted())
        {
            if(mModeContext.mGameState.getPlayerCar().getLapUtils().getAfterFinishLinePassTime() < 3.0f && mModeContext.mGameState.getPlayerCar().getLapUtils().getCurrentLap() > 1)
            {
                mUIRace->setRaceTime(Tools::SecondsToString(mModeContext.mGameState.getPlayerCar().getLapUtils().getLastLapTime()));
            }
            else
            {
                mUIRace->setRaceTime(Tools::SecondsToString(mModeContext.mGameState.getPlayerCar().getLapUtils().getLapTime()));
            }
        }
        else
        {
            mUIRace->setRaceTime("00:00:00");
        }


#if SHOW_DETAILS_PANEL
        //mDetailsPanel->setParamValue(0, Ogre::StringConverter::toString(mCamera->getDerivedPosition().x));
        //mDetailsPanel->setParamValue(1, Ogre::StringConverter::toString(mCamera->getDerivedPosition().y));
        //mDetailsPanel->setParamValue(2, Ogre::StringConverter::toString(mCamera->getDerivedPosition().z));
        mDetailsPanel->setParamValue(0, Ogre::StringConverter::toString(mModeContext.mGameState.getPlayerCar().getModelNode()->getPosition().x));
        mDetailsPanel->setParamValue(1, Ogre::StringConverter::toString(mModeContext.mGameState.getPlayerCar().getModelNode()->getPosition().y));
        mDetailsPanel->setParamValue(2, Ogre::StringConverter::toString(mModeContext.mGameState.getPlayerCar().getModelNode()->getPosition().z));
        
        mDetailsPanel->setParamValue(4, "");//Ogre::StringConverter::toString(mModeContext.mGameState.getPlayerCar().getLinearVelocity().length()));
        mDetailsPanel->setParamValue(5, Ogre::StringConverter::toString(mModeContext.mGameState.getPlayerCar().getAlignedVelocity()));
        mDetailsPanel->setParamValue(6, "");//Ogre::StringConverter::toString(mModeContext.mGameState.getPlayerCar().getLateralVelocity()));
#if 0
        mDetailsPanel->setParamValue(4, Ogre::StringConverter::toString(mModeContext.mGameState.getAICar(0].getLinearVelocity().length()));
        mDetailsPanel->setParamValue(5, Ogre::StringConverter::toString(mModeContext.mGameState.getAICar(0].getAlignedVelocity()));
        mDetailsPanel->setParamValue(6, Ogre::StringConverter::toString(mModeContext.mGameState.getAICar(0].getLateralVelocity()));
#endif

        mDetailsPanel->setParamValue(8, mModeContext.mGameState.getPlayerCar().getFrontLWheelColliderString());
        mDetailsPanel->setParamValue(9, mModeContext.mGameState.getPlayerCar().getFrontRWheelColliderString());
        mDetailsPanel->setParamValue(10, mModeContext.mGameState.getPlayerCar().getBackLWheelColliderString());
        mDetailsPanel->setParamValue(11, mModeContext.mGameState.getPlayerCar().getBackRWheelColliderString());
#if 0
        mDetailsPanel->setParamValue(8, mModeContext.mGameState.getAICar(0].getFrontLWheelColliderString());
        mDetailsPanel->setParamValue(9, mModeContext.mGameState.getAICar(0].getFrontRWheelColliderString());
        mDetailsPanel->setParamValue(10, mModeContext.mGameState.getAICar(0].getBackLWheelColliderString());
        mDetailsPanel->setParamValue(11, mModeContext.mGameState.getAICar(0].getBackRWheelColliderString());
#endif

        mDetailsPanel->setParamValue(13, "");//Ogre::StringConverter::toString(mStaticMeshProcesser.getLongtitudeFriction(mModeContext.mGameState.getPlayerCar().getFrontLWheelColliderIndex())));
        mDetailsPanel->setParamValue(14, "");//Ogre::StringConverter::toString(mStaticMeshProcesser.getLongtitudeFriction(mModeContext.mGameState.getPlayerCar().getFrontRWheelColliderIndex())));
        mDetailsPanel->setParamValue(15, "");//Ogre::StringConverter::toString(mStaticMeshProcesser.getLongtitudeFriction(mModeContext.mGameState.getPlayerCar().getBackLWheelColliderIndex())));
        mDetailsPanel->setParamValue(16, "");//Ogre::StringConverter::toString(mStaticMeshProcesser.getLongtitudeFriction(mModeContext.mGameState.getPlayerCar().getBackRWheelColliderIndex())));
#if 0
        mDetailsPanel->setParamValue(13, Ogre::StringConverter::toString(mStaticMeshProcesser.getLongtitudeFriction(mModeContext.mGameState.getAICar(0].getFrontLWheelColliderIndex())));
        mDetailsPanel->setParamValue(14, Ogre::StringConverter::toString(mStaticMeshProcesser.getLongtitudeFriction(mModeContext.mGameState.getAICar(0].getFrontRWheelColliderIndex())));
        mDetailsPanel->setParamValue(15, Ogre::StringConverter::toString(mStaticMeshProcesser.getLongtitudeFriction(mModeContext.mGameState.getAICar(0].getBackLWheelColliderIndex())));
        mDetailsPanel->setParamValue(16, Ogre::StringConverter::toString(mStaticMeshProcesser.getLongtitudeFriction(mModeContext.mGameState.getAICar(0].getBackRWheelColliderIndex())));
#endif

        mDetailsPanel->setParamValue(18, "");//Ogre::StringConverter::toString(mStaticMeshProcesser.getLatitudeFriction(mModeContext.mGameState.getPlayerCar().getFrontLWheelColliderIndex())));
        mDetailsPanel->setParamValue(19, "");//Ogre::StringConverter::toString(mStaticMeshProcesser.getLatitudeFriction(mModeContext.mGameState.getPlayerCar().getFrontRWheelColliderIndex())));
        mDetailsPanel->setParamValue(20, "");//Ogre::StringConverter::toString(mStaticMeshProcesser.getLatitudeFriction(mModeContext.mGameState.getPlayerCar().getBackLWheelColliderIndex())));
        mDetailsPanel->setParamValue(21, "");//Ogre::StringConverter::toString(mStaticMeshProcesser.getLatitudeFriction(mModeContext.mGameState.getPlayerCar().getBackRWheelColliderIndex())));
#if 0
        mDetailsPanel->setParamValue(18, Ogre::StringConverter::toString(mStaticMeshProcesser.getLatitudeFriction(mModeContext.mGameState.getAICar(0].getFrontLWheelColliderIndex())));
        mDetailsPanel->setParamValue(19, Ogre::StringConverter::toString(mStaticMeshProcesser.getLatitudeFriction(mModeContext.mGameState.getAICar(0].getFrontRWheelColliderIndex())));
        mDetailsPanel->setParamValue(20, Ogre::StringConverter::toString(mStaticMeshProcesser.getLatitudeFriction(mModeContext.mGameState.getAICar(0].getBackLWheelColliderIndex())));
        mDetailsPanel->setParamValue(21, Ogre::StringConverter::toString(mStaticMeshProcesser.getLatitudeFriction(mModeContext.mGameState.getAICar(0].getBackRWheelColliderIndex())));
#endif

        mDetailsPanel->setParamValue(23, Ogre::StringConverter::toString(mModeContext.mGameState.getPlayerCar().getLapUtils().getLapPosition()));
        mDetailsPanel->setParamValue(24, Tools::SecondsToString(mModeContext.mGameState.getPlayerCar().getLapUtils().getLastLapTime()));
        mDetailsPanel->setParamValue(25, Tools::SecondsToString(mModeContext.mGameState.getPlayerCar().getLapUtils().getLapTime()));
        mDetailsPanel->setParamValue(26, Ogre::StringConverter::toString(mModeContext.mGameState.getPlayerCar().getLapUtils().getCurrentLap()));
        mDetailsPanel->setParamValue(27, Ogre::StringConverter::toString(mLapController.getTotalPosition(0)));
        mDetailsPanel->setParamValue(28, Ogre::StringConverter::toString(mModeContext.mGameState.getPlayerCar().getPhysicsVehicle()->getCarEngine().getCurrentGear()));
        mDetailsPanel->setParamValue(29, Ogre::StringConverter::toString(mModeContext.mGameState.getPlayerCar().getPhysicsVehicle()->getCarEngine().getEngineRPM()));
#endif
#endif
    }

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_TRIVIAL, "[BaseRaceMode::frameRenderingQueued]: Exit");
}

void BaseRaceMode::beforeStartSequence()
{
    if( !mModeContext.mGameState.getRaceStarted() && 
        mModeContext.mGameState.getBeforeStartTimerTime() > mModeContext.mGameState.getSTRRacecrud().getFloatValue("on-grid parameters", "ready left start") * 1000.0f && 
        !mModeContext.mGameState.isGamePaused())
    {
        mUIRace->setRearViewMirrorPanelShow(false);
        mUIRace->hideAllStart();
        mUIRace->showBeforeStart1();
#ifndef NO_OPENAL
        mModeContext.mSoundsProcesser.playBeforeStart1();
#endif
    }

    if(!mModeContext.mGameState.getRaceStarted() && 
        mModeContext.mGameState.getBeforeStartTimerTime() > mModeContext.mGameState.getSTRRacecrud().getFloatValue("on-grid parameters", "set left start") * 1000.0f && 
        !mModeContext.mGameState.isGamePaused())
    {
        mUIRace->hideAllStart();
        mUIRace->showBeforeStart2();
#ifndef NO_OPENAL
        mModeContext.mSoundsProcesser.playBeforeStart2();
#endif
    }

    if(!mModeContext.mGameState.getRaceStarted() && 
        mModeContext.mGameState.getBeforeStartTimerTime() > mModeContext.mGameState.getSTRRacecrud().getFloatValue("on-grid parameters", "go left start") * 1000.0f && 
        !mModeContext.mGameState.isGamePaused())
    {
        mUIRace->hideAllStart();
        mUIRace->showBeforeStart3();
#ifndef NO_OPENAL
        mModeContext.mSoundsProcesser.playBeforeStart3();
#endif

        mModeContext.mGameState.getPlayerCar().raceStarted();
        for(size_t q = 0; q < mModeContext.mGameState.getAICountInRace(); ++q)
        {
            mModeContext.mGameState.getAICar(q).raceStarted();
        }

        customFrameRenderingQueuedDoRaceStarted();

        //reset lap timer before race started (for every human player include self, and ai)
        mModeContext.mGameState.getPlayerCar().getLapUtils().resetLapTimer();
        for(int q = 0; q < mModeContext.mGameState.getMaxMultiplayerHumans(); ++q)
        {
            mModeContext.mGameState.getMultiplayerCarHuman(q).getLapUtils().resetLapTimer();
        }
        for(size_t q = 0; q < mModeContext.mGameState.getAICountInRace(); ++q)
        {
            mModeContext.mGameState.getAICar(q).getLapUtils().resetLapTimer();
        }

        mModeContext.mGameState.setRaceStarted(true);
    }

    if(mModeContext.mGameState.getBeforeStartTimerTime() > (mModeContext.mGameState.getSTRRacecrud().getFloatValue("on-grid parameters", "go left start") * 1000.0f + mModeContext.mGameState.getSTRRacecrud().getFloatValue("on-grid parameters", "go left length") * 1000.0f) && !mModeContext.mGameState.isGamePaused())
    {
        mUIRace->hideAllStart();

        if(mModeContext.mGameState.getMirrorEnabled() && !mModeContext.mGameState.getRaceFinished())
        {
            mUIRace->setRearViewMirrorPanelShow(true);
        }
    }
}

void BaseRaceMode::timeStepBefore(Physics * physics)
{
    Ogre::SceneNode* playerNode = mModeContext.mGameState.getPlayerCar().getModelNode();
    if(!playerNode)
    {
#if defined(WII) || defined(__wii__)
        WiiDebugLog("[RACE] timeStepBefore: player model node is null, skipping frame\n");
#endif
        return;
    }

    Ogre::Vector3 playerPos = playerNode->getPosition();

    Ogre::Vector3 playerDir = mModeContext.mGameState.getPlayerCar().getForwardAxis();

#ifndef NO_OPENAL
    mModeContext.mSoundsProcesser.setListenerPos(playerPos, mModeContext.mGameState.getPlayerCar().getUpAxis(), playerDir);
    if(!mModeContext.mGameState.isGamePaused())
    {
        if(mModeContext.mMusicProcessor.isPaused())
        {
            mModeContext.mMusicProcessor.play();
        }

        if(mModeContext.mSoundsProcesser.getListenerGain() == 0.0f)
        {
            mModeContext.mSoundsProcesser.setListenerGain(1.0f);
        }
    }
    else
    {
        if(!mModeContext.mMusicProcessor.isPaused())
        {
            mModeContext.mMusicProcessor.pause();
        }

        if(mModeContext.mSoundsProcesser.getListenerGain() == 1.0f)
        {
            mModeContext.mSoundsProcesser.setListenerGain(0.0f);
        }
    }
#endif

    if(!mModeContext.mGameState.getRaceFinished())
        mModeContext.mGameState.getPlayerCar().getLapUtils().checkCheckPoints(playerPos, mModeContext.mGameState.getSpeedCheatUsed());

#if defined(WII) || defined(__wii__)
    if(mModeContext.mGameState.getPlayerCar().getLapUtils().hasLapData() && mModeContext.mGameState.getArrowNode())
        mModeContext.mGameState.getArrowNode()->setOrientation(mModeContext.mGameState.getPlayerCar().getLapUtils().getArrowOrientation(playerPos, playerDir));
#else
    mModeContext.mGameState.getArrowNode()->setOrientation(mModeContext.mGameState.getPlayerCar().getLapUtils().getArrowOrientation(playerPos, playerDir));
#endif

    if(!mModeContext.mGameState.isGamePaused())
    {
        mModeContext.mGameState.getPlayerCar().processFrameBeforePhysics(mStaticMeshProcesser, mModeContext.mGameState.getRaceStarted());

        for(size_t q = 0; q < mModeContext.mGameState.getAICountInRace(); ++q)
        {
            Ogre::SceneNode* aiNode = mModeContext.mGameState.getAICar(q).getModelNode();
            if(!aiNode)
            {
#if defined(WII) || defined(__wii__)
                continue;
#endif
            }
            else if(!mModeContext.mGameState.getRaceFinished())
            {
                mModeContext.mGameState.getAICar(q).getLapUtils().checkCheckPoints(aiNode->getPosition(), false);
            }

            mModeContext.mGameState.getAICar(q).processFrameBeforePhysics(mStaticMeshProcesser, mModeContext.mGameState.getRaceStarted());
        }

        customFrameStartedDoProcessFrameBeforePhysics();
    }

    mLapController.calculateLapPositions();
}

void BaseRaceMode::timeStepAfter(Physics * physics)
{
    if(!mModeContext.mGameState.isGamePaused())
    {
#if defined(WII_NATIVE_ASSET_PIPELINE)
        WiiParticles::step();

        // Only the three nearest opponents throw up dust in the next step.
        const size_t kDusty = 3;
        const Ogre::SceneNode* playerNode = mModeContext.mGameState.getPlayerCar().getModelNode();
        size_t nearest[kDusty];
        Ogre::Real distance[kDusty];
        size_t found = 0;
        for(size_t q = 0; playerNode && q < mModeContext.mGameState.getRivalCount(); ++q)
        {
            PSControllableCar* car = mModeContext.mGameState.getRival(q);
            if(!car)
                continue;
            car->setRaisesDust(false);
            if(!car->getModelNode())
                continue;
            const Ogre::Real d = car->getModelNode()->getPosition().squaredDistance(playerNode->getPosition());
            size_t at = found < kDusty ? found++ : kDusty;
            for(; at > 0 && distance[at - 1] > d; --at)
                if(at < kDusty)
                {
                    distance[at] = distance[at - 1];
                    nearest[at] = nearest[at - 1];
                }
            if(at < kDusty)
            {
                distance[at] = d;
                nearest[at] = q;
            }
        }
        for(size_t q = 0; q < found; ++q)
            mModeContext.mGameState.getRival(nearest[q])->setRaisesDust(true);
#endif
        mModeContext.mGameState.getPlayerCar().processSounds();
        processSounds();
    }


    if(mModeContext.getGameModeSwitcher()->getMode() == ModeRaceTimetrial)
    {
        if(!mModeContext.mGameState.isGamePaused() && mModeContext.mGameState.getRaceStarted())
        {
            Ogre::Real lapTime = mModeContext.mGameState.getPlayerCar().getLapUtils().getLapTimer().getMilliseconds() / 1000.0f;
            GhostPos ghostPos(mModeContext.mGameState.getPlayerCar());
            mTrialGhost.storePoint(ghostPos, lapTime);

            if(mTrialGhost.isVisible() && mModeContext.mGameState.getGhostEnabled())
            {
                GhostPos ghostPoint = mTrialGhost.getInterpolatedPoint(lapTime);
#if defined(WII_NATIVE_ASSET_PIPELINE)
                mGhostPoint = ghostPoint;
#else
                if(mGhostVisible)
                {
                    mGhost.repositionVehicle(ghostPoint.chassisPos, ghostPoint.chassisRot, ghostPoint.wheelPos, ghostPoint.wheelRot);
                    if(mModeContext.mGameState.getGhostVisibility())
                    {
                        mGhost.setVisibility(true);
                    }
                }
                if(mGhostUserVisible)
                {
                    mGhostUser.repositionVehicle(ghostPoint.chassisPos, ghostPoint.chassisRot, ghostPoint.wheelPos, ghostPoint.wheelRot);
                    if(mModeContext.mGameState.getGhostVisibility())
                    {
                        mGhostUser.setVisibility(true);
                    }
                }

                if(!mModeContext.mGameState.getGhostVisibility())
                {
                    mGhost.setVisibility(false);
                    mGhostUser.setVisibility(false);
                }
#endif
            }
        }
    }

    customFrameStartedDoProcessFrameAfterPhysics();
}


#if defined(__ANDROID__)
void BaseRaceMode::reloadTextures()
{
    TEXLoader().load(mModeContext.mGameState.getPFLoaderData(), "data/deii", "d3d2display1_m_1.tex", "OriginalParticle", mModeContext.mGameState.getX2LUTs(), mModeContext.mGameState.getX4LUTs());
    TEXLoader().load(mModeContext.mGameState.getPFLoaderData(), "data/misc", "arrow_m_3.tex", "OriginalArrow", mModeContext.mGameState.getX2LUTs(), mModeContext.mGameState.getX4LUTs());

    mModeContext.mGameState.getPlayerCar().reloadTextures(mModeContext.mGameState);

    for(size_t q = 0; q < mModeContext.mGameState.getAICountInRace(); ++q)
    {
        mModeContext.mGameState.getAICar(q).reloadTextures(mModeContext.mGameState);
    }

    std::string pfFolderName = mModeContext.mGameState.getSTRPowerslide().getBaseDir(mModeContext.mGameState.getTrackName());
    mStaticMeshProcesser.loadTextures(mModeContext.mGameState, mModeContext.mGameState.getPFLoaderData(), pfFolderName, mModeContext.mGameState.getGamma(), mModeContext.mGameState.getDoUpscale(), NULL);

    mUIRace->reloadTextures(mModeContext.mGameState);
}
#endif

void BaseRaceMode::processSounds()
{
    //customProcessCollision(triIndex);

#ifndef NO_OPENAL
    //surface sound
    bool isSoundPlay = false;
    if(mModeContext.mGameState.getPlayerCar().getPhysicsVehicle()->getFrontCollision() || mModeContext.mGameState.getPlayerCar().getPhysicsVehicle()->getBackCollision())
    {
        //if(mModeContext.mGameState.getPlayerCar().getAcceleration() || mModeContext.mGameState.getPlayerCar().getBrake())
        {
            char backLWheel = mModeContext.mGameState.getPlayerCar().getPhysicsVehicle()->getWheelBackLTerrainIndex();
            if(backLWheel != -1)
            {
                isSoundPlay = true;
                Ogre::Real velDiff = Ogre::Math::Abs(
                    Ogre::Math::Abs(mModeContext.mGameState.getPlayerCar().getPhysicsVehicle()->getWheelBackLVelocity()) - 
                    Ogre::Math::Abs(mModeContext.mGameState.getPlayerCar().getPhysicsVehicle()->getAlignedVelocitySpeedometer())
                    );
                
                mModeContext.mSoundsProcesser.playSurface(backLWheel, velDiff, Ogre::Math::Abs(mModeContext.mGameState.getPlayerCar().getPhysicsVehicle()->getAlignedVelocitySpeedometer()));
            }
        }
    }
    if(!isSoundPlay)
    {
        mModeContext.mSoundsProcesser.stopSoundSurfaces();
    }
#if 0
    //surface crash sound
    Ogre::Vector3 playerVel = mModeContext.mGameState.getPlayerCar().getLinearVelocitySpeedometer();
    Ogre::Real playerVelDiff = playerVel.distance(mModeContext.mGameState.getPLayerCarPrevVel());
    mModeContext.mGameState.setPLayerCarPrevVel(playerVel);
    if(playerVelDiff > 10.0f)
    {
        if(mModeContext.mGameState.getPlayerCar().checkFrontCollision() || mModeContext.mGameState.getPlayerCar().checkRearCollision() || mModeContext.mGameState.getPlayerCar().checkChassisCollision())
        {

            unsigned char collisionSurface = 0;

            if(mModeContext.mGameState.getPlayerCar().checkFrontCollision())
            {
                collisionSurface = mModeContext.mGameState.getPlayerCar().getFrontLWheelColliderIndex();
            }

            if(mModeContext.mGameState.getPlayerCar().checkRearCollision())
            {
                collisionSurface = mModeContext.mGameState.getPlayerCar().getBackLWheelColliderIndex();
            }

            if(mModeContext.mGameState.getPlayerCar().checkChassisCollision())
            {
                collisionSurface = mModeContext.mGameState.getPlayerCar().getChassisColliderIndex();
            }

            mModeContext.mSoundsProcesser.playSurfaceCrash(collisionSurface);
        }
    }

    //ai with player crash sounds
    for(size_t q = 0; q < mModeContext.mGameState.getAICountInRace(); ++q)
    {
        if(mModeContext.mGameState.getPlayerCar().isCollideChassis(mModeContext.mGameState.getAICar(q)))
        {
            Ogre::Vector3 aiVel = mModeContext.mGameState.getAICar(q).getLinearVelocitySpeedometer();
            Ogre::Real velDiff = playerVel.distance(aiVel);
            if(velDiff > 20.0f && velDiff <= 50.0f)
            {
                mModeContext.mSoundsProcesser.playCrash1();
                break;
            }
            else if(velDiff > 50.0f)
            {
                mModeContext.mSoundsProcesser.playCrash2();
                break;
            }
            
        }
    }
#endif
#endif
}

void BaseRaceMode::loadResources()
{
    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::loadResources]: Enter");

#if defined(__ANDROID__)
    LOGI("BaseApp[loadResources]: Begin"); 
#endif

    Ogre::ResourceGroupManager::getSingleton().createResourceGroup(TEMP_RESOURCE_GROUP_NAME);

    //http://ogre3d.org/forums/viewtopic.php?f=2&t=54469
    //mModeContext.mTrayMgr->showLoadingBar(2, 2);
    //Ogre::ResourceGroupManager::getSingleton().initialiseAllResourceGroups();

    Ogre::ResourceGroupManager::getSingleton().addResourceGroupListener(this);

    Ogre::ResourceGroupManager::getSingleton().initialiseResourceGroup("Popular");
    Ogre::ResourceGroupManager::getSingleton().loadResourceGroup("Popular");

    Ogre::ResourceGroupManager::getSingleton().removeResourceGroupListener(this);


    //mModeContext.mTrayMgr->hideLoadingBar();

#if defined(__ANDROID__)
    LOGI("BaseApp[loadResources]: End"); 
#endif

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[BaseRaceMode::loadResources]: Exit");
}

void BaseRaceMode::resourceGroupScriptingStarted(const Ogre::String& groupName, size_t scriptCount)
{
}

void BaseRaceMode::scriptParseEnded(const Ogre::String& scriptName, bool skipped)
{
}

void BaseRaceMode::resourceGroupLoadStarted(const Ogre::String& groupName, size_t resourceCount)
{
}

void BaseRaceMode::resourceLoadEnded()
{
}

void BaseRaceMode::unloadResources()
{

    mUIRace->setRearViewMirrorPanelMaterial("BaseWhite");
    mUIRace->setRearViewMirrorPanelShow(false);

    //deinit sounds of system

    //clear sounds of cars as well
    mModeContext.mGameState.getPlayerCar().deinitSounds();
    for(size_t q = 0; q < mModeContext.mGameState.getAICountInRace(); ++q)
        mModeContext.mGameState.getAICar(q).deinitSounds();

    customUnloadResources();

#ifndef NO_OPENAL
    mModeContext.mSoundsProcesser.stopSounds();
#endif

    Ogre::ParticleSystemManager::getSingleton().removeAllTemplates();

    Ogre::ResourceGroupManager::getSingleton().clearResourceGroup("Popular");

    Ogre::ResourceGroupManager::getSingleton().destroyResourceGroup(TEMP_RESOURCE_GROUP_NAME);

    //Ogre::MaterialManager::getSingleton().removeUnreferencedResources();
    //Ogre::MaterialManager::getSingleton().initialise();
}

void BaseRaceMode::onLapFinished()
{
    GameState& gameState = mModeContext.getGameState();

    size_t lap = gameState.getPlayerCar().getLapUtils().getCurrentLap() - 1;

    if(lap <= gameState.getLapsCount() || mModeContext.getGameModeSwitcher()->getMode() == ModeRaceTimetrial)
    {
        Ogre::Real lastLapTime = gameState.getPlayerCar().getLapUtils().getLastLapTime();
        std::string time = Tools::SecondsToString(lastLapTime);
        std::string lapS = Conversions::DMToString(lap);
#if defined(WII_NATIVE_ASSET_PIPELINE)
        if(mModeContext.getGameModeSwitcher()->getMode() == ModeRaceTimetrial)
        {
            const bool best = lap > 1 && lastLapTime <= gameState.getPlayerCar().getLapUtils().getBestLapTime();
            WiiFrontEnd::message((best ? std::string("BEST LAP     ") : "LAP " + lapS + "     ") + time);
        }
        else if(lap >= 1 && lap < gameState.getLapsCount())
            WiiFrontEnd::message((lap + 1 == gameState.getLapsCount() ? std::string("LAST LAP     ") : "LAP " + lapS + "     ") + time);
#endif
        mUIRace->addMiscPanelText("Lap finished " + Ogre::String(lapS) + ": [" + Ogre::String(time) + "]", gameState.getSTRPowerslide().getTrackTimeTrialColor(gameState.getTrackName()));

        if(mModeContext.getGameModeSwitcher()->getMode() == ModeRaceTimetrial)
        {
            Ogre::Real bestLapTime = gameState.getPlayerCar().getLapUtils().getBestLapTime();
            std::string bestTime = Tools::SecondsToString(bestLapTime);
            mUIRace->setMiscText(bestTime);
            mUIRace->setShowMiscText(true);

#if defined(WII_NATIVE_ASSET_PIPELINE)
            mTrialGhost.lapFinished(bestLapTime, gameState.getDataDir(), gameState.isSupercar(), gameState.getPlayerCar().getCharacterName());
            WiiDebugLog("[TRIAL] lap %u last=%.2f best=%.2f\n", static_cast<unsigned int>(lap), static_cast<float>(lastLapTime), static_cast<float>(bestLapTime));
#else
            if(gameState.getGhostEnabled())
            {
                bool isBestBeaten = mTrialGhost.lapFinished(bestLapTime, gameState.getDataDir(), gameState.isSupercar(), mGhostUser.getCharacterName());
                if(mTrialGhost.isVisible())
                {
                    if(isBestBeaten)
                    {
                        mGhostVisible = false;
                        mGhostUserVisible = true;
                        mGhost.setVisibility(false);
                        mGhostUser.setVisibility(true);
                    }
                    else
                    {
                        if(!mGhostUserVisible)
                        {
                            mGhostVisible = true;
                            mGhost.setVisibility(true);
                        }
                    }
                }
            }

#endif

            if (gameState.isLugeTrack())
            {
                gameState.getPlayerCar().getPhysicsVehicle()->repositionToStart();
            }
        }
    }

    
    if(mModeContext.getGameModeSwitcher()->getMode() != ModeRaceTimetrial)
    {
        //race finished
        if(lap == gameState.getLapsCount())
        {
            gameState.resetAfterFinishTimer();

            std::string totalTime = Tools::SecondsToString(gameState.getPlayerCar().getLapUtils().getTotalTime());
            mUIRace->addMiscPanelText("Race finished: [" + Ogre::String(totalTime) + "]", gameState.getSTRPowerslide().getTrackTimeTrialColor(gameState.getTrackName()));

            gameState.getPlayerCar().setDisableMouse(false);
            mCamera->setPosition(mModeContext.mGameState.getSTRPowerslide().getFinishCameraPos(gameState.getTrackName()));
            mUIRace->setRearViewMirrorPanelShow(false);
            mUIRace->setVisibleFinishSign(true, mLapController.getTotalPosition(0));
            mModeContext.mGameState.setRaceFinished(true);

            //update hiscores
            {
                bool isBestBeaten = gameState.updateHiscores(
                    gameState.getPlayerCar().getCharacterName(),
                    gameState.getPlayerName(),
                    gameState.getPlayerCar().getLapUtils().getBestLapTime());

                if(isBestBeaten)
                {
                    std::string bestTime = Tools::SecondsToString(gameState.getPlayerCar().getLapUtils().getBestLapTime());
#if defined(WII_NATIVE_ASSET_PIPELINE)
                    WiiFrontEnd::message("NEW TRACK RECORD     " + bestTime);
#endif
                    mUIRace->addMiscPanelText("Track record updated: [" + bestTime + "]", Ogre::ColourValue::Red);
                }
            }
        }
    }
}

void BaseRaceMode::preRenderTargetUpdate(const Ogre::RenderTargetEvent& evt)
{
    if(evt.source == mModeContext.mWindow)//for arrow
    {
#if SHOW_DETAILS_PANEL
        mDetailsPanel->show();
#endif
    }
    else//rear view mirror
    {
#if SHOW_DETAILS_PANEL
        mDetailsPanel->hide();
#endif
        //http://www.ogre3d.org/forums/viewtopic.php?t=45499
        if(mCameraMan->getCameraPositionType() != CameraPosition_Bumper)
            mModeContext.mGameState.getPlayerCar().setVisibility(false);

        mModeContext.mGameState.getPlayerCar().setParticlesVisibility(false);

        mUIRace->setVisibleTachoNeedleAndPointer(false);
    }
}

void BaseRaceMode::postRenderTargetUpdate(const Ogre::RenderTargetEvent& evt)
{
    if(evt.source == mModeContext.mWindow)//for arrow
    {
    }
    else//rear view mirror
    {
        if(mCameraMan->getCameraPositionType() != CameraPosition_Bumper)
            mModeContext.mGameState.getPlayerCar().setVisibility(true);

        mModeContext.mGameState.getPlayerCar().setParticlesVisibility(true);

        mUIRace->setVisibleTachoNeedleAndPointer(true);
    }
}

void BaseRaceMode::preViewportUpdate(const Ogre::RenderTargetViewportEvent& evt)
{
    if(evt.source == mViewPortCarUI)//for arrow
    {
#if SHOW_DETAILS_PANEL
        mDetailsPanel->show();
#endif
        mModeContext.mGameState.getArrowNode()->setVisible(false);
        mUIRace->setVisible(true);
    }
    if(evt.source == mViewPortScene)//for arrow
    {
#if SHOW_DETAILS_PANEL
        mDetailsPanel->hide();
#endif
        if( !mModeContext.mGameState.isStuntTrack()         &&
            !mModeContext.mGameState.isFoxnhound1Track()    &&
            !mModeContext.mGameState.isFoxnhound2Track()
            )
            mModeContext.mGameState.getArrowNode()->setVisible(true);

        mUIRace->setVisible(false);
    }
}
