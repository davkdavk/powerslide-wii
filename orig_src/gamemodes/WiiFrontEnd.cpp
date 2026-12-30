#if defined(WII_NATIVE_ASSET_PIPELINE)

#include "WiiFrontEnd.h"
#include "../../wii_stubs/WiiFiles.h"

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../WiiDebugLog.h"
#include "../mesh/StaticMeshProcesser.h"
#include "../physics/PhysicsVehicle.h"
#include "../tools/Conversions.h"
#include "../tools/Tools.h"

#include "OGRE/WiiGXRenderer.h"
#include "WiiInput.h"
#include "WiiSound.h"
#include "WiiUI.h"
#if defined(POWERSLIDE_ONLINE)
#include "../gamelogic/RacingGridGeneration.h"
#include "../multiplayer/MultiplayerControllerMaster.h"
#include "../multiplayer/MultiplayerControllerSlave.h"
#endif
// Shown under the title, so that there is no doubt which one is running. Goes up with every one handed out.
#if defined(X360)
#define VERSION "TEST 8"
#else
#define VERSION "BUILD 9"
#endif
#if defined(X360)
#include <xsdk/xam.h>
#include "../../x360/xenos_video.h"
#define PICK "A: PICK"
#define GO_BACK "B: BACK"
#define TO_QUIT "PRESS A TO QUIT"
#define WHERE_1 "Copy these three into the Powerslide folder, beside default.xex:"
#define WHERE_2 "The game files are not complete."
#else
#define PICK "A OR 2: PICK"
#define GO_BACK "B OR 1: BACK"
#define TO_QUIT "PRESS A, 2 OR HOME TO QUIT"
#define WHERE_1 "Copy these three into a folder named powerslide on the SD card:"
#define WHERE_2 "The game files on the SD card are not complete."
#endif

namespace WiiFrontEnd
{
    namespace
    {
        using namespace WiiUI;

        const char* const kSettingsFile = "sd:/powerslide/wii_settings.txt";
        const char* const kProgressFile = "sd:/powerslide/wii_progress.txt";
        const u32 kWhite = 0xFFFFFFFF, kDim = 0xB9A58CFF, kOrange = 0xFF9A1EFF, kDark = 0x000000B0;
        const u32 kRowBack = 0xFF8A0038, kButton = 0xC24A00E0, kRed = 0xFF5030FF;
        // A TV may hide the outer 5% of the picture.
        const float kLeft = 34.0f, kRight = 606.0f, kTop = 28.0f;

        Action sAction = Nothing;

        // A race over the network: its menu does not stop it, and it is over when everybody has finished.
        struct OnlineState { bool menu, done, over; float time; int position, cars; };
        OnlineState sOnline = {};
        GameMode sMode = ModeRaceSingle;

        // Lets the game be driven by a script when testing: one letter per
        // press (u d l r a b p), '.' waits half a second.
        std::string sScript;
        size_t sScriptPos = 0;
        int sScriptWait = 0;

        // During a race the race code has already read the controllers.
        WiiInput::Controls readControls(bool scan = true)
        {
            if(scan)
                WiiInput::Update();
            WiiInput::Controls c = WiiInput::getControls();
            if(sScriptPos < sScript.size() && ++sScriptWait >= 30)
            {
                sScriptWait = 0;
                switch(sScript[sScriptPos++])
                {
                case 'u': c.up = true; break;
                case 'd': c.down = true; break;
                case 'l': c.left = true; break;
                case 'r': c.right = true; break;
                case 'a': c.accept = true; break;
                case 'b': c.back = true; break;
                case 'p': c.pause = true; break;
                }
            }
            return c;
        }

        void beginScreen()
        {
            WiiGX::Renderer& gx = WiiGX::Renderer::getInstance();
            gx.setSceneShift(0.0f);
            gx.setFramePresentEnabled(true);
            gx.beginFrame();
            WiiUI::begin();
        }

        void endScreen()
        {
            WiiGX::Renderer& gx = WiiGX::Renderer::getInstance();
            gx.endFrame();
            gx.setFramePresentEnabled(false);
        }

        std::string lower(std::string s)
        {
            std::transform(s.begin(), s.end(), s.begin(), ::tolower);
            return s;
        }

        // Smaller if it would be wider than the room there is.
        void fitText(Font font, float x, float y, float size, float room, const std::string& value, u32 colour, Align align = Left)
        {
            const float wide = textWidth(font, value, size);
            const float fitted = wide > room ? size * room / wide : size;
            text(font, x, y + (size - fitted) / 2, fitted, value, colour, align);
        }

        std::string upper(std::string s)
        {
            std::transform(s.begin(), s.end(), s.begin(), ::toupper);
            return s;
        }

        // The fonts have no more than ASCII.
        std::string plain(const std::string& s)
        {
            std::string out;
            for(size_t i = 0; i < s.size(); ++i)
            {
                const unsigned char c = s[i];
                if((c & 0xC0) != 0x80)// one sign for a letter of several bytes
                    out += c >= 32 && c < 127 ? static_cast<char>(c) : '?';
            }
            return out;
        }

        std::string number(size_t n) { return Conversions::DMToString(n); }

        // m:ss.hh
        std::string clock(float seconds)
        {
            if(seconds <= 0.0f)
                return "--";
            char text[32];
            const unsigned int hundredths = static_cast<unsigned int>(seconds * 100.0f);
            snprintf(text, sizeof(text), "%u:%02u.%02u", hundredths / 6000, hundredths / 100 % 60, hundredths % 100);
            return text;
        }

        struct Track { const char* name; int picture; bool race; };
        // Pictures are data/gameshell/trackN.bmp.
        const Track kTracks[] = {
            {"desert track", 1, true}, {"speedway track", 0, true}, {"dam", 4, true}, {"mountain forest track", 6, true},
            {"mineshaft", 5, true}, {"alpine track", 3, true}, {"city track", 2, true}, {"nutopia track", 7, true},
            {"stunt track", 9, false}, {"luge track", 8, false}, {"Foxnhound1 track", 10, false}, {"Foxnhound2 track", 11, false}};
        const int kTrackCount = sizeof(kTracks) / sizeof(kTracks[0]);

        const char* const kLevels[] = {"NOVICE", "ADVANCED", "EXPERT", "INSANE"};

        // Tracks with a lap to time. The others are open maps to drive about in.
        bool timed(int track) { return kTracks[track].race || std::string(kTracks[track].name) == "luge track"; }

        int trackIndex(const std::string& name)
        {
            const std::string plain = lower(name) == "speedway night track" ? "speedway track" : lower(name);
            for(int i = 0; i < kTrackCount; ++i)
                if(lower(kTracks[i].name) == plain)
                    return i;
            return 0;
        }

        std::string trackTitle(const GameState& gs, int index)
        {
            if(index == 10) return "FOX N HOUND 1";
            if(index == 11) return "FOX N HOUND 2";
            return upper(gs.getSTRPowerslide().getValue(std::string(kTracks[index].name) + " parameters", "english", kTracks[index].name));
        }

        std::string carTitle(const GameState& gs, const std::string& driver)
        {
            std::string car = gs.getSTRPowerslide().getValue(driver + " parameters", "car", "feral max");
            std::vector<std::string> names = gs.getSTRPowerslide().getArrayValue(car + " parameters", "names");
            if(names.empty())
            {
                // "mustang2" is another body for the "mustang".
                while(!car.empty() && isdigit(static_cast<unsigned char>(car[car.size() - 1])))
                    car.resize(car.size() - 1);
                names = gs.getSTRPowerslide().getArrayValue(car + " parameters", "names");
            }
            return upper(names.empty() ? car : names[0]);
        }

        std::string driverTitle(const std::string& driver)
        {
            const std::string title = STRPowerslide::getCharacterTitle(lower(driver));
            return upper(title.empty() ? driver : title);
        }

        // The championship level at which the original opens a driver, car or track.
        int levelNeeded(const GameState& gs, const std::string& name)
        {
            return gs.getSTRPowerslide().getIntValue(name + " parameters", "difficulty available", 0);
        }

        int driverLevel(const GameState& gs, const std::string& driver)
        {
            return std::max(levelNeeded(gs, driver), levelNeeded(gs, gs.getSTRPowerslide().getCarFromCharacter(driver)));
        }

        std::vector<std::string> championshipTracks(const GameState& gs, int level)
        {
            std::vector<std::string> tracks = gs.getSTRPowerslide().getArrayValue("", "available tracks");
            tracks.resize(std::min(tracks.size(), Championship::getTracksCount(static_cast<AIStrength>(level))));
            return tracks;
        }

        // "car3_1s.bmp" is a driver's small icon; "car3_1.bmp" and "char3_1.bmp" the large pictures.
        std::string driverIcon(const GameState& gs, const std::string& driver)
        {
            return lower(gs.getSTRPowerslide().getValue(driver + " parameters", "icon", "car0_0s.bmp"));
        }

        Image* driverPicture(const GameState& gs, const std::string& driver)
        {
            std::string id = driverIcon(gs, driver);
            id = id.substr(0, id.find('.'));
            if(!id.empty() && id[id.size() - 1] == 's')
                id.resize(id.size() - 1);
            const std::string person = "char" + id.substr(std::min<size_t>(3, id.size())) + ".bmp";
            size_t size = 0;
            if(WiiFiles::find("data/gameshell/" + person, size))
                return load("gameshell/" + person);
            return load("gameshell/" + id + ".bmp");
        }

