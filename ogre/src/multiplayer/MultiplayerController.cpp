
#include "MultiplayerController.h"

#include <cmath>

#include "jsonxx.h"

#include "../tools/Tools.h"

#include "../tools/Conversions.h"

namespace{
    Ogre::NameGenerator nameGenNodes("Scene/Mutiplayer/Node/Name");
}

MultiplayerController::MultiplayerController(MultiplayerControllerEvents* events, size_t broadcastInterval)
    : mEvents(events), mSessionStarted(false), mStartHappened(false), mSharedTurn(0), mIsLost(false),
    mBroadcastInterval(broadcastInterval)
{
}

MultiplayerController::~MultiplayerController()
{
    mEvents = NULL;//whoever listened may be gone already, and leaving the race would tell them
    clearSession();
    clearLobby();
}

void MultiplayerController::clearSession()
{
    mSession.reset();
    mSessionStarted = false;
    mStartHappened = false;
}

void MultiplayerController::clearLobby()
{
    mLobby.reset();
}

void MultiplayerController::onJoined(multislider::Lobby* lobby, const multislider::RoomInfo & room)
{
    if(mEvents)
    {
        std::string player = lobby->getPlayerName();
        std::vector<std::string> players = room.getPlayers();
        std::vector<std::string> playersFiltered;
        for(size_t q = 0; q < players.size(); ++q)
        {
            if(players[q] != player)
                playersFiltered.push_back(players[q]);
        }

        mEvents->onRoomEnter(room.getName(), player, playersFiltered);
    }
}

bool MultiplayerController::sendLobbyMessage(const MultiplayerLobbyData& multiplayerLobbyData, bool sendToSelf, size_t attemptsAmount)
{
    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerController::sendLobbyMessage]");

    bool res = true;

    size_t attempts = 0;
    while(attempts < attemptsAmount)
    {
        try{

            mLobby->say(fillLobbyMessage(multiplayerLobbyData), sendToSelf);

        }catch(const std::runtime_error& err)
        {
            res = false;
            Ogre::LogManager::getSingleton().logMessage(Ogre::LML_CRITICAL, "[MultiplayerControllerSlave::sendLobbyMessage]: " + Ogre::String(err.what()));
        }

        ++attempts;

        if(res)break;
    }

    return res;
}

void MultiplayerController::onStart(multislider::Session* session)
{
    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerController::onStart]");

    mStartSessionTimer.reset();
}

void MultiplayerController::onUpdate(multislider::Session* session, const multislider::SessionData & data, const multislider::PlayerData & sharedData)
{
    //Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerController::onUpdate]");

    //human data
    for(playerToData::iterator ii = mOtherPlayersSessionData.begin(), jj = mOtherPlayersSessionData.end(); 
        ii != jj ; ++ii)
    {
        multislider::SessionData::const_iterator i = data.find((*ii).first);
        if(i != data.end())
        {
            if(!(*i).second.data.empty())
            {
                jsonxx::Object jsonObject;
                jsonObject.parse((*i).second.data);
                parseDataPacket((*ii).second, jsonObject);
            }
        }
    }

    //ai data
    if (!isDriver())
    {
        if(!sharedData.data.empty())
        {
            //Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerController::onUpdate]: shared data " + Ogre::String(sharedData.data));

            jsonxx::Array jsonArray;
            jsonArray.parse(sharedData.data);
            if(mAIPlayersSessionData.size() == jsonArray.size())
            {
                for(size_t q = 0; q < jsonArray.size(); ++q)
                {
                    parseDataPacket(mAIPlayersSessionData[q], jsonArray.get<jsonxx::Object>(q));
                }
            }

            //Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerController::onUpdate]: time " + Ogre::String(Conversions::DMToString(mAIDataTimestamp)));
        }
    }

    if(mEvents)
    {
        mEvents->onSessionUpdate(mOtherPlayersSessionData, mAIPlayersSessionData, isDriver());
    }
}

