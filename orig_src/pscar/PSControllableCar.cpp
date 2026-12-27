
#include "PSControllableCar.h"

#include "../mesh/StaticMeshProcesser.h"
#include "../physics/Physics.h"
#include "../physics/PhysicsVehicle.h"

#include "../GameState.h"

#include "../CameraMan.h"
#include "../tools/Conversions.h"

#ifndef NO_OPENAL
    #include "../sound/SoundSource.h"
#endif

#include "../tools/OgreTools.h"

#if defined(WII) || defined(__wii__)
#include "../WiiDebugLog.h"
#include "../../wii_stubs/OGRE/WiiParticles.h"
#endif

namespace
{
    const float defaultLowPitch = 0.25f;
    const float defaultMidPitch = 0.15f;
    const float defaultHighPitch = 0.5f;

    const float carMaxSpeed = 300.0f;

    const float psCarMass = 45.0f;
    const float psInvCarMass = 1.0f / psCarMass;
}

Ogre::NameGenerator PSControllableCar::nameGenMaterialsParticles("Scene/Material/Particles/Name");

PSControllableCar::PSControllableCar() :
    mIsDisableMouse(true),
    mCameraMan(NULL),
    mBrakeEnabled(false),
    mAccelEnabled(false)
{
}

void PSControllableCar::initModel(  lua_State * pipeline, 
                                    const GameState& gameState,
                                    Ogre::SceneManager* sceneMgr, Ogre::SceneNode* mainNode,
                                    ModelsPool* modelsPool,
                                    Physics * world,
                                    const std::string& characterName,
                                    InitialVehicleSetup& initialVehicleSetup,
                                    bool isPossesCamera,
                                    bool isAI)
{
    mIsDisableMouse = true;
    mBrakeEnabled = false;
    mAccelEnabled = false;
#if defined(__ANDROID__)
    if(!isAI)
        mAccelEnabled = true;
#endif

    mParticles = gameState.getParticles();

    PSBaseCar::initModel(pipeline, gameState, sceneMgr, mainNode, modelsPool, world, characterName, 
        initialVehicleSetup,
        isAI);

#if defined(WII) || defined(__wii__)
    mIsPossesCamera = isPossesCamera;
    mRaisesDust = !isAI;//for opponents BaseRaceMode picks the nearest
    if(!mModelNode || !mPhysicsVehicle)
    {
        WiiDebugLog("[MODEL] PSControllableCar::initModel Wii bypass tail (no model/physics)\n");
        return;
    }
    WiiDebugLog("[MODEL] PSControllableCar::initModel Wii skip particle tail\n");
    return;
#endif

#if 0
    //debug impulse
    {
        mManual =  sceneMgr->createManualObject(); 

        mManual->begin("BaseWhiteNoLighting", Ogre::RenderOperation::OT_LINE_LIST); 

        mManual->position(Ogre::Vector3::ZERO);
        mManual->position(Ogre::Vector3::ZERO);

        mManual->end(); 
        mManual->setCastShadows(false);
        mModelNode->attachObject(mManual);
    }
#endif

    {
        //steering params
        //todo

        //sound params
        std::vector<std::string> freqLow = getCarArrayValueParameter("", "frequency 0");
        std::vector<std::string> freqMid = getCarArrayValueParameter("", "frequency 1");
        std::vector<std::string> freqHigh = getCarArrayValueParameter("", "frequency 2");
        std::vector<std::string> volLow = getCarArrayValueParameter("", "volume 0");
        std::vector<std::string> volMid = getCarArrayValueParameter("", "volume 1");
        std::vector<std::string> volHigh = getCarArrayValueParameter("", "volume 2");

#if defined(WII) || defined(__wii__)
        const size_t expected = 11;
        if(freqLow.size() < expected || freqMid.size() < expected || freqHigh.size() < expected ||
           volLow.size() < expected || volMid.size() < expected || volHigh.size() < expected)
        {
            WiiDebugLog("[MODEL] PSControllableCar::initModel invalid spline array sizes, using defaults\n");
            freqLow.assign(expected, "1.0");
            freqMid.assign(expected, "1.0");
            freqHigh.assign(expected, "1.0");
            volLow.assign(expected, "0.2");
            volMid.assign(expected, "0.2");
            volHigh.assign(expected, "0.2");
        }
#endif
        assert(freqLow.size() == 11);
        assert(freqMid.size() == 11);
        assert(freqHigh.size() == 11);
        assert(volLow.size() == 11);
        assert(volMid.size() == 11);
        assert(volHigh.size() == 11);

        float hscale0 = getCarParameter("", "frequency 0 hscale", true);
        float hscale1 = getCarParameter("", "frequency 1 hscale", true);
        float hscale2 = getCarParameter("", "frequency 2 hscale", true);

        mPitchValueLow.clear();
        mPitchValueMid.clear();
        mPitchValueHigh.clear();
        mGainValueLow.clear();
        mGainValueMid.clear();
        mGainValueHigh.clear();

        for(size_t q = 0; q < 11; ++q)
        {
            float val;
            if(!Conversions::DMFromString(freqLow[q], val)) val = defaultLowPitch;
            mPitchValueLow.addPoint(static_cast<float>(q) * 1000.0f, val * hscale0);

            if(!Conversions::DMFromString(freqMid[q], val)) val = defaultMidPitch;
            mPitchValueMid.addPoint(static_cast<float>(q) * 1000.0f, val * hscale1);

            if(!Conversions::DMFromString(freqHigh[q], val)) val = defaultHighPitch;
            mPitchValueHigh.addPoint(static_cast<float>(q) * 1000.0f, val * hscale2);

            if(!Conversions::DMFromString(volLow[q], val)) val = 0.2f;
            mGainValueLow.addPoint(static_cast<float>(q) * 1000.0f, val);

            if(!Conversions::DMFromString(volMid[q], val)) val = 0.2f;
            mGainValueMid.addPoint(static_cast<float>(q) * 1000.0f, val);

            if(!Conversions::DMFromString(volHigh[q], val)) val = 0.2f;
            mGainValueHigh.addPoint(static_cast<float>(q) * 1000.0f, val);
        }
    }

    mIsPossesCamera = isPossesCamera;

    mWheelBackLParticle = sceneMgr->createParticleSystem(nameGenNodes.generate(), "Particle/Wheel");
    mWheelBackRParticle = sceneMgr->createParticleSystem(nameGenNodes.generate(), "Particle/Wheel");

    const Ogre::Vector2& fogStartEnd = gameState.getSTRPowerslide().getFogStartEnd(gameState.getTrackName());
    bool isFogEnabled = fogStartEnd.x >= 1000000.0f ? false : true;

    mParticleMaterialName = nameGenMaterialsParticles.generate();

    if(!isFogEnabled)
    {
        CloneMaterial(  mParticleMaterialName, 
                        "Test/Particle", 
                        std::vector<Ogre::String>(), 
                        1.0f,
                        TEMP_RESOURCE_GROUP_NAME);
    }
    else
    {
        Ogre::MaterialPtr newMatParticle = CloneMaterial(  mParticleMaterialName, 
                        "Test/ParticleFog", 
                        std::vector<Ogre::String>(), 
                        1.0f,
                        TEMP_RESOURCE_GROUP_NAME);

        const Ogre::ColourValue& skyColor = gameState.getSTRPowerslide().getTrackSkyColor(gameState.getTrackName());

        //newMatParticle->setFog(true, Ogre::FOG_LINEAR, skyColor, 0.0f, fogStartEnd.x, fogStartEnd.y);
    }

    mWheelBackLParticle->setMaterialName(mParticleMaterialName);
    mWheelBackRParticle->setMaterialName(mParticleMaterialName);

    mParticleNodeWheelBackL = sceneMgr->getRootSceneNode()->createChildSceneNode(nameGenNodes.generate());
    mParticleNodeWheelBackL->attachObject(mWheelBackLParticle);

    mParticleNodeWheelBackR = sceneMgr->getRootSceneNode()->createChildSceneNode(nameGenNodes.generate());
    mParticleNodeWheelBackR->attachObject(mWheelBackRParticle);
}


