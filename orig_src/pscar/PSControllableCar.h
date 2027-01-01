#ifndef PSCONTROLLABLECAR
#define PSCONTROLLABLECAR

#include "../includes/OgreInclude.h"
#include "PSBaseCar.h"

#include "../tools/LinearController.h"

#include "../gamelogic/LapUtils.h"

#include "../tools/Tools.h"

#include "PSCarEngine.h"

class CameraMan;

class PSControllableCar : public PSBaseCar
{
public:
    PSControllableCar();

    virtual ~PSControllableCar(){}

    virtual void initModel( lua_State * pipeline, 
                            const GameState& gameState,
                            Ogre::SceneManager* sceneMgr, Ogre::SceneNode* mainNode,
                            ModelsPool* modelsPool,
                            Physics * world,
                            const std::string& characterName,
                            InitialVehicleSetup& initialVehicleSetup,
                            bool isPossesCamera,
                            bool isAI = true);

    void setCameraMan(CameraMan * cameraMan){mCameraMan = cameraMan;}

    virtual void processFrameBeforePhysics(const StaticMeshProcesser& processer, bool isRaceStarted);

    virtual void processCamera(GameState& gameState) override;

    void setAcceleration(bool isEnable){mAccelEnabled = isEnable;}
    bool getAcceleration() const{return mAccelEnabled;} // multiplayer

    void setBrake(bool isEnable){mBrakeEnabled = isEnable;}
    bool getBrake() const {return mBrakeEnabled;} // multiplayer

    bool getAcceleration(){return mAccelEnabled;}
    bool getBrake(){return mBrakeEnabled;}

    LapUtils& getLapUtils(){return mLapUtils;}
    const LapUtils& getLapUtils()const{return mLapUtils;}

    size_t getCurrentLap() const override {return mLapUtils.getCurrentLap();}
    Ogre::Real getLapPosition() const override {return mLapUtils.getLapPosition();}

    bool getDisableMouse() const {return mIsDisableMouse;}
    void setDisableMouse(bool disableMouse) {mIsDisableMouse = disableMouse ;}

    void setParticlesVisibility(bool isVisible);

    void processSounds();

#if defined(WII) || defined(__wii__)
    void setRaisesDust(bool raises){mRaisesDust = raises;}
#endif

protected:

    LinearController<float> mPitchValueLow;
    LinearController<float> mPitchValueMid;
    LinearController<float> mPitchValueHigh;
    LinearController<float> mGainValueLow;
    LinearController<float> mGainValueMid;
    LinearController<float> mGainValueHigh;

    


private:

    LapUtils mLapUtils;

    bool mIsDisableMouse;
    bool mIsPossesCamera;

protected:

    Ogre::ParticleSystem* mWheelBackLParticle = NULL;// a car driven over the network has none
    Ogre::ParticleSystem* mWheelBackRParticle = NULL;// a car driven over the network has none

    Ogre::SceneNode* mParticleNodeWheelBackL = NULL;// a car driven over the network has none
    Ogre::SceneNode* mParticleNodeWheelBackR = NULL;// a car driven over the network has none

private:

    std::vector<Particle> mParticles;

    Ogre::String mParticleMaterialName;

    static Ogre::NameGenerator nameGenMaterialsParticles;

    void adjustWheelsParticles(const Ogre::Quaternion& rot);

#if defined(WII) || defined(__wii__)
    bool mRaisesDust;
    void raiseDust(bool isRaceStarted) const;
#endif

protected:

    bool mBrakeEnabled;
    bool mAccelEnabled;

    CameraMan * mCameraMan;

};

#endif