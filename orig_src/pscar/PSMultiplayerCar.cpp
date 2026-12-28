
#include "PSMultiplayerCar.h"

#include <algorithm>
#include <cmath>

#include "../customs/MovableText.h"

#include "../physics/Physics.h"
#include "../physics/PhysicsVehicle.h"

PSMultiplayerCar::PSMultiplayerCar() :
    mCurrentLap(0), mLapPosition(0.0f)
{
}

void PSMultiplayerCar::initModel(    lua_State * pipeline, 
                            const GameState& gameState,
                            Ogre::SceneManager* sceneMgr, Ogre::SceneNode* mainNode,
                            ModelsPool* modelsPool,
                            Physics * world,
                            const std::string& characterName,
                            InitialVehicleSetup& initialVehicleSetup,
                            bool isPossesCamera,
                            const std::string& humanName, bool isHuman)
{
    mLastTimeOfUpdate = 0;

    PSPlayerCar::initModel(pipeline, gameState, sceneMgr, mainNode, modelsPool, world, characterName, 
        initialVehicleSetup,
        isPossesCamera);

#if !defined(WII_NATIVE_ASSET_PIPELINE)//there WiiFrontEnd writes the names
    if(isHuman)
    {
        mPlayerTitle = std::make_shared<Ogre::MovableText>("Title", humanName, "SdkTrays/Caption", 5.0f);
        mPlayerTitle->setTextAlignment(Ogre::MovableText::H_CENTER, Ogre::MovableText::V_ABOVE);
        mPlayerTitle->setLocalTranslation(Ogre::Vector3(0.0f, 10.0f, 0.0f));
        mModelNode->attachObject(mPlayerTitle.get());
    }
#endif

    mPhysicsVehicle->setVehicleType(AIVehicle);
}

void PSMultiplayerCar::clear()
{
    mWorld->removeListener(this);

    PSPlayerCar::clear();

    mPlayerTitle.reset();
}

void PSMultiplayerCar::setModelImpulse(const Ogre::Vector3& linear, const Ogre::Vector3& angular)
{
    if(mModelNode)
    {
        setLinearImpulse(linear);
        setAngularImpulse(angular);
    }
}

#if defined(WII_NATIVE_ASSET_PIPELINE)
void PSMultiplayerCar::follow(const Ogre::Vector3& pos, const Ogre::Quaternion& rot, const Ogre::Vector3& linear, const Ogre::Vector3& angular, Ogre::uint64 timestamp)
{
    const Ogre::Real sum = pos.x + pos.y + pos.z + rot.w + rot.x + rot.y + rot.z + linear.x + linear.y + linear.z + angular.x + angular.y + angular.z;
    if(timestamp <= mLastTimeOfUpdate || !mPhysicsVehicle || !(sum - sum == 0.0f))
        return;
    // From 50 ms between consoles to 350 ms from the PC version.
    const Ogre::Real seconds = Ogre::Math::Clamp((timestamp - mLastTimeOfUpdate) / 1000.0f, 0.03f, 0.5f);
    const bool first = mLastTimeOfUpdate == 0;
    mLastTimeOfUpdate = timestamp;

    const InitialVehicleSetup& setup = mPhysicsVehicle->getVehicleSetup();
    Ogre::Vector3 off = pos - setup.mCarGlobalPos;
    if(first || off.length() > 60.0f)
    {
        repositionVehicle(pos, rot);
        setModelImpulse(linear, angular);
        return;
    }
    // Enough extra speed to be where it should be in this many seconds. A step moves a car by impulse * scale / mass.
    const Ogre::Real within = std::max(seconds, 0.2f);
    off.z = -off.z;//original data is left hand
    setModelImpulse(linear + off * (setup.mChassisMass / (60.0f * within * std::max(setup.mVelocityScale, 0.01f))), angular);

    // The short way round, and close enough to a true slerp for the few degrees there are.
    const Ogre::Quaternion& now = setup.mCarRot;
    const Ogre::Real part = std::min(seconds * 5.0f, 0.6f);
    const Ogre::Real side = now.w * rot.w + now.x * rot.x + now.y * rot.y + now.z * rot.z < 0.0f ? -part : part;
    Ogre::Quaternion turned(now.w * (1.0f - part) + rot.w * side, now.x * (1.0f - part) + rot.x * side,
        now.y * (1.0f - part) + rot.y * side, now.z * (1.0f - part) + rot.z * side);
    const Ogre::Real size = std::sqrt(turned.w * turned.w + turned.x * turned.x + turned.y * turned.y + turned.z * turned.z);
    if(size > 0.001f)
        mInitialVehicleSetup.mCarRot = Ogre::Quaternion(turned.w / size, turned.x / size, turned.y / size, turned.z / size);
}
#endif

void PSMultiplayerCar::removeFromScene(Ogre::SceneManager* sceneMgr)
{
    //remove bullet objects
    clear();

    //remove title
    mPlayerTitle.reset();

    //remove ogre objects
    if(mModelNode)
    {
        
        if(Ogre::SceneNode * parent = mModelNode->getParentSceneNode())
        {
            parent->removeAndDestroyChild(mModelNode->getName());
        }
    }

    for(size_t q = 0; q < 4; ++q)
    {
        if(mWheelNodes[q])
        {
            if(Ogre::SceneNode * parent = mWheelNodes[q]->getParentSceneNode())
            {
                parent->removeAndDestroyChild(mWheelNodes[q]->getName());
            }
        }

        if(mWheelEntitys[q])
        {
            sceneMgr->destroyEntity(mWheelEntitys[q]);
        }
    }

    if(mModelEntity[0])
        sceneMgr->destroyEntity(mModelEntity[0]);

    if(mParticleNodeWheelBackL)
    {
        if(Ogre::SceneNode * parent = mParticleNodeWheelBackL->getParentSceneNode())
        {
            parent->removeAndDestroyChild(mParticleNodeWheelBackL->getName());
        }
    }

    if(mParticleNodeWheelBackR)
    {
        if(Ogre::SceneNode * parent = mParticleNodeWheelBackR->getParentSceneNode())
        {
            parent->removeAndDestroyChild(mParticleNodeWheelBackR->getName());
        }
    }

    if(mWheelBackLParticle)
    {
        sceneMgr->destroyParticleSystem(mWheelBackLParticle);
    }

    if(mWheelBackRParticle)
    {
        sceneMgr->destroyParticleSystem(mWheelBackRParticle);
    }


    //other clearing
    deinitSounds();
}

