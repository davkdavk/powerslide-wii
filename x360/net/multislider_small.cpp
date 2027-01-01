#include "multislider_small.h"

#if defined(__wii__)
#include "../../wii_stubs/net/wii_sockets.h"
#elif defined(_WIN32)
#include "../../pc/win_sockets.h"
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#endif

#include "jsonxx_small.h"

namespace multislider
{
    using jsonxx::Object;
    using jsonxx::Array;
    using jsonxx::Number;

    namespace
    {
        const char* const kFront = "FrontendMessage$";
        const char* const kBack = "BackendMessage$";
        const uint64_t kGone = 15000;// ms without a word from the server
        char sDatagram[60000];

        uint64_t now()
        {
#if defined(__wii__)
            return ticks_to_millisecs(gettime());
#else
            struct timespec t;
            clock_gettime(CLOCK_MONOTONIC, &t);
            return static_cast<uint64_t>(t.tv_sec) * 1000u + t.tv_nsec / 1000000;
#endif
        }

        bool resolve(const std::string& name, uint32_t& address)
        {
            struct in_addr a;
            if(inet_pton(AF_INET, name.c_str(), &a) == 1)
            {
                address = a.s_addr;
                return true;
            }
#if defined(__wii__)
            return WiiSockets::lookUp(name.c_str(), address);
#else
            struct addrinfo hints, *found = NULL;
            memset(&hints, 0, sizeof(hints));
            hints.ai_family = AF_INET;
            if(getaddrinfo(name.c_str(), NULL, &hints, &found) != 0 || !found)
                return false;
            address = reinterpret_cast<const struct sockaddr_in*>(found->ai_addr)->sin_addr.s_addr;
            freeaddrinfo(found);
            return true;
#endif
        }

        struct sockaddr_in place(uint32_t address, uint16_t port)
        {
            struct sockaddr_in to;
            memset(&to, 0, sizeof(to));
            to.sin_family = AF_INET;
            to.sin_addr.s_addr = address;
            to.sin_port = htons(port);
            return to;
        }

        int openDatagrams(bool broadcast)
        {
            const int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if(s < 0)
                return -1;
            const int yes = 1, room = 64 * 1024;
            setsockopt(s, SOL_SOCKET, SO_RCVBUF, &room, sizeof(room));
            if(broadcast)
                setsockopt(s, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
            const struct sockaddr_in any = place(htonl(INADDR_ANY), 0);
            if(bind(s, reinterpret_cast<const struct sockaddr*>(&any), sizeof(any)) != 0 || fcntl(s, F_SETFL, O_NONBLOCK) != 0)
            {
                close(s);
                return -1;
            }
            return s;
        }

        std::string kindOf(const Object& message)
        {
            const std::string name = message.get<std::string>("jsonClass");
            const size_t at = name.find('$');
            return at == std::string::npos ? name : name.substr(at + 1);
        }

        Object make(const char* side, const char* kind)
        {
            Object o;
            o << "jsonClass" << std::string(side) + kind;
            return o;
        }

        bool fill(RoomInfo& room, const Object& o)
        {
            if(!o.has<std::string>("name") || !o.has<std::string>("host") || !o.has<Number>("playersLimit"))
                return false;
            room = RoomInfo();
            room.mName = o.get<std::string>("name");
            room.mHost = o.get<std::string>("host");
            room.mDescription = o.get<std::string>("description");
            room.mLimit = static_cast<size_t>(o.get<Number>("playersLimit"));
            room.mReserved = static_cast<size_t>(o.get<Number>("playersReserved"));
            room.mNumber = static_cast<size_t>(o.get<Number>("playersNumber"));
            const Array players = o.get<Array>("players");
            for(size_t i = 0; i < players.size(); ++i)
                room.mPlayers.push_back(players.get<std::string>(i));
            return true;
        }
    }

    bool RoomInfo::deserialize(const std::string& text)
    {
        Object o;
        return o.parse(text) && fill(*this, o);
    }

    // ---- Finder ----

    bool Finder::start(const std::string& address, uint16_t port)
    {
        stop();
        mFrom.clear();
        mRooms.clear();
        mAsked = 0;
        mPort = port;
        mTo = htonl(INADDR_BROADCAST);
        if(!address.empty() && !resolve(address, mTo))
            return false;
        mSocket = openDatagrams(address.empty());
        return mSocket >= 0;
    }

    void Finder::stop()
    {
        if(mSocket >= 0)
            close(mSocket);
        mSocket = -1;
    }

