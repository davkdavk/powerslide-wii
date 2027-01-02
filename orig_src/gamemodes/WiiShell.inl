// The menus of the original: its pages, with its pictures, places, letters and greys, taken from its own gameshell.pgs.
// The icons along the bottom are the pages. Part of WiiFrontEnd.cpp.

        // What the original writes its lists in: at rest, pointed at, and not to be had.
        const u32 kRest = 0xB4B4B4FF, kOver = 0xFFFFFFFF, kGone = 0x787878FF;

        // "SINGLE RACE" as "Single Race", which is how the original has it.
        std::string proper(std::string s)
        {
            for(size_t i = 1; i < s.size(); ++i)
                if((isalpha(static_cast<unsigned char>(s[i - 1])) || s[i - 1] == '\'') && isalpha(static_cast<unsigned char>(s[i])))
                    s[i] = static_cast<char>(tolower(static_cast<unsigned char>(s[i])));
            return s;
        }

        void pageTitle(const std::string& name) { text(Big, 327, 11, 18, proper(name), kOver); }

        // One of a page's list. height is what the original's file has.
        void entry(float x, float y, float height, const std::string& name, bool over, bool able = true, float room = 290.0f, int row = -1)
        {
            if(row >= 0)
                spot(x - 6, y - 3, room + 6, height * 0.9f, row);
            const bool near = row >= 0 && able && !over && mouseIn(x - 6, y - 3, room + 6, height * 0.9f);
            fitText(Big, x, y, height * 0.63f, room, proper(name), near ? kOrange : !able ? (over ? 0xB09090FF : kGone) : over ? kOver : kRest);
        }

        void modePicture()
        {
            image(load("gameshell/tmga.bmp"), 0, 0, 197, 328);
            image(load("gameshell/tmgb.bmp"), 197, 0, 102, 217);
        }

        // car3_1s.bmp: the third car, and the first of its drivers.
        int carNumber(const GameState& gs, const std::string& driver) { return driverIcon(gs, driver)[3] - '0'; }

        class Shell
        {
        public:
            Shell(GameState& gs, const std::vector<std::string>& drivers) : mGs(gs), mDrivers(drivers), mPage(sPage), mSeen(0) {}

            // False when the player wants something else than a race here: the mode is then ModeRaceMulti.
            bool run(GameMode& mode)
            {
                // The page that was left last, but never the way out.
                mReached = std::min(static_cast<int>(mGs.getPlayerData().level), 3);
                if(sRow[IconRace] > 0)
                    sRow[IconRace] = 0;
                for(;;)
                {
                    const WiiInput::Controls in = readControls();
                    switch(mPage)
                    {
                    case IconMode:
                        if(modePage(in))
                        {
                            sPage = IconMode;
                            freeImages();
                            mode = ModeRaceMulti;
                            return false;
                        }
                        break;
                    case IconTrack: trackPage(in); break;
                    case IconDriver: carPage(in); break;
                    case IconOptions: optionsPage(in); break;
                    case IconRace:
                        if(racePage(in))
                        {
                            sPage = IconRace;
                            mode = sKind;
                            freeImages();
                            return true;
                        }
                        break;
                    default: exitPage(in); break;
                    }
                    if(mSeen > 10)
                    {
                        // Big pictures are dropped as others are looked at, to bound memory.
                        mSeen = 0;
                        freeImages();
                    }
                }
            }

        private:
            bool champion() const { return sKind == ModeRaceChampionship; }
            bool trial() const { return sKind == ModeRaceTimetrial; }
            int& driverChoice() { return champion() ? sChoice.champDriver : sChoice.driver; }
            int& levelChoice() { return champion() ? sChoice.champLevel : sChoice.level; }

            void go(int page)
            {
                if(page == IconTrack && champion())
                    page = mPage < page ? IconDriver : IconMode;// a championship has its own tracks
                mPage = page;
                mDeep = 0;
                freeImages();
                mSeen = 0;
            }

            // Up and down in the list, and to the other pages with left and right. True once one is picked.
            bool move(const WiiInput::Controls& in, int& row, int count, bool turns = true, bool twice = false)
            {
                bool accept = in.accept;
                if(sPointPage >= 0 && !(sPointPage == IconTrack && champion()))
                {
                    WiiSound::play(WiiSound::MenuPick);
                    go(sPointPage);
                    return false;
                }
                // The lists hold what is chosen, so the mouse must click: only passing over changes nothing. Where there is
                // something to look at first, a second click goes on.
                if(sClicked && pointed(row, count))
                {
                    ++mSeen;
                    accept = !twice;
                }
                if((in.up || in.down) && count > 1)
                {
                    row = cycle(row, in.down ? 1 : -1, 0, count - 1);
                    ++mSeen;
                    WiiSound::play(WiiSound::MenuMove);
                }
                if(turns && (in.left || in.right))
                {
                    const int before = mPage;
                    int to = cycle(mPage, in.right ? 1 : -1, 0, IconCount - 1);
                    if(to == IconTrack && champion())
                        to = in.right ? IconDriver : IconMode;
                    if(to != before)
                    {
                        WiiSound::play(WiiSound::MenuMove);
                        mPage = to;
                        mDeep = 0;
                        freeImages();
                    }
                    return false;
                }
                if(in.pause && mPage != IconRace)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    go(IconRace);
                    return false;
                }
                if(accept)
                    WiiSound::play(WiiSound::MenuPick);
                return accept;
            }

            void open(const std::string& name)
            {
                beginScreen();
                background();
                mTitle = name;
            }

            void close(const std::string& help)
            {
                pageTitle(mTitle);
                text(Small, 320, 376, 10.5f, help, 0xC8A078FF, Center);
                iconBar(champion() ? "champ" : trial() ? "time" : "single", static_cast<Icon>(mPage), champion() ? 1u << IconTrack : 0u, true);
                endScreen();
            }

            // True for the other players' races.
            bool modePage(const WiiInput::Controls& in)
            {
                if(mDeep == 1)
                {
                    // How good the others are. A championship that is under way can be gone on with.
                    const bool more = champion() && sRunning.on;
                    const int first = more ? 1 : 0;
                    int row = mGoOn && more ? 0 : levelChoice() + first;
                    const bool picked = move(in, row, 4 + first, false);
                    if(mPage != IconMode || !mDeep)
                        return false;
                    mGoOn = more && row == 0;
                    if(!mGoOn)
                        levelChoice() = row - first;
                    if(in.back)
                    {
                        WiiSound::play(WiiSound::MenuPick);
                        mDeep = 0;
                        return false;
                    }
                    if(picked && (mGoOn || !champion() || levelChoice() <= mReached))
                    {
                        go(mGoOn ? IconRace : champion() ? IconDriver : IconTrack);
                        return false;
                    }
                    open(champion() ? "CHAMPIONSHIP" : "DIFFICULTY");
                    if(champion())
                        image(load("gameshell/lcup.bmp"), 30, 30, 246, 290);
                    else
                        modePicture();
                    if(champion())
                    {
                        const int level = mGoOn ? sRunning.level : levelChoice();
                        const std::vector<std::string> tracks = championshipTracks(mGs, level);
                        for(size_t i = 0; i < tracks.size(); ++i)
                        {
                            const size_t now = mGs.getChampionship().getCurrentTrack();
                            const u32 colour = level > mReached || (mGoOn && i < now) ? kGone : mGoOn && i == now ? kOver : kRest;
                            text(Big, 66, 92 + i * 24.0f, 12, number(i + 1), colour, Right);
                            text(Big, 78, 92 + i * 24.0f, 12, proper(trackTitle(mGs, trackIndex(tracks[i]))), colour);
                        }
                    }
                    if(more)
                        entry(327, 60, 30, "CARRY ON, RACE " + number(mGs.getChampionship().getCurrentTrack() + 1), mGoOn, true, 290, 0);
                    for(int i = 0; i < 4; ++i)
                    {
                        const bool shut = champion() && i > mReached;
                        entry(327, 110 + i * 38.0f, 30, kLevels[i], !mGoOn && i == levelChoice(), !shut, 290, i + first);
                        if(champion() && mGs.getPlayerData().fruit[i])
                            text(Big, 600, 113 + i * 38.0f, 13, "Won", kOrange, Right);
                    }
                    if(champion() && !mGoOn && levelChoice() > mReached)
                        text(Small, 327, 280, 13, std::string("Win the ") + proper(kLevels[levelChoice() - 1]) + " level first.", kRed);
                    close("UP/DOWN: CHOOSE    " PICK "    " GO_BACK);
                    return false;
                }
                const GameMode kinds[3] = {ModeRaceSingle, ModeRaceChampionship, ModeRaceTimetrial};
#if defined(POWERSLIDE_ONLINE)
                const int count = 4;
#else
                const int count = 3;
#endif
                int& row = sRow[IconMode];
                const bool picked = move(in, row, count);
                if(mPage != IconMode)
                    return false;
                if(row < 3)
                    sKind = kinds[row];
                if(picked)
                {
                    if(row == 3)
                        return true;
                    if(row == 2)
                        go(IconTrack);
                    else
                    {
                        mDeep = 1;
                        mGoOn = true;
                        freeImages();
                    }
                    return false;
                }
                open("GAME MODE");
                modePicture();
                entry(327, 86, 35, "SINGLE PLAYER", row < 3);
                static const char* const kNames[3] = {"SINGLE RACE", "CHAMPIONSHIP", "TIME TRIAL"};
                for(int i = 0; i < 3; ++i)
                    entry(345, 122 + i * 26.0f, 25, kNames[i], row == i, true, 272, i);
                if(count > 3)
                    entry(327, 212, 35, "MULTI PLAYER", row == 3, true, 290, 3);
                text(Small, 327, 350, 9.5f, VERSION, kGone);
                close("UP/DOWN: CHOOSE    LEFT/RIGHT: OTHER PAGES    " PICK);
                return false;
            }

            void trackPage(const WiiInput::Controls& in)
            {
                Choice& c = sChoice;
                if(trial() && !timed(c.track))
                    c.track = 0;
                int track = c.track;
                const bool picked = move(in, track, kTrackCount, true, true);
                if(mPage != IconTrack)
                    return;
                while(trial() && !timed(track))
                    track = cycle(track, in.up ? -1 : 1, 0, kTrackCount - 1);
                c.track = track;
                if(in.back)
                    return leave(IconMode);
                if(picked)
                    return go(IconDriver);
                open("TRACK");
                image(load("gameshell/track" + number(kTracks[c.track].picture) + ".bmp"), 0, 0, 313, 218);
                for(int i = 0; i < kTrackCount; ++i)
                    entry(333, 50 + i * 26.0f, 27, trackTitle(mGs, i), i == c.track, !trial() || timed(i), 290, !trial() || timed(i) ? i : -1);
                if(timed(c.track))
                {
                    text(Big, 129, 243, 13, "Lap Record", kRest);
                    text(Big, 230, 243, 13, clock(recordTime(mGs, kTracks[c.track].name)), kOver);
                }
                if(!kTracks[c.track].race && !trial())
                    text(Big, 129, 268, 13, "No opponents here", kRest);
                close("UP/DOWN: CHOOSE    LEFT/RIGHT: OTHER PAGES    " PICK "    " GO_BACK);
            }

            void leave(int page)
            {
                WiiSound::play(WiiSound::MenuPick);
                go(page);
            }

            void carPage(const WiiInput::Controls& in)
            {
                // The cars in the order of their first drivers, and who drives the one that is pointed at.
                std::vector<int> cars, first, own;
                int& driver = driverChoice();
                const int mine = carNumber(mGs, mDrivers[driver]);
                int car = 0, who = 0;
                for(size_t i = 0; i < mDrivers.size(); ++i)
                {
                    const int number = carNumber(mGs, mDrivers[i]);
                    if(std::find(cars.begin(), cars.end(), number) == cars.end())
                    {
                        if(number == mine)
                            car = static_cast<int>(cars.size());
                        cars.push_back(number);
                        first.push_back(static_cast<int>(i));
                    }
                    if(number == mine)
                    {
                        if(static_cast<int>(i) == driver)
                            who = static_cast<int>(own.size());
                        own.push_back(static_cast<int>(i));
                    }
                }
                if(mDeep == 0)
                {
                    const int before = car;
                    const bool picked = move(in, car, static_cast<int>(cars.size()), true, true);
                    if(mPage != IconDriver)
                        return;
                    if(car != before)
                        driver = first[car];
                    if(in.back)
                        return leave(champion() ? IconMode : IconTrack);
                    if(picked)
                    {
                        mDeep = 1;
                        freeImages();
                        return;
                    }
                    open("CAR");
                    const std::string name = number(cars[car]);
                    image(load("gameshell/car" + name + (cars[car] == 0 ? "_1.bmp" : "_0.bmp")), 0, 0, 311, 219);
                    Image* const stats = load("gameshell/carst" + name + ".bmp");
                    image(stats, 169, 219, 119, 136);
                    static const char* const kStats[7] = {"Mass:", "Power:", "Acceleration:", "Traction:", "Top Speed:", "AeroDynamics:", "Stability:"};
                    static const float kStatsY[7] = {223, 243, 261, 280, 299, 317, 336};
                    for(int i = 0; stats && i < 7; ++i)
                        text(Big, 162, kStatsY[i] + 1, 9.5f, kStats[i], kRest, Right);
                    for(size_t i = 0; i < cars.size(); ++i)
                        entry(333, 54 + i * 40.0f, 30, carTitle(mGs, mDrivers[first[i]]), static_cast<int>(i) == car,
                            !champion() || levelNeeded(mGs, mGs.getSTRPowerslide().getCarFromCharacter(mDrivers[first[i]])) <= mReached, 290, static_cast<int>(i));
                    close("UP/DOWN: CHOOSE    LEFT/RIGHT: OTHER PAGES    " PICK "    " GO_BACK);
                    return;
                }
                const bool picked = move(in, who, static_cast<int>(own.size()), true, true);
                if(mPage != IconDriver)
                    return;
                driver = own[who];
                if(in.back)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    mDeep = 0;
                    freeImages();
                    return;
                }
                const int needs = champion() ? driverLevel(mGs, mDrivers[driver]) : 0;
                if(picked && needs <= mReached)
                    return go(IconRace);
                open("CHARACTER");
                Image* const face = driverPicture(mGs, mDrivers[driver]);
                image(face, 0, 0, width(face), height(face), needs > mReached ? 0x606060FF : kWhite);
                const float step = own.size() > 7 ? 28.0f : 40.0f;
                for(size_t i = 0; i < own.size(); ++i)
                    entry(333, 54 + i * step, 30, driverTitle(mDrivers[own[i]]), static_cast<int>(i) == who,
                        !champion() || driverLevel(mGs, mDrivers[own[i]]) <= mReached, 290, static_cast<int>(i));
                if(needs > mReached)
                    text(Small, 327, 345, 13, needs > 3 ? "Locked." : std::string("Win the ") + proper(kLevels[needs - 1]) + " level first.", kRed);
                close("UP/DOWN: CHOOSE    LEFT/RIGHT: OTHER PAGES    " PICK "    " GO_BACK);
            }

            void optionsPage(const WiiInput::Controls& in)
            {
                enum Option { Gears, Units, Video, Smooth, Shadows, Scores };
                static const Option kRows[] = {Gears, Units,
#if defined(PC)
                    Video,
#else
                    Smooth,
#if defined(X360)
                    Shadows,
#endif
#endif
                    Scores};
                const int count = static_cast<int>(sizeof(kRows) / sizeof(kRows[0]));
                static const char* const kNames[] = {"TRANSMISSION", "SPEED IN", "VIDEO", "ANTIALIASING", "CAR SHADOWS", "HIGH SCORES"};
                Choice& c = sChoice;
                int& row = sRow[IconOptions];
#if defined(PC)
                if(mDeep)
                {
                    if(sPointPage >= 0)
                    {
                        saveVideo();
                        WiiSound::play(WiiSound::MenuPick);
                        return go(sPointPage);
                    }
                    open("VIDEO");
                    modePicture();
                    const bool done = drawVideo(in, false);
                    close("UP/DOWN: CHOOSE    LEFT/RIGHT: CHANGE    " GO_BACK);
                    if(done)
                        mDeep = 0;
                    return;
                }
#endif
                pointed(row, count);
                const bool scores = kRows[row] == Scores || kRows[row] == Video;
                bool picked = move(in, row, count, scores);
                if(mPage != IconOptions)
                    return;
                if(in.back)
                    return leave(IconMode);
                if(picked && kRows[row] == Scores)
                {
                    saveChoice(c, mDrivers);
                    freeImages();
                    recordsScreen(mGs);
                    return;
                }
#if defined(PC)
                if(picked && kRows[row] == Video)
                {
                    mDeep = 1;
                    sVideoRow = 0;
                    return;
                }
#endif
                const int by = scores ? 0 : in.right || picked ? 1 : in.left ? -1 : 0;
                if(by)
                {
                    switch(kRows[row])
                    {
                    case Gears: c.gears = !c.gears; break;
                    case Units: c.units = !c.units; break;
#if defined(X360)
                    case Smooth: XenosVideo::setAntialiasing(cycle(XenosVideo::antialiasing(), by, 0, 2)); break;
                    case Shadows: XenosVideo::setRealShadows(!XenosVideo::realShadows()); break;
#else
                    case Smooth: WiiGX::Renderer::setSmooth(!WiiGX::Renderer::smooth()); break;
#endif
                    default: break;
                    }
                    WiiSound::play(WiiSound::MenuMove);
                    saveChoice(c, mDrivers);
                }
                open("OPTIONS");
                modePicture();
                for(int i = 0; i < count; ++i)
                {
                    std::string value;
                    switch(kRows[i])
                    {
                    case Gears: value = c.gears ? "AUTOMATIC" : "MANUAL"; break;
                    case Units: value = c.units ? "KM/H" : "MPH"; break;
#if defined(X360)
                    case Smooth: value = XenosVideo::antialiasing() == 0 ? "OFF" : XenosVideo::antialiasing() == 1 ? "2X" : "4X"; break;
                    case Shadows: value = XenosVideo::realShadows() ? "REAL" : "SIMPLE"; break;
#else
                    case Smooth: value = WiiGX::Renderer::smooth() ? "ON" : "OFF"; break;
#endif
                    default: break;
                    }
                    const float y = 72 + i * (count > 7 ? 35.0f : 40.0f);
                    entry(333, y, 27, kNames[kRows[i]], i == row, true, 160, i);
                    setting(505, 610, y, value == "KM/H" || value == "MPH" ? value : proper(value), i == row && kRows[i] != Scores && kRows[i] != Video, i);
                }
                close(scores ? "UP/DOWN: CHOOSE    LEFT/RIGHT: OTHER PAGES    " PICK "    " GO_BACK :
                    "UP/DOWN: CHOOSE    LEFT/RIGHT: CHANGE    " GO_BACK);
            }

            // A value, between arrows while it can be changed.
            void setting(float left, float right, float y, const std::string& value, bool over, int row)
            {
                if(value.empty())
                    return;
                spot(left - 8, y - 6, (right - left) / 2 + 8, 27, row, SpotLess);
                spot((left + right) / 2, y - 6, (right - left) / 2 + 8, 27, row, SpotMore);
                fitText(Big, (left + right) / 2, y, 16, right - left - 26, value, over ? kOver : kRest, Center);
                if(over)
                {
                    text(Big, left, y, 16, "<", kOrange, Left);
                    text(Big, right, y, 16, ">", kOrange, Right);
                }
            }

            // The starting grid. True when the race is on.
            bool racePage(const WiiInput::Controls& in)
            {
                Choice& c = sChoice;
                const bool resume = champion() && sRunning.on && mGoOn;
                if(trial() && !timed(c.track))
                    c.track = 0;
                const bool race = champion() || (kTracks[c.track].race && !trial());
                enum Field { Start, Laps, Opponents };
                std::vector<Field> fields(1, Start);
                if(race && !resume)
                    fields.push_back(Opponents);
                if(race && !champion())
                    fields.push_back(Laps);
                int& row = sRow[IconRace];
                row = std::min<int>(row, static_cast<int>(fields.size()) - 1);
                pointed(row, static_cast<int>(fields.size()));
                const bool turns = fields[row] == Start;
                const bool picked = move(in, row, static_cast<int>(fields.size()), turns) || in.pause;
                if(mPage != IconRace)
                    return false;
                const int by = turns || fields[row] == Start ? 0 : in.right ? 1 : in.left ? -1 : 0;
                if(by)
                {
                    if(fields[row] == Laps)
                        c.laps = cycle(c.laps, by, 1, 10);
                    else
                        c.opponents = cycle(c.opponents, by, 3, 11);
                    WiiSound::play(WiiSound::MenuMove);
                }
                if(in.back)
                {
                    leave(resume ? IconMode : IconDriver);
                    return false;
                }
                const std::string driver = resume ? sRunning.driver : mDrivers[driverChoice()];
                const int level = resume ? sRunning.level : levelChoice();
                const bool shut = champion() && !resume && (level > mReached || driverLevel(mGs, driver) > mReached);
                if(picked && !shut)
                {
                    if(fields[row] != Start)
                        row = 0;
                    else
                    {
                        begin(resume);
                        return true;
                    }
                }

                const std::vector<std::string> cup = champion() ? championshipTracks(mGs, level) : std::vector<std::string>();
                const size_t next = resume ? mGs.getChampionship().getCurrentTrack() : 0;
                const int track = champion() ? trackIndex(cup.empty() ? "" : cup[std::min(next, cup.size() - 1)]) : c.track;
                // The same drivers that the race will have, each in its place.
                const int others = race ? (resume ? sRunning.opponents : c.opponents) : 0;
                const std::string asked = driver + number(level) + " " + number(others);
                if(asked != mGridFor)
                {
                    mGridFor = asked;
                    const size_t before = mGs.getAICountInRace();
                    std::vector<size_t> slots;
                    mGs.setRaceParameters(kTracks[track].name, static_cast<AIStrength>(level), c.laps);
                    mGs.setAICountInRace(others);
                    mGrid = others ? RacingGridGeneration().generate(mGs, std::vector<std::string>(1, driver), slots) : std::vector<std::string>();
                    mGs.setAICountInRace(before);
                }
                open("RACE");
                const int cars = race ? 1 + (resume ? sRunning.opponents : c.opponents) : 1;
                for(int q = 0; q < 12; ++q)
                {
                    // Two rows, as on the track. The player starts from the back.
                    const float x = (q / 2) * 100.0f + (q % 2 ? 40.0f : 0.0f) + 10.0f, y = q % 2 ? 199.0f : 49.0f;
                    if(q >= cars)
                        continue;
                    const std::string who = q == cars - 1 ? driver : q < static_cast<int>(mGrid.size()) ? mGrid[q] : driver;
                    const std::string icon = driverIcon(mGs, who), face = "char" + icon.substr(3);
                    size_t size = 0;
                    image(load("gameshell/" + (WiiFiles::find("data/gameshell/" + face, size) ? face : icon)), x, y, 83, 130, q == cars - 1 && shut ? 0x606060FF : kWhite);
                }
                fitText(Big, 20, 12, 15, 290, proper(trackTitle(mGs, track)), kOver);
                fitText(Big, 400, 14, 13, 225, proper(champion() ? std::string("CHAMPIONSHIP, ") + kLevels[level] : trial() ? std::string("TIME TRIAL") :
                    race ? std::string("SINGLE RACE, ") + kLevels[level] : std::string("FREE DRIVING")), kRest);
                fitText(Big, 20, 33, 10.5f, 280, proper(driverTitle(driver)) + ", " + proper(carTitle(mGs, driver)), kRest);
                rect(0, 338, 640, 32, 0x00000090);
                entry(24, 346, 27, champion() ? resume ? "CARRY ON" : sRunning.on ? "START A NEW ONE" : "START" : trial() ? "START TRIAL" : race ? "START RACE" : "START", fields[row] == Start, !shut, 190, 0);
                if(shut)
                    text(Small, 230, 349, 13, "This level or driver is still locked.", kRed);
                else
                    for(size_t i = 1; i < fields.size(); ++i)
                    {
                        const bool over = static_cast<int>(i) == row;
                        const float x = i == 1 ? 225.0f : 445.0f;
                        text(Big, x, 347, 14, fields[i] == Laps ? "Laps" : "Opponents", over ? kOver : kRest);
                        spot(x - 6, 340, 96, 28, static_cast<int>(i), SpotOnly);
                        setting(x + (fields[i] == Laps ? 50.0f : 90.0f), x + (fields[i] == Laps ? 130.0f : 170.0f), 347, number(fields[i] == Laps ? c.laps : c.opponents), over, static_cast<int>(i));
                    }
                close(fields[row] == Start ? "UP/DOWN: CHOOSE    LEFT/RIGHT: OTHER PAGES    " PICK "    " GO_BACK :
                    "UP/DOWN: CHOOSE    LEFT/RIGHT: CHANGE    " GO_BACK);
                return false;
            }

            void begin(bool resume)
            {
                Choice& c = sChoice;
                const bool race = kTracks[c.track].race;
                mGs.setTransmissionType(c.gears ? trAuto : trManual);
                mGs.setKMPh(c.units != 0);
                mGs.setAICount(resume ? sRunning.opponents : c.opponents);
                mGs.getPlayerCar().setCharacterName(resume ? sRunning.driver : mDrivers[driverChoice()]);
                if(champion())
                {
                    // The switcher picks the track, from the number of races done.
                    mGs.setRaceParameters(kTracks[c.track].name, static_cast<AIStrength>(resume ? sRunning.level : c.champLevel));
                    if(!resume)
                    {
                        mGs.getChampionship().init();
                        keepChampionship(mGs, true);
                    }
                }
                else
                {
                    // A trial always has the handling and the speedway of the first level, so that times compare.
                    mGs.setRaceParameters(kTracks[c.track].name, static_cast<AIStrength>(race && !trial() ? c.level : 0), c.laps);
                    mGs.setAICountInRace(race && !trial() ? c.opponents : 0);
                    checkFiles(mGs);
                }
                saveChoice(c, mDrivers);
            }

            void exitPage(const WiiInput::Controls& in)
            {
                int& row = sRow[IconExit];
                pointed(row, 2);
                const bool picked = move(in, row, 2);
                if(mPage != IconExit)
                {
                    row = 0;
                    return;
                }
                if(picked && row == 1)
                    exit(0);
                if(picked || in.back)
                    return leave(IconMode);
                open("EXIT");
                image(load("gameshell/exitsign.bmp"), 20, 45, 290, 322);
                text(Big, 333, 80, 17, "Leave Powerslide?", kRest);
                entry(333, 130, 30, "NO", row == 0, true, 290, 0);
                entry(333, 170, 30, "YES", row == 1, true, 290, 1);
                close("UP/DOWN: CHOOSE    LEFT/RIGHT: OTHER PAGES    " PICK "    " GO_BACK);
            }

            GameState& mGs;
            const std::vector<std::string>& mDrivers;
            int mPage, mSeen, mReached = 0, mDeep = 0;
            bool mGoOn = true;
            std::string mTitle, mGridFor;
            std::vector<std::string> mGrid;
            static int sPage;
            static int sRow[IconCount];
            static GameMode sKind;
        };
        int Shell::sPage = IconMode;
        int Shell::sRow[IconCount] = {0, 0, 0, 0, 0, 0};
        GameMode Shell::sKind = ModeRaceSingle;
    }

