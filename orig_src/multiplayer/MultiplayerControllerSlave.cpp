
#include "MultiplayerControllerSlave.h"

#define FLAG_IS_EJECTED multislider::Lobby::FLAG_IS_EJECTED
#define FLAG_JOINED multislider::Lobby::FLAG_JOINED
#define FLAG_LEFT multislider::Lobby::FLAG_LEFT
#define FLAG_NEW_HOST multislider::Lobby::FLAG_NEW_HOST
#define FLAG_RECONFIGURED_BY_HOST multislider::Lobby::FLAG_RECONFIGURED_BY_HOST
#define FLAG_RECONFIGURE_FAIL multislider::Lobby::FLAG_RECONFIGURE_FAIL
#define FLAG_ROOM_CLOSED_BY_HOST multislider::Lobby::FLAG_ROOM_CLOSED_BY_HOST

#include "jsonxx.h"

MultiplayerControllerSlave::MultiplayerControllerSlave(MultiplayerControllerEvents* events, size_t broadcastInterval)
    : MultiplayerController(events, broadcastInterval)
{
}

bool MultiplayerControllerSlave::startLobbySlave(std::string ip, uint16_t port, std::string userName, std::string roomName)
{
    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerControllerSlave::startLobbySlave]");

    bool res = true;

    {
        mLobby = std::make_shared<multislider::Lobby>(ip, port);

        typedef std::vector<multislider::RoomInfo> roomV;
        const roomV& rooms = multislider::Lobby::getRooms(ip, port);

        bool roomFound = false;
        size_t index = 0;
        for(size_t q = 0; q < rooms.size(); ++q)
        {
            if(rooms[q].getName() == roomName)
            {
                roomFound = true;
                index = q;
                break;
            }
        }

        if(roomFound)
        {
            multislider::Lobby::Status status = mLobby->joinRoom(userName, rooms[index], this);
            mEnterStatus = status;

            if(status == multislider::Lobby::SUCCESS)
            {
                Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerControllerSlave::startLobbySlave]: room joined [" + Ogre::String(rooms[index].getName()) + "]");

            }
            else
            {
                res = false;
                if(mEvents)
                {
                    mEvents->onError("room not joined");
                }
                Ogre::LogManager::getSingleton().logMessage(Ogre::LML_CRITICAL, "[MultiplayerControllerSlave::startLobbySlave]: room not joined");
            }
        }
        else
        {
            res = false;
            if(mEvents)
            {
                mEvents->onError("room not found");
            }
            Ogre::LogManager::getSingleton().logMessage(Ogre::LML_CRITICAL, "[MultiplayerControllerSlave::startLobbySlave]: room not found");
        }

    }

    return res;
}

void MultiplayerControllerSlave::onMessage(multislider::Lobby* lobby, const multislider::RoomInfo & room, const std::string & sender, const std::string & message)
{
    if (!message.empty())
    {
        Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerControllerSlave::onMessage]: message [" + Ogre::String(message) + "]");

        MultiplayerLobbyData multiplayerLobbyData;
        parseLobbyMessage(message, multiplayerLobbyData);

        if(mEvents)
        {
            mEvents->onLobbyMessage(sender, multiplayerLobbyData);
        }
    }
}

void MultiplayerControllerSlave::onRoomUpdate(multislider::Lobby* lobby, const multislider::RoomInfo & room, const std::string & sender, uint8_t flags)
{
    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerControllerSlave::onRoomUpdate]");

    if(mEvents)
    {
        if(flags & FLAG_IS_EJECTED)
        {
            mEvents->onPlayerEjected(sender);
        }

        if(flags & FLAG_JOINED)
        {
            mEvents->onPlayerJoined(sender);
        }

        if(flags & FLAG_LEFT)
        {
            mEvents->onPlayerLeft(sender);
        }

        if(flags & FLAG_NEW_HOST)
        {
            mEvents->onNewHost(sender);
        }

        if(flags & FLAG_RECONFIGURED_BY_HOST)
        {
            mEvents->onReconfigure(sender);
        }

        if(flags & FLAG_RECONFIGURE_FAIL)
        {
            assert(false);
        }

        if(flags & FLAG_ROOM_CLOSED_BY_HOST)
        {
            mEvents->onRoomClosed(sender);
        }
    }
}