void MultiplayerController::onQuit(multislider::Session* session, const std::string & playerName, bool byTimeout) throw ()
{

    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerController::onQuit]: " + playerName);

    bool isHost = getDriverName() == playerName;

    if(mEvents)
    {
        mEvents->onPlayerQuitSession(playerName, isHost);
    }

    mOtherPlayersSessionData.erase(playerName);

    if(isHost)
    {
        mAIPlayersSessionData.clear();
    }
}

bool MultiplayerController::isInRoom()const
{
    return !mIsLost && mLobby.get() && mLobby->isJoined();
}

bool MultiplayerController::isSessionOver()const
{
    return mSessionStarted && mSession && !mSession->isStarted();
}

void MultiplayerController::receiveData()
{
    //Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerController::receiveData]");

    if(mSessionStarted)
    {
        if(!mStartHappened)
        {
            const size_t timeToWaitForOthersToLoad = 10000;//in ms
            if(mStartSessionTimer.getMilliseconds() > timeToWaitForOthersToLoad)
                mStartHappened = true;
        }

        try{
            mSession->receive();
            //mSession->keepAlive();

            try{
                if(isInRoom())
                    mLobby->receive();
            }catch(...)
            {
                mIsLost = true;
                throw;
            }
        }catch(multislider::RuntimeError& e)
        {
            Ogre::LogManager::getSingleton().logMessage(Ogre::LML_CRITICAL, "[MultiplayerController::receiveData]: " + Ogre::String(e.what()));
        }catch(...)
        {
            Ogre::LogManager::getSingleton().logMessage(Ogre::LML_CRITICAL, "[MultiplayerController::receiveData]: Unknown exception");
        }
    }
    else
    {
        try{
            if(isInRoom())
                mLobby->receive();
        }catch(const std::runtime_error& err)
        {
            mIsLost = true;
            Ogre::LogManager::getSingleton().logMessage(Ogre::LML_CRITICAL, "[MultiplayerController::receiveData]: " + Ogre::String(err.what()));
        }
        Tools::Sleep(10);
    }
}

void MultiplayerController::updateSessionData(const MultiplayerSessionData& dataHuman, const std::vector<MultiplayerSessionData>& dataAI)
{
    if(mSessionStarted && mSession && mSession->isStarted())
    {

        if(mBroadcastTimer.getMilliseconds() > mBroadcastInterval)
        {
            mBroadcastTimer.reset();

            //https://github.com/hjiang/jsonxx

            std::string sharedData = "";

            if (isDriver() && !dataAI.empty())
            {
                // Three cars at a time, the others as empty objects that nobody reads: it has to fit into one packet
                // of the network. With eight of them everybody hears of each car about seven times a second.
                const size_t atOnce = 3, turns = (dataAI.size() + atOnce - 1) / atOnce;
                const size_t turn = mSharedTurn++ % turns;

                jsonxx::Array jsonArray;
                for(size_t q = 0; q < dataAI.size(); ++q)
                {
                    if(q / atOnce == turn)
                        jsonArray << fillDataPacket(dataAI[q]);
                    else
                        jsonArray << jsonxx::Object();
                }

                sharedData = jsonArray.json();
            }

            try{
                mSession->broadcast(fillDataPacket(dataHuman).json(), sharedData, false);
            }catch(multislider::RuntimeError& e)
            {
                Ogre::LogManager::getSingleton().logMessage(Ogre::LML_CRITICAL, "[MultiplayerController::updateSessionData]: " + Ogre::String(e.what()));
            }catch(...)
            {
                Ogre::LogManager::getSingleton().logMessage(Ogre::LML_CRITICAL, "[MultiplayerController::updateSessionData]: Unknown exception");
            }
        }
    }
}

size_t MultiplayerController::getLobbyPing()
{
    size_t res = 0;
    if(isInRoom())
    {
        mLobby->pollPing();
        res = mLobby->getLastPing();
    }

    return res;
}