        float recordTime(const GameState& gs, const std::string& track)
        {
            const std::vector<std::string> times = gs.getSTRHiscores().getArrayValue(track + " parameters", "lap times");
            return times.empty() ? 0.0f : static_cast<float>(atof(times[0].c_str()));
        }

        struct Choice
        {
            int track, driver, level, opponents, laps, gears, units;
            int champLevel, champDriver;
        };
        Choice sChoice;

        // The championship under way. Its races and points are in GameState's Championship.
        struct Running
        {
            bool on;
            int level, opponents;
            std::string driver;
        };
        Running sRunning = {false, 0, 0, ""};

        void saveChoice(const Choice& c, const std::vector<std::string>& drivers)
        {
            FILE* f = fopen(kSettingsFile, "wb");
            if(!f)
                return;
            fprintf(f, "%s\n%s\n%d %d %d %d %d\n", kTracks[c.track].name, drivers[c.driver].c_str(), c.level, c.opponents, c.laps, c.gears, c.units);
            fprintf(f, "%d %s\n", c.champLevel, drivers[c.champDriver].c_str());
#if defined(X360)
            fprintf(f, "antialiasing %d\nshadows %d\n", XenosVideo::antialiasing(), XenosVideo::realShadows() ? 1 : 0);
#else
            fprintf(f, "antialiasing %d\n", WiiGX::Renderer::smooth() ? 1 : 0);
#endif
            fclose(f);
        }