void MultiplayerControllerSlave::onSessionStart(multislider::Lobby* lobby, const multislider::RoomInfo & room, multislider::SessionPtr session, const std::string & sessionData)
{
    Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerControllerSlave::onSessionStart]");

    std::vector<std::string> aiSkins;
    std::map<std::string, std::string> readyPlayers;
    std::string trackName = "dam";
    size_t aiStrength = 0;
    size_t lapsCount = 3;

    {

        Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerControllerSlave::onSessionStart]: message [" + Ogre::String(sessionData) + "]");

        jsonxx::Object jsonObjectBase;
        jsonObjectBase.parse(sessionData);


        //humandata
        {
            jsonxx::Array jsonArray = jsonObjectBase.get<jsonxx::Array>("humandata");

            for(size_t q = 0; q < jsonArray.size(); ++q)
            {
                jsonxx::Object jsonObject = jsonArray.get<jsonxx::Object>(q);
                if(jsonObject.has<jsonxx::String>("name") && jsonObject.has<jsonxx::String>("cartype"))
                {
                    readyPlayers.insert(std::make_pair(jsonObject.get<jsonxx::String>("name"), jsonObject.get<jsonxx::String>("cartype")));
                }
            }
        }

        //aidata
        {
            jsonxx::Array jsonArray = jsonObjectBase.get<jsonxx::Array>("aidata");

            for(size_t q = 0; q < jsonArray.size(); ++q)
            {
                jsonxx::Object jsonObject = jsonArray.get<jsonxx::Object>(q);
                if(jsonObject.has<jsonxx::String>("cartype"))
                {
                    aiSkins.push_back(jsonObject.get<jsonxx::String>("cartype"));
                }
            }
        }

        //hostdata
        {
            jsonxx::Object jsonObjectHostInfo = jsonObjectBase.get<jsonxx::Object>("hostinfo");

            if(jsonObjectHostInfo.has<jsonxx::String>("trackName"))
            {
                trackName = jsonObjectHostInfo.get<jsonxx::String>("trackName");
            }

            mDriver = "";
            if(jsonObjectHostInfo.has<jsonxx::String>("driver"))
            {
                mDriver = jsonObjectHostInfo.get<jsonxx::String>("driver");
            }

            if(jsonObjectHostInfo.has<jsonxx::Number>("aiStrength"))
            {
                aiStrength = static_cast<size_t>(jsonObjectHostInfo.get<jsonxx::Number>("aiStrength"));
            }

            if(jsonObjectHostInfo.has<jsonxx::Number>("lapsCount"))
            {
                lapsCount = static_cast<size_t>(jsonObjectHostInfo.get<jsonxx::Number>("lapsCount"));
            }
        }



        //init AI data
        mAIPlayersSessionData.clear();

        for(size_t q = 0; q < aiSkins.size(); ++q)
        {
            mAIPlayersSessionData.push_back(MultiplayerSessionData());
        }


        //init human data
        mOtherPlayersSessionData.clear();

        const std::vector<std::string> players = room.getPlayers();
        for(size_t q = 0; q < players.size(); ++q)
        {
            if(players[q] != lobby->getPlayerName())//current player name
            {
                mOtherPlayersSessionData.insert(std::make_pair(players[q], MultiplayerSessionData()));

                if(mEvents)
                {
                    mEvents->onPlayerAddedToSession(players[q]);
                }

                Ogre::LogManager::getSingleton().logMessage(Ogre::LML_NORMAL, "[MultiplayerControllerSlave::onSessionStart]: player added to list [" + Ogre::String(players[q] + "]"));
            }
            else//execute event for current player
            {
                if(mEvents)
                {
                    MultiplayerSessionStartInfo sessionStartInfo(
                        players, q, 
                        isDriver(), 
                        aiSkins, readyPlayers,
                        trackName,
                        aiStrength, lapsCount);
                    mEvents->onSessionStart(sessionStartInfo);
                }
            }
        }


        mSession = session;
        mSession->startup(this, 10000);
        mSessionStarted = true;
    }
}