void PSControllableCar::processFrameBeforePhysics(const StaticMeshProcesser& processer, bool isRaceStarted)
{
    processSounds();

#if defined(WII) || defined(__wii__)
    raiseDust(isRaceStarted);
    return;
#endif

    Ogre::Vector3 carUpVector = mInitialVehicleSetup.mCarRot * Ogre::Vector3::UNIT_Y;
    Ogre::Real upProjY = Ogre::Vector3::UNIT_Y.dotProduct(carUpVector);

    Ogre::Real speedometerVel = getAlignedVelocitySpeedometer();
    Ogre::Real wheelVel = getWheelBackLVelocity();

    //wheels rotation by engine addition
    if( (mAccelEnabled || mBrakeEnabled) &&
        isRaceStarted && 
        mPhysicsVehicle->getCarEngine().getCurrentGear() != 0 &&
        ( speedometerVel > 10.0f || wheelVel > 10.0f))
    {
        if(!mParticles.empty())
        {
            adjustWheelsParticles(mInitialVehicleSetup.mCarRot);
        }
    }
    else
    {
        mWheelBackLParticle->setEmitting(false);
        mWheelBackRParticle->setEmitting(false);
    }

}

#if defined(WII) || defined(__wii__)
// The same rules as the PC code around it, with WiiParticles in place of OGRE's particle systems.
void PSControllableCar::raiseDust(bool isRaceStarted) const
{
    if(!mRaisesDust || !isRaceStarted || !mPhysicsVehicle)
        return;
    // The PC version asks for the pedals, which only the player's car has, so its opponents never raise dust.
    // Here they do while they are in gear and moving.
    if(!mIsAI && !mAccelEnabled && !mBrakeEnabled)
        return;
    if(mPhysicsVehicle->getCarEngine().getCurrentGear() == 0 ||
        (getAlignedVelocitySpeedometer() <= 10.0f && getWheelBackLVelocity() <= 10.0f))
        return;

    const Ogre::Quaternion& rot = mInitialVehicleSetup.mCarRot;
    const Ogre::Real radius = mInitialVehicleSetup.mWheelRadius[0];
    const Ogre::Real rate = mPhysicsVehicle->isNitro() ? 200.0f : 41.0f;
    for(int q = 0; q < 2; ++q)//back right, back left
    {
        const bool touches = q == 0 ? mPhysicsVehicle->getWheelBackRCollision() : mPhysicsVehicle->getWheelBackLCollision();
        const int surface = q == 0 ? mPhysicsVehicle->getWheelBackRTerrainIndex() : mPhysicsVehicle->getWheelBackLTerrainIndex();
        if(!mWheelNodes[q] || !touches || surface < 0 || surface >= static_cast<int>(mParticles.size()) || !mParticles[surface].isVisible)
            continue;
        const Ogre::Real velocity = q == 0 ? mPhysicsVehicle->getWheelBackRVelocity() : mPhysicsVehicle->getWheelBackLVelocity();
        Ogre::Vector3 position = mWheelNodes[q]->getPosition();
        position.y -= radius / 1.5f;
        position -= rot * (Ogre::Vector3::NEGATIVE_UNIT_Z * radius);
        const Ogre::Vector3 direction = rot * Ogre::Vector3(0.0f, 1.0f, velocity < 0.0f ? -0.1f : 0.1f);
        WiiParticles::emit(!mIsAI, surface, position, direction, rate);
    }
}
#endif