        void loadChoice(Choice& c, const std::vector<std::string>& drivers)
        {
            FILE* f = fopen(kSettingsFile, "rb");
            if(!f)
                return;
            char track[64] = "", driver[64] = "";
            int v[5];
            if(fgets(track, sizeof(track), f) && fgets(driver, sizeof(driver), f) &&
               fscanf(f, "%d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4]) == 5)
            {
                track[strcspn(track, "\r\n")] = 0;
                driver[strcspn(driver, "\r\n")] = 0;
                c.track = trackIndex(track);
                for(size_t i = 0; i < drivers.size(); ++i)
                    if(lower(drivers[i]) == lower(driver))
                        c.driver = static_cast<int>(i);
                c.level = std::min(std::max(v[0], 0), 3);
                c.opponents = std::min(std::max(v[1], 3), 11);
                c.laps = std::min(std::max(v[2], 1), 10);
                c.gears = v[3] ? 1 : 0;
                c.units = v[4] ? 1 : 0;
                // Not in files from before there were championships.
                if(fscanf(f, "%d %63s", &v[0], driver) == 2)
                {
                    c.champLevel = std::min(std::max(v[0], 0), 3);
                    for(size_t i = 0; i < drivers.size(); ++i)
                        if(lower(drivers[i]) == lower(driver))
                            c.champDriver = static_cast<int>(i);
                }
#if defined(X360)
                if(fscanf(f, " antialiasing %d", &v[0]) == 1)
                    XenosVideo::setAntialiasing(v[0]);
                if(fscanf(f, " shadows %d", &v[0]) == 1)
                    XenosVideo::setRealShadows(v[0] != 0);
#else
                if(fscanf(f, " antialiasing %d", &v[0]) == 1)
                    WiiGX::Renderer::setSmooth(v[0] != 0);
#endif
            }
            fclose(f);
        }

        void loadProgress(GameState& gs)
        {
            FILE* f = fopen(kProgressFile, "rb");
            if(!f)
                return;
            // Whatever was won with the PC game, as read from player.str, counts too.
            STRPlayerSettings::PlayerData& player = gs.getPlayerData();
            int level = 0, count = 0, on = 0;
            char driver[64] = "";
            bool ok = fscanf(f, " level %d fruit %d", &level, &count) == 2;
            if(ok && level > player.level)
                player.level = static_cast<AIStrength>(std::min(level, 3));
            for(int i = 0; ok && i < count; ++i)
            {
                int won = 0;
                ok = fscanf(f, "%d", &won) == 1;
                if(ok && won && i < static_cast<int>(player.fruit.size()))
                    player.fruit[i] = true;
            }
            Running r = sRunning;
            if(ok && fscanf(f, " championship %d %d %d %63s", &on, &r.level, &r.opponents, driver) == 4 && on)
            {
                r.on = gs.getChampionship().read(f) && r.level >= 0 && r.level <= 3 &&
                    gs.getChampionship().getCurrentTrack() < Championship::getTracksCount(static_cast<AIStrength>(r.level));
                r.opponents = std::min(std::max(r.opponents, 3), 11);
                r.driver = driver;
                sRunning = r;
            }
            fclose(f);
            WiiDebugLog("[PROGRESS] level=%d championship=%d race=%u\n", static_cast<int>(player.level), sRunning.on ? 1 : 0,
                static_cast<unsigned int>(sRunning.on ? gs.getChampionship().getCurrentTrack() + 1 : 0));
        }

        int cycle(int value, int by, int low, int high)
        {
            value += by;
            return value < low ? high : value > high ? low : value;
        }

        // ---- race display ----

        struct Dash
        {
            Image* dash;
            Image* strip;
            Image* tacho;
            Image* digits;
            Image* lights[3][3];
            Image* playerIcon;
            std::vector<Image*> icons;
            Ogre::Vector4 tachoRegion, digitRegion, digitPlace[3];
            float needleX, needleY, needleLength, needleOffset, needleTop, needleBottom, needleZero, needleTen;
            float needleU0, needleV0, needleU1, needleV1;
            struct Lamp { Ogre::Vector4 place, region; float rpm; };
            std::vector<Lamp> lamps;
            bool pairLamps;
        };
        Dash sDash;
        bool sDashReady = false;
        std::string sMessage;
        float sMessageLeft = 0.0f;
        int sPauseRow = 0;
        int sLightStage = 0;
        int sFinishFrames = 0;
        Ogre::Vector3 sLastVelocity;
        int sHitWait = 0;

        const float kTachoW = 640.0f / 5.73f, kTachoH = 480.0f / 4.73f;
        const float kDashH = kTachoH / 1.7f, kDashY = 480.0f - kDashH;
        const float kStripH = kDashH / 1.8f;

        void regionPart(const Image* image, const Ogre::Vector4& place, const Ogre::Vector4& region)
        {
            part(image, place.x, place.y, place.z - place.x, place.w - place.y,
                region.x / 255.0f, region.y / 255.0f, region.z / 255.0f, region.w / 255.0f);
        }

        std::string texName(std::string file, const char* suffix)
        {
            file = lower(file);
            return file.substr(0, file.find_last_of('.')) + suffix;
        }

        void loadDash(const GameState& gs)
        {
            const std::string driver = gs.getPlayerCar().getCharacterName();
            const std::string section = driver + " dash parameters";
            const STRRacecrud& crud = gs.getSTRRacecrud();

            sDash = Dash();
            sDash.dash = load("misc/dashes/" + lower(crud.getValue(section, "dash file", "max_dash.tga")));
            sDash.strip = load("misc/dashes/" + texName(gs.getSTRPowerslide().getValue(driver + " parameters", "dash texture", "max.tex"), "_m_3.tex"));
            sDash.tacho = load("misc/tachos/" + texName(crud.getValue(section, "tacho file 1", "frantic_1024x768.tex"), "_m_1.tex"));
            sDash.digits = load("misc/font_set_1_m_1.tex", Mask);
            const char* const stage[3] = {"ready", "set", "go"};
            const char* const side[3] = {"left", "centre", "right"};
            for(int s = 0; s < 3; ++s)
                for(int i = 0; i < 3; ++i)
                    sDash.lights[s][i] = load(std::string("misc/startlights/") + (s == 1 && i == 1 ? "ready" : stage[s]) + "_" + side[i] + "_m_2.tex");

            sDash.tachoRegion = crud.getArray4Value(section, "tacho texture region 1");
            sDash.digitRegion = crud.getArray4Value(section, "speed digit texture 1");
            sDash.digitPlace[0] = crud.getArray4Value(section, "speed digit units 1");
            sDash.digitPlace[1] = crud.getArray4Value(section, "speed digit tens 1");
            sDash.digitPlace[2] = crud.getArray4Value(section, "speed digit hundreds 1");
            sDash.needleX = crud.getFloatValue(section, "needle centre 1 x");
            sDash.needleY = crud.getFloatValue(section, "needle centre 1 y");
            sDash.needleLength = crud.getFloatValue(section, "needle size 1");
            sDash.needleOffset = crud.getFloatValue(section, "needle offset 1");
            sDash.needleTop = crud.getFloatValue(section, "needle width top 1");
            sDash.needleBottom = crud.getFloatValue(section, "needle width bottom 1");
            sDash.needleZero = crud.getFloatValue(section, "revs zero angle") - 90.0f;
            sDash.needleTen = sDash.needleZero + crud.getFloatValue(section, "revs 10k delta angle");
            const std::vector<std::string> needle = crud.getArrayValue(section, "needle texture region 1");
            if(needle.size() >= 8)
            {
                sDash.needleU0 = atof(needle[0].c_str()) / 255.0f;
                sDash.needleV0 = atof(needle[1].c_str()) / 255.0f;
                sDash.needleU1 = atof(needle[6].c_str()) / 255.0f;
                sDash.needleV1 = atof(needle[7].c_str()) / 255.0f;
            }
            const int lamps = crud.getIntValue(section, "num tacho lights");
            sDash.pairLamps = crud.getIntValue(section, "pickup hack") != 0;
            for(int i = 0; i < lamps + (sDash.pairLamps ? 1 : 0) && i < 8; ++i)
            {
                Dash::Lamp lamp;
                lamp.place = crud.getArray4Value(section, "tacho 1 lights screen " + number(i));
                lamp.region = crud.getArray4Value(section, "tacho 1 lights " + number(i));
                lamp.rpm = i < lamps ? crud.getFloatValue(section, "tacho rev range " + number(i)) : 1e9f;
                sDash.lamps.push_back(lamp);
            }

            sDash.playerIcon = load("gameshell/" + driverIcon(gs, driver), BlackKey);
            for(size_t q = 0; q < gs.getRivalCount(); ++q)
                sDash.icons.push_back(gs.getRival(q) ? load("gameshell/" + driverIcon(gs, gs.getRival(q)->getCharacterName()), BlackKey) : NULL);
            for(int i = 1; i <= 4; ++i)
                load("misc/" + number(i) + "_m_1.tex");
            sDashReady = true;
        }

        // The dashboard's own digits: 0-5 on the first row, 6-9 and / on the second, - : R N on the third.
        void dashDigits(float x, float y, float w, float h, const std::string& text)
        {
            const char* const order = "0123456789/ -:RN";
            for(size_t i = 0; i < text.size(); ++i, x += w)
            {
                const char* at = strchr(order, text[i]);
                if(!at || text[i] == ' ')
                    continue;
                int n = static_cast<int>(at - order);
                int row = 0;
                if(n >= 12) { row = 2; n -= 12; }
                else if(n >= 6) { row = 1; n -= 6; }
                part(sDash.digits, x, y, w, h, n * 37.0f / 255.0f, row * 0.2385f, (n + 1) * 37.0f / 255.0f, row * 0.2385f + 0.237f);
            }
        }

        void dashCar(Image* icon, float x)
        {
            const float w = 640.0f / 18.0f, h = kDashH / 4.0f;
            // Icons face left in the file.
            part(icon, x, kDashY + kStripH * 0.12f, w, h, 1.0f, 0.0f, 0.0f, 1.0f);
        }

        void drawDash(const GameState& gs, int position, int cars)
        {
            const PSPlayerCar& player = gs.getPlayerCar();
            const PhysicsVehicle* vehicle = player.getPhysicsVehicle();
            if(!sDashReady || !vehicle)
                return;

            // Strip showing how far ahead and behind the others are.
            part(sDash.strip, 0, kDashY, 640, kStripH, 0, 0, 1, 1);
            for(int i = 0; i < 10; ++i)
                part(sDash.strip, i * 64.0f, kDashY, 64, kStripH, 0, 0, 1, 1);
            const float here = 640.0f / 3.0f + 640.0f / 18.0f;
            const float playerAt = player.getLapUtils().getCurrentLap() + player.getLapUtils().getLapPosition();
            for(size_t q = 0; q < sDash.icons.size(); ++q)
            {
                const PSControllableCar* const car = gs.getRival(q);
                if(!car)
                    continue;
                const float ahead = car->getCurrentLap() + car->getLapPosition() - playerAt;
                if(ahead > -1.0f && ahead < 1.0f)
                    dashCar(sDash.icons[q], here + here * ahead);
            }
            dashCar(sDash.playerIcon, here);

            image(sDash.dash, 0, kDashY, 640, kDashH);
            regionPart(sDash.tacho, Ogre::Vector4(640.0f - kTachoW, 480.0f - kTachoH, 640.0f, 480.0f), sDash.tachoRegion);

            const float rpm = vehicle->getCarEngine().getEngineRPM();
            int lit = -1;
            for(size_t i = 0; i < sDash.lamps.size(); ++i)
                if(rpm > sDash.lamps[i].rpm)
                    lit = static_cast<int>(i);
            if(lit >= 0)
            {
                regionPart(sDash.tacho, sDash.lamps[lit].place, sDash.lamps[lit].region);
                if(sDash.pairLamps && lit + 1 < static_cast<int>(sDash.lamps.size()))
                    regionPart(sDash.tacho, sDash.lamps[lit + 1].place, sDash.lamps[lit + 1].region);
            }

            // Digits lie on their side in the texture.
            float speed = fabsf(player.getAlignedVelocitySpeedometer());
            if(!gs.isKMPh())
                speed /= 1.8f;
            const int shown = std::min(static_cast<int>(speed), 999);
            const int digit[3] = {shown % 10, shown / 10 % 10, shown / 100};
            for(int i = 0; i < 3; ++i)
            {
                if((i == 1 && shown < 10) || (i == 2 && shown < 100))
                    break;
                const Ogre::Vector4& p = sDash.digitPlace[i];
                const Ogre::Vector4& r = sDash.digitRegion;
                const float v0 = (r.y + r.w * digit[i]) / 255.0f, v1 = (r.y + r.w * (digit[i] + 1)) / 255.0f;
                const float top = r.x / 255.0f, bottom = r.z / 255.0f;
                const float xy[8] = {p.x, p.y, p.z, p.y, p.z, p.w, p.x, p.w};
                const float uv[8] = {top, v0, top, v1, bottom, v1, bottom, v0};
                quad(sDash.tacho, xy, uv);
            }

            {
                const float t = std::min(std::max((rpm - 1000.0f) / 9000.0f, 0.0f), 1.05f);
                const float angle = (sDash.needleZero + (sDash.needleTen - sDash.needleZero) * t) * 3.14159265f / 180.0f;
                const float c = cosf(angle), s = sinf(angle);
                const float y0 = sDash.needleOffset, y1 = sDash.needleOffset + sDash.needleLength;
                const float local[8] = {-sDash.needleTop / 2, y1, sDash.needleTop / 2, y1, sDash.needleBottom / 2, y0, -sDash.needleBottom / 2, y0};
                float xy[8];
                for(int i = 0; i < 4; ++i)
                {
                    xy[i * 2] = sDash.needleX + local[i * 2] * c - local[i * 2 + 1] * s;
                    xy[i * 2 + 1] = sDash.needleY - (local[i * 2] * s + local[i * 2 + 1] * c);
                }
                const float uv[8] = {sDash.needleU0, sDash.needleV0, sDash.needleU1, sDash.needleV0,
                                     sDash.needleU1, sDash.needleV1, sDash.needleU0, sDash.needleV1};
                quad(sDash.tacho, xy, uv);
            }

            // Readouts beside the flag, lap, stopwatch and gear symbols.
            const float w = kTachoW * 0.14f, h = kTachoH * 0.25f, y = kDashY + h * 1.1f;
            const float sw = w * 0.8f, sh = h * 0.8f, sy = y + h - sh - 1.0f;
            const std::string pos = number(std::max(position, 1));
            const bool trial = sMode == ModeRaceTimetrial;
            if(!trial)
            {
                dashDigits(56, y, w, h, pos);
                dashDigits(56 + w * pos.size(), sy, sw, sh, "/" + number(cars));
            }
            const size_t laps = gs.getLapsCount();
            const size_t onLap = std::max<size_t>(player.getLapUtils().getCurrentLap(), 1);
            const std::string lap = number(trial ? onLap : std::min(onLap, laps));
            dashDigits(192, y, w, h, lap);
            if(!trial)
                dashDigits(192 + w * lap.size(), sy, sw, sh, "/" + number(laps));
            const LapUtils& lapTimes = player.getLapUtils();
            const bool justFinished = lapTimes.getCurrentLap() > 1 && lapTimes.getLapTime() < 3.0f;
            const float time = !gs.getRaceStarted() ? 0.0f : justFinished || gs.getRaceFinished() ? lapTimes.getLastLapTime() : lapTimes.getLapTime();
            const unsigned int hundredths = static_cast<unsigned int>(time * 100.0f);
            char text[16];
            snprintf(text, sizeof(text), "%u:%02u:%02u", std::min(hundredths / 6000, 9u), hundredths / 100 % 60, hundredths % 100);
            dashDigits(327, y, w * 0.98f, h, text);
            const int gear = vehicle->getCarEngine().getCurrentGear();
            dashDigits(495, y, w, h, gear < 0 ? "R" : gear == 0 ? "N" : number(gear));
        }

        void drawTrialTimes(const GameState& gs)
        {
            rect(kLeft - 6, kTop - 6, 186, 52, 0x000000C8);//dark enough for snow
            text(Small, kLeft, kTop + 1, 14, "BEST LAP", kWhite);
            text(Big, kLeft + 174, kTop, 16, clock(gs.getPlayerCar().getLapUtils().getBestLapTime()), kOrange, Right);
            text(Small, kLeft, kTop + 25, 14, "RECORD", kWhite);
            text(Big, kLeft + 174, kTop + 24, 16, clock(recordTime(gs, gs.getTrackNameAsOriginal())), kWhite, Right);
        }

        void drawStartLights(GameState& gs)
        {
            const float t = gs.getBeforeStartTimerTime() / 1000.0f;
            const int stage = t < 0.2f ? 0 : t < 4.2f ? 1 : t < 6.2f ? 2 : t < 7.7f ? 3 : 4;
            if(stage != sLightStage && !gs.isGamePaused())
            {
                sLightStage = stage;
                if(stage >= 1 && stage <= 3)
                    WiiSound::play(stage == 1 ? WiiSound::Ready : stage == 2 ? WiiSound::Set : WiiSound::Go);
            }
            if(stage < 1 || stage > 3)
                return;
            // 184 wide in the original, a little larger here to read on a TV.
            const float s = 0.75f, x = 320.0f - 184.0f * s;
            Image* const* l = sDash.lights[stage - 1];
            part(l[0], x, 0, 120 * s, 128 * s, 16 / 255.0f, 0, 1, 1);
            part(l[1], x + 120 * s, 0, 128 * s, 128 * s, 0.002f, 0, 1, 1);
            part(l[2], x + 248 * s, 0, 120 * s, 128 * s, 1 / 255.0f, 0, 240 / 255.0f, 1);
        }

        bool drawPause(GameState& gs, const WiiInput::Controls& c)
        {
            // A trial ends when the player says so. A championship race left early counts as last place.
            const char* const allRows[4][4] = {
                {"CARRY ON", "START AGAIN", "BACK TO MENU", "QUIT GAME"},
                {"CARRY ON", "START AGAIN", "END TRIAL", "QUIT GAME"},
                {"CARRY ON", "START AGAIN", "FORFEIT RACE", "GIVE UP"},
                {"CARRY ON", "LEAVE RACE", "MAIN MENU", "QUIT GAME"}};
            const Action allActions[4][4] = {
                {Nothing, Restart, BackToMenu, QuitGame},
                {Nothing, Restart, BackToMenu, QuitGame},
                {Nothing, Restart, LeaveRace, GiveUp},
                {Nothing, LeaveRace, BackToMenu, QuitGame}};
            const int kind = sMode == ModeRaceTimetrial ? 1 : sMode == ModeRaceChampionship ? 2 : sMode == ModeRaceMulti ? 3 : 0;
            const char* const* rows = allRows[kind];
            rect(0, 0, 640, 480, 0x00000080);
            image(load("misc/paused_bg.tga"), 215, 78, 210, 250);
            text(Big, 320, 96, 26, kind == 3 ? "RACE ON" : "PAUSED", 0x1A1208FF, Center);
            for(int i = 0; i < 4; ++i)
            {
                const float y = 146 + i * 42.0f;
                if(i == sPauseRow)
                    rect(231, y - 8, 178, 36, 0x1A1208FF);
                text(Big, 320, y, 19, rows[i], i == sPauseRow ? kOrange : 0x3A2A10FF, Center);
            }
            if(c.up || c.down)
            {
                sPauseRow = cycle(sPauseRow, c.down ? 1 : -1, 0, 3);
                WiiSound::play(WiiSound::MenuMove);
            }
            if(c.accept)
            {
                WiiSound::play(WiiSound::MenuPick);
                sAction = allActions[kind][sPauseRow];
            }
            return c.pause || c.back || (c.accept && sPauseRow == 0);
        }

#if defined(POWERSLIDE_ONLINE)
        // Over the other players' cars.
        void drawNames(GameState& gs)
        {
            const std::vector<std::string> names = gs.getMultiplayerCarHumanNames();
            for(size_t i = 0; i < names.size(); ++i)
            {
                const Ogre::SceneNode* const node = gs.getMultiplayerCarHuman(names[i]).getModelNode();
                if(!node)
                    continue;
                const Ogre::Vector3 p = node->getPosition();
                const float over[3] = {p.x, p.y + 7.0f, p.z};
                float x, y, away;
                if(!WiiGX::Renderer::getInstance().whereOnScreen(over, x, y, away) || away > 260.0f || y > 330.0f)
                    continue;
                const float size = std::min(std::max(15.0f - away * 0.04f, 9.0f), 14.0f);
                const u32 fade = static_cast<u32>(std::min((260.0f - away) / 60.0f, 1.0f) * 255.0f);
                text(Small, x + 1, y + 1, size, plain(names[i]), fade * 3 / 4, Center);
                text(Small, x, y, size, plain(names[i]), 0xFFC060u << 8 | fade, Center);
            }
        }
#endif

        void raceSounds(GameState& gs, const StaticMeshProcesser& track)
        {
            const PSPlayerCar& player = gs.getPlayerCar();
            const PhysicsVehicle* vehicle = player.getPhysicsVehicle();
            if(!vehicle || !player.getModelNode())
                return;
            const Ogre::Vector3 at = player.getModelNode()->getPosition();
            Ogre::Vector3 right = player.getForwardAxis().crossProduct(player.getUpAxis());
            right.normalise();

            WiiSound::Player p;
            p.rpm = vehicle->getCarEngine().getEngineRPM();
            p.surface = -1;
            p.surfaceVolume = 0.0f;
            p.surfacePitch = 1.0f;
            const int terrain = static_cast<signed char>(vehicle->getWheelBackLTerrainIndex());
            int hitSample = 1;
            const float speed = fabsf(vehicle->getAlignedVelocitySpeedometer());
            if(terrain >= 0 && terrain < TerrainData::mTerrainsAmount)
            {
                const TerrainData& ground = track.getTerrainData(terrain);
                hitSample = static_cast<signed char>(ground.mSoundIndex2);
                if(vehicle->getFrontCollision() || vehicle->getBackCollision())
                {
                    const float slip = fabsf(fabsf(vehicle->getWheelBackLVelocity()) - speed);
                    const bool roll = static_cast<signed char>(ground.mSoundIndex3) == 0;
                    p.surface = roll ? 7 : std::min(static_cast<int>(static_cast<signed char>(ground.mSoundIndex)), 6);
                    // A quiet rumble with speed, louder as the tyres slide.
                    p.surfaceVolume = std::min(slip / 100.0f + std::min(speed / 250.0f, 1.0f) * 0.25f, 1.0f);
                    p.surfacePitch = roll ? std::max(speed / 200.0f, 0.2f) : 1.0f;
                }
            }

            std::vector<WiiSound::Car> others(gs.getRivalCount());
            float nearest = 1e9f;
            for(size_t q = 0; q < others.size(); ++q)
            {
                const PSControllableCar* const car = gs.getRival(q);
                others[q].distance = 1e6f;
                others[q].rpm = 3000.0f;
                others[q].pan = 0.0f;
                if(!car || !car->getModelNode() || !car->getPhysicsVehicle())
                    continue;
                const Ogre::Vector3 to = car->getModelNode()->getPosition() - at;
                others[q].distance = to.length();
                others[q].rpm = car->getPhysicsVehicle()->getCarEngine().getEngineRPM();
                others[q].pan = others[q].distance > 1.0f ? right.dotProduct(to) / others[q].distance : 0.0f;
                nearest = std::min(nearest, others[q].distance);
            }
            WiiSound::update(p, others);

            // A sudden change of speed is a hit; how hard sets the sound.
            const Ogre::Vector3 velocity = vehicle->getLinearImpulse() * vehicle->getVehicleSetup().mChassisInvMass * 60.0f;
            Ogre::Vector3 change = velocity - sLastVelocity;
            sLastVelocity = velocity;
            change.y *= 0.5f;//landing from a jump
            const float hit = change.length();
            static int sSinceHit = 1000;
            ++sSinceHit;
            if(sHitWait > 0)
                --sHitWait;
            else if(hit > 18.0f && gs.getRaceStarted())
            {
                sHitWait = 20;
                // Scraping along a wall is many hits in a row: only the first is at full volume.
                const float volume = std::min(0.35f + hit / 120.0f, 1.0f) * (sSinceHit < 60 ? 0.35f : 1.0f);
                sSinceHit = 0;
                if(hit > 60.0f)
                    WiiSound::play(WiiSound::BigCrash, volume);
                else if(nearest < 22.0f)
                    WiiSound::play(WiiSound::Crash, volume);
                else
                    WiiSound::playSurfaceHit(hitSample, volume);
            }
        }

        void background() { image(load("gameshell/bg.bmp"), 0, 0, 640, 480); }

        // ---- menus ----

        void title(const std::string& name, const std::string& right)
        {
            text(Big, kLeft, kTop, 26, name, kWhite);
            fitText(Big, kRight, kTop + 3, 20, kRight - kLeft - textWidth(Big, name, 26) - 20, right, kOrange, Right);
        }

        // A row of buttons along the bottom.
        void buttons(const std::vector<std::string>& options, int choice)
        {
            const float gap = 12.0f, w = std::min((kRight - kLeft + gap) / options.size() - gap, 240.0f);
            float x = 320.0f - (options.size() * (w + gap) - gap) / 2;
            for(size_t i = 0; i < options.size(); ++i, x += w + gap)
            {
                rect(x, 418, w, 34, static_cast<int>(i) == choice ? kButton : kDark);
                fitText(Big, x + w / 2, 426, 18, w - 16, options[i], kWhite, Center);
            }
        }

        // True once one is picked.
        bool pick(const WiiInput::Controls& in, int& choice, size_t count)
        {
            if(count > 1 && (in.left || in.right || in.up || in.down))
            {
                choice = cycle(choice, in.right || in.down ? 1 : -1, 0, static_cast<int>(count) - 1);
                WiiSound::play(WiiSound::MenuMove);
            }
            if(in.accept || in.pause)
                WiiSound::play(WiiSound::MenuPick);
            return in.accept || in.pause;
        }

        std::vector<std::string> list(const char* a, const char* b = NULL, const char* c = NULL)
        {
            std::vector<std::string> all(1, a);
            if(b) all.push_back(b);
            if(c) all.push_back(c);
            return all;
        }

        void tableRow(float y, bool player)
        {
            if(player)
                rect(kLeft - 4, y - 5, kRight - kLeft + 8, 25, kRowBack);
        }

        void smallCar(const GameState& gs, const std::string& driver, float x, float y)
        {
            image(load("gameshell/" + driverIcon(gs, driver), BlackKey), x, y - 2, 52, 18);
        }

        // The best lap table of a track. ownLap marks the row that was just driven.
        void drawRecords(const GameState& gs, const std::string& track, float ownLap)
        {
            const STRHiscores& scores = gs.getSTRHiscores();
            const std::string section = track + " parameters";
            const std::vector<std::string> names = scores.getArrayValue(section, "names"), times = scores.getArrayValue(section, "lap times"),
                drivers = scores.getArrayValue(section, "characters"), own = scores.getArrayValue(section, "4th dimension coefficient");
            const size_t count = std::min(std::min(names.size(), times.size()), std::min(drivers.size(), own.size()));
            rect(kLeft - 6, 62, kRight - kLeft + 12, 348, kDark);
            for(size_t i = 0; i < count && i < 12; ++i)
            {
                const float y = 70 + i * 26.0f, time = static_cast<float>(atof(times[i].c_str()));
                // Times that came with the game are under a driver's name, the others under the player's.
                const bool player = own[i] != "0", mark = player && ownLap > 0.0f && fabsf(time - ownLap) < 0.005f;
                const u32 colour = player ? kOrange : kWhite;
                tableRow(y, mark);
                text(Small, 62, y, 16, number(i + 1), colour, Right);
                fitText(Small, 76, y, 16, 230, player ? upper(names[i]) : driverTitle(names[i]), colour);
                smallCar(gs, drivers[i], 316, y);
                fitText(Small, 380, y, 16, 120, carTitle(gs, drivers[i]), colour);
                text(Small, kRight - 6, y, 16, clock(time), colour, Right);
            }
            const float hot = gs.getSTRRacetimes().getFloatValue("emergent gun times", track);
            if(hot > 0.0f)
                text(Small, kRight, 390, 15, "RATBAG'S HOT TIME  " + clock(hot), kDim, Right);
        }

        void recordsScreen(const GameState& gs)
        {
            // The open maps have no laps.
            static int track = 0;
            for(;;)
            {
                const WiiInput::Controls in = readControls();
                const int by = in.right || in.down ? 1 : in.left || in.up ? -1 : 0;
                if(by)
                {
                    do track = cycle(track, by, 0, kTrackCount - 1); while(!timed(track));
                    WiiSound::play(WiiSound::MenuMove);
                }
                if(in.accept || in.back || in.pause)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    break;
                }
                beginScreen();
                background();
                title("BEST LAPS", trackTitle(gs, track));
                drawRecords(gs, kTracks[track].name, 0.0f);
                text(Small, kLeft, 390, 15, "LEFT/RIGHT: OTHER TRACKS", kDim);
                buttons(list("BACK"), 0);
                endScreen();
            }
            freeImages();
        }

        enum MainRow
        {
            MainSingle, MainChampionship, MainTrial,
#if defined(POWERSLIDE_ONLINE)
            MainOnline,
#endif
            MainRecords, MainQuit, MainCount
        };

        // The original's icons in the black squares, at its positions. Each picture holds four 83 line
        // states: normal, pointed at, chosen, not available. The first shows the mode, as in the original.
        enum Icon { IconMode, IconTrack, IconDriver, IconOptions, IconRace, IconExit, IconCount };
        void iconBar(const char* mode, Icon lit, unsigned int greyed)
        {
            static const struct { const char* file; float x, w; } kIcons[IconCount] = {
                {NULL, 1, 108}, {"track", 116, 94}, {"truck", 212, 106}, {"option", 335, 74}, {"race", 435, 81}, {"exit", 542, 66}};
            for(int i = 0; i < IconCount; ++i)
            {
                const int state = i == lit ? 2 : (greyed & (1u << i)) ? 3 : 0;
                part(load(std::string("gameshell/") + (i == IconMode ? mode : kIcons[i].file) + ".bmp", BlackKey),
                    kIcons[i].x, 392, kIcons[i].w, 83, 0, state * 0.25f, 1, (state + 1) * 0.25f);
            }
        }

        void hint(const std::string& value)
        {
            rect(0, 370, 640, 20, kDark);
            text(Small, 320, 374, 12, value, kDim, Center);
        }

        MainRow mainScreen()
        {
            static int row = 0;
            const char* const names[MainCount] = {"SINGLE RACE", "CHAMPIONSHIP", "TIME TRIAL",
#if defined(POWERSLIDE_ONLINE)
                "MULTIPLAYER",
#endif
                "BEST LAPS", "QUIT"};
            const char* const symbols[MainCount] = {"single", "champ", "time",
#if defined(POWERSLIDE_ONLINE)
                "single",
#endif
                "single", "single"};
            const float step = 250.0f / MainCount;
            for(;;)
            {
                const WiiInput::Controls in = readControls();
                if(in.up || in.down)
                {
                    row = cycle(row, in.down ? 1 : -1, 0, MainCount - 1);
                    WiiSound::play(WiiSound::MenuMove);
                }
                if(in.accept || in.pause)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    break;
                }
                beginScreen();
                background();
                text(Big, 320, 38, 40, "POWERSLIDE", kWhite, Center);
                text(Small, 320, 84, 14, VERSION, kDim, Center);
                for(int i = 0; i < MainCount; ++i)
                {
                    const float y = 108 + i * step;
                    rect(150, y, 340, step - 7, i == row ? kButton : kDark);
                    text(Big, 320, y + (step - 28) / 2, 21, names[i], i == row ? kWhite : kDim, Center);
                }
                hint("UP/DOWN: CHOOSE    " PICK);
                // The best laps are among the options in the original.
                iconBar(symbols[row], row == MainRecords ? IconOptions : row == MainQuit ? IconExit : IconMode,
                    (1u << IconTrack) | (1u << IconDriver) | (1u << IconRace));
                endScreen();
            }
            freeImages();
            return static_cast<MainRow>(row);
        }
    }

