// Multiplayer over a network: finding a server, its rooms, and the room before and after each race. Part of
// WiiFrontEnd.cpp, inside its namespace. The server is in server/, and the PC version uses the same one.
namespace
{
    const char* const kOnlineFile = "sd:/powerslide/wii_online.txt";
    const size_t kNameLength = 15;
#if defined(PC)
#define DONE_KEY "ENTER"
#define DONE_SHORT "ENTER"
#define NO_KEY "ESC"
#else
#define DONE_KEY "START OR DONE"
#define DONE_SHORT "START"
#define NO_KEY "B"
#endif
#if defined(PC)
    const char* const kConsole = "PC";
#elif defined(X360)
    const char* const kConsole = "XBOX 360";
#else
    const char* const kConsole = "WII";
#endif
    const size_t kBroadcast = 50;// ms between two reports of where this car is

    struct Server { std::string name, address; };// no address: look for one at home
    Server sServer;

    struct Mate { std::string driver; bool ready; };

    // What happens in the room, as the controller tells it.
    struct Room : public MultiplayerControllerEvents
    {
        std::shared_ptr<MultiplayerController> controller;
        bool host = false, ready = false, canStart = false, racing = false, over = false;
        int announce = 0;// pictures until this player's choices are told again
        std::string name, leader, me;
        std::map<std::string, Mate> mates;
        std::vector<std::string> said;
        int track = 0, laps = 3, computers = 0, level = 0;
        MultiplayerSessionStartInfo race;

        void say(const std::string& line)
        {
            said.push_back(line);
            if(said.size() > 4)
                said.erase(said.begin());
        }
        void join(const std::string& player)
        {
            if(player == me || mates.count(player))
                return;
            const Mate mate = {"frantic", false};
            mates[player] = mate;
        }
        void drop(const std::string& player)
        {
            mates.erase(player);
            if(player == leader && !host)
                over = true;
            if(player != me)
                say(player + " LEFT");
        }
        void onRoomEnter(const std::string&, const std::string& player, const std::vector<std::string>& players) override
        {
            me = player;
            for(size_t i = 0; i < players.size(); ++i)
                join(players[i]);
        }
        void onPlayerJoined(const std::string& player) override
        {
            join(player);
            say(player + " IS HERE");
            announce = 20;// the newcomer knows nothing yet
        }
        void onPlayerEjected(const std::string& player) override { drop(player); }
        void onPlayerLeft(const std::string& player) override { drop(player); }
        void onNewHost(const std::string&) override { over = !host; }
        void onReconfigure(const std::string&) override {}
        void onReconfigureFailed(const std::string&) override { say("NO ROOM FOR THAT MANY COMPUTER CARS"); }
        void onRoomClosed(const std::string&) override { over = true; }
        void onLobbyMessage(const std::string& player, const MultiplayerLobbyData& data) override
        {
            if(data.mDataType != lobbyDataRegular)
                return;
            if(!data.mPlayerMessage.empty())
                say(player == leader && !mates.count(player) && player != me ? data.mPlayerMessage : player + ": " + data.mPlayerMessage);
            if(mates.count(player))
            {
                mates[player].driver = data.mCharacterName;
                mates[player].ready = data.mIsReady;
            }
            if(player == leader && !host && !data.mTrackName.empty())
            {
                track = trackIndex(data.mTrackName);
                laps = std::min(std::max(static_cast<int>(data.mLapsCount), 1), 10);
                computers = std::min(static_cast<int>(data.mAICount), 11);
                level = std::min(static_cast<int>(data.mAIStrength), 3);
            }
        }
        void onPlayerAddedToSession(const std::string&) override {}
        void onPlayerQuitSession(const std::string&, bool) override {}
        void onSessionReadyToStart() override { canStart = true; }
        void onSessionNotReadyToStart() override { canStart = false; }
        void onSessionStart(const MultiplayerSessionStartInfo& info) override
        {
            race = info;
            racing = true;
        }
        void onSessionUpdate(const playerToData&, const std::vector<MultiplayerSessionData>&, bool) override {}
        void onError(const std::string&) override {}
    };
    Room sRoom;
    const std::vector<std::string>* sDrivers = NULL;
    std::string sGoodbye;// why the player is out of the room