void PSControllableCar::processCamera(GameState& gameState)
{
    if(mCameraMan && mIsPossesCamera)
    {
        if(mCameraMan->getCameraPositionType() == CameraPosition_Bumper)
        {
            setVisibility(false);
        }
        else
        {
            setVisibility(true);
        }

        if(mIsDisableMouse)
        {
            Ogre::Camera* cam = mCameraMan->getCamera();
            if(cam)
            {
                cam->setAutoTracking(false);
                mCameraMan->setYawPitchDist(mInitialVehicleSetup,
                    gameState.getGlobalLight(), gameState.getShadowLight());
            }
        }
        else
        {
            Ogre::Camera* cam = mCameraMan->getCamera();
            if(cam)
            {
                cam->setAutoTracking(true, mModelNode);
            }
        }
        
    }
}

void PSControllableCar::adjustWheelsParticles(const Ogre::Quaternion& rot)
{
    Ogre::Vector3 wheelBackLPos = mWheelNodes[1]->getPosition();
    Ogre::Vector3 wheelBackRPos = mWheelNodes[0]->getPosition();
    Ogre::Vector3 particlesShift = rot * (Ogre::Vector3::NEGATIVE_UNIT_Z * mInitialVehicleSetup.mWheelRadius[0]);
    Ogre::Vector3 particlesDirL = rot * Ogre::Vector3(0.0f, 1.0f, 0.1f);
    Ogre::Vector3 particlesDirR = rot * Ogre::Vector3(0.0f, 1.0f, 0.1f);
    wheelBackLPos.y -= mInitialVehicleSetup.mWheelRadius[0] / 1.5f;
    wheelBackRPos.y -= mInitialVehicleSetup.mWheelRadius[0] / 1.5f;
    wheelBackLPos -= particlesShift;
    wheelBackRPos -= particlesShift;
    mParticleNodeWheelBackL->setPosition(wheelBackLPos);
    mParticleNodeWheelBackR->setPosition(wheelBackRPos);

    char terrainIndexL = mPhysicsVehicle->getWheelBackLTerrainIndex();
    char terrainIndexR = mPhysicsVehicle->getWheelBackRTerrainIndex();

    if(terrainIndexL != - 1 && terrainIndexR != - 1)
    {
        Ogre::Real wheelBackLVelocitySign = Ogre::Math::Sign(mPhysicsVehicle->getWheelBackLVelocity());
        Ogre::Real wheelBackRVelocitySign = Ogre::Math::Sign(mPhysicsVehicle->getWheelBackRVelocity());
        particlesDirL.z *= wheelBackLVelocitySign;
        particlesDirR.z *= wheelBackRVelocitySign;

        const Particle& particleL = mParticles[terrainIndexL];
        const Particle& particleR = mParticles[terrainIndexR];
        
        mWheelBackLParticle->setEmitting(   mPhysicsVehicle->getWheelBackLCollision()   && 
                                            (mAccelEnabled || mBrakeEnabled)    &&
                                            particleL.isVisible
                                            );

        mWheelBackRParticle->setEmitting(   mPhysicsVehicle->getWheelBackRCollision()   && 
                                            (mAccelEnabled || mBrakeEnabled)    &&
                                            particleR.isVisible
                                            );

        mWheelBackLParticle->getEmitter(0)->setColour(particleL.rgb1);
        mWheelBackRParticle->getEmitter(0)->setColour(particleR.rgb1);

        mWheelBackLParticle->getEmitter(0)->setDirection(particlesDirL);
        mWheelBackRParticle->getEmitter(0)->setDirection(particlesDirR);
        //mWheelBackLParticle->getEmitter(0)->setParticleVelocity(linearVel);
        //mWheelBackRParticle->getEmitter(0)->setParticleVelocity(linearVel);
        //if(linearVel > 10.0f || linearVel < -10.0f)
        if(!mPhysicsVehicle->isNitro())
        {
            //Ogre::Real emmisionRate = mParticlesEmmisionRate.getVal(rotAngleAddition);
            Ogre::Real emmisionRate = 1.0f;//Ogre::Math::Abs(rotAngleAddition);
            mWheelBackLParticle->getEmitter(0)->setEmissionRate(emmisionRate + 40.0f);
            mWheelBackRParticle->getEmitter(0)->setEmissionRate(emmisionRate + 40.0f);
        }
        else
        {
            mWheelBackLParticle->getEmitter(0)->setEmissionRate(200.0f);
            mWheelBackRParticle->getEmitter(0)->setEmissionRate(200.0f);
        }

        Ogre::MaterialPtr particleMaterial = Ogre::MaterialManager::getSingleton().getByName(mParticleMaterialName);
        Ogre::TextureUnitState * stateParticle = particleMaterial->getTechnique(0)->getPass(0)->getTextureUnitState(0);
        stateParticle->setTextureScale(8.0f, 8.0f);

        //snow? (1st row left to right)[left 4 samples]
        if(particleL.index == 0)
        {
            stateParticle->setTextureScroll(-7.0f / 16.0f, -7.0f / 16.0f);
            //stateParticle->setTextureScroll(-5.0f / 16.0f, -7.0f / 16.0f);
            //stateParticle->setTextureScroll(-3.0f / 16.0f, -7.0f / 16.0f);
            //stateParticle->setTextureScroll(-1.0f / 16.0f, -7.0f / 16.0f);
        }

        //(2nd row left to right)[left 4 samples]
        if(particleL.index == 1)
        {
            stateParticle->setTextureScroll(-7.0f / 16.0f, -5.0f / 16.0f);
            //stateParticle->setTextureScroll(-5.0f / 16.0f, -5.0f / 16.0f);
            //stateParticle->setTextureScroll(-3.0f / 16.0f, -5.0f / 16.0f);
            //stateParticle->setTextureScroll(-1.0f / 16.0f, -5.0f / 16.0f);
        }

        //(3rd row left to right)[left 4 samples]
        if(particleL.index == 2)
        {
            stateParticle->setTextureScroll(-7.0f / 16.0f, -3.0f / 16.0f);
            //stateParticle->setTextureScroll(-5.0f / 16.0f, -3.0f / 16.0f);
            //stateParticle->setTextureScroll(-3.0f / 16.0f, -3.0f / 16.0f);
            //stateParticle->setTextureScroll(-1.0f / 16.0f, -3.0f / 16.0f);
        }

        //mud (4th row left to right)[left 4 samples]
        if(particleL.index == 3)
        {
            stateParticle->setTextureScroll(-7.0f / 16.0f, -1.0f / 16.0f);
            //stateParticle->setTextureScroll(-5.0f / 16.0f, -1.0f / 16.0f);
            //stateParticle->setTextureScroll(-5.0f / 16.0f, -1.0f / 16.0f);
            //stateParticle->setTextureScroll(-3.0f / 16.0f, -1.0f / 16.0f);
        }

        //(2nd row left to right)[right 4 samples]
        //stateParticle->setTextureScroll(1.0f / 16.0f, -5.0f / 16.0f);
        //stateParticle->setTextureScroll(3.0f / 16.0f, -5.0f / 16.0f);
        //stateParticle->setTextureScroll(5.0f / 16.0f, -5.0f / 16.0f);
        //stateParticle->setTextureScroll(7.0f / 16.0f, -5.0f / 16.0f);
    }
    else
    {
        mWheelBackLParticle->setEmitting(false);
        mWheelBackRParticle->setEmitting(false);
    }

}

