// The Wii's sound calls (x360/include/asndlib.h), mixed here for SDL at 48 kHz.
//
// The game's thread changes the voices; SDL's mixes them, and holds a lock of the device while it does.
#include <asndlib.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <SDL.h>

namespace
{
    const int kVoices = 16, kRate = 48000, kMost = 512;
    struct Voice
    {
        const s8* data;
        u32 size;
        double at, step;
        float left, right;      // wanted
        float nowLeft, nowRight;// as last mixed: moved to the wanted ones over a frame, so there are no clicks
        bool playing, looping, paused;
    };
    Voice sVoices[kVoices];
    SDL_AudioDeviceID sDevice = 0;

    struct Hold
    {
        Hold() { SDL_LockAudioDevice(sDevice); }
        ~Hold() { SDL_UnlockAudioDevice(sDevice); }
    };

    bool valid(int voice) { return voice >= 0 && voice < kVoices; }

    void mix(Voice& v, float* l, float* r, int count)
    {
        if(!v.playing || v.paused)
            return;
        const float dl = (v.left - v.nowLeft) / count, dr = (v.right - v.nowRight) / count;
        for(int i = 0; i < count; ++i)
        {
            const u32 a = static_cast<u32>(v.at);
            const u32 b = a + 1u < v.size ? a + 1u : v.looping ? 0u : a;
            const float s = (v.data[a] + (v.data[b] - v.data[a]) * static_cast<float>(v.at - a)) * (1.0f / 128.0f);
            v.nowLeft += dl;
            v.nowRight += dr;
            l[i] += s * v.nowLeft;
            r[i] += s * v.nowRight;
            v.at += v.step;
            if(v.at >= v.size)
            {
                if(!v.looping)
                {
                    v.playing = false;
                    return;
                }
                while(v.at >= v.size)
                    v.at -= v.size;
            }
        }
        v.nowLeft = v.left;
        v.nowRight = v.right;
    }

    // Straight up to 0.7, then bends, so many sounds at once do not crackle.
    float soft(float v)
    {
        const float a = v < 0.0f ? -v : v;
        if(a <= 0.7f)
            return v;
        const float out = 0.7f + 0.3f * (1.0f - 1.0f / (1.0f + (a - 0.7f) / 0.3f));
        return v < 0.0f ? -out : out;
    }

    void SDLCALL playAll(void*, Uint8* stream, int bytes)
    {
        float* out = reinterpret_cast<float*>(stream);
        float l[kMost], r[kMost];
        for(int left = bytes / 8; left > 0;)
        {
            const int count = std::min(left, kMost);
            memset(l, 0, sizeof(l));
            memset(r, 0, sizeof(r));
            for(int i = 0; i < kVoices; ++i)
                mix(sVoices[i], l, r, count);
            for(int i = 0; i < count; ++i)
            {
                *out++ = soft(l[i]);
                *out++ = soft(r[i]);
            }
            left -= count;
        }
    }

    void start(int voice, int hz, void* data, int bytes, int left, int right, bool looping)
    {
        if(!valid(voice) || !data || bytes < 2)
            return;
        Hold hold;
        Voice& v = sVoices[voice];
        v = Voice();
        v.data = static_cast<const s8*>(data);
        v.size = bytes;
        v.step = static_cast<double>(hz) / kRate;
        v.left = v.nowLeft = left / 255.0f;
        v.right = v.nowRight = right / 255.0f;
        v.looping = looping;
        v.playing = true;
    }
}

void ASND_Init(void)
{
    if(sDevice)
        return;
    SDL_AudioSpec want = {}, got = {};
    want.freq = kRate;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = playAll;
    sDevice = SDL_OpenAudioDevice(NULL, 0, &want, &got, 0);
    if(!sDevice)
    {
        SYS_Report("sound: %s", SDL_GetError());
        return;
    }
    SYS_Report("sound: %s", SDL_GetCurrentAudioDriver());
    SDL_PauseAudioDevice(sDevice, 0);
}

void ASND_StopVoice(int voice) { if(valid(voice)) { Hold hold; sVoices[voice].playing = false; } }
void ASND_PauseVoice(int voice, int paused) { if(valid(voice)) { Hold hold; sVoices[voice].paused = paused != 0; } }
int ASND_StatusVoice(int voice) { return valid(voice) && sVoices[voice].playing ? SND_WORKING : SND_UNUSED; }
void ASND_SetVoice(int voice, int, int hz, int, void* data, int bytes, int left, int right, void (*)(int)) { start(voice, hz, data, bytes, left, right, false); }
void ASND_SetInfiniteVoice(int voice, int, int hz, int, void* data, int bytes, int left, int right) { start(voice, hz, data, bytes, left, right, true); }
void ASND_ChangePitchVoice(int voice, int hz) { if(valid(voice)) { Hold hold; sVoices[voice].step = static_cast<double>(hz) / kRate; } }
void ASND_ChangeVolumeVoice(int voice, int left, int right)
{
    if(!valid(voice))
        return;
    Hold hold;
    sVoices[voice].left = left / 255.0f;
    sVoices[voice].right = right / 255.0f;
}