    void loadServer()
    {
        static bool loaded = false;
        if(loaded)
            return;
        loaded = true;
        if(FILE* f = fopen(kOnlineFile, "rb"))
        {
            char line[128];
            while(fgets(line, sizeof(line), f))
            {
                line[strcspn(line, "\r\n")] = 0;
                if(strncmp(line, "name ", 5) == 0)
                    sServer.name = std::string(line + 5).substr(0, kNameLength);
                if(strncmp(line, "server ", 7) == 0)
                    sServer.address = line + 7;
            }
            fclose(f);
        }
        if(sServer.name.empty())
        {
#if defined(X360) && !defined(PC)
            uint32_t user = 0;
            char tag[XSDK_XAM_GAMERTAG_BYTES] = "";
            if(xsdk_xam_signed_in_user(&user, tag) == 0)
                sServer.name = tag;
#elif defined(__wii__)
            // The name in the console's own settings, in UTF-16.
            u16 nick[16] = {0};
            if(CONF_Init() >= 0 && CONF_GetNickName(reinterpret_cast<u8*>(nick)) > 0)
                for(size_t i = 0; i < 10 && nick[i]; ++i)
                    if(nick[i] >= 32 && nick[i] < 127 && nick[i] != '"' && nick[i] != '\\')
                        sServer.name += static_cast<char>(nick[i]);
#endif
            if(sServer.name.empty())
                sServer.name = "PLAYER " + number(100 + static_cast<int>(gettime() % 900));
        }
    }

    void saveServer()
    {
        if(FILE* f = fopen(kOnlineFile, "wb"))
        {
            fprintf(f, "name %s\nserver %s\n", sServer.name.c_str(), sServer.address.c_str());
            fclose(f);
        }
    }

    void keepInTouch()
    {
        if(sRoom.controller)
            sRoom.controller->receiveData();
    }

    // Letters to pick with the pad. False if the player changed their mind.
    bool type(const std::string& what, const std::string& help, std::string& value, size_t longest)
    {
        const char* const kKeys[4] = {"1234567890", "ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ.-!?"};
        const std::vector<std::string> ends = {"SPACE", "DELETE", "DONE"};
        std::string now = upper(plain(value));
        int row = 1, col = 0;
#if defined(PC)
        struct Typing
        {
            Typing() { pcTyping(true); }
            ~Typing() { pcTyping(false); }
        } typing;
#endif
        for(;;)
        {
            const WiiInput::Controls in = readControls();
            keepInTouch();
#if defined(PC)
            const std::string typed = upper(pcTyped());
            for(size_t i = 0; i < typed.size(); ++i)
                if(typed[i] == '\b')
                    now = now.substr(0, now.empty() ? 0 : now.size() - 1);
                else if(now.size() < longest && (isalnum(static_cast<unsigned char>(typed[i])) || strchr(" .-!?:", typed[i])))
                    now += typed[i];
#endif
            if(sPoint >= 0)
            {
                row = sPoint / 10;
                col = sPoint % 10;
            }
            const int width = row == 4 ? 3 : 10;
            if(in.up || in.down)
            {
                const int next = cycle(row, in.down ? 1 : -1, 0, 4);
                if(next == 4) col = std::min(col / 3, 2);
                else if(row == 4) col = col * 3 + 1;
                row = next;
            }
            if(in.left || in.right)
                col = cycle(col, in.right ? 1 : -1, 0, width - 1);
            if(in.up || in.down || in.left || in.right)
                WiiSound::play(WiiSound::MenuMove);
            if(in.back)
                return false;
            if(in.accept || in.pause)
            {
                WiiSound::play(WiiSound::MenuPick);
                if(in.pause || (row == 4 && col == 2))
                {
                    while(!now.empty() && now[now.size() - 1] == ' ')
                        now.resize(now.size() - 1);
                    value = now;
                    return true;
                }
                if(row == 4 && col == 1)
                    now = now.substr(0, now.empty() ? 0 : now.size() - 1);
                else if(now.size() < longest)
                    now += row == 4 ? ' ' : kKeys[row][col];
            }
            beginScreen();
            background();
            title(what, "");
            rect(60, 76, 520, 44, kDark);
            fitText(Big, 320, 88, 20, 500, now + "_", kOrange, Center);
            for(int r = 0; r < 4; ++r)
                for(int c = 0; c < 10; ++c)
                {
                    const float x = 102 + c * 44.0f, y = 142 + r * 42.0f;
                    spot(x, y, 44, 42, r * 10 + c);
                    rect(x, y, 40, 38, r == row && c == col ? kButton : kDark);
                    text(Big, x + 20, y + 10, 18, std::string(1, kKeys[r][c]), kWhite, Center);
                }
            for(int c = 0; c < 3; ++c)
            {
                const float x = 102 + c * 146.0f;
                spot(x, 312, 146, 38, 40 + c);
                rect(x, 312, 142, 38, row == 4 && c == col ? kButton : kDark);
                text(Big, x + 71, 322, 17, ends[c], kWhite, Center);
            }
            hint(help);
            endScreen();
        }
    }

