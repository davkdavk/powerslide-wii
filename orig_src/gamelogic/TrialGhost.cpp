
#include "TrialGhost.h"

#include <algorithm>
#include <stdio.h>
#include <string.h>

#include "../tools/Tools.h"
#include "../tools/SectionsFile.h"

#include "../pscar/PSBaseGraphicsVehicle.h"

namespace{
    const size_t maxRecordedSamples = 10000;

#if defined(WII_NATIVE_ASSET_PIPELINE)
    // The PC writes its structures as they are in memory, in the PC's byte order, with all tracks in
    // one file. Here each track has its own file, so that saving one does not rewrite the rest.
    // It starts with this number, so a file in the other byte order is refused.
    const Ogre::uint32 kGhostMagic = 0x50534731;//PSG1
    const size_t kGhostFloats = 1 + 7 * (InitialVehicleSetup::mWheelsAmount + 1);
    // Points are blended when played, so 30 a second is enough and saves memory.
    const Ogre::Real kGhostStep = 1.0f / 31.0f;

    std::string ghostFile(const std::string& dataDir, const std::string& trackName)
    {
        std::string name = trackName;
        std::replace(name.begin(), name.end(), ' ', '_');
        return dataDir + "/wii_ghost_" + name + ".dat";
    }

    float* put(float* to, const Ogre::Vector3& v, const Ogre::Quaternion& r)
    {
        const float all[7] = {v.x, v.y, v.z, r.w, r.x, r.y, r.z};
        return std::copy(all, all + 7, to);
    }

    const float* get(const float* from, Ogre::Vector3& v, Ogre::Quaternion& r)
    {
        v = Ogre::Vector3(from[0], from[1], from[2]);
        r = Ogre::Quaternion(from[3], from[4], from[5], from[6]);
        return from + 7;
    }
#endif
}

const std::string TrialGhost::mFileName = "hiscores.dat";

GhostPos::GhostPos() 
    : chassisPos(Ogre::Vector3::ZERO), chassisRot(Ogre::Quaternion::IDENTITY)
{}

GhostPos::GhostPos(PSBaseGraphicsVehicle& playerCar)
    :   chassisPos(playerCar.getModelNode()->getPosition()),
        chassisRot(playerCar.getModelNode()->getOrientation())
{
    for(size_t q = 0; q < InitialVehicleSetup::mWheelsAmount; ++q)
    {
        wheelPos[q] = playerCar.getWheelNodes()[q]->getPosition();
        wheelRot[q] = playerCar.getWheelNodes()[q]->getOrientation();
    }
}

namespace{
    // The same rotation can be written with either sign; take the one that turns the short way.
    Ogre::Quaternion nearer(const Ogre::Quaternion& to, const Ogre::Quaternion& from)
    {
        return from.Dot(to) < 0.0f ? -to : to;
    }
}

GhostPos GhostPos::lerp(const GhostPos& other, Ogre::Real min, Ogre::Real max, Ogre::Real cur) const
{
    GhostPos ret;

    Ogre::Real step = (cur - min) / (max - min);

    ret.chassisPos = Tools::lerp(chassisPos, other.chassisPos, step);
    ret.chassisRot = Ogre::Quaternion::Slerp(step, chassisRot, nearer(other.chassisRot, chassisRot));
    //ret.chassisRot = Tools::lerp(chassisRot, other.chassisRot, step);

    for(size_t q = 0; q < InitialVehicleSetup::mWheelsAmount; ++q)
    {
        ret.wheelPos[q] = Tools::lerp(wheelPos[q], other.wheelPos[q], step);
        ret.wheelRot[q] = Ogre::Quaternion::Slerp(step, wheelRot[q], nearer(other.wheelRot[q], wheelRot[q]));
        //ret.wheelRot[q] = Tools::lerp(wheelRot[q], other.wheelRot[q], step);
    }

    return ret;
}