    // Only what is inside the program: the pictures of the menus are among the missing files.
    static void stopScreen(const std::string& title, const std::vector<std::string>& lines)
    {
        WiiDebugLog("[STOP] %s\n", title.c_str());
        WiiGX::Renderer::getInstance().setClearColor(20, 10, 4, 255);
        for(;;)
        {
            const WiiInput::Controls in = readControls();
            if(in.pause || in.accept)
                exit(0);
            beginScreen();
            rect(0, 0, 640, 96, 0x7A2C00FF);
            text(Big, 48, 40, 32, "POWERSLIDE", kWhite);
            text(Big, 48, 128, 22, title, kOrange);
            for(size_t i = 0; i < lines.size(); ++i)
                text(Small, 48, 178 + i * 26.0f, 15, lines[i], kWhite);
            text(Small, 48, 420, 13, TO_QUIT, kDim);
            endScreen();
        }
    }

    void checkFiles(const GameState& gs)
    {
        std::vector<std::string> lines;
        const std::string missing = WiiFiles::missing();
        if(!missing.empty())
        {
            lines.push_back("This needs the files of the PC game Powerslide.");
            lines.push_back(WHERE_1);
            lines.push_back("");
            lines.push_back("    data.pf");
            lines.push_back("    store.pf");
            lines.push_back("    gameshell.pf");
            stopScreen(upper(missing) + " NOT FOUND", lines);
        }
        const std::string track = gs.getTrackName();
        const std::string file = "data/tracks/" + gs.getSTRPowerslide().getBaseDir(track) + "/" +
            gs.getSTRPowerslide().getValue(track + " parameters", "de2 filename", "?");
        size_t size = 0;
        if(!WiiFiles::find(file, size))
        {
            lines.push_back(WHERE_2);
            lines.push_back("Copy them again. Looked for:");
            lines.push_back(file);
            stopScreen("TRACK FILES NOT FOUND", lines);
        }
    }