    void waiting(const std::string& what)
    {
        beginScreen();
        background();
        title("MULTIPLAYER", "");
        text(Big, 320, 210, 22, what, kWhite, Center);
        endScreen();
    }

    // "somewhere.net:8800"; the port may be left out.
    uint16_t portOf(std::string& address)
    {
        const size_t colon = address.find(':');
        if(colon == std::string::npos)
            return 8800;
        const int port = atoi(address.c_str() + colon + 1);
        address.resize(colon);
        return static_cast<uint16_t>(port > 0 && port < 65536 ? port : 8800);
    }

    void leaveRoom(const std::string& why)
    {
        WiiDebugLog("[NET] out of the room: %s\n", why.c_str());
        if(sRoom.controller)
            sRoom.controller->setEvents(NULL);
        sRoom.controller.reset();
        sGoodbye = why;
    }

    bool enterRoom(GameState& gs, const std::string& ip, uint16_t port, const multislider::RoomInfo* info)
    {
        waiting("CONNECTING");
        sRoom = Room();
        sRoom.host = info == NULL;
        sRoom.track = sChoice.track;
        sRoom.laps = sChoice.laps;
        sRoom.level = sChoice.level;
        bool in;
        if(info)
        {
            sRoom.name = info->getName();
            sRoom.leader = info->getHostName();
            sRoom.controller = std::make_shared<MultiplayerControllerSlave>(&sRoom, kBroadcast);
            in = sRoom.controller->startLobbySlave(ip, port, sServer.name, sRoom.name);
        }
        else
        {
            if(!kTracks[sRoom.track].race)
                sRoom.track = 0;
            sRoom.name = sServer.name + "'S ROOM";
            sRoom.leader = sServer.name;
            sRoom.controller = std::make_shared<MultiplayerControllerMaster>(&sRoom, kBroadcast);
            in = sRoom.controller->startLobbyMaster(ip, port, sServer.name, sRoom.name, GameState::mRaceGridCarsMax, 0, kConsole);
        }
        WiiDebugLog("[NET] %s \"%s\" as %s: %s\n", info ? "joining" : "opening", sRoom.name.c_str(), sServer.name.c_str(), in ? "in" : "refused");
        if(!in)
        {
            const multislider::Lobby::Status why = sRoom.controller->getEnterStatus();
            leaveRoom(why == multislider::Lobby::ROOM_IS_FULL ? "THAT ROOM IS FULL" :
                why == multislider::Lobby::NAME_EXISTS ? "SOMEBODY THERE HAS YOUR NAME. CHANGE YOURS." :
                why == multislider::Lobby::ROOM_EXISTS ? "YOU HAVE A ROOM OPEN ALREADY. CHANGE YOUR NAME." : "COULD NOT GET IN. TRY AGAIN.");
            return false;
        }
        sRoom.announce = 1;
        return true;
    }

    void announce(GameState& gs, const std::string& words)
    {
        // A host is always ready: the race starts when it says so.
        const MultiplayerLobbyData data(sRoom.host || sRoom.ready, (*sDrivers)[sChoice.driver], words, sRoom.host ? kTracks[sRoom.track].name : "",
            sRoom.computers, sRoom.level, sRoom.laps);
        sRoom.controller->sendLobbyMessage(data, true);
        sRoom.announce = 0;
    }

    // Names from the network are not to be trusted.
    std::string knownDriver(const std::string& driver)
    {
        for(size_t i = 0; i < sDrivers->size(); ++i)
            if(lower((*sDrivers)[i]) == lower(driver))
                return (*sDrivers)[i];
        return "frantic";
    }

    void startAsHost(GameState& gs)
    {
        MultiplayerControllerMaster* const master = static_cast<MultiplayerControllerMaster*>(sRoom.controller.get());
        gs.setRaceParameters(kTracks[sRoom.track].name, static_cast<AIStrength>(sRoom.level), sRoom.laps);
        gs.setAICountInRace(sRoom.computers);
        std::vector<size_t> slots;
        std::vector<std::string> taken = master->getAllPlayersSkins();
        const std::vector<std::string> computers = RacingGridGeneration().generate(gs, taken, slots);
        gs.setAICharacters(computers);
        for(size_t q = 0; q < gs.getAICountInRace(); ++q)
        {
            gs.getAICar(q).setCharacterName(computers[q]);
            gs.getAICar(q).setSlotIndex(slots[q]);
        }
        master->setAISkins(computers);
        master->startSession(kTracks[sRoom.track].name, sRoom.level, sRoom.laps);
    }