size_t MultiplayerController::getSessionPing()const
{
    Ogre::uint64 res = 0;
    if(mSessionStarted && mSession)
    {
        res = mSession->getLastPing();
    }

    return static_cast<size_t>(res);
}

const multislider::RoomInfo& MultiplayerController::getRoomInfo() const
{
    return mLobby->getRoomInfo();
}

const std::string& MultiplayerController::getPlayerName() const
{
    return mLobby->getPlayerName();
}

void MultiplayerController::parseDataPacket(MultiplayerSessionData& data, const jsonxx::Object& jsonObject)
{
    if(jsonObject.has<jsonxx::Number>("x"))
    {
        data.dataUpdateTimestamp = static_cast<Ogre::uint64>(jsonObject.get<jsonxx::Number>("timestamp"));
        data.pos.x = static_cast<float>(jsonObject.get<jsonxx::Number>("x"));
        data.pos.y = static_cast<float>(jsonObject.get<jsonxx::Number>("y"));
        data.pos.z = static_cast<float>(jsonObject.get<jsonxx::Number>("z"));
        data.rot.x = static_cast<float>(jsonObject.get<jsonxx::Number>("rotx"));
        data.rot.y = static_cast<float>(jsonObject.get<jsonxx::Number>("roty"));
        data.rot.z = static_cast<float>(jsonObject.get<jsonxx::Number>("rotz"));
        data.rot.w = static_cast<float>(jsonObject.get<jsonxx::Number>("rotw"));
        data.vel.x = static_cast<float>(jsonObject.get<jsonxx::Number>("velx"));
        data.vel.y = static_cast<float>(jsonObject.get<jsonxx::Number>("vely"));
        data.vel.z = static_cast<float>(jsonObject.get<jsonxx::Number>("velz"));
        data.velang.x = static_cast<float>(jsonObject.get<jsonxx::Number>("velangx"));
        data.velang.y = static_cast<float>(jsonObject.get<jsonxx::Number>("velangy"));
        data.velang.z = static_cast<float>(jsonObject.get<jsonxx::Number>("velangz"));
        data.isAcc = jsonObject.get<jsonxx::Boolean>("isAcc");
        data.isBrake = jsonObject.get<jsonxx::Boolean>("isBrake");
        data.steering = static_cast<float>(jsonObject.get<jsonxx::Number>("steering"));
        data.currentLap = static_cast<size_t>(jsonObject.get<jsonxx::Number>("lap"));
        data.lapPosition = static_cast<Ogre::Real>(jsonObject.get<jsonxx::Number>("lappos"));

        //Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerController::onUpdate]: x " + Ogre::String(Conversions::DMToString((*ii).second.pos.x)));
    }
}

namespace
{
    // Four places behind the point are plenty, and half the packet.
    double shortened(Ogre::Real value)
    {
        return floor(static_cast<double>(value) * 10000.0 + 0.5) / 10000.0;
    }
}

jsonxx::Object MultiplayerController::fillDataPacket(const MultiplayerSessionData& data)
{
    jsonxx::Object jsonObject;
    jsonObject << "timestamp" << mStartSessionTimer.getMilliseconds();
    jsonObject << "x" << shortened(data.pos.x);
    jsonObject << "y" << shortened(data.pos.y);
    jsonObject << "z" << shortened(data.pos.z);
    jsonObject << "rotx" << shortened(data.rot.x);
    jsonObject << "roty" << shortened(data.rot.y);
    jsonObject << "rotz" << shortened(data.rot.z);
    jsonObject << "rotw" << shortened(data.rot.w);
    jsonObject << "velx" << shortened(data.vel.x);
    jsonObject << "vely" << shortened(data.vel.y);
    jsonObject << "velz" << shortened(data.vel.z);
    jsonObject << "velangx" << shortened(data.velang.x);
    jsonObject << "velangy" << shortened(data.velang.y);
    jsonObject << "velangz" << shortened(data.velang.z);
    jsonObject << "isAcc" << data.isAcc;
    jsonObject << "isBrake" << data.isBrake;
    jsonObject << "steering" << shortened(data.steering);
    jsonObject << "lap" << data.currentLap;
    jsonObject << "lappos" << shortened(data.lapPosition);

    //Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerController::updateSessionData]: x " + Ogre::String(Conversions::DMToString(data.pos.x)));

    return jsonObject;
}