void TrialGhost::init(const std::string& dataDir, const std::string& trackName, const std::string& characterName)
{
    mTimedPositions.clear();
    mTimedPositionsPrev.clear();
    mGhostBestLapTime = 0.0f;
    mIsGhostVisible = false;
    mIsNew = false;
    mPlaybackIndex = 0;

    mTimeIncWeightingRecord.clear();
    mPrevTimeRecord = 0.0f;
    mWeightedTimeRecord = 0.0f;

    mTimeIncWeighting.clear();
    mPrevTimePlayback = 0.0f;
    mWeightedTimePlayback = 0.0f;

    mTrackName = trackName;
    mCharacterName = characterName;

    //load();
    loadBinFromFile(dataDir);
}

void TrialGhost::storePoint(const GhostPos& pos, Ogre::Real time)
{
#if defined(WII_NATIVE_ASSET_PIPELINE)
    if(!mTimedPositions.empty() && time - mPrevTimeRecord < kGhostStep)
        return;
#endif
    if(mTimedPositions.size() < maxRecordedSamples)
    {
        Ogre::Real timeDiff = time - mPrevTimeRecord;
        mPrevTimeRecord = time;

        Ogre::Real weightedTimeInc = 0.0f;

        mTimeIncWeightingRecord.push_back(timeDiff);

        const size_t timeWeightWindow = 10;

        while(mTimeIncWeightingRecord.size() > timeWeightWindow)
        {
            mTimeIncWeightingRecord.erase(mTimeIncWeightingRecord.begin());
        }

        for(size_t q = 0; q < mTimeIncWeightingRecord.size(); ++q)
        {
            weightedTimeInc += mTimeIncWeightingRecord[q];
        }
        weightedTimeInc /= mTimeIncWeightingRecord.size();
        mWeightedTimeRecord += weightedTimeInc;
        mWeightedTimeRecord -= (mWeightedTimeRecord - time) / 10.0f;

        mTimedPositions.push_back(std::make_pair(mWeightedTimeRecord, pos));
    }
}

GhostPos TrialGhost::getInterpolatedPoint(Ogre::Real time)
{
    GhostPos res;

    Ogre::Real timeDiff = time - mPrevTimePlayback;
    mPrevTimePlayback = time;

    Ogre::Real weightedTimeInc = 0.0f;

    mTimeIncWeighting.push_back(timeDiff);

    const size_t timeWeightWindow = 10;

    while(mTimeIncWeighting.size() > timeWeightWindow)
    {
        mTimeIncWeighting.erase(mTimeIncWeighting.begin());
    }

    for(size_t q = 0; q < mTimeIncWeighting.size(); ++q)
    {
        weightedTimeInc += mTimeIncWeighting[q];
    }
    weightedTimeInc /= mTimeIncWeighting.size();
    mWeightedTimePlayback += weightedTimeInc;
    mWeightedTimePlayback -= (mWeightedTimePlayback - time) / 10.0f;

    if(!mTimedPositionsPrev.empty())
    {
        res = mTimedPositionsPrev[0].second;

        // Time only runs forward within a lap, so carry on from the last place found.
        if(mPlaybackIndex >= mTimedPositionsPrev.size() || mWeightedTimePlayback < mTimedPositionsPrev[mPlaybackIndex].first)
            mPlaybackIndex = 0;

        for(size_t q = mPlaybackIndex; q + 1 < mTimedPositionsPrev.size(); ++q)
        {
            Ogre::Real timeA = mTimedPositionsPrev[q + 0].first;
            Ogre::Real timeB = mTimedPositionsPrev[q + 1].first;

            if(mWeightedTimePlayback >= timeA && mWeightedTimePlayback < timeB)
            {
                res = mTimedPositionsPrev[q + 0].second.lerp(mTimedPositionsPrev[q + 1].second, timeA, timeB, mWeightedTimePlayback);
                mPlaybackIndex = q;

                break;
            }
        }
    }

    return res;
}