    bool Finder::poll()
    {
        if(mSocket < 0)
            return false;
        if(!mAsked || now() - mAsked > 1500)
        {
            mAsked = now();
            const std::string question = make(kFront, "GetRooms").json();
            const struct sockaddr_in to = place(mTo, mPort);
            sendto(mSocket, question.data(), question.size(), 0, reinterpret_cast<const struct sockaddr*>(&to), sizeof(to));
        }
        struct sockaddr_in from;
        socklen_t size = sizeof(from);
        const int got = recvfrom(mSocket, sDatagram, sizeof(sDatagram), 0, reinterpret_cast<struct sockaddr*>(&from), &size);
        if(got <= 0)
            return false;
        Array list;
        if(!list.parse(std::string(sDatagram, got)))
            return false;
        char name[INET_ADDRSTRLEN] = "";
        inet_ntop(AF_INET, &from.sin_addr, name, sizeof(name));
        // The first to answer, if there are several at home.
        if(!mFrom.empty() && mFrom != name)
            return false;
        mFrom = name;
        mRooms.clear();
        for(size_t i = 0; i < list.size(); ++i)
        {
            RoomInfo room;
            if(fill(room, list.get<Object>(i)))
                mRooms.push_back(room);
        }
        return true;
    }

    // ---- Lobby ----

