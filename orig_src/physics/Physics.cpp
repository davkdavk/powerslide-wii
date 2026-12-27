
#include "Physics.h"

#include "../mesh/StaticMeshProcesser.h"

#include "PhysicsVehicle.h"
#include "PhysicsVehicleAI.h"

#include "../listeners/PhysicsListener.h"
#include "../WiiProfile.h"

#include "../WiiDebugLog.h"
#include "../../wii_stubs/OGRE/WiiGXRenderer.h"
#if defined(WII_PHYSICS_TEST)
#include <ogc/system.h>
#include "../tools/Randomizer.h"
#endif


Physics::Physics(StaticMeshProcesser * meshProesser)
    : 
    mMeshProesser(meshProesser),
    mTimeStep(-1),
    mTimeStep2(0),
    mAfterStartCounter(0)
{}

Physics::~Physics()
{
    WiiDebugLogHold(false);
}

#if defined(WII_PHYSICS_TEST)
// Two builds can be compared when nothing in a race depends on the clock. With a
// number in sd:/physics_test.txt that many steps run per frame, the random numbers
// always start from the same seed, and a hash of the state of every car is printed.
bool Physics::repeatableTimeStep(GameState& gameState)
{
    static int sStepsPerFrame = -1;
    static unsigned int sBefore = 0, sSteps = 0;
    static Ogre::uint32 sHash = 2166136261u;
    if(sStepsPerFrame < 0)
    {
        sStepsPerFrame = 0;
        if(FILE* f = fopen("sd:/physics_test.txt", "rb"))
        {
            if(fscanf(f, "%d", &sStepsPerFrame) != 1)
                sStepsPerFrame = 0;
            fclose(f);
        }
    }
    if(sStepsPerFrame <= 0)
        return false;

    const bool started = gameState.getRaceStarted();
    if(started && sSteps == 0)
        Randomizer::GetInstance().InitSeed(1);
    for(int q = 0; q < sStepsPerFrame; ++q)
    {
        if(!started && sBefore == 120)
            break;
        internalTimeStep(gameState);
        for(vehicles::const_iterator i = mVehicles.begin(); i != mVehicles.end(); ++i)
        {
            const InitialVehicleSetup& setup = i->second->getVehicleSetup();
            const Ogre::Vector3 linear = i->second->getLinearImpulse(), angular = i->second->getAngularImpulse();
            const float state[13] = {setup.mCarGlobalPos.x, setup.mCarGlobalPos.y, setup.mCarGlobalPos.z,
                setup.mCarRot.w, setup.mCarRot.x, setup.mCarRot.y, setup.mCarRot.z,
                linear.x, linear.y, linear.z, angular.x, angular.y, angular.z};
            Ogre::uint32 bits[13];
            memcpy(bits, state, sizeof(bits));
            for(int w = 0; w < 13; ++w)
                sHash = (sHash ^ bits[w]) * 16777619u;
        }
        if(!started)
        {
            ++sBefore;
            continue;
        }
        if(++sSteps % 20 == 0)
        {
            const Ogre::Vector3 pos = gameState.getPlayerCar().getModelNode()->getPosition();
            Ogre::uint32 bits[3];
            memcpy(bits, &pos.x, sizeof(bits));
            SYS_Report("[TRACE] step=%u hash=%08x player=%08x,%08x,%08x (%.2f,%.2f,%.2f)\n", sSteps, (unsigned)sHash,
                (unsigned)bits[0], (unsigned)bits[1], (unsigned)bits[2], pos.x, pos.y, pos.z);
        }
    }
    return true;
}
#endif

void Physics::timeStep(GameState& gameState)
{
    WiiProfile::Scope profile(WiiProfile::Physics);
#if defined(WII_PHYSICS_TEST)
    if(repeatableTimeStep(gameState))
        return;
#endif
#if defined(WII) || defined(__wii__)
    // One step for each picture the TV shows. Counting time instead drifts against the TV, and then
    // some pictures move the cars twice and others not at all.
    mTimeStep2 = static_cast<Ogre::int32>(WiiGX::Renderer::retraces());
    if(mTimeStep < 0 || mTimeStep2 - mTimeStep > 6 || mTimeStep - mTimeStep2 > 2)
        mTimeStep = mTimeStep2 - 1;
    if(mTimeStep2 <= mTimeStep)
        mTimeStep2 = mTimeStep + 1;
#else
    Ogre::Real timeFromStartSeconds = mTimer.getMilliseconds() / 1000.0f;

    mTimeStep2 = static_cast<Ogre::int32>(timeFromStartSeconds * 60.0f + 1.0f);

    if(mTimeStep2 - mTimeStep > 15 || mTimeStep2 < mTimeStep)
        mTimeStep = mTimeStep2 - 15;
#endif

    if(mTimeStep < mTimeStep2)
    {
        do
        {
            internalTimeStep(gameState);
            ++mTimeStep;
        }while(mTimeStep < mTimeStep2);
    }
}