    // The game's settings for the race that the server has started.
    void prepareRace(GameState& gs)
    {
        MultiplayerSessionStartInfo& race = sRoom.race;
        if(!sRoom.host)
        {
            sRoom.track = trackIndex(race.mTrackName);
            sRoom.level = std::min(static_cast<int>(race.mAIStrength), 3);
            sRoom.laps = std::min(std::max(static_cast<int>(race.mLapsCount), 1), 10);
        }
        const size_t grid = GameState::mRaceGridCarsMax;
        if(race.mPlayers.size() + race.mAISkins.size() > grid)
            race.mAISkins.resize(grid - std::min(grid, race.mPlayers.size()));
        for(size_t i = 0; i < race.mAISkins.size(); ++i)
            race.mAISkins[i] = knownDriver(race.mAISkins[i]);
        for(std::map<std::string, std::string>::iterator i = race.mPlayersSkins.begin(); i != race.mPlayersSkins.end(); ++i)
            i->second = knownDriver(i->second);
        const std::map<std::string, std::string>::const_iterator own = race.mPlayersSkins.find(sRoom.me);
        gs.getPlayerCar().setCharacterName(own != race.mPlayersSkins.end() ? own->second : (*sDrivers)[sChoice.driver]);
        gs.setMultiplayerMaster(race.mIsHost);
        gs.setTransmissionType(sChoice.gears ? trAuto : trManual);
        gs.setKMPh(sChoice.units != 0);
        gs.setRaceParameters(kTracks[sRoom.track].name, static_cast<AIStrength>(sRoom.level), sRoom.laps);
        if(!race.mIsHost)
            gs.setAICountInRace(0);
        else if(!sRoom.host)
        {
            // Nobody hosts the server's own room, and it has picked this console to drive the computer's cars.
            gs.setAICountInRace(race.mAISkins.size());
            gs.setAICharacters(race.mAISkins);
            for(size_t q = 0; q < race.mAISkins.size(); ++q)
            {
                gs.getAICar(q).setCharacterName(race.mAISkins[q]);
                gs.getAICar(q).setSlotIndex(RacingGridGeneration().getSlot(gs, race.mAISkins[q]));
            }
        }
        checkFiles(gs);
        saveChoice(sChoice, *sDrivers);
        sMode = ModeRaceMulti;
        freeImages();
        WiiDebugLog("[NET] race on %s, %u players, %u computers\n", kTracks[sRoom.track].name,
            static_cast<unsigned int>(race.mPlayers.size()), static_cast<unsigned int>(race.mAISkins.size()));
    }

    void drawOnlineResults(const GameState& gs, const std::vector<OnlineResult>& board)
    {
        rect(kLeft - 6, 60, kRight - kLeft + 12, 32.0f + board.size() * 26.0f, kDark);
        text(Small, 76, 66, 14, "PLAYER", kDim);
        text(Small, 290, 66, 14, "CAR", kDim);
        text(Small, 494, 66, 14, "TIME", kDim, Right);
        text(Small, kRight - 4, 66, 14, "BEST LAP", kDim, Right);
        for(size_t i = 0; i < board.size(); ++i)
        {
            const OnlineResult& r = board[i];
            const float y = 91 + i * 26.0f;
            const u32 colour = r.me ? kOrange : r.name.empty() ? kDim : kWhite;
            const std::string driver = knownDriver(r.driver);
            tableRow(y, r.me);
            text(Small, 62, y, 16, number(i + 1), colour, Right);
            fitText(Small, 76, y, 16, 206, r.name.empty() ? driverTitle(driver) : plain(r.name), colour);
            fitText(Small, 290, y, 16, 118, carTitle(gs, driver), colour);
            text(Small, 494, y, 16, r.total > 0.0f ? clock(r.total) : "DNF", colour, Right);
            text(Small, kRight - 4, y, 16, clock(r.best), colour, Right);
        }
    }

    bool finishedFirst(const OnlineResult& a, const OnlineResult& b)
    {
        return (a.total > 0.0f ? a.total : 1e9f) < (b.total > 0.0f ? b.total : 1e9f);
    }

    enum RoomRow { RoomGo, RoomDriver, RoomTrack, RoomLaps, RoomComputers, RoomLevel, RoomSay, RoomLeave };