bool TrialGhost::lapFinished(Ogre::Real bestTime, const std::string& dataDir, bool isSupercar, const std::string& characterName)
{
    bool isBestBeaten = false;

    if(mGhostBestLapTime == 0.0f)
    {
        isBestBeaten = true;
        mCharacterName = characterName;
        mGhostBestLapTime = bestTime;
        swapData();
        if(!isSupercar)
        {
            //save();
            saveBinToFile(dataDir);
        }
    }
    else
    {
        if(mGhostBestLapTime > bestTime)
        {
            isBestBeaten = true;
            mCharacterName = characterName;
            mGhostBestLapTime = bestTime;
            swapData();
            if(!isSupercar)
            {
                //save();
                saveBinToFile(dataDir);
            }
        }
    }
    clearCurrent();
    mIsGhostVisible = true;

    return isBestBeaten;
}

void TrialGhost::swapData()
{
    mTimedPositionsPrev = mTimedPositions;
}

void TrialGhost::clearCurrent()
{
    mTimedPositions.clear();
    mPlaybackIndex = 0;

    mTimeIncWeightingRecord.clear();
    mPrevTimeRecord = 0.0f;
    mWeightedTimeRecord = 0.0f;

    mTimeIncWeighting.clear();
    mPrevTimePlayback = 0.0f;
    mWeightedTimePlayback = 0.0f;
}

void TrialGhost::save()
{
    FILE * f = fopen("test.txt", "w");
    if(f)
    {
        fprintf(f, "%f\n", mGhostBestLapTime);
        fprintf(f, "%d\n", mTimedPositionsPrev.size());
        for(size_t q = 0; q < mTimedPositionsPrev.size(); ++q)
        {
            fprintf(f, "%f\n", mTimedPositionsPrev[q].first);
            fprintf(f, "%f %f %f\n", mTimedPositionsPrev[q].second.chassisPos.x, mTimedPositionsPrev[q].second.chassisPos.y, mTimedPositionsPrev[q].second.chassisPos.z);
            fprintf(f, "%f %f %f %f\n", mTimedPositionsPrev[q].second.chassisRot.x, mTimedPositionsPrev[q].second.chassisRot.y, mTimedPositionsPrev[q].second.chassisRot.z, mTimedPositionsPrev[q].second.chassisRot.w);
            for(size_t w = 0; w < InitialVehicleSetup::mWheelsAmount; ++w)
            {
                fprintf(f, "%f %f %f\n", mTimedPositionsPrev[q].second.wheelPos[w].x, mTimedPositionsPrev[q].second.wheelPos[w].y, mTimedPositionsPrev[q].second.wheelPos[w].z);
                fprintf(f, "%f %f %f %f\n", mTimedPositionsPrev[q].second.wheelRot[w].x, mTimedPositionsPrev[q].second.wheelRot[w].y, mTimedPositionsPrev[q].second.wheelRot[w].z, mTimedPositionsPrev[q].second.wheelRot[w].w);
            }
        }
        fclose(f);
    }
}

void TrialGhost::load()
{
    FILE * f = fopen("test.txt", "r");
    if(f)
    {
        mTimedPositionsPrev.clear();

        size_t amount = 0;
        fscanf(f, "%f\n", &mGhostBestLapTime);
        fscanf(f, "%d\n", &amount);

        for(size_t q = 0; q < amount; ++q)
        {
            GhostPos pos;
            Ogre::Real time;
            fscanf(f, "%f\n", &time);
            fscanf(f, "%f %f %f\n", &pos.chassisPos.x, &pos.chassisPos.y, &pos.chassisPos.z);
            fscanf(f, "%f %f %f %f\n", &pos.chassisRot.x, &pos.chassisRot.y, &pos.chassisRot.z, &pos.chassisRot.w);
            for(size_t w = 0; w < InitialVehicleSetup::mWheelsAmount; ++w)
            {
                fscanf(f, "%f %f %f\n", &pos.wheelPos[w].x, &pos.wheelPos[w].y, &pos.wheelPos[w].z);
                fscanf(f, "%f %f %f %f\n", &pos.wheelRot[w].x, &pos.wheelRot[w].y, &pos.wheelRot[w].z, &pos.wheelRot[w].w);
            }

            mTimedPositionsPrev.push_back(std::make_pair(time, pos));
        }
        fclose(f);
        mIsGhostVisible = true;
    }
}