void Physics::internalTimeStep(GameState& gameState)
{
    // A pause is a good time to write the log to the card.
    WiiDebugLogHold(!gameState.isGamePaused());
    WiiProfile::count(WiiProfile::Steps);
    {
        WiiProfile::Scope profile(WiiProfile::Listeners);
        for (physicsListener::iterator i = mListeners.begin(), j = mListeners.end(); i != j; ++i)
        {
            (*i)->timeStepBefore(this);
        }
    }

    if(!gameState.isGamePaused())
    {
        //process physics
        for (vehicles::iterator i = mVehicles.begin(), j = mVehicles.end(); i != j; ++i)
        {
            (*i).second->timeStep(gameState);
            (*i).first->processCamera(gameState);
        }

        //process collisions
        for (vehicles::iterator i = mVehicles.begin(), j = mVehicles.end(); i != j; ++i)
        {
               if(gameState.getRaceStarted())
                    processCarsCollisions((*i).second.get());
        }

        //process impulse weighter
        for (vehicles::iterator i = mVehicles.begin(), j = mVehicles.end(); i != j; ++i)
        {
            if(gameState.getRaceStarted())
            {
                processCollisionsImpulseWeighter((*i).second.get());
            }
            else
            {
                if((*i).second->getVehicleType() == AIVehicle)
                    (*i).second->getCarEngine().setEngineRPM(8000.0f);
                (*i).second->zeroImpulses();
            }
        }

        //process listeners
        for (vehicles::iterator i = mVehicles.begin(), j = mVehicles.end(); i != j; ++i)
        {
            if(gameState.getRaceStarted())
            {
                for (physicsListener::iterator ii = mListeners.begin(), jj = mListeners.end(); ii != jj; ++ii)
                {
                    (*ii)->timeStepForVehicle((*i).second.get(), mVehicles);
                }
            }
        }

        if(gameState.getRaceStarted())
            ++mAfterStartCounter;
    }

    WiiProfile::Scope profile(WiiProfile::Listeners);
    // in multiplayer removeListener called
    for (int index = mListeners.size() - 1; index >=0; --index)
    {
        mListeners[index]->timeStepAfter(this);
    }

}

PhysicsVehicle* Physics::addVehicle(InitialVehicleSetup& initialVehicleSetup, PSBaseVehicle * vehiclePtr,
                        Ogre::SceneNode *wheelNodes[InitialVehicleSetup::mWheelsAmount], Ogre::SceneNode *chassis,
                        InputType type,
                        bool isAI,
                        bool isUltraInsane)
{
    PhysicsVehicle* ret = NULL;

    vehicles::const_iterator found = mVehicles.find(vehiclePtr);

    if(found == mVehicles.end())
    {
        CommonIncludes::shared_ptr<PhysicsVehicle> vehicle;
        if(isAI)
            vehicle = std::make_shared<PhysicsVehicleAI>(this, mMeshProesser, initialVehicleSetup, wheelNodes, chassis, itKeyboard, static_cast<PSAICar*>(vehiclePtr), isUltraInsane);
        else
            vehicle = std::make_shared<PhysicsVehicle>(this, mMeshProesser, initialVehicleSetup, wheelNodes, chassis, type);
        ret = vehicle.get();
        mVehicles.insert(std::make_pair(vehiclePtr, vehicle));
    }

    return ret;
}

void Physics::removeVehicle(PSBaseVehicle * vehiclePtr)
{
    vehicles::const_iterator found = mVehicles.find(vehiclePtr);
    mVehicles.erase(found);
}