    // True when a race starts, false when the player is out of the room.
    bool roomScreen(GameState& gs, std::vector<OnlineResult> results)
    {
        std::vector<RoomRow> rows;
        rows.push_back(RoomGo);
        rows.push_back(RoomDriver);
        if(sRoom.host)
        {
            rows.push_back(RoomTrack);
            rows.push_back(RoomLaps);
            rows.push_back(RoomComputers);
            rows.push_back(RoomLevel);
        }
        rows.push_back(RoomSay);
        rows.push_back(RoomLeave);
        const char* const labels[] = {"", "DRIVER", "TRACK", "LAPS", "COMPUTER CARS", "THEIR LEVEL", "", ""};
        std::stable_sort(results.begin(), results.end(), finishedFirst);
        size_t row = 0;
        int seen = 0;// pictures looked at, dropped now and then to bound memory
        WiiGX::Renderer::getInstance().setClearColor(0, 0, 0, 255);
        for(;;)
        {
            const WiiInput::Controls in = readControls();
            keepInTouch();
            if(!sRoom.controller->isInRoom() || sRoom.over)
            {
                leaveRoom(sRoom.over ? "THE HOST CLOSED THE ROOM" : "THE SERVER IS GONE");
                freeImages();
                return false;
            }
            if(sRoom.racing && sRoom.controller->isSessionStarted())
            {
                sRoom.racing = false;
                prepareRace(gs);
                return true;
            }
            if(sRoom.racing && sRoom.controller->isSessionFailed())
            {
                sRoom.racing = false;
                sRoom.controller->clearSession();
                sRoom.say("THE RACE DID NOT START");
                sRoom.announce = 1;
            }
            if(sRoom.announce > 0 && --sRoom.announce == 0)
                announce(gs, "");

            if(!results.empty())
            {
                if(in.accept || in.back || in.pause)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    results.clear();
                }
                else
                {
                    beginScreen();
                    background();
                    title("RESULTS", trackTitle(gs, trackIndex(gs.getTrackName())));
                    drawOnlineResults(gs, results);
                    if(sRoom.racing)
                        text(Small, 320, 400, 15, "THE NEXT RACE IS STARTING", kOrange, Center);
                    buttons(list("BACK TO THE ROOM"), 0);
                    endScreen();
                    continue;
                }
            }

            const int players = 1 + static_cast<int>(sRoom.mates.size());
            if(!sRoom.racing)
                pointed(row, static_cast<int>(rows.size()));
            const RoomRow at = rows[row];
            if(!sRoom.racing)
            {
                if(in.up || in.down)
                {
                    row = cycle(static_cast<int>(row), in.down ? 1 : -1, 0, static_cast<int>(rows.size()) - 1);
                    WiiSound::play(WiiSound::MenuMove);
                }
                const int by = in.right ? 1 : in.left ? -1 : 0;
                if(by && at >= RoomDriver && at <= RoomLevel)
                {
                    switch(at)
                    {
                    case RoomDriver: sChoice.driver = cycle(sChoice.driver, by, 0, static_cast<int>(sDrivers->size()) - 1); break;
                    case RoomTrack: do sRoom.track = cycle(sRoom.track, by, 0, kTrackCount - 1); while(!kTracks[sRoom.track].race); ++seen; break;
                    case RoomLaps: sRoom.laps = cycle(sRoom.laps, by, 1, 10); break;
                    case RoomLevel: sRoom.level = cycle(sRoom.level, by, 0, 3); break;
                    case RoomComputers:
                        sRoom.computers = cycle(sRoom.computers, by, 0, 12 - std::max(players, 2));
                        static_cast<MultiplayerControllerMaster*>(sRoom.controller.get())->reconfigureSession(sRoom.computers);
                        break;
                    default: break;
                    }
                    WiiSound::play(WiiSound::MenuMove);
                    sRoom.announce = 25;// once the player has settled on something
                }
                if(in.accept || in.pause)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    if(at == RoomLeave && in.accept)
                    {
                        leaveRoom("");
                        freeImages();
                        return false;
                    }
                    if(at == RoomSay && in.accept)
                    {
                        std::string words;
                        if(type("SAY SOMETHING", DONE_KEY ": SEND    " NO_KEY ": NEVER MIND", words, 48) && !words.empty())
                            announce(gs, words);
                        continue;
                    }
                    if(at != RoomGo)
                        row = 0;
                    else if(!sRoom.host)
                    {
                        sRoom.ready = !sRoom.ready;
                        announce(gs, "");
                    }
                    else if(sRoom.canStart && players > 1)
                    {
                        // The choices may not have been told yet.
                        announce(gs, "");
                        startAsHost(gs);
                    }
                }
            }