    void saveProgress(GameState& gs)
    {
        FILE* f = fopen(kProgressFile, "wb");
        if(!f)
            return;
        const STRPlayerSettings::PlayerData& player = gs.getPlayerData();
        fprintf(f, "level %d\nfruit %u", static_cast<int>(player.level), static_cast<unsigned int>(player.fruit.size()));
        for(size_t i = 0; i < player.fruit.size(); ++i)
            fprintf(f, " %d", player.fruit[i] ? 1 : 0);
        fprintf(f, "\nchampionship %d %d %d %s\n", sRunning.on ? 1 : 0, sRunning.level, sRunning.opponents,
            sRunning.driver.empty() ? "-" : sRunning.driver.c_str());
        if(sRunning.on)
            gs.getChampionship().write(f);
        fclose(f);
    }

    void keepChampionship(GameState& gs, bool running)
    {
        sRunning.on = running;
        sRunning.level = gs.getAIStrength();
        sRunning.opponents = static_cast<int>(gs.getAICount());
        sRunning.driver = gs.getPlayerCar().getCharacterName();
        saveProgress(gs);
    }

    namespace
    {
        enum Row { RowContinue, RowTrack, RowLevel, RowDriver, RowOpponents, RowLaps, RowGears, RowUnits, RowSmooth, RowShadows, RowStart, RowExit };