void PSControllableCar::setParticlesVisibility(bool isVisible)
{
    if (mWheelBackLParticle) mWheelBackLParticle->setVisible(isVisible);
    if (mWheelBackRParticle) mWheelBackRParticle->setVisible(isVisible);
}

void PSControllableCar::processSounds()
{

    Ogre::Vector3 pos = mModelNode->getPosition();

    Ogre::Real engineRPM = mWorld->getVehicle(this)->getCarEngine().getEngineRPM();

#ifndef NO_OPENAL
    if(!mIsAI)
    {
        mEngLow->setPosition(pos.x, pos.y, pos.z);
        mEngMid->setPosition(pos.x, pos.y, pos.z);
        mEngHigh->setPosition(pos.x, pos.y, pos.z);

        mEngLow->setPitch(mPitchValueLow.getVal(engineRPM) * 0.5f);
        mEngLow->setGain(mGainValueLow.getVal(engineRPM) * mMasterGain);

        mEngMid->setPitch(mPitchValueMid.getVal(engineRPM) * 0.5f);
        mEngMid->setGain(mGainValueMid.getVal(engineRPM) * mMasterGain);

        mEngHigh->setPitch(mPitchValueHigh.getVal(engineRPM));
        mEngHigh->setGain(mGainValueHigh.getVal(engineRPM) * mMasterGain);
    }
    else
    {
        mEngHigh->setPosition(pos.x, pos.y, pos.z);
        mEngHigh->setPitch(mPitchValueHigh.getVal(engineRPM));
        mEngHigh->setGain(0.5f * mMasterGain);
    }



    if(!mIsAI && mEngLow->getSourceState() == SoundSource::Stopped)
    {
        mEngLow->setPitch(defaultLowPitch);
        mEngLow->startPlaying();
    }

    if(!mIsAI && mEngMid->getSourceState() == SoundSource::Stopped)
    {
        mEngMid->setPitch(defaultMidPitch);
        mEngMid->startPlaying();
    }

    if(mEngHigh->getSourceState() == SoundSource::Stopped)
    {
        mEngHigh->setPitch(defaultHighPitch);
        mEngHigh->startPlaying();
    }
#endif
}
