
#include "PHYLoader.h"

#include "../tools/Conversions.h"
#include "../tools/Endian.h"

void PHYLoader::load(GameState& gameState) const
{
    std::vector<InitialVehicleSetup>& initialSetups = gameState.getInitialVehicleSetup();
    initialSetups.assign(GameState::mAIMax + 1, InitialVehicleSetup());

    const std::string baseDir = gameState.getSTRPowerslide().getBaseDir(gameState.getTrackName());
    const std::string relativeDir = "data/tracks/" + baseDir + "/record";

    size_t loadedCount = 0;

    for(int q = 0; q < (GameState::mAIMax + 1); ++q)
    {
        const std::string fileName = "car" + Conversions::DMToString(q) + ".phy";
        Ogre::DataStreamPtr fileToLoad = gameState.getPFLoaderData().getFile(relativeDir, fileName);
        if(fileToLoad.get() && fileToLoad->isReadable())
        {
            InitialVehicleSetup initialVehicleSetup = initialSetups[q];

            Endian::readLE32(fileToLoad);//unknown

            Ogre::Vector3 rotX;
            Ogre::Vector3 rotY;
            Ogre::Vector3 rotZ;
            Ogre::Vector3 pos;
            Ogre::Vector3 impulseRot;
            Ogre::Vector3 impulseLinear;
            Ogre::Vector3 impulseRotInc;
            Ogre::Vector3 impulseLinearInc;

            // The original files are little endian, but earlier versions of
            // wii_baker.py byte swapped them. The first axis has unit length,
            // which tells the two apart.
            const Ogre::uint32 rawAxis[3] = { Endian::readLE32(fileToLoad), Endian::readLE32(fileToLoad), Endian::readLE32(fileToLoad) };
            rotX = Ogre::Vector3(Endian::asFloat(rawAxis[0]), Endian::asFloat(rawAxis[1]), Endian::asFloat(rawAxis[2]));
            const bool isSwapped = !(Ogre::Math::Abs(rotX.squaredLength() - 1.0f) < 0.01f);
            if(isSwapped)
                rotX = Ogre::Vector3(Endian::asFloat(Endian::swap32(rawAxis[0])), Endian::asFloat(Endian::swap32(rawAxis[1])), Endian::asFloat(Endian::swap32(rawAxis[2])));

            const auto readReal = [&fileToLoad, isSwapped]()
            {
                const Ogre::uint32 raw = Endian::readLE32(fileToLoad);
                return Endian::asFloat(isSwapped ? Endian::swap32(raw) : raw);
            };
            const auto readVec3 = [&readReal](Ogre::Vector3& v)
            {
                v.x = readReal();
                v.y = readReal();
                v.z = readReal();
            };

            readVec3(rotY);
            readVec3(rotZ);
            readVec3(pos);
            readVec3(impulseRot);
            readVec3(impulseLinear);
            readVec3(impulseRotInc);
            readVec3(impulseLinearInc);

            readReal();
            readReal();
            Endian::readLE32(fileToLoad);//gear

            for(size_t qq = 0; qq < InitialVehicleSetup::mWheelsAmount; ++qq)
            {
                readVec3(initialVehicleSetup.mSuspensionDataWheel[InitialVehicleSetup::mWheelsAmount - qq - 1]);//FL, FR, RL, RR
                readReal();
                readReal();
            }

            Ogre::Matrix4 transform(
                rotX.x, rotY.x, rotZ.x, pos.x,
                rotX.y, rotY.y, rotZ.y, pos.y,
                rotX.z, rotY.z, rotZ.z, -pos.z,
                0.0f, 0.0f, 0.0f, 1.0f);

            initialVehicleSetup.mTrackPosition = transform;
            initialVehicleSetup.mInitialImpulseLinear = Ogre::Vector3(impulseLinear.x, impulseLinear.y, impulseLinear.z);
            initialVehicleSetup.mInitialImpulseLinearInc = Ogre::Vector3(impulseLinearInc.x, impulseLinearInc.y, impulseLinearInc.z);
            initialVehicleSetup.mInitialImpulseRot = Ogre::Vector3(impulseRot.x, impulseRot.y, impulseRot.z);
            initialVehicleSetup.mInitialImpulseRotInc = Ogre::Vector3(impulseRotInc.x, impulseRotInc.y, impulseRotInc.z);

            initialSetups[q] = initialVehicleSetup;

            ++loadedCount;

            fileToLoad->close();
        }
        else
        {
            Ogre::LogManager::getSingleton().logMessage(
                Ogre::LML_CRITICAL,
                "[PHYLoader::load]: missing PHY " + Ogre::String((relativeDir + "/" + fileName).c_str()));
        }
    }

    Ogre::LogManager::getSingleton().logMessage(
        Ogre::LML_NORMAL,
        "[PHYLoader::load]: loaded " + Conversions::DMToString(loadedCount) + "/" + Conversions::DMToString(static_cast<size_t>(GameState::mAIMax + 1)) + " files");
}