        // The race setup. The three modes share it, each with its own rows. False to go back.
        bool setup(GameState& gs, GameMode mode, const std::vector<std::string>& drivers)
        {
            Choice& c = sChoice;
            const bool champion = mode == ModeRaceChampionship, trial = mode == ModeRaceTimetrial;
            const int reached = std::min(static_cast<int>(gs.getPlayerData().level), 3);
            if(trial && !timed(c.track))
                c.track = 0;

            std::vector<Row> rows;
            if(champion && sRunning.on)
                rows.push_back(RowContinue);
            rows.push_back(champion ? RowLevel : RowTrack);
            rows.push_back(RowDriver);
            if(mode == ModeRaceSingle)
                rows.push_back(RowLevel);
            if(!trial)
                rows.push_back(RowOpponents);
            if(mode == ModeRaceSingle)
                rows.push_back(RowLaps);
            rows.push_back(RowGears);
            rows.push_back(RowUnits);
#if defined(X360)
            rows.push_back(RowSmooth);
            rows.push_back(RowShadows);
#else
            rows.push_back(RowSmooth);
#endif
            const int startRow = static_cast<int>(rows.size());
            rows.push_back(RowStart);
            rows.push_back(RowExit);
            const int last = startRow + 1;
            const char* const labels[] = {"", "TRACK", "LEVEL", "DRIVER", "OPPONENTS", "LAPS", "GEARS", "SPEED IN", "ANTIALIASING", "CAR SHADOWS", "", "EXIT"};
            const char* const name = champion ? "CHAMPIONSHIP" : trial ? "TIME TRIAL" : "SINGLE RACE";
            const char* const start = champion ? sRunning.on ? "START A NEW ONE" : "START" : trial ? "START TRIAL" : "START RACE";

            // Each mode comes back to the row it was left on.
            static int sRows[3] = {0, 0, 0};
            int& row = sRows[champion ? 1 : trial ? 2 : 0];
            row = champion && sRunning.on ? 0 : std::min(row, last);
            int& driverChoice = champion ? c.champDriver : c.driver;
            int& levelChoice = champion ? c.champLevel : c.level;

            // Big pictures of drivers are dropped as others are looked at, to bound memory.
            int picturesShown = 0;
            Image* lastPicture = NULL;

            for(;;)
            {
                const WiiInput::Controls in = readControls();
                if(in.back)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    freeImages();
                    return false;
                }
                if(in.pause)
                {
                    // HOME or + on the menu: nothing to pause, so it moves to START.
                    row = startRow;
                }
                if(in.up || in.down)
                {
                    row = cycle(row, in.down ? 1 : -1, 0, last);
                    WiiSound::play(WiiSound::MenuMove);
                }
                const int by = in.right ? 1 : in.left ? -1 : 0;
                const Row at = rows[row];
                if(by && at < RowStart && at != RowContinue)
                {
                    switch(at)
                    {
                    case RowTrack: do c.track = cycle(c.track, by, 0, kTrackCount - 1); while(trial && !timed(c.track)); break;
                    case RowDriver: driverChoice = cycle(driverChoice, by, 0, static_cast<int>(drivers.size()) - 1); break;
                    case RowLevel: levelChoice = cycle(levelChoice, by, 0, 3); break;
                    case RowOpponents: c.opponents = cycle(c.opponents, by, 3, 11); break;
                    case RowLaps: c.laps = cycle(c.laps, by, 1, 10); break;
                    case RowGears: c.gears = !c.gears; break;
                    case RowUnits: c.units = !c.units; break;
#if defined(X360)
                    case RowSmooth: XenosVideo::setAntialiasing(cycle(XenosVideo::antialiasing(), by, 0, 2)); break;
                    case RowShadows: XenosVideo::setRealShadows(!XenosVideo::realShadows()); break;
#else
                    case RowSmooth: WiiGX::Renderer::setSmooth(!WiiGX::Renderer::smooth()); break;
#endif
                    default: break;
                    }
                    WiiSound::play(WiiSound::MenuMove);
                }

                const std::string driver = drivers[driverChoice];
                // The original locks these in every mode. Here only the championship does, as single races
                // on the Wii have always had everything open.
                const int driverNeeds = champion ? driverLevel(gs, driver) : 0;
                const bool levelLocked = champion && levelChoice > reached, driverLocked = driverNeeds > reached;
                if(in.accept)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    if(at == RowExit)
                        exit(0);
                    if(at == RowContinue || (at == RowStart && !levelLocked && !driverLocked))
                        break;
                    row = at == RowStart ? levelLocked ? 0 : 1 : startRow;
                    if(champion && sRunning.on && at == RowStart)
                        ++row;
                }

                const Row here = rows[row];
                const bool race = kTracks[c.track].race;
                beginScreen();
                background();
                title("POWERSLIDE", name);

                Image* picture = NULL;
                if(here == RowDriver)
                {
                    picture = driverPicture(gs, driver);
                    const float ph = 248.0f, pw = height(picture) ? ph * width(picture) / height(picture) : 0.0f;
                    const float fit = pw > 264.0f ? 264.0f / pw : 1.0f;
                    rect(kLeft, 70, 268, 252, kDark);
                    image(picture, kLeft + 2 + (264 - pw * fit) / 2, 72 + (248 - ph * fit) / 2, pw * fit, ph * fit, driverLocked ? 0x606060FF : kWhite);
                    if(driverLocked)
                        text(Big, kLeft + 134, 190, 30, "LOCKED", kRed, Center);
                    fitText(Big, kLeft, 328, 19, 268, driverTitle(driver), kWhite);
                    text(Small, kLeft, 352, 14, carTitle(gs, driver), kDim);
                }
                else if(champion)
                {
                    const int level = here == RowContinue ? sRunning.level : levelChoice;
                    const std::vector<std::string> tracks = championshipTracks(gs, level);
                    rect(kLeft, 70, 268, 252, kDark);
                    image(load("gameshell/lcup.bmp"), kLeft + 2, 72, 264, 248, level > reached ? 0x606060FF : 0xE0E0E0FF);
                    text(Big, kLeft + 14, 86, 20, kLevels[level], kWhite);
                    if(level > reached)
                        text(Big, kLeft + 254, 86, 20, "LOCKED", kRed, Right);
                    else if(gs.getPlayerData().fruit[level])
                        text(Big, kLeft + 254, 86, 20, "WON", kOrange, Right);
                    for(size_t i = 0; i < tracks.size(); ++i)
                    {
                        const bool done = here == RowContinue && i < gs.getChampionship().getCurrentTrack();
                        const bool next = here == RowContinue && i == gs.getChampionship().getCurrentTrack();
                        const u32 colour = done || level > reached ? kDim : next ? kOrange : kWhite;
                        text(Small, kLeft + 30, 122 + i * 26.0f, 16, number(i + 1), colour, Right);
                        text(Small, kLeft + 42, 122 + i * 26.0f, 16, trackTitle(gs, trackIndex(tracks[i])), colour);
                        if(done)
                            text(Small, kLeft + 254, 122 + i * 26.0f, 16, "DONE", colour, Right);
                    }
                    fitText(Small, kLeft, 332, 15, 268, driverTitle(here == RowContinue ? sRunning.driver : driver) + "  -  " +
                        carTitle(gs, here == RowContinue ? sRunning.driver : driver), kDim);
                }
                else
                {
                    rect(kLeft, 70, 268, 192, kDark);
                    image(load("gameshell/track" + number(kTracks[c.track].picture) + ".bmp"), kLeft + 2, 72, 264, 188);
                    text(Big, kLeft, 276, 22, trackTitle(gs, c.track), kWhite);
                    if(timed(c.track))
                        text(Small, kLeft, 304, 15, "BEST LAP  " + clock(recordTime(gs, kTracks[c.track].name)), kDim);
                    if(!race && !trial)
                        text(Small, kLeft, timed(c.track) ? 350 : 304, 15, "FREE DRIVING, NO OPPONENTS", kDim);
                    fitText(Small, kLeft, 327, 15, 268, driverTitle(driver) + "  -  " + carTitle(gs, driver), kDim);
                }
                if(picture && picture != lastPicture)
                {
                    lastPicture = picture;
                    ++picturesShown;
                }