void MultiplayerController::parseLobbyMessage(const std::string& message, MultiplayerLobbyData& data)
{
    jsonxx::Object jsonObject;
    jsonObject.parse(message);

    data.mDataType = static_cast<MultiplayerLobbyDataType>(static_cast<size_t>(jsonObject.get<jsonxx::Number>("type")));

    if(data.mDataType == lobbyDataRegular)
    {
        data.mIsReady = false;
        data.mCharacterName = "frantic";
        data.mPlayerMessage = "";
        data.mTrackName = "";

        if(jsonObject.has<jsonxx::Boolean>("isReady"))
        {
            data.mIsReady = jsonObject.get<jsonxx::Boolean>("isReady");
        }

        if(jsonObject.has<jsonxx::String>("characterName"))
        {
            data.mCharacterName = jsonObject.get<jsonxx::String>("characterName");
        }

        if(jsonObject.has<jsonxx::String>("playerMessage"))
        {
            data.mPlayerMessage = jsonObject.get<jsonxx::String>("playerMessage");
        }

        if(jsonObject.has<jsonxx::String>("trackName"))
        {
            data.mTrackName = jsonObject.get<jsonxx::String>("trackName");
        }

        if(jsonObject.has<jsonxx::Number>("aiCount"))
        {
            data.mAICount = static_cast<size_t>(jsonObject.get<jsonxx::Number>("aiCount"));
        }

        if(jsonObject.has<jsonxx::Number>("aiStrength"))
        {
            data.mAIStrength = static_cast<size_t>(jsonObject.get<jsonxx::Number>("aiStrength"));
        }

        if(jsonObject.has<jsonxx::Number>("lapsCount"))
        {
            data.mLapsCount = static_cast<size_t>(jsonObject.get<jsonxx::Number>("lapsCount"));
        }
    }
    else
    {
        data.mCharacterName = "frantic";
        data.mRaceTotalTime = 9999.00f;
        data.mRaceBestTime = 9999.00f;

        if(jsonObject.has<jsonxx::String>("characterName"))
        {
            data.mCharacterName = jsonObject.get<jsonxx::String>("characterName");
        }

        if(jsonObject.has<jsonxx::Number>("totalTime"))
        {
            data.mRaceTotalTime = static_cast<Ogre::Real>(jsonObject.get<jsonxx::Number>("totalTime"));
        }

        if(jsonObject.has<jsonxx::Number>("bestTime"))
        {
            data.mRaceBestTime = static_cast<Ogre::Real>(jsonObject.get<jsonxx::Number>("bestTime"));
        }
    }
}

std::string MultiplayerController::fillLobbyMessage(const MultiplayerLobbyData& data)
{
    jsonxx::Object jsonObject;

    jsonObject << "type" << static_cast<size_t>(data.mDataType);

    if(data.mDataType == lobbyDataRegular)
    {
        jsonObject << "isReady" << data.mIsReady;
        jsonObject << "characterName" << data.mCharacterName;
        jsonObject << "playerMessage" << data.mPlayerMessage;
        jsonObject << "trackName" << data.mTrackName;
        jsonObject << "aiCount" << data.mAICount;
        jsonObject << "aiStrength" << data.mAIStrength;
        jsonObject << "lapsCount" << data.mLapsCount;
        jsonObject << "drives" << true;//the computer's cars, if the server asks
    }
    else
    {
        jsonObject << "totalTime" << data.mRaceTotalTime;
        jsonObject << "bestTime" << data.mRaceBestTime;
        jsonObject << "characterName" << data.mCharacterName;
    }

    return jsonObject.json();
}