const PhysicsVehicle * Physics::getVehicle(PSBaseVehicle * vehiclePtr) const
{
    const PhysicsVehicle * ret = NULL;
    vehicles::const_iterator found = mVehicles.find(vehiclePtr);
    if(found != mVehicles.end())
        ret = (*found).second.get();
    return ret;
}

PhysicsVehicle * Physics::getVehicle(PSBaseVehicle * vehiclePtr)
{
    PhysicsVehicle * ret = NULL;
    vehicles::const_iterator found = mVehicles.find(vehiclePtr);
    if(found != mVehicles.end())
        ret = (*found).second.get();
    return ret;
}

void Physics::addListener(PhysicsListener* listener)
{
    mListeners.push_back(listener);
}

void Physics::removeListener(PhysicsListener* listener)
{
    physicsListener::const_iterator found = std::find(mListeners.begin(), mListeners.end(), listener);
    if(found != mListeners.end())
        mListeners.erase(found);
}

void Physics::processCarsCollisions(PhysicsVehicle* vehicle)
{
    for (vehicles::iterator i = mVehicles.begin(), j = mVehicles.end(); i != j; ++i)
    {
        if((*i).second.get() != vehicle)//don`t collide with yourself
        {
            Ogre::Matrix3 carRotMatrix;
            Ogre::Vector3 carARotX;//original data is left hand
            Ogre::Vector3 carARotZ;//original data is left hand
            Ogre::Vector3 carBRotZ;//original data is left hand

            vehicle->getVehicleSetup().mCarRot.ToRotationMatrix(carRotMatrix);
            carARotX = Ogre::Vector3(carRotMatrix[0][0], carRotMatrix[1][0], -carRotMatrix[2][0]);
            carARotZ = Ogre::Vector3(-carRotMatrix[0][2], -carRotMatrix[1][2], carRotMatrix[2][2]);

            (*i).second->getVehicleSetup().mCarRot.ToRotationMatrix(carRotMatrix);
            carBRotZ = Ogre::Vector3(-carRotMatrix[0][2], -carRotMatrix[1][2], carRotMatrix[2][2]);

            Ogre::Vector3 cogAGlobal(vehicle->getVehicleSetup().mCOGGlobal);
            cogAGlobal.z = -cogAGlobal.z;//original data is left hand

            Ogre::Vector3 cogBGlobal((*i).second->getVehicleSetup().mCOGGlobal);
            cogBGlobal.z = -cogBGlobal.z;//original data is left hand

            Ogre::Real collisionRadiusDiff = (*i).second->getVehicleSetup().mCollisionRadius + 
                vehicle->getVehicleSetup().mCollisionRadius - 2.0f + 1.0f;

            Ogre::Vector3 cogDiff(cogBGlobal - cogAGlobal);
            Ogre::Vector3 cogDiffAbs(Ogre::Math::Abs(cogDiff.x), 
                Ogre::Math::Abs(cogDiff.y), 
                Ogre::Math::Abs(cogDiff.z));

            if( collisionRadiusDiff >= cogDiffAbs.x &&
                collisionRadiusDiff >= cogDiffAbs.y &&
                collisionRadiusDiff >= cogDiffAbs.z &&
                collisionRadiusDiff * collisionRadiusDiff > cogDiff.squaredLength()
                )
            {
                Ogre::Real collisionRadiusDiffMore = (*i).second->getVehicleSetup().mCollisionRadius + 
                vehicle->getVehicleSetup().mCollisionRadius - 6.0f - 2.0f + 1.0f;
                collisionRadiusDiffMore *= collisionRadiusDiffMore;

                Ogre::Vector3 cogDiffSub = Ogre::Vector3::ZERO;
                Ogre::Vector3 cogDiffAdd = Ogre::Vector3::ZERO;
                Ogre::Real distance = 0.0f;
                Ogre::uint32 threshold = 0;
                Ogre::int8 counter = 0;

                Ogre::Vector3 aVal;
                Ogre::Vector3 bVal;
                do
                {
                    switch(counter)
                    {
                    case 0:
                        aVal = cogAGlobal - carARotZ * -3.0f;
                        bVal = cogBGlobal - carBRotZ * -3.0f;
                        break;
                    case 1:
                        bVal = cogBGlobal - carBRotZ * 3.0f;
                        break;
                    case 2:
                        aVal = cogAGlobal - carARotZ * 3.0f;
                        break;
                    case 3:
                        bVal = cogBGlobal - carBRotZ * -3.0f;
                        break;
                    default:
                        break;
                    }

                    Ogre::Vector3 diff(bVal - aVal);
                    Ogre::Real sqLength = diff.squaredLength();
                    if(sqLength < collisionRadiusDiffMore)
                    {
                        cogDiffSub -= cogDiff * -0.5f;

                        if(sqLength > distance)
                            distance = collisionRadiusDiffMore - sqLength;

                        ++threshold;
                        cogDiffAdd += (cogDiff * -1.0f / Ogre::Math::Sqrt(sqLength));
                    }

                    ++counter;
                }while(counter < 4);

                if(threshold > 0)
                {
                    cogDiffSub *= 1.0f / static_cast<float>(threshold);
                    cogDiffAdd.normalise();

                    Ogre::Vector3 impulseDiff((*i).second->getLinearImpulse() - vehicle->getLinearImpulse());

                    Ogre::Real velocity = impulseDiff.dotProduct(cogDiffAdd);
                    if(velocity < 0.0f) velocity = 0.0f;

                    Ogre::Real impulseDiffReciprocalLen = impulseDiff.squaredLength();
                    if(impulseDiffReciprocalLen > 0.0f)
                        impulseDiffReciprocalLen = 1.0f / Ogre::Math::Sqrt(impulseDiffReciprocalLen);
                    impulseDiff.normalise();

                    Ogre::Real velocityMul = velocity * impulseDiffReciprocalLen * 0.7f;
                    cogDiffAdd = cogDiffAdd * (1.0f - velocityMul) + impulseDiff * velocityMul;
                    cogDiffAdd.normalise();

                    Ogre::Real vdv = mCollisionVDV.getPoint(velocity);
                    Ogre::Real ddv = mCollisionDDV.getPoint(distance) * vdv;
                    Ogre::Real dd = mCollisionDD.getPoint(distance) + ddv;
                    Ogre::Real finalImpulse = mCollisionVV.getPoint(velocity) + dd;
                    if(finalImpulse > 100.0f) finalImpulse = 100.0f;

                    Ogre::Vector3 impulseLinear = cogDiffAdd * finalImpulse;
                    vehicle->adjustImpulseInc(cogDiffSub, impulseLinear);
                    vehicle->setCollisionSteeringAdditionalParam(carARotX.dotProduct(impulseLinear) * 0.02f);
                }
            }

        }
    }
}