    Lobby::Lobby(const std::string& ip, uint16_t port)
    {
        uint32_t address = 0;
        if(!resolve(ip, address))
            return;
        // Sessions send to it many times a second, which is no time to look a name up.
        struct in_addr found;
        char text[INET_ADDRSTRLEN] = "";
        found.s_addr = address;
        inet_ntop(AF_INET, &found, text, sizeof(text));
        mIp = text;
        mSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if(mSocket < 0)
            return;
        const int yes = 1;
        setsockopt(mSocket, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
        const struct sockaddr_in to = place(address, port);
        if(connect(mSocket, reinterpret_cast<const struct sockaddr*>(&to), sizeof(to)) != 0 || fcntl(mSocket, F_SETFL, O_NONBLOCK) != 0)
        {
            lost();
            return;
        }
        Object greeting;
        if(!greeting.parse(await(5000)) || kindOf(greeting) != "Greeting" || greeting.get<Number>("verMajor") != 0.0 || greeting.get<Number>("verMinor") != 8.0)
            lost();
    }

    Lobby::~Lobby()
    {
        if(mJoined && mSocket >= 0)
            envelop(make(kFront, "LeaveRoom").json());
        if(mSocket >= 0)
            close(mSocket);
    }

    void Lobby::lost()
    {
        if(mSocket >= 0)
            close(mSocket);
        mSocket = -1;
    }

    bool Lobby::read()
    {
        while(mSocket >= 0)
        {
            const int got = recv(mSocket, sDatagram, sizeof(sDatagram), 0);
            if(got > 0)
                mBuffer.append(sDatagram, got);
            else
            {
                if(got == 0 || (errno != EAGAIN && errno != EWOULDBLOCK))
                    lost();
                break;
            }
        }
        return !mBuffer.empty();
    }

    // Messages have nothing between them: an object ends with its last bracket, and a word has four letters.
    bool Lobby::next(std::string& message)
    {
        if(mBuffer.empty())
            return false;
        if(mBuffer[0] != '{')
        {
            if(mBuffer.size() < 4)
                return false;
            message = mBuffer.substr(0, 4);
            mBuffer.erase(0, 4);
            return true;
        }
        int depth = 0;
        bool inside = false;
        for(size_t i = 0; i < mBuffer.size(); ++i)
        {
            const char c = mBuffer[i];
            if(inside)
            {
                if(c == '\\') ++i;
                else if(c == '"') inside = false;
            }
            else if(c == '"') inside = true;
            else if(c == '{' || c == '[') ++depth;
            else if((c == '}' || c == ']') && --depth == 0)
            {
                message = mBuffer.substr(0, i + 1);
                mBuffer.erase(0, i + 1);
                return true;
            }
        }
        return false;
    }

    std::string Lobby::await(int milliseconds)
    {
        std::string message;
        const uint64_t until = now() + milliseconds;
        while(!next(message))
        {
            const uint64_t t = now();
            if(mSocket < 0 || t >= until)
                return std::string();
            struct pollfd wait = {mSocket, POLLIN, 0};
            ::poll(&wait, 1, static_cast<int>(until - t));
            read();
        }
        return message;
    }

    void Lobby::send(const std::string& message)
    {
        size_t at = 0;
        const uint64_t until = now() + 2000;
        while(mSocket >= 0 && at < message.size())
        {
            const int sent = ::send(mSocket, message.data() + at, message.size() - at, 0);
            if(sent > 0)
                at += sent;
            else if((errno == EAGAIN || errno == EWOULDBLOCK) && now() < until)
            {
                struct pollfd wait = {mSocket, POLLOUT, 0};
                ::poll(&wait, 1, 50);
            }
            else
                lost();
        }
    }

    void Lobby::envelop(const std::string& message)
    {
        Object o = make(kFront, "Envelop");
        o << "roomName" << mRoom.mName;
        o << "data" << message;
        send(o.json());
    }

    std::vector<RoomInfo> Lobby::getRooms(const std::string& ip, uint16_t port)
    {
        Finder finder;
        const uint64_t until = now() + 3000;
        if(finder.start(ip, port))
            while(now() < until && !finder.poll())
                ::poll(NULL, 0, 10);
        return finder.rooms();
    }

    Lobby::Status Lobby::enter(const std::string& answer, const std::string& player, Callback* callback, bool host)
    {
        if(!mRoom.deserialize(answer))
            return answer == "FULL" ? ROOM_IS_FULL : answer == "NAME" ? NAME_EXISTS : answer == "ROOM" ? ROOM_EXISTS : FAIL;
        mPlayer = player;
        mCallback = callback;
        mJoined = true;
        mIsHost = host;
        mCallback->onJoined(this, mRoom);
        return SUCCESS;
    }

    Lobby::Status Lobby::createRoom(const std::string& player, const std::string& room, const std::string& description, uint32_t limit, uint32_t reserved, Callback* callback)
    {
        Object o = make(kFront, "CreateRoom");
        o << "playerName" << player;
        o << "roomName" << room;
        o << "description" << description;
        o << "playersLimit" << limit;
        o << "playersReserved" << reserved;
        o << "userParam" << std::string();
        send(o.json());
        return enter(await(5000), player, callback, true);
    }

    Lobby::Status Lobby::joinRoom(const std::string& player, const RoomInfo& room, Callback* callback)
    {
        Object o = make(kFront, "JoinRoom");
        o << "playerName" << player;
        o << "roomName" << room.getName();
        send(o.json());
        return enter(await(5000), player, callback, false);
    }

    void Lobby::say(const std::string& message, bool toSelf)
    {
        Object o = make(kFront, "Message");
        o << "sender" << mPlayer;
        o << "data" << message;
        o << "toSelf" << toSelf;
        envelop(o.json());
    }

    void Lobby::startSession(const std::string& data)
    {
        Object o = make(kFront, "StartSession");
        o << "data" << data;
        envelop(o.json());
    }

    void Lobby::reconfigure(uint32_t limit, uint32_t reserved)
    {
        Object o = make(kFront, "Reconfigure");
        o << "playersLimit" << limit;
        o << "playersReserved" << reserved;
        envelop(o.json());
    }

    void Lobby::receive()
    {
        if(!mJoined)
            return;
        read();
        std::string text;
        while(mJoined && next(text))
        {
            Object o;
            if(!o.parse(text))
                continue;
            const std::string kind = kindOf(o);
            if(kind == "Update")
            {
                if(fill(mRoom, o.get<Object>("room")))
                    mCallback->onRoomUpdate(this, mRoom, o.get<std::string>("sender"), static_cast<uint8_t>(o.get<Number>("flags")));
            }
            else if(kind == "Message")
                mCallback->onMessage(this, mRoom, o.get<std::string>("sender"), o.get<std::string>("data"));
            else if(kind == "SessionStarted")
                // At the address that led here: the server may know itself by another one.
                mCallback->onSessionStart(this, mRoom, std::make_shared<Session>(mIp, static_cast<uint16_t>(o.get<Number>("port")), mPlayer,
                    static_cast<uint32_t>(o.get<Number>("id"))), o.get<std::string>("data"));
            else if(kind == "Ejected")
            {
                mJoined = false;
                mCallback->onLeft(this, mRoom, static_cast<uint8_t>(o.get<Number>("flags")));
            }
            else if(kind == "ReconfigureSucc")
            {
                if(fill(mRoom, o.get<Object>("room")))
                    mCallback->onRoomUpdate(this, mRoom, mRoom.mHost, FLAG_RECONFIGURED_BY_HOST);
            }
            else if(kind == "ReconfigureSuck")
                mCallback->onRoomUpdate(this, mRoom, mPlayer, FLAG_RECONFIGURE_FAIL);
        }
        if(mSocket < 0 && mJoined)
        {
            mJoined = false;
            mCallback->onLeft(this, mRoom, 0);
        }
    }

    // ---- Session ----

    Session::Session(const std::string& ip, uint16_t port, const std::string& player, uint32_t id) : mIp(ip), mPlayer(player), mPort(port), mId(id) {}

    Session::~Session() { quit(); }

    void Session::quit()
    {
        if(mSocket >= 0)
        {
            Object o = make(kBack, "Quit");
            o << "playerName" << mPlayer;
            const std::string message = o.json();
            // Nothing answers it, so twice; the lobby's connection tells as well.
            send(message);
            send(message);
            close(mSocket);
        }
        mSocket = -1;
        mStarted = false;
    }

    void Session::send(const std::string& message)
    {
        Object o = make(kBack, "Envelop");
        o << "sessionId" << mId;
        o << "data" << message;
        const std::string whole = o.json();
        uint32_t address = 0;
        if(mSocket < 0 || !resolve(mIp, address))
            return;
        const struct sockaddr_in to = place(address, mPort);
        sendto(mSocket, whole.data(), whole.size(), 0, reinterpret_cast<const struct sockaddr*>(&to), sizeof(to));
    }

    void Session::ready()
    {
        mSaidReady = now();
        Object o = make(kBack, "Ready");
        o << "playerName" << mPlayer;
        // Our server then sends each car by itself as soon as it moves (Car). The original ignores this.
        o << "push" << true;
        send(o.json());
    }

    void Session::startup(SessionCallback* callback, uint32_t)
    {
        mCallback = callback;
        mSocket = openDatagrams(false);
        mFailed = mSocket < 0;
        mBegan = mHeard = now();
        ready();
    }

    void Session::broadcast(const std::string& data, const std::string& shared, bool forced)
    {
        if(!mStarted)
            return;
        Object o = make(kBack, "Update");
        o << "playerName" << mPlayer;
        o << "timestamp" << now() - mBegan + 1;
        o << "forceBroadcast" << forced;
        o << "data" << data;
        o << "sharedData" << shared;
        send(o.json());
    }

    void Session::receive()
    {
        while(mSocket >= 0)
        {
            const int got = recv(mSocket, sDatagram, sizeof(sDatagram), 0);
            if(got <= 0)
                break;
            mHeard = now();
            Object o;
            if(!o.parse(std::string(sDatagram, got)))
                continue;
            const std::string kind = kindOf(o);
            if(kind == "Start")
            {
                if(!mStarted)
                {
                    mStarted = true;
                    mCallback->onStart(this);
                }
            }
            else if(kind == "Car")
            {
                SessionData cars;
                PlayerData& car = cars[o.get<std::string>("name")];
                car.data = o.get<std::string>("data");
                car.timestamp = static_cast<uint64_t>(o.get<Number>("timestamp"));
                mCallback->onUpdate(this, cars, PlayerData());
            }
            else if(kind == "SessionState")
            {
                Array list;
                list.parse(o.get<std::string>("data"));
                SessionData cars;
                for(size_t i = 0; i < list.size(); ++i)
                {
                    const Object entry = list.get<Object>(i);
                    PlayerData& car = cars[entry.get<std::string>("name")];
                    car.data = entry.get<std::string>("data");
                    car.timestamp = static_cast<uint64_t>(entry.get<Number>("timestamp"));
                }
                PlayerData shared;
                shared.data = o.get<std::string>("sharedData");
                shared.timestamp = static_cast<uint64_t>(o.get<Number>("sharedTimestamp"));
                mCallback->onUpdate(this, cars, shared);
            }
            else if(kind == "ClockSync")
            {
                if(static_cast<int>(o.get<Number>("id", -1.0)) == mClockId)
                    mPing = (now() - mClockAsked) / 2;
            }
            else if(kind == "Quit")
            {
                const std::string who = o.get<std::string>("playerName");
                if(who != mPlayer)
                    mCallback->onQuit(this, who, false);
                else
                {
                    mFailed = true;
                    mStarted = false;
                    mCallback->onQuit(this, who, true);
                    return;
                }
            }
        }
        if(mSocket < 0 || mFailed)
            return;
        const uint64_t t = now();
        if(!mStarted && t - mSaidReady > 1000)
            ready();
        if(t - mHeard > (mStarted ? kGone : 40000))
        {
            mFailed = true;
            mStarted = false;
            mCallback->onQuit(this, mPlayer, true);
            return;
        }
        if(mStarted && (!mClockAsked || t - mClockAsked > 3000))
        {
            mClockAsked = t;
            mClockId = (mClockId + 1) % 250;
            Object o = make(kBack, "ClockSync");
            o << "id" << mClockId;
            o << "requestTime" << t;
            o << "responseTime" << 0;
            send(o.json());
        }
    }
}