                for(int i = 0; i <= last; ++i)
                {
                    const float y = 80 + i * (last > 10 ? 24.5f : last > 9 ? 26.5f : last > 8 ? 29.0f : 32.0f) + (i >= startRow ? 5.0f : 0.0f);
                    const bool lit = i == row, button = rows[i] >= RowStart || rows[i] == RowContinue;
                    if(lit)
                        rect(318, y - 8, 290, last > 9 ? 27 : 31, button ? kButton : kRowBack);
                    if(button)
                    {
                        const std::string value = rows[i] == RowExit ? labels[RowExit] : rows[i] == RowStart ? start :
                            "CONTINUE: RACE " + number(gs.getChampionship().getCurrentTrack() + 1);
                        fitText(Big, 463, y - 2, 21, 274, value, rows[i] == RowStart && (levelLocked || driverLocked) ? kDim : kWhite, Center);
                        continue;
                    }
                    const bool used = champion || trial || race || (rows[i] != RowLevel && rows[i] != RowOpponents && rows[i] != RowLaps);
                    const bool locked = (rows[i] == RowLevel && levelLocked) || (rows[i] == RowDriver && driverLocked);
                    text(Small, 326, y, 15, labels[rows[i]], lit ? kWhite : kDim);
                    std::string value;
                    switch(rows[i])
                    {
                    case RowTrack: value = trackTitle(gs, c.track); break;
                    case RowDriver: value = driverTitle(driver); break;
                    case RowLevel: value = kLevels[levelChoice]; break;
                    case RowOpponents: value = number(c.opponents); break;
                    case RowLaps: value = number(c.laps); break;
                    case RowGears: value = c.gears ? "AUTOMATIC" : "MANUAL"; break;
                    case RowUnits: value = c.units ? "KM/H" : "MPH"; break;
#if defined(X360)
                    case RowSmooth: value = XenosVideo::antialiasing() == 0 ? "OFF" : XenosVideo::antialiasing() == 1 ? "2X" : "4X"; break;
                    case RowShadows: value = XenosVideo::realShadows() ? "REAL" : "SIMPLE"; break;
#else
                    case RowSmooth: value = WiiGX::Renderer::smooth() ? "ON" : "OFF"; break;
#endif
                    default: break;
                    }
                    if(!used)
                        value = "-";
                    fitText(Big, 514, y - 1, 17, 148, value, locked ? kRed : lit ? kOrange : kWhite, Center);
                    if(lit && used)
                    {
                        text(Big, 430, y - 1, 17, "<", kOrange, Center);
                        text(Big, 598, y - 1, 17, ">", kOrange, Center);
                    }
                }
                const int needs = levelLocked ? levelChoice : driverLocked ? driverNeeds : 0;
                if(needs > 3)
                    text(Small, 326, 338, 14, "LOCKED", kRed);
                else if(needs > 0)
                {
                    text(Small, 326, 336, 14, std::string(levelLocked ? "THIS LEVEL" : "THIS DRIVER") + " IS LOCKED.", kRed);
                    text(Small, 326, 353, 14, std::string("WIN THE ") + kLevels[needs - 1] + " LEVEL FIRST.", kRed);
                }
                hint("UP/DOWN: CHOOSE    LEFT/RIGHT: CHANGE    " PICK "    " GO_BACK);
                iconBar(champion ? "champ" : trial ? "time" : "single",
                    here == RowTrack ? IconTrack : here == RowDriver ? IconDriver : here == RowGears || here == RowUnits || here == RowSmooth || here == RowShadows ? IconOptions :
                    here == RowStart || here == RowContinue ? IconRace : here == RowExit ? IconExit : IconMode,
                    champion ? 1u << IconTrack : 0u);
                endScreen();

                if(picturesShown > 12)
                {
                    picturesShown = 0;
                    lastPicture = NULL;
                    freeImages();
                }
            }

            const bool resume = rows[row] == RowContinue, race = kTracks[c.track].race;
            gs.setTransmissionType(c.gears ? trAuto : trManual);
            gs.setKMPh(c.units != 0);
            gs.setAICount(resume ? sRunning.opponents : c.opponents);
            gs.getPlayerCar().setCharacterName(resume ? sRunning.driver : drivers[driverChoice]);
            if(champion)
            {
                // The switcher picks the track, from the number of races done.
                gs.setRaceParameters(kTracks[c.track].name, static_cast<AIStrength>(resume ? sRunning.level : c.champLevel));
                if(!resume)
                {
                    gs.getChampionship().init();
                    keepChampionship(gs, true);
                }
            }
            else
            {
                // A trial always has the handling and the speedway of the first level, so that times compare.
                gs.setRaceParameters(kTracks[c.track].name, static_cast<AIStrength>(race && !trial ? c.level : 0), c.laps);
                gs.setAICountInRace(race && !trial ? c.opponents : 0);
                checkFiles(gs);
            }
            saveChoice(c, drivers);
            freeImages();
            return true;
        }
    }