#if defined(WII_NATIVE_ASSET_PIPELINE)
void TrialGhost::saveBinToFile(const std::string& dataDir)
{
    mIsNew = true;
}

void TrialGhost::saveIfNew(const std::string& dataDir)
{
    if(!mIsNew || mTimedPositionsPrev.empty())
        return;
    mIsNew = false;

    std::vector<float> data(mTimedPositionsPrev.size() * kGhostFloats);
    float* to = &data[0];
    for(size_t q = 0; q < mTimedPositionsPrev.size(); ++q)
    {
        const GhostPos& pos = mTimedPositionsPrev[q].second;
        *to++ = mTimedPositionsPrev[q].first;
        to = put(to, pos.chassisPos, pos.chassisRot);
        for(size_t w = 0; w < InitialVehicleSetup::mWheelsAmount; ++w)
            to = put(to, pos.wheelPos[w], pos.wheelRot[w]);
    }

    FILE* f = fopen(ghostFile(dataDir, mTrackName).c_str(), "wb");
    if(!f)
        return;
    const Ogre::uint32 head[2] = {kGhostMagic, static_cast<Ogre::uint32>(mTimedPositionsPrev.size())};
    char name[32] = "";
    strncpy(name, mCharacterName.c_str(), sizeof(name) - 1);
    fwrite(head, sizeof(head), 1, f);
    fwrite(&mGhostBestLapTime, sizeof(float), 1, f);
    fwrite(name, sizeof(name), 1, f);
    fwrite(&data[0], sizeof(float), data.size(), f);
    fclose(f);
}

void TrialGhost::loadBinFromFile(const std::string& dataDir)
{
    FILE* f = fopen(ghostFile(dataDir, mTrackName).c_str(), "rb");
    if(!f)
        return;
    Ogre::uint32 head[2] = {0, 0};
    float best = 0.0f;
    char name[32] = "";
    std::vector<float> data;
    bool ok = fread(head, sizeof(head), 1, f) == 1 && head[0] == kGhostMagic && head[1] > 0 && head[1] <= maxRecordedSamples &&
        fread(&best, sizeof(float), 1, f) == 1 && best > 0.0f && fread(name, sizeof(name), 1, f) == 1;
    if(ok)
    {
        data.resize(head[1] * kGhostFloats);
        ok = fread(&data[0], sizeof(float), data.size(), f) == data.size();
    }
    fclose(f);
    if(!ok)
        return;

    mTimedPositionsPrev.resize(head[1]);
    const float* from = &data[0];
    for(size_t q = 0; q < mTimedPositionsPrev.size(); ++q)
    {
        GhostPos& pos = mTimedPositionsPrev[q].second;
        mTimedPositionsPrev[q].first = *from++;
        from = get(from, pos.chassisPos, pos.chassisRot);
        for(size_t w = 0; w < InitialVehicleSetup::mWheelsAmount; ++w)
            from = get(from, pos.wheelPos[w], pos.wheelRot[w]);
    }
    name[sizeof(name) - 1] = 0;
    mCharacterName = name;
    mGhostBestLapTime = best;
    mIsGhostVisible = true;
}
#else
void TrialGhost::saveBinToFile(const std::string& dataDir)
{
    SectionsFile sectionFile;
    sectionFile.load(dataDir, mFileName);
    sectionFile.updateSection(mTrackName, mGhostBestLapTime, mTimedPositionsPrev, mCharacterName);
    sectionFile.save(dataDir, mFileName);
}

void TrialGhost::loadBinFromFile(const std::string& dataDir)
{
    SectionsFile sectionFile;
    sectionFile.load(dataDir, mFileName);
    if(sectionFile.isSectionExists(mTrackName))
    {
        mGhostBestLapTime = sectionFile.getSectionTime(mTrackName);
        mTimedPositionsPrev = sectionFile.getSectionData(mTrackName);
        mCharacterName = sectionFile.getSectionCharacter(mTrackName);
        mIsGhostVisible = true;
    }
}
#endif
