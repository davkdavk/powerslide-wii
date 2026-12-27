#if defined(WII_NATIVE_ASSET_PIPELINE)

#include "WiiFrontEnd.h"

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

namespace WiiFrontEnd
{
    namespace
    {
        using namespace WiiUI;

        const char* const kSettingsFile = "sd:/powerslide/wii_settings.txt";
        const u32 kWhite = 0xFFFFFFFF, kDim = 0xB9A58CFF, kOrange = 0xFF9A1EFF, kDark = 0x000000B0;

        Action sAction = Nothing;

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

        std::string upper(std::string s)
        {
            std::transform(s.begin(), s.end(), s.begin(), ::toupper);
            return s;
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
            const std::string base = "sd:/powerslide/wii_data/data/gameshell/";
            const std::string person = "char" + id.substr(std::min<size_t>(3, id.size())) + ".bmp";
            struct stat info;
            if(stat((base + person).c_str(), &info) == 0)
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
        };

        void saveChoice(const Choice& c, const std::vector<std::string>& drivers)
        {
            FILE* f = fopen(kSettingsFile, "wb");
            if(!f)
                return;
            fprintf(f, "%s\n%s\n%d %d %d %d %d\n", kTracks[c.track].name, drivers[c.driver].c_str(), c.level, c.opponents, c.laps, c.gears, c.units);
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
            }
            fclose(f);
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
            for(size_t q = 0; q < gs.getAICountInRace(); ++q)
                sDash.icons.push_back(load("gameshell/" + driverIcon(gs, gs.getAICar(q).getCharacterName()), BlackKey));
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
                const LapUtils& lap = gs.getAICar(q).getLapUtils();
                const float ahead = lap.getCurrentLap() + lap.getLapPosition() - playerAt;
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
            dashDigits(56, y, w, h, pos);
            dashDigits(56 + w * pos.size(), sy, sw, sh, "/" + number(cars));
            const size_t laps = gs.getLapsCount();
            const std::string lap = number(std::min(std::max<size_t>(player.getLapUtils().getCurrentLap(), 1), laps));
            dashDigits(192, y, w, h, lap);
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
            const char* const rows[4] = {"CARRY ON", "START AGAIN", "BACK TO MENU", "QUIT GAME"};
            rect(0, 0, 640, 480, 0x00000080);
            image(load("misc/paused_bg.tga"), 215, 78, 210, 250);
            text(Big, 320, 96, 26, "PAUSED", 0x1A1208FF, Center);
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
                if(sPauseRow == 1) sAction = Restart;
                if(sPauseRow == 2) sAction = BackToMenu;
                if(sPauseRow == 3) exit(0);
            }
            return c.pause || c.back || (c.accept && sPauseRow == 0);
        }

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

            std::vector<WiiSound::Car> others(gs.getAICountInRace());
            float nearest = 1e9f;
            for(size_t q = 0; q < others.size(); ++q)
            {
                const PSAICar& car = gs.getAICar(q);
                others[q].distance = 1e6f;
                others[q].rpm = 3000.0f;
                others[q].pan = 0.0f;
                if(!car.getModelNode() || !car.getPhysicsVehicle())
                    continue;
                const Ogre::Vector3 to = car.getModelNode()->getPosition() - at;
                others[q].distance = to.length();
                others[q].rpm = car.getPhysicsVehicle()->getCarEngine().getEngineRPM();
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
            if(sHitWait > 0)
                --sHitWait;
            else if(hit > 18.0f && gs.getRaceStarted())
            {
                sHitWait = 20;
                const float volume = std::min(0.35f + hit / 120.0f, 1.0f);
                if(hit > 60.0f)
                    WiiSound::play(WiiSound::BigCrash, volume);
                else if(nearest < 22.0f)
                    WiiSound::play(WiiSound::Crash, volume);
                else
                    WiiSound::playSurfaceHit(hitSample, volume);
            }
        }

        void background() { image(load("gameshell/bg.bmp"), 0, 0, 640, 480); }
    }

    void checkFiles(const GameState& gs)
    {
        const std::string root = "sd:/powerslide/wii_data/";
        struct stat info;
        if(stat((root + "powerslide.str").c_str(), &info) != 0)
            WiiGX::Renderer::getInstance().stopWithMessage(
                "  Game data not found on the SD card.\n\n"
                "  Looked for:\n    " + root + "powerslide.str\n\n"
                "  In Dolphin: Config > Wii, tick Insert SD Card,\n"
                "  choose the wii_sd folder as SD Sync Folder,\n"
                "  then press Pack.\n");
        const std::string track = gs.getTrackName();
        const std::string file = root + "data/tracks/" + gs.getSTRPowerslide().getBaseDir(track) + "/" +
            gs.getSTRPowerslide().getValue(track + " parameters", "de2 filename", "?");
        if(stat(file.c_str(), &info) != 0)
            WiiGX::Renderer::getInstance().stopWithMessage(
                "  Track files not found: " + track + "\n\n"
                "  Looked for:\n    " + file + "\n\n"
                "  Copy all of the game data to the card.\n"
                "  In Dolphin, press Pack again afterwards.\n");
    }

    void menu(GameState& gs)
    {
        WiiSound::init();
        checkFiles(gs);

        std::vector<std::string> drivers = gs.getSTRPowerslide().getArrayValue("", "available characters");
        if(drivers.empty())
            drivers.push_back("frantic");

        // The first time, start from player.str. After that, from the last race.
        static Choice c;
        static bool loaded = false;
        static int row = 0;
        if(!loaded)
        {
            loaded = true;
            c.track = trackIndex(gs.getTrackName());
            c.driver = 0;
            for(size_t i = 0; i < drivers.size(); ++i)
                if(lower(drivers[i]) == lower(gs.getPlayerCar().getCharacterName()))
                    c.driver = static_cast<int>(i);
            c.level = std::min(static_cast<int>(gs.getAIStrength()), 3);
            c.opponents = static_cast<int>(gs.getAICount());
            c.laps = std::min<int>(std::max<int>(gs.getLapsCount(), 1), 10);
            c.gears = gs.getTransmissionType() == trManual ? 0 : 1;
            c.units = gs.isKMPh() ? 1 : 0;
            loadChoice(c, drivers);

            if(FILE* f = fopen("sd:/menu_test.txt", "rb"))
            {
                char line[1024] = "";
                if(fgets(line, sizeof(line), f))
                    sScript = line;
                fclose(f);
            }
        }

        enum { RowTrack, RowDriver, RowLevel, RowOpponents, RowLaps, RowGears, RowUnits, RowStart, RowExit, RowCount };
        const char* const labels[RowCount] = {"TRACK", "DRIVER", "LEVEL", "OPPONENTS", "LAPS", "GEARS", "SPEED IN", "START RACE", "EXIT"};
        // Big pictures of drivers are dropped as others are looked at, to bound memory.
        int picturesShown = 0;
        Image* lastPicture = NULL;

        WiiGX::Renderer::getInstance().setClearColor(0, 0, 0, 255);
        for(;;)
        {
            const WiiInput::Controls in = readControls();
            if(in.pause)
            {
                // HOME or + on the menu: nothing to pause, so it moves to START.
                row = RowStart;
            }
            if(in.up || in.down)
            {
                row = cycle(row, in.down ? 1 : -1, 0, RowCount - 1);
                WiiSound::play(WiiSound::MenuMove);
            }
            const int by = in.right ? 1 : in.left ? -1 : 0;
            if(by && row < RowStart)
            {
                switch(row)
                {
                case RowTrack: c.track = cycle(c.track, by, 0, kTrackCount - 1); break;
                case RowDriver: c.driver = cycle(c.driver, by, 0, static_cast<int>(drivers.size()) - 1); break;
                case RowLevel: c.level = cycle(c.level, by, 0, 3); break;
                case RowOpponents: c.opponents = cycle(c.opponents, by, 3, 11); break;
                case RowLaps: c.laps = cycle(c.laps, by, 1, 10); break;
                case RowGears: c.gears = !c.gears; break;
                case RowUnits: c.units = !c.units; break;
                }
                WiiSound::play(WiiSound::MenuMove);
            }
            if(in.accept)
            {
                WiiSound::play(WiiSound::MenuPick);
                if(row == RowStart)
                    break;
                if(row == RowExit)
                    exit(0);
                row = RowStart;
            }

            const bool race = kTracks[c.track].race;
            const std::string driver = drivers[c.driver];
            beginScreen();
            background();
            text(Big, 26, 22, 30, "POWERSLIDE", kWhite);

            Image* picture = NULL;
            if(row == RowDriver)
            {
                picture = driverPicture(gs, driver);
                const float ph = 300.0f, pw = height(picture) ? ph * width(picture) / height(picture) : 0.0f;
                const float fit = pw > 274.0f ? 274.0f / pw : 1.0f;
                rect(24, 68, 278, 304, kDark);
                image(picture, 26 + (274 - pw * fit) / 2, 70 + (300 - ph * fit) / 2, pw * fit, ph * fit);
            }
            else
            {
                rect(24, 68, 278, 196, kDark);
                image(load("gameshell/track" + number(kTracks[c.track].picture) + ".bmp"), 26, 70, 274, 192);
                text(Big, 26, 276, 22, trackTitle(gs, c.track), kWhite);
                if(race)
                    text(Small, 26, 312, 15, "BEST LAP  " + clock(recordTime(gs, kTracks[c.track].name)), kDim);
                else
                    text(Small, 26, 312, 15, "FREE DRIVING, NO OPPONENTS", kDim);
                text(Small, 26, 340, 15, upper(driver) + "  -  " + carTitle(gs, driver), kDim);
            }
            if(picture && picture != lastPicture)
            {
                lastPicture = picture;
                ++picturesShown;
            }

            for(int i = 0; i < RowCount; ++i)
            {
                const float y = 74 + i * 32.0f + (i >= RowStart ? 5.0f : 0.0f);
                const bool here = i == row;
                if(here)
                    rect(322, y - 8, 296, 31, i >= RowStart ? 0xC24A00E0 : 0xFF8A0038);
                if(i >= RowStart)
                {
                    text(Big, 470, y - 2, 21, labels[i], kWhite, Center);
                    continue;
                }
                const bool used = race || (i != RowLevel && i != RowOpponents && i != RowLaps);
                text(Small, 330, y, 14, labels[i], here ? kWhite : kDim);
                std::string value;
                switch(i)
                {
                case RowTrack: value = trackTitle(gs, c.track); break;
                case RowDriver: value = upper(driver); break;
                case RowLevel: value = kLevels[c.level]; break;
                case RowOpponents: value = number(c.opponents); break;
                case RowLaps: value = number(c.laps); break;
                case RowGears: value = c.gears ? "AUTOMATIC" : "MANUAL"; break;
                case RowUnits: value = c.units ? "KM/H" : "MPH"; break;
                }
                if(!used)
                    value = "-";
                const float size = textWidth(Big, value, 17) > 150 ? 13.0f : 17.0f;
                text(Big, 520, y - 1 + (17 - size) / 2, size, value, here ? kOrange : kWhite, Center);
                if(here && used)
                {
                    text(Big, 430, y - 1, 17, "<", kOrange, Center);
                    text(Big, 610, y - 1, 17, ">", kOrange, Center);
                }
            }
            text(Small, 330, 364, 11, "UP/DOWN: CHOOSE    LEFT/RIGHT: CHANGE", kDim);
            text(Small, 330, 379, 11, "A OR 2: PICK", kDim);

            // The original's icons in the black squares, at its positions. Each picture holds
            // four 83 line states: normal, pointed at, chosen, not available.
            {
                static const struct { const char* file; float x, w; int first, last; } kIcons[] = {
                    {"single", 1, 108, RowLevel, RowLaps},
                    {"track", 116, 94, RowTrack, RowTrack},
                    {"truck", 212, 106, RowDriver, RowDriver},
                    {"option", 335, 74, RowGears, RowUnits},
                    {"race", 435, 81, RowStart, RowStart},
                    {"exit", 542, 66, RowExit, RowExit}};
                for(size_t i = 0; i < sizeof(kIcons) / sizeof(kIcons[0]); ++i)
                {
                    const bool here = row >= kIcons[i].first && row <= kIcons[i].last;
                    const int state = here ? 2 : (i == 0 && !race) ? 3 : 0;
                    part(load(std::string("gameshell/") + kIcons[i].file + ".bmp", BlackKey),
                        kIcons[i].x, 392, kIcons[i].w, 83, 0, state * 0.25f, 1, (state + 1) * 0.25f);
                }
            }
            endScreen();

            if(picturesShown > 12)
            {
                picturesShown = 0;
                lastPicture = NULL;
                freeImages();
            }
        }

        const bool race = kTracks[c.track].race;
        gs.setTransmissionType(c.gears ? trAuto : trManual);
        gs.setKMPh(c.units != 0);
        gs.getPlayerCar().setCharacterName(drivers[c.driver]);
        gs.setRaceParameters(kTracks[c.track].name, static_cast<AIStrength>(race ? c.level : 0), c.laps);
        gs.setAICount(c.opponents);
        gs.setAICountInRace(race ? c.opponents : 0);
        saveChoice(c, drivers);
        checkFiles(gs);
        freeImages();
    }

    void loading(const GameState& gs, float done)
    {
        beginScreen();
        image(load("misc/loading/background.tga"), 0, 0, 640, 480);
        text(Big, 320, 214, 34, trackTitle(gs, trackIndex(gs.getTrackName())), kWhite, Center);
        text(Small, 320, 262, 16, upper(gs.getPlayerCar().getCharacterName()) + "  -  " + carTitle(gs, gs.getPlayerCar().getCharacterName()), kDim, Center);
        if(gs.isAITrack())
            text(Small, 320, 290, 16, std::string(kLevels[std::min(static_cast<int>(gs.getAIStrength()), 3)]) + "    " + number(gs.getAICountInRace()) + " OPPONENTS    " + number(gs.getLapsCount()) + " LAPS", kDim, Center);
        rect(85, 381, 470, 18, 0x000000C0);
        rect(87, 383, 466 * std::min(std::max(done, 0.0f), 1.0f), 14, kOrange);
        endScreen();
    }

    void message(const std::string& value)
    {
        sMessage = value;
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

        WiiSound::Curve curves[3];
        std::vector<std::string> others;
        for(int i = 0; i < 3; ++i)
        {
            curves[i].pitch = gs.getPlayerCar().getSoundCurve("frequency " + number(i));
            curves[i].volume = gs.getPlayerCar().getSoundCurve("volume " + number(i));
        }
        for(size_t q = 0; q < gs.getAICountInRace(); ++q)
            others.push_back("cars/" + lower(gs.getAICar(q).getCarPath(gs)));
        WiiSound::startRace("cars/" + lower(gs.getPlayerCar().getCarPath(gs)), curves, others);
    }

    void raceEnded()
    {
        WiiSound::stopRace();
        freeImages();
        sDashReady = false;
    }

    void raceFrame(GameState& gs, int position, int cars, const StaticMeshProcesser& track)
    {
        const WiiInput::Controls in = readControls(false);
        WiiUI::begin();
        if(gs.getRaceFinished())
        {
            ++sFinishFrames;
            const int sign = std::min(std::max(position, 1), 4);
            // Drops in from the top.
            const float y = std::min(-190.0f + sFinishFrames * 14.0f, 50.0f);
            image(load("misc/" + number(sign) + "_m_1.tex"), 230, y, 180, 180);
            if(sFinishFrames > 60)
                text(Big, 320, 250, 24, "TIME  " + clock(gs.getPlayerCar().getLapUtils().getTotalTime()), kWhite, Center);
        }
        drawDash(gs, position, cars);
        drawStartLights(gs);
        if(sMessageLeft > 0.0f && !sMessage.empty())
        {
            const u32 fade = sMessageLeft < 1.0f ? static_cast<u32>(sMessageLeft * 255.0f) : 255u;
            text(Big, 322, 112, 20, sMessage, fade * 3 / 4, Center);
            text(Big, 320, 110, 20, sMessage, 0xFFFFFF00u | fade, Center);
            if(!gs.isGamePaused())
                sMessageLeft -= 1.0f / 60.0f;
        }

        if(gs.isGamePaused())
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
                    sAction = BackToMenu;
            }
            else if(in.pause)
            {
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

    Action results(const GameState& gs, const finishBoardVec& board)
    {
        int choice = 0;
        WiiGX::Renderer::getInstance().setClearColor(0, 0, 0, 255);
        for(;;)
        {
            const WiiInput::Controls in = readControls();
            if(in.left || in.right || in.up || in.down)
            {
                choice = !choice;
                WiiSound::play(WiiSound::MenuMove);
            }
            if(in.accept || in.pause)
            {
                WiiSound::play(WiiSound::MenuPick);
                break;
            }
            beginScreen();
            background();
            rect(20, 60, 600, 32.0f + board.size() * 24.0f, kDark);
            text(Big, 26, 22, 26, "RESULTS", kWhite);
            text(Big, 614, 26, 20, trackTitle(gs, trackIndex(gs.getTrackName())), kOrange, Right);
            text(Small, 80, 66, 13, "DRIVER", kDim);
            text(Small, 250, 66, 13, "CAR", kDim);
            text(Small, 480, 66, 13, "TIME", kDim, Right);
            text(Small, 606, 66, 13, "BEST LAP", kDim, Right);
            for(size_t i = 0; i < board.size(); ++i)
            {
                const finishBoardElement& e = board[i];
                const float y = 90 + i * 24.0f;
                const u32 colour = e.mIsPlayer ? kOrange : kWhite;
                if(e.mIsPlayer)
                    rect(24, y - 5, 592, 23, 0xFF8A0038);
                text(Small, 50, y, 15, number(i + 1), colour, Right);
                text(Small, 80, y, 15, upper(e.mCharName), colour);
                text(Small, 250, y, 15, carTitle(gs, e.mCharName), colour);
                text(Small, 480, y, 15, clock(e.mRaceTime), colour, Right);
                text(Small, 606, y, 15, clock(e.mBestLapTime), colour, Right);
            }
            const char* const options[2] = {"RACE AGAIN", "BACK TO MENU"};
            for(int i = 0; i < 2; ++i)
            {
                const float x = 90 + i * 240.0f;
                rect(x, 432, 220, 36, i == choice ? 0xC24A00E0 : kDark);
                text(Big, x + 110, 440, 19, options[i], kWhite, Center);
            }
            endScreen();
        }
        freeImages();
        return choice == 0 ? Restart : BackToMenu;
    }
}

#endif