            beginScreen();
            background();
            title(plain(sRoom.name), trackTitle(gs, sRoom.track));
            rect(kLeft - 6, 62, 316, 236, kDark);
            {
                // The names come from the server; the rest is what they have said.
                const std::vector<std::string>& names = sRoom.controller->getRoomInfo().getPlayers();
                const float step = names.size() > 9 ? 19.0f : 25.0f, size = names.size() > 9 ? 13.0f : 15.0f;
                for(size_t i = 0; i < names.size() && i < 12; ++i)
                {
                    const bool me = names[i] == sRoom.me;
                    const std::map<std::string, Mate>::const_iterator mate = sRoom.mates.find(names[i]);
                    const bool ready = me ? sRoom.host || sRoom.ready : mate != sRoom.mates.end() && mate->second.ready;
                    const float y = 72 + i * step;
                    fitText(Small, kLeft + 2, y, size, 156, plain(names[i]), me ? kOrange : kWhite);
                    smallCar(gs, me ? (*sDrivers)[sChoice.driver] : knownDriver(mate != sRoom.mates.end() ? mate->second.driver : ""), kLeft + 164, y);
                    text(Small, kLeft + 304, y, size, names[i] == sRoom.leader ? "HOST" : ready ? "READY" : "NOT READY",
                        ready || names[i] == sRoom.leader ? kOrange : kDim, Right);
                }
            }
            rect(kLeft - 6, 302, 316, 66, kDark);
            for(size_t i = 0; i < sRoom.said.size(); ++i)
                fitText(Small, kLeft + 2, 308 + i * 15.0f, 12, 300, plain(sRoom.said[i]), i + 1 == sRoom.said.size() ? kWhite : kDim);