#if defined(POWERSLIDE_ONLINE)
#include "WiiOnline.inl"
#endif

    GameMode menu(GameState& gs)
    {
        WiiSound::init();
        checkFiles(gs);

        std::vector<std::string> drivers = gs.getSTRPowerslide().getArrayValue("", "available characters");
        if(drivers.empty())
            drivers.push_back("frantic");

#if defined(POWERSLIDE_ONLINE)
        static std::vector<std::string> sAllDrivers;
#endif
        // The first time, start from player.str. After that, from the last race.
        static bool loaded = false;
        if(!loaded)
        {
            loaded = true;
            Choice& c = sChoice;
            c.track = trackIndex(gs.getTrackName());
            c.driver = c.champDriver = 0;
            for(size_t i = 0; i < drivers.size(); ++i)
                if(lower(drivers[i]) == lower(gs.getPlayerCar().getCharacterName()))
                    c.driver = static_cast<int>(i);
            c.level = std::min(static_cast<int>(gs.getAIStrength()), 3);
            c.opponents = static_cast<int>(gs.getAICount());
            c.laps = std::min<int>(std::max<int>(gs.getLapsCount(), 1), 10);
            c.gears = gs.getTransmissionType() == trManual ? 0 : 1;
            c.units = gs.isKMPh() ? 1 : 0;
            c.champLevel = 0;
            loadChoice(c, drivers);
            loadProgress(gs);

            if(FILE* f = fopen("sd:/menu_test.txt", "rb"))
            {
                char line[1024] = "";
                if(fgets(line, sizeof(line), f))
                    sScript = line;
                fclose(f);
            }
        }

        WiiGX::Renderer::getInstance().setClearColor(0, 0, 0, 255);
        for(;;)
        {
            switch(mainScreen())
            {
            case MainSingle: sMode = ModeRaceSingle; break;
            case MainChampionship: sMode = ModeRaceChampionship; break;
            case MainTrial: sMode = ModeRaceTimetrial; break;
            case MainRecords: recordsScreen(gs); continue;
#if defined(POWERSLIDE_ONLINE)
            case MainOnline:
                sDrivers = &sAllDrivers;
                sAllDrivers = drivers;
                if(serverScreen(gs))
                    return ModeRaceMulti;
                continue;
#endif
            default: exit(0);
            }
            if(setup(gs, sMode, drivers))
                return sMode;
        }
    }

    void loading(GameState& gs, float done)
    {
#if defined(POWERSLIDE_ONLINE)
        if(sMode == ModeRaceMulti)
            keepInTouch();
#endif
        beginScreen();
        image(load("misc/loading/background.tga"), 0, 0, 640, 480);
        text(Big, 320, 214, 34, trackTitle(gs, trackIndex(gs.getTrackName())), kWhite, Center);
        text(Small, 320, 262, 16, driverTitle(gs.getPlayerCar().getCharacterName()) + "  -  " + carTitle(gs, gs.getPlayerCar().getCharacterName()), kDim, Center);
        if(sMode == ModeRaceTimetrial)
            text(Small, 320, 290, 16, "TIME TRIAL", kDim, Center);
#if defined(POWERSLIDE_ONLINE)
        else if(sMode == ModeRaceMulti)
            text(Small, 320, 290, 16, number(sRoom.race.mPlayers.size()) + " PLAYERS    " +
                (sRoom.race.mAISkins.empty() ? "" : number(sRoom.race.mAISkins.size()) + " COMPUTER CARS    ") + number(gs.getLapsCount()) + " LAPS", kDim, Center);
#endif
        else if(gs.isAITrack())
            text(Small, 320, 290, 16, std::string(kLevels[std::min(static_cast<int>(gs.getAIStrength()), 3)]) + "    " + number(gs.getAICountInRace()) + " OPPONENTS    " + number(gs.getLapsCount()) + " LAPS", kDim, Center);
        if(sMode == ModeRaceChampionship)
            text(Small, 320, 180, 16, "CHAMPIONSHIP RACE " + number(gs.getChampionship().getCurrentTrack() + 1) + " OF " +
                number(Championship::getTracksCount(gs.getAIStrength())), kDim, Center);
        rect(85, 381, 470, 18, 0x000000C0);
        rect(87, 383, 466 * std::min(std::max(done, 0.0f), 1.0f), 14, kOrange);
        endScreen();
    }

    void message(const std::string& value)
    {
        sMessage = plain(value);
        sMessageLeft = 4.0f;
    }

    void raceStarting(const GameState& gs)
    {
        freeImages();
        loadDash(gs);
        load("misc/paused_bg.tga");
        sAction = Nothing;
        sMessage.clear();
        sPauseRow = 0;
        sLightStage = 0;
        sFinishFrames = 0;
        sHitWait = 0;
        sLastVelocity = Ogre::Vector3::ZERO;
        sOnline = OnlineState();

        WiiSound::Curve curves[3];
        std::vector<std::string> others;
        for(int i = 0; i < 3; ++i)
        {
            curves[i].pitch = gs.getPlayerCar().getSoundCurve("frequency " + number(i));
            curves[i].volume = gs.getPlayerCar().getSoundCurve("volume " + number(i));
        }
        for(size_t q = 0; q < gs.getRivalCount(); ++q)
            others.push_back("cars/" + lower((gs.getRival(q) ? static_cast<const PSBaseCar*>(gs.getRival(q)) : &gs.getPlayerCar())->getCarPath(gs)));
        WiiSound::startRace("cars/" + lower(gs.getPlayerCar().getCarPath(gs)), curves, others);
    }

    void raceEnded()
    {
        WiiSound::stopRace();
        freeImages();
        sDashReady = false;
    }

    bool raceMenuOpen() { return sOnline.menu; }

    void onlineFinish(float time)
    {
        sOnline.done = true;
        sOnline.time = time;
    }

    void onlineRaceOver(int position, int cars)
    {
        sOnline.over = true;
        sOnline.position = position;
        sOnline.cars = cars;
    }

    void onlineLost()
    {
        if(sAction == Nothing)
            sAction = LeaveRace;
    }

    void raceFrame(GameState& gs, int position, int cars, const StaticMeshProcesser& track)
    {
        const WiiInput::Controls in = readControls(false);
        const bool online = sMode == ModeRaceMulti;
        WiiUI::begin();
#if defined(POWERSLIDE_ONLINE)
        if(online)
            drawNames(gs);
#endif
        if(online && sOnline.over)
        {
            position = sOnline.position;
            cars = sOnline.cars;
            sMessage.clear();
        }
        if(gs.getRaceFinished())
        {
            ++sFinishFrames;
            const int sign = std::min(std::max(position, 1), 4);
            // Drops in from the top.
            const float y = std::min(-190.0f + sFinishFrames * 14.0f, 50.0f);
            image(load("misc/" + number(sign) + "_m_1.tex"), 230, y, 180, 180);
            if(sFinishFrames > 60)
                text(Big, 320, 250, 24, "TIME  " + clock(online ? sOnline.time : gs.getPlayerCar().getLapUtils().getTotalTime()), kWhite, Center);
        }
        drawDash(gs, position, cars);
        if(sMode == ModeRaceTimetrial)
            drawTrialTimes(gs);
        else
            drawStartLights(gs);
        if(online && !gs.getRaceStarted() && gs.getBeforeStartTimerTime() < 200)
            text(Big, 320, 60, 20, "WAITING FOR THE START", kWhite, Center);
        if(online && sOnline.done && !gs.getRaceFinished())
        {
            rect(170, 30, 300, 62, 0x000000A0);
            text(Big, 320, 40, 19, "YOUR TIME  " + clock(sOnline.time), kOrange, Center);
            text(Small, 320, 68, 14, "WAITING FOR THE OTHERS TO FINISH", kWhite, Center);
        }
        if(sMessageLeft > 0.0f && !sMessage.empty())
        {
            const u32 fade = sMessageLeft < 1.0f ? static_cast<u32>(sMessageLeft * 255.0f) : 255u;
            text(Big, 322, 112, 20, sMessage, fade * 3 / 4, Center);
            text(Big, 320, 110, 20, sMessage, 0xFFFFFF00u | fade, Center);
            if(!gs.isGamePaused())
                sMessageLeft -= 1.0f / 60.0f;
        }

        if(sOnline.menu)
        {
            raceSounds(gs, track);
            if(drawPause(gs, in) || gs.getRaceFinished())
                sOnline.menu = false;
        }
        else if(gs.isGamePaused())
        {
            WiiSound::setPaused(true);
            if(drawPause(gs, in))
            {
                gs.resetGamePaused();
                WiiSound::setPaused(false);
            }
        }
        else
        {
            raceSounds(gs, track);
            if(gs.getRaceFinished())
            {
                if((in.accept && sFinishFrames > 120) || sFinishFrames > 480)
                    sAction = online ? LeaveRace : BackToMenu;
            }
            else if(in.pause)
            {
                if(online)
                    sOnline.menu = true;
                else
                    gs.setGamePaused();
                sPauseRow = 0;
            }
        }
    }

    Action takeAction()
    {
        const Action a = sAction;
        sAction = Nothing;
        return a;
    }

    bool results(const GameState& gs, const finishBoardVec& board, bool championship)
    {
        const std::vector<std::string> options = championship ? list("CONTINUE") : list("RACE AGAIN", "BACK TO MENU");
        int choice = 0;
        WiiGX::Renderer::getInstance().setClearColor(0, 0, 0, 255);
        while(!pick(readControls(), choice, options.size()))
        {
            beginScreen();
            background();
            title("RESULTS", trackTitle(gs, trackIndex(gs.getTrackName())));
            rect(kLeft - 6, 60, kRight - kLeft + 12, 32.0f + board.size() * 26.0f, kDark);
            text(Small, 76, 66, 14, "DRIVER", kDim);
            text(Small, 290, 66, 14, "CAR", kDim);
            text(Small, 494, 66, 14, "TIME", kDim, Right);
            text(Small, kRight - 4, 66, 14, "BEST LAP", kDim, Right);
            for(size_t i = 0; i < board.size(); ++i)
            {
                const finishBoardElement& e = board[i];
                const float y = 91 + i * 26.0f;
                const u32 colour = e.mIsPlayer ? kOrange : kWhite;
                tableRow(y, e.mIsPlayer);
                text(Small, 62, y, 16, number(i + 1), colour, Right);
                fitText(Small, 76, y, 16, 206, driverTitle(e.mCharName), colour);
                fitText(Small, 290, y, 16, 118, carTitle(gs, e.mCharName), colour);
                text(Small, 494, y, 16, e.mRaceTime > 0.0f ? clock(e.mRaceTime) : "DNF", colour, Right);
                text(Small, kRight - 4, y, 16, clock(e.mBestLapTime), colour, Right);
            }
            buttons(options, choice);
            endScreen();
        }
        freeImages();
        return !championship && choice == 0;
    }

    bool standings(GameState& gs, const finishBoardVec& board)
    {
        const Championship& championship = gs.getChampionship();
        const bool over = championship.isFinished();
        const std::string level = kLevels[std::min(static_cast<int>(gs.getAIStrength()), 3)];
        const std::vector<std::string> tracks = championshipTracks(gs, gs.getAIStrength());
        const std::vector<std::string> options = over ? list("CONTINUE") : list("NEXT RACE", "SAVE AND LEAVE", "GIVE UP");
        int choice = 0;
        while(!pick(readControls(), choice, options.size()))
        {
            beginScreen();
            background();
            title(over ? "FINAL STANDINGS" : "STANDINGS", level);
            rect(kLeft - 6, 60, kRight - kLeft + 12, 32.0f + board.size() * 26.0f, kDark);
            text(Small, 76, 66, 14, over ? "AFTER THE LAST RACE" :
                "AFTER RACE " + number(championship.getCurrentTrack()) + " OF " + number(tracks.size()), kDim);
            text(Small, kRight - 4, 66, 14, "POINTS", kDim, Right);
            for(size_t i = 0; i < board.size(); ++i)
            {
                const finishBoardElement& e = board[i];
                const float y = 91 + i * 26.0f;
                const u32 colour = e.mIsPlayer ? kOrange : kWhite;
                tableRow(y, e.mIsPlayer);
                text(Small, 62, y, 16, number(i + 1), colour, Right);
                fitText(Small, 76, y, 16, 230, driverTitle(e.mCharName), colour);
                smallCar(gs, e.mCharName, 316, y);
                fitText(Small, 380, y, 16, 130, carTitle(gs, e.mCharName), colour);
                text(Big, kRight - 4, y, 16, number(e.mPos), colour, Right);
            }
            if(!over)
                text(Small, 326, 66, 14, "NEXT: " + trackTitle(gs, trackIndex(tracks[championship.getCurrentTrack()])), kDim);
            buttons(options, choice);
            endScreen();
        }
        freeImages();
        if(!over && choice == 2)
            keepChampionship(gs, false);
        return !over && choice == 0;
    }

    bool trialRecords(GameState& gs, float bestLap)
    {
        const std::string track = gs.getTrackNameAsOriginal();
        const bool supercar = gs.isSupercar();
        const std::string line = bestLap <= 0.0f ? "NO LAP FINISHED" : "YOUR BEST LAP  " + clock(bestLap);
        const std::vector<std::string> options = list("DRIVE AGAIN", "BACK TO MENU");
        int choice = 0;
        WiiGX::Renderer::getInstance().setClearColor(0, 0, 0, 255);
        while(!pick(readControls(), choice, options.size()))
        {
            beginScreen();
            background();
            title("TIME TRIAL", trackTitle(gs, trackIndex(track)));
            drawRecords(gs, track, supercar ? 0.0f : bestLap);
            text(Small, kLeft, 390, 15, line + (supercar ? "  (SUPERCAR: NOT KEPT)" : ""), kOrange);
            buttons(options, choice);
            endScreen();
        }
        freeImages();
        return choice == 0;
    }

    bool awards(bool won, const std::vector<std::string>& lines, bool offerRetry)
    {
        // Broken into lines that fit.
        std::vector<std::string> rows;
        for(size_t i = 0; i < lines.size(); ++i)
        {
            std::string row;
            size_t at = 0;
            while(at < lines[i].size())
            {
                const size_t end = std::min(lines[i].find(' ', at), lines[i].size());
                const std::string word = lines[i].substr(at, end - at);
                if(!row.empty() && textWidth(Small, row + " " + word, 17) > 540.0f)
                {
                    rows.push_back(row);
                    row.clear();
                }
                row += (row.empty() ? "" : " ") + word;
                at = end + 1;
            }
            if(!row.empty())
                rows.push_back(row);
        }
        if(rows.empty())
            rows.push_back(won ? "You have won the championship again." : "You did not win the championship.");

        const std::vector<std::string> options = offerRetry ? list("TRY AGAIN", "BACK TO MENU") : list("CONTINUE");
        int choice = 0;
        WiiGX::Renderer::getInstance().setClearColor(0, 0, 0, 255);
        while(!pick(readControls(), choice, options.size()))
        {
            beginScreen();
            image(load(won ? "gameshell/endchamp.bmp" : "gameshell/fail.bmp"), 0, 0, 640, 480);
            const float top = 404.0f - rows.size() * 25.0f;
            rect(0, top - 10, 640, rows.size() * 25.0f + 14, kDark);
            for(size_t i = 0; i < rows.size(); ++i)
                text(Small, 320, top + i * 25.0f, 17, rows[i], kWhite, Center);
            buttons(options, choice);
            endScreen();
        }
        freeImages();
        return offerRetry && choice == 0;
    }
}

#endif
