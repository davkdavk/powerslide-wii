#include "WiiSound.h"
#include "WiiFiles.h"
#include "../orig_src/WiiDebugLog.h"

#include <algorithm>
#include <asndlib.h>
#include <gccore.h>
#include <malloc.h>
#include <map>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace WiiSound
{
    namespace
    {
        // Engine samples carry their own playback rate, which the original game
        // scales by the pitch curve.
        struct Sample { void* data; u32 size; int rate; };
        typedef std::map<std::string, Sample> Samples;

        enum Voices { VoiceEngine = 0, VoiceOther = 3, OtherVoices = 4, VoiceSurface = 7, VoiceHit = 8, VoiceCrash = 9, VoiceEffect = 10 };

        bool sReady = false;
        bool sRace = false;
        Samples sEffects;       // kept
        Samples sRaceSamples;   // freed after the race
        Curve sCurves[3];
        int sEngineRate[3];
        std::vector<std::string> sOtherCars;
        int sOtherOnVoice[OtherVoices];
        int sSurface = -1;
        int sSurfaceWait = 0;
        float sOtherVolume[OtherVoices];

        const Sample* get(Samples& cache, const std::string& path)
        {
            Samples::iterator found = cache.find(path);
            if(found != cache.end())
                return found->second.data ? &found->second : NULL;
            Sample s = {NULL, 0, 0};
            std::vector<u8> file;
            size_t fileSize = 0;
            if(WiiFiles::find("data/" + path, fileSize) && fileSize > 80 && fileSize < 4u * 1024 * 1024)
            {
                file.resize(fileSize);
                if(!WiiFiles::read("data/" + path, &file[0], fileSize))
                    file.clear();
            }
            if(!file.empty() && memcmp(&file[0], "IMPS", 4) == 0)
            {
                const u8* head = &file[0];
                const u32 length = head[48] | (head[49] << 8) | (head[50] << 16) | (head[51] << 24);
                const int rate = head[60] | (head[61] << 8) | (head[62] << 16);
                if(length >= 64 && length < 4u * 1024 * 1024)
                {
                    // Whole 32 byte blocks. A loop drops the odd bytes, a single
                    // shot has silence there; dropping them suits both.
                    s.size = length & ~31u;
                    s.rate = rate;
                    s.data = memalign(32, s.size);
                    if(s.data)
                    {
                        s.size = std::min<u32>(s.size, (fileSize - 80) & ~31u);
                        memcpy(s.data, head + 80, s.size);
                        DCFlushRange(s.data, s.size);
                    }
                }
            }
            if(!s.data)
                WiiDebugLog("[SOUND] cannot load '%s'\n", path.c_str());
            cache[path] = s;
            return s.data ? &cache[path] : NULL;
        }

        int clampVolume(float v)
        {
            const int i = static_cast<int>(v * 255.0f);
            return i < 0 ? 0 : i > 255 ? 255 : i;
        }

        int clampPitch(float hz) { return hz < 1000.0f ? 1000 : hz > 96000.0f ? 96000 : static_cast<int>(hz); }

        void once(int voice, const Sample* s, float volume)
        {
            if(!s || !sReady)
                return;
            const int v = clampVolume(volume);
            ASND_StopVoice(voice);
            ASND_SetVoice(voice, VOICE_MONO_8BIT, clampPitch(static_cast<float>(s->rate)), 0, s->data, s->size, v, v, NULL);
        }

        void loop(int voice, const Sample* s)
        {
            ASND_StopVoice(voice);
            if(s)
                ASND_SetInfiniteVoice(voice, VOICE_MONO_8BIT, clampPitch(static_cast<float>(s->rate)), 0, s->data, s->size, 0, 0);
        }

        float at(const std::vector<float>& curve, float rpm, float otherwise)
        {
            if(curve.empty())
                return otherwise;
            const float x = rpm / 1000.0f;
            if(x <= 0.0f)
                return curve[0];
            const size_t i = static_cast<size_t>(x);
            if(i + 1 >= curve.size())
                return curve.back();
            return curve[i] + (curve[i + 1] - curve[i]) * (x - i);
        }

        std::string surfaceFile(int index)
        {
            char name[48];
            if(index == 7)
                return "sfx/surfaces/8broll0.its";
            snprintf(name, sizeof(name), "sfx/surfaces/8bsurf%d.its", index);
            return name;
        }
    }

    void init()
    {
        if(sReady)
            return;
        ASND_Init();
        ASND_Pause(0);
        sReady = true;
        get(sEffects, "gameshell/over.its");
        get(sEffects, "gameshell/down.its");
    }

    void play(Effect effect, float volume)
    {
        static const char* files[EffectCount] = {
            "sfx/beeps/8bst1.its", "sfx/beeps/8bst2.its", "sfx/beeps/8bst3.its",
            "sfx/crashes/8bcrash1.its", "sfx/crashes/8bcrash2.its",
            "gameshell/over.its", "gameshell/down.its"};
        if(!sReady)
            return;
        const bool crash = effect == Crash || effect == BigCrash;
        once(crash ? VoiceCrash : VoiceEffect, get(sEffects, files[effect]), crash ? volume * 0.6f :
            effect == Ready || effect == Set || effect == Go ? volume * 0.35f : volume * 0.8f);
    }

    void playSurfaceHit(int sample, float volume)
    {
        if(sample < 0 || sample > 5 || !sReady || ASND_StatusVoice(VoiceHit) != SND_UNUSED)
            return;
        char name[48];
        snprintf(name, sizeof(name), "sfx/surfaces/8bsurfcrash%d.its", sample);
        once(VoiceHit, get(sEffects, name), volume * 0.6f);
    }

    void startRace(const std::string& playerCar, const Curve curves[3], const std::vector<std::string>& otherCars)
    {
        stopRace();
        if(!sReady)
            return;
        static const char* parts[3] = {"eng_low", "eng_mid", "eng_high"};
        for(int i = 0; i < 3; ++i)
        {
            const Sample* s = get(sRaceSamples, playerCar + "/sfx/enggears/" + parts[i] + ".its");
            sCurves[i] = curves[i];
            sEngineRate[i] = s ? s->rate : 11025;
            loop(VoiceEngine + i, s);
        }
        sOtherCars = otherCars;
        for(size_t i = 0; i < otherCars.size(); ++i)
            get(sRaceSamples, otherCars[i] + "/sfx/enggears/eng_high.its");
        for(int i = 0; i < 8; ++i)
            get(sRaceSamples, surfaceFile(i));
        // Loaded now so that the first use does not stop the game to read the card.
        for(int i = 0; i < 6; ++i)
        {
            char name[48];
            snprintf(name, sizeof(name), "sfx/surfaces/8bsurfcrash%d.its", i);
            get(sEffects, name);
        }
        get(sEffects, "sfx/crashes/8bcrash1.its");
        get(sEffects, "sfx/crashes/8bcrash2.its");
        get(sEffects, "sfx/beeps/8bst1.its");
        get(sEffects, "sfx/beeps/8bst2.its");
        get(sEffects, "sfx/beeps/8bst3.its");
        for(int i = 0; i < OtherVoices; ++i)
            sOtherOnVoice[i] = -1;
        sSurface = -1;
        sRace = true;
    }

    void update(const Player& player, const std::vector<Car>& others)
    {
        if(!sReady || !sRace)
            return;
        // The car's three samples cross-fade as the engine speed rises.
        for(int i = 0; i < 3; ++i)
        {
            const float volume = at(sCurves[i].volume, player.rpm, i == 2 ? 1.0f : 0.0f) * 0.32f;
            const float pitch = at(sCurves[i].pitch, player.rpm, 1.0f);
            ASND_ChangePitchVoice(VoiceEngine + i, clampPitch(sEngineRate[i] * pitch));
            const int v = clampVolume(volume);
            ASND_ChangeVolumeVoice(VoiceEngine + i, v, v);
        }

        // The nearest few opponents. A car keeps its voice while it stays among them.
        std::vector<int> nearest;
        for(size_t i = 0; i < others.size(); ++i)
        {
            size_t at = nearest.size();
            while(at > 0 && others[nearest[at - 1]].distance > others[i].distance)
                --at;
            nearest.insert(nearest.begin() + at, static_cast<int>(i));
        }
        if(nearest.size() > OtherVoices)
            nearest.resize(OtherVoices);
        for(int v = 0; v < OtherVoices; ++v)
        {
            bool keep = false;
            for(size_t n = 0; n < nearest.size(); ++n)
                if(nearest[n] == sOtherOnVoice[v])
                    keep = true;
            if(!keep && sOtherOnVoice[v] >= 0)
            {
                ASND_StopVoice(VoiceOther + v);
                sOtherOnVoice[v] = -1;
            }
        }
        // Together the opponents are never louder than this, however many are close.
        const float together = 0.30f;
        float wanted[OtherVoices], sum = 0.0f;
        for(size_t n = 0; n < nearest.size(); ++n)
        {
            const float distance = others[nearest[n]].distance;
            wanted[n] = 0.24f * 25.0f / (25.0f + (distance > 10.0f ? distance - 10.0f : 0.0f));
            sum += wanted[n];
        }
        for(size_t n = 0; n < nearest.size(); ++n)
        {
            const int car = nearest[n];
            int voice = -1, spare = -1;
            for(int v = 0; v < OtherVoices; ++v)
            {
                if(sOtherOnVoice[v] == car) voice = v;
                if(sOtherOnVoice[v] < 0) spare = v;
            }
            const Sample* s = static_cast<size_t>(car) < sOtherCars.size()
                ? get(sRaceSamples, sOtherCars[car] + "/sfx/enggears/eng_high.its") : NULL;
            if(!s)
                continue;
            if(voice < 0)
            {
                if(spare < 0)
                    continue;
                voice = spare;
                loop(VoiceOther + voice, s);
                sOtherOnVoice[voice] = car;
                sOtherVolume[voice] = 0.0f;
            }
            const Car& c = others[car];
            const float target = sum > together ? wanted[n] * together / sum : wanted[n];
            sOtherVolume[voice] += (target - sOtherVolume[voice]) * 0.15f;
            const float volume = sOtherVolume[voice];
            // Many cars share one recording. In step they would add up to a single, much louder engine,
            // so each runs at its own slightly different pitch.
            const float own = 0.94f + 0.012f * static_cast<float>((car * 7) % 11);
            const float pitch = own * (0.6f + 0.6f * (c.rpm > 10000.0f ? 1.0f : c.rpm / 10000.0f));
            ASND_ChangePitchVoice(VoiceOther + voice, clampPitch(s->rate * pitch));
            ASND_ChangeVolumeVoice(VoiceOther + voice, clampVolume(volume * (c.pan > 0.0f ? 1.0f - c.pan * 0.8f : 1.0f)),
                clampVolume(volume * (c.pan < 0.0f ? 1.0f + c.pan * 0.8f : 1.0f)));
        }

        // Tyres on the ground.
        // A wheel on the edge between two surfaces changes back and forth; starting the sound each time
        // is a rattle, so a new surface has to last a moment.
        sSurfaceWait = player.surface == sSurface ? 0 : sSurfaceWait + 1;
        if(sSurfaceWait > (sSurface < 0 || player.surface < 0 ? 0 : 8))
        {
            sSurfaceWait = 0;
            sSurface = player.surface;
            loop(VoiceSurface, sSurface >= 0 ? get(sRaceSamples, surfaceFile(sSurface)) : NULL);
        }
        if(sSurface >= 0)
        {
            const Sample* s = get(sRaceSamples, surfaceFile(sSurface));
            const int v = clampVolume((player.surface < 0 ? 0.0f : player.surfaceVolume) * 0.32f);
            if(s)
                ASND_ChangePitchVoice(VoiceSurface, clampPitch(s->rate * player.surfacePitch));
            ASND_ChangeVolumeVoice(VoiceSurface, v, v);
        }
    }

    void setPaused(bool paused)
    {
        if(!sReady || !sRace)
            return;
        for(int v = 0; v <= VoiceCrash; ++v)
            ASND_PauseVoice(v, paused ? 1 : 0);
    }

    void stopRace()
    {
        if(!sReady)
            return;
        for(int v = 0; v <= VoiceCrash; ++v)
            ASND_StopVoice(v);
        sRace = false;
        sSurface = -1;
        sOtherCars.clear();
        if(!sRaceSamples.empty())
        {
            // Let the mixer finish with the block it is on before the memory goes.
            VIDEO_WaitVSync();
            VIDEO_WaitVSync();
            for(Samples::iterator i = sRaceSamples.begin(); i != sRaceSamples.end(); ++i)
                free(i->second.data);
            sRaceSamples.clear();
        }
    }
}