            rect(350, 62, 262, 122, kDark);
            if(at == RoomDriver)
            {
                Image* const picture = driverPicture(gs, (*sDrivers)[sChoice.driver]);
                const float w = height(picture) ? 118.0f * width(picture) / height(picture) : 0.0f, fit = w > 258.0f ? 258.0f / w : 1.0f;
                image(picture, 481 - w * fit / 2, 64 + (118 - 118 * fit) / 2, w * fit, 118 * fit);
            }
            else
            {
                image(load("gameshell/track" + number(kTracks[sRoom.track].picture) + ".bmp"), 398, 64, 166, 118);
                // Two lines beside the picture would not fit.
            }
            text(Small, 481, 189, 13, number(sRoom.laps) + (sRoom.laps == 1 ? " LAP" : " LAPS") +
                (sRoom.computers ? "    " + number(sRoom.computers) + " COMPUTER CARS, " + kLevels[sRoom.level] : ""), kDim, Center);
            for(size_t i = 0; i < rows.size(); ++i)
            {
                const float y = 212 + i * (rows.size() > 6 ? 19.5f : 30.0f), h = rows.size() > 6 ? 19.0f : 27.0f, s = rows.size() > 6 ? 13.0f : 16.0f;
                const bool lit = i == row;
                const float ty = y + (h - s) / 2;
                if(rows[i] < RoomDriver || rows[i] > RoomLevel)
                    spot(350, y, 262, h, static_cast<int>(i));
                else
                {
                    spot(350, y, 100, h, static_cast<int>(i), SpotOnly);
                    spot(450, y, 86, h, static_cast<int>(i), SpotLess);
                    spot(536, y, 86, h, static_cast<int>(i), SpotMore);
                }
                if(lit)
                    rect(350, y, 262, h, rows[i] >= RoomDriver && rows[i] <= RoomLevel ? kRowBack : kButton);
                if(rows[i] < RoomDriver || rows[i] > RoomLevel)
                {
                    const bool able = rows[i] != RoomGo || !sRoom.host || (sRoom.canStart && players > 1);
                    const std::string words = rows[i] == RoomSay ? "SAY SOMETHING" : rows[i] == RoomLeave ? "LEAVE THE ROOM" :
                        !sRoom.host ? sRoom.ready ? "WAIT, NOT READY" : "I AM READY" : able ? "START RACE" : players < 2 ? "WAITING FOR PLAYERS" : "WAITING UNTIL ALL ARE READY";
                    fitText(Big, 481, ty, s, 250, words, able ? kWhite : kDim, Center);
                    continue;
                }
                std::string value;
                switch(rows[i])
                {
                case RoomDriver: value = driverTitle((*sDrivers)[sChoice.driver]); break;
                case RoomTrack: value = trackTitle(gs, sRoom.track); break;
                case RoomLaps: value = number(sRoom.laps); break;
                case RoomComputers: value = number(sRoom.computers); break;
                default: value = kLevels[sRoom.level]; break;
                }
                text(Small, 356, ty, s - 1, labels[rows[i]], lit ? kWhite : kDim);
                fitText(Big, 536, ty, s, 128, value, lit ? kOrange : kWhite, Center);
                if(lit)
                {
                    text(Big, 462, ty, s, "<", kOrange, Center);
                    text(Big, 606, ty, s, ">", kOrange, Center);
                }
            }
            if(sRoom.racing)
            {
                rect(0, 196, 640, 60, 0x000000E0);
                text(Big, 320, 216, 20, "GETTING EVERYBODY TO THE START", kOrange, Center);
            }
            hint(at >= RoomDriver && at <= RoomLevel ? "UP/DOWN: CHOOSE    LEFT/RIGHT: CHANGE" : "UP/DOWN: CHOOSE    " PICK);
            iconBar("single", at == RoomDriver ? IconDriver : at == RoomTrack ? IconTrack : at == RoomLeave ? IconExit : at == RoomGo ? IconRace : IconOptions, 0);
            endScreen();
            if(seen > 12)
            {
                seen = 0;
                freeImages();
            }
        }
    }

    // The server's rooms. True when a race starts, false to go back to the menu.
    bool serverScreen(GameState& gs)
    {
        loadServer();
        multislider::Finder finder;
        std::string typed;
        uint16_t port = 8800;
        bool network = true, look = true;
        int row = 0, waited = 0;
        for(;;)
        {
            if(look)
            {
                look = false;
                waited = 0;
                typed = sServer.address;
                port = portOf(typed);
                if(!typed.empty())
                    waiting("LOOKING UP " + sServer.address);
                network = finder.start(typed, port);
            }
            const WiiInput::Controls in = readControls();
            finder.poll();
            ++waited;
            if(!network && typed.empty() && waited % 120 == 0)
                network = finder.start(typed, port);// a cable just put in
            const bool found = finder.answered();
            const std::vector<multislider::RoomInfo>& rooms = finder.rooms();
            const int shown = found ? std::min<int>(static_cast<int>(rooms.size()), 6) : 0;
            enum { NewRoom, Name, Address, Back, Options };
            row = std::min(row, shown + Options - 1);
            pointed(row, shown + Options);
            if(in.up || in.down)
            {
                row = cycle(row, in.down ? 1 : -1, 0, shown + Options - 1);
                WiiSound::play(WiiSound::MenuMove);
            }
            if(in.back || (in.accept && row == shown + Back))
            {
                WiiSound::play(WiiSound::MenuPick);
                sGoodbye.clear();
                freeImages();
                return false;
            }
            if(in.accept)
            {
                WiiSound::play(WiiSound::MenuPick);
                sGoodbye.clear();
                if(row == shown + Name)
                {
                    std::string name = sServer.name;
                    if(type("YOUR NAME", DONE_KEY ": KEEP    " NO_KEY ": NEVER MIND", name, kNameLength) && !name.empty())
                    {
                        sServer.name = name;
                        saveServer();
                    }
                }
                else if(row == shown + Address)
                {
                    std::string address = sServer.address;
                    if(type("SERVER ADDRESS", "LEAVE IT EMPTY TO LOOK ON YOUR OWN NETWORK    " DONE_SHORT ": KEEP    " NO_KEY ": NEVER MIND", address, 60))
                    {
                        address.erase(std::remove(address.begin(), address.end(), ' '), address.end());
                        sServer.address = lower(address);
                        saveServer();
                        look = true;
                    }
                }
                else if(found && row <= shown)
                {
                    const multislider::RoomInfo chosen = row < shown ? rooms[row] : multislider::RoomInfo();
                    const std::string ip = finder.from();
                    finder.stop();
                    if(enterRoom(gs, ip, port, row < shown ? &chosen : NULL) && roomScreen(gs, std::vector<OnlineResult>()))
                        return true;
                    look = true;
                }
                continue;
            }

            beginScreen();
            background();
            title("MULTIPLAYER", "");
            rect(kLeft - 6, 62, kRight - kLeft + 12, 186, kDark);
            text(Small, kLeft + 6, 70, 13, "ROOM", kDim);
            text(Small, 330, 70, 13, "HOST", kDim);
            text(Small, kRight - 6, 70, 13, "PLAYERS", kDim, Right);
            for(int i = 0; i < shown; ++i)
            {
                const multislider::RoomInfo& r = rooms[i];
                const float y = 92 + i * 26.0f;
                spot(kLeft - 2, y - 6, kRight - kLeft + 4, 26, i);
                if(i == row)
                    rect(kLeft - 2, y - 6, kRight - kLeft + 4, 26, kButton);
                fitText(Small, kLeft + 6, y, 16, 280, plain(r.getName()), kWhite);
                // A server of ours says in the description what goes on in its own rooms.
                const std::string& about = r.getDescription();
                const bool racing = about.compare(0, 6, "Racing") == 0;
                fitText(Small, 330, y, 16, 180, racing ? "RACING" : about.compare(0, 7, "Waiting") == 0 ? "WAITING" : plain(r.getHostName()), racing ? kDim : kWhite);
                text(Small, kRight - 6, y, 16, number(r.getPlayersNumber()) + "/" + number(r.getPlayersLimit() - std::min(r.getReservedPlayersNumber(), r.getPlayersLimit())), kWhite, Right);
            }
            if(!shown)
            {
                const bool slow = waited > 300;
                text(Big, 320, 134, 18, !network ? typed.empty() ? "NO NETWORK. CHECK THE CONSOLE'S CABLE OR WI-FI." : "NO SUCH ADDRESS" :
                    found ? "NO ROOMS YET. OPEN ONE." : slow ? "NO ANSWER FROM A SERVER" : "LOOKING FOR A SERVER", slow || !network ? kRed : kWhite, Center);
                if(!found && slow && network)
                    text(Small, 320, 166, 14, typed.empty() ? "IF YOURS IS SOMEWHERE ELSE, TYPE ITS ADDRESS BELOW." : "IS IT ON, AND IS THE ADDRESS RIGHT?  STILL TRYING.", kDim, Center);
            }
            for(int i = 0; i < Options; ++i)
            {
                const float y = 256 + i * 28.0f;
                const bool lit = row == shown + i;
                spot(kLeft - 6, y, kRight - kLeft + 12, 28, shown + i);
                rect(kLeft - 6, y, kRight - kLeft + 12, 25, lit ? kButton : kDark);
                const u32 colour = i == NewRoom && !found ? kDim : kWhite;
                if(i == NewRoom || i == Back)
                    text(Big, 320, y + 5, 15, i == Back ? "BACK" : "OPEN A ROOM OF YOUR OWN", colour, Center);
                else
                {
                    text(Small, kLeft + 6, y + 6, 14, i == Name ? "YOUR NAME" : "SERVER", kDim);
                    fitText(Big, 200, y + 5, 15, 390, i == Name ? plain(sServer.name) : !sServer.address.empty() ? sServer.address :
                        found ? "FOUND AT " + finder.from() : "ON YOUR OWN NETWORK", colour);
                }
            }
            if(!sGoodbye.empty())
            {
                rect(0, 218, 640, 30, 0x000000E0);
                fitText(Big, 320, 226, 15, 600, sGoodbye, kOrange, Center);
            }
            hint("UP/DOWN: CHOOSE    " PICK "    " GO_BACK);
            iconBar("single", IconMode, (1u << IconTrack) | (1u << IconDriver) | (1u << IconRace));
            endScreen();
        }
    }
}

