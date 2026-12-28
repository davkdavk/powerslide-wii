// The PC version's network library, MultiSlider 0.8, written anew over plain sockets for a console: the same names,
// messages and order of events, but nothing throws and nothing waits long. For the server in server/, or the original.
#pragma once
#include <map>
#include <memory>
#include <stdint.h>
#include <string>
#include <vector>

namespace multislider
{
    template <typename T> using shared_ptr = std::shared_ptr<T>;

    struct PlayerData { std::string data; uint64_t timestamp = 0; };
    typedef std::map<std::string, PlayerData> SessionData;
    class Session;
    class Lobby;
    typedef std::shared_ptr<Session> SessionPtr;

    class SessionCallback
    {
    public:
        virtual ~SessionCallback() {}
        virtual void onStart(Session*) {}
        virtual void onUpdate(Session*, const SessionData&, const PlayerData&) {}
        virtual void onQuit(Session*, const std::string&, bool) throw () {}
    };

    class RoomInfo
    {
    public:
        const std::string& getName() const { return mName; }
        const std::string& getDescription() const { return mDescription; }
        const std::string& getHostName() const { return mHost; }
        size_t getPlayersNumber() const { return mNumber; }
        size_t getPlayersLimit() const { return mLimit; }
        size_t getReservedPlayersNumber() const { return mReserved; }
        const std::vector<std::string>& getPlayers() const { return mPlayers; }
        bool deserialize(const std::string& text);
        std::string mName, mDescription, mHost;
        size_t mNumber = 0, mLimit = 0, mReserved = 0;
        std::vector<std::string> mPlayers;
    };

    // Lists the rooms of a server. With no address it asks the whole home network, and learns the address.
    class Finder
    {
    public:
        ~Finder() { stop(); }
        bool start(const std::string& address, uint16_t port);// false if there is no network or no such name
        void stop();
        bool poll();// call it often; true when a list has come
        bool answered() const { return !mFrom.empty(); }
        const std::string& from() const { return mFrom; }
        const std::vector<RoomInfo>& rooms() const { return mRooms; }
    private:
        int mSocket = -1;
        uint32_t mTo = 0;
        uint16_t mPort = 0;
        uint64_t mAsked = 0;
        std::string mFrom;
        std::vector<RoomInfo> mRooms;
    };

    class Lobby
    {
    public:
        enum Status { SUCCESS, FAIL, ROOM_IS_FULL, NAME_EXISTS, ROOM_EXISTS };
        enum
        {
            FLAG_IS_EJECTED = 1 << 0, FLAG_JOINED = 1 << 1, FLAG_LEFT = 1 << 2, FLAG_NEW_HOST = 1 << 3,
            FLAG_ROOM_CLOSED_BY_HOST = 1 << 4, FLAG_RECONFIGURED_BY_HOST = 1 << 5, FLAG_RECONFIGURE_FAIL = 1 << 6
        };
        class Callback
        {
        public:
            virtual ~Callback() {}
            virtual void onJoined(Lobby*, const RoomInfo&) {}
            virtual void onLeft(Lobby*, const RoomInfo&, uint8_t) {}
            virtual void onMessage(Lobby*, const RoomInfo&, const std::string&, const std::string&) {}
            virtual void onRoomUpdate(Lobby*, const RoomInfo&, const std::string&, uint8_t) {}
            virtual void onSessionStart(Lobby*, const RoomInfo&, SessionPtr, const std::string&) {}
        };

        Lobby(const std::string& ip, uint16_t port);
        ~Lobby();
        static std::vector<RoomInfo> getRooms(const std::string& ip, uint16_t port);
        Status createRoom(const std::string& player, const std::string& room, const std::string& description, uint32_t limit, uint32_t reserved, Callback* callback);
        Status joinRoom(const std::string& player, const RoomInfo& room, Callback* callback);
        void receive();
        void say(const std::string& message, bool toSelf);
        void startSession(const std::string& data);
        void reconfigure(uint32_t limit, uint32_t reserved);
        void pollPing() {}
        size_t getLastPing() const { return 0; }
        bool isHost() const { return mIsHost; }
        bool isConnected() const { return mSocket >= 0; }// false once the server is gone
        bool isJoined() const { return mJoined; }
        const RoomInfo& getRoomInfo() const { return mRoom; }
        const std::string& getPlayerName() const { return mPlayer; }

    private:
        Lobby(const Lobby&);
        bool read();// what has come so far
        bool next(std::string& message);
        std::string await(int milliseconds);
        void send(const std::string& message);
        void envelop(const std::string& message);
        void lost();
        Status enter(const std::string& answer, const std::string& player, Callback* callback, bool host);
        std::string mIp, mBuffer, mPlayer;
        int mSocket = -1;
        RoomInfo mRoom;
        Callback* mCallback = NULL;
        bool mJoined = false, mIsHost = false;
    };

    class Session
    {
    public:
        Session(const std::string& ip, uint16_t port, const std::string& player, uint32_t id);
        ~Session();
        // Says that this player is ready. Unlike the original it does not wait: receive() until started().
        void startup(SessionCallback* callback, uint32_t milliseconds);
        void receive();
        void broadcast(const std::string& data, const std::string& shared, bool forced);
        void quit();
        bool started() const { return mStarted; }
        bool failed() const { return mFailed; }
        uint64_t getLastPing() const { return mPing; }

    private:
        Session(const Session&);
        void send(const std::string& message);
        void ready();
        std::string mIp, mPlayer;
        uint16_t mPort;
        uint32_t mId;
        int mSocket = -1;
        SessionCallback* mCallback = NULL;
        bool mStarted = false, mFailed = false;
        uint64_t mBegan = 0, mSaidReady = 0, mHeard = 0, mClockAsked = 0, mPing = 0;
        int mClockId = 0;
    };
}