void Physics::processCollisionsImpulseWeighter(PhysicsVehicle* vehicle)
{
    vehicle->setSlipStreamFactor(0.0f);

    for (vehicles::iterator i = mVehicles.begin(), j = mVehicles.end(); i != j; ++i)
    {
        if((*i).second.get() != vehicle)//don`t collide with yourself
        {
            Ogre::Vector3 carAPos(vehicle->getVehicleSetup().mCarGlobalPos);
            carAPos.z = -carAPos.z;//original data is left hand

            Ogre::Vector3 carBPos((*i).second->getVehicleSetup().mCarGlobalPos);
            carBPos.z = -carBPos.z;//original data is left hand

            Ogre::Vector3 posDiff(carBPos - carAPos);

            if(posDiff.squaredLength() < 4225.0f)
            {
                Ogre::Real posDiffLen = posDiff.length();
                Ogre::Real carBImpulseLen = (*i).second->getLinearImpulse().length();
                Ogre::Real impulseWeight = posDiffLen * carBImpulseLen;
                if(posDiffLen < 10.0f)
                    posDiffLen = 10.0f;

                posDiffLen = (posDiffLen - 10.0f) * 0.018181818f;

                if(impulseWeight > 0.0f)
                {
                    impulseWeight = (*i).second->getLinearImpulse().dotProduct(posDiff) / impulseWeight - 
                    (posDiffLen - (1.0f - posDiffLen) * -0.7f);

                    if(impulseWeight > 0.0f)
                    {
                        impulseWeight *= carBImpulseLen * 0.015f;

                        if(impulseWeight > 0.6f)
                            impulseWeight = 0.6f;
                        if(impulseWeight > vehicle->getSlipStreamFactor())
                            vehicle->setSlipStreamFactor(impulseWeight);
                    }
                }
            }
        }
    }
}