std::shared_ptr<MultiplayerController> onlineController() { return sRoom.controller; }
void leaveOnline() { leaveRoom(""); }
const MultiplayerSessionStartInfo& onlineRace() { return sRoom.race; }

bool onlineRoom(GameState& gs, const std::vector<OnlineResult>& results)
{
    if(sRoom.controller)
    {
        // Who came and went during the race.
        const std::vector<std::string> names = sRoom.controller->getRoomInfo().getPlayers();
        std::map<std::string, Mate> mates;
        for(size_t i = 0; i < names.size(); ++i)
            if(names[i] != sRoom.me)
            {
                const Mate newcomer = {"frantic", false};
                mates[names[i]] = sRoom.mates.count(names[i]) ? sRoom.mates[names[i]] : newcomer;
                mates[names[i]].ready = false;
            }
        sRoom.mates.swap(mates);
        sRoom.ready = sRoom.canStart = sRoom.racing = false;
        // Without its host a room can't go on: its new one may be a console that knows only how to join.
        sRoom.over = !sRoom.host && sRoom.leader != sRoom.controller->getRoomInfo().getHostName();
        sRoom.announce = 5;
        sRoom.controller->setEvents(&sRoom);
        if(roomScreen(gs, results))
            return true;
    }
    return serverScreen(gs);
}
