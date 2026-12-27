// The Wii's sound calls (include/asndlib.h), mixed here for the Xbox 360's audio at 48 kHz.
//
// The game's thread changes the voices; a thread of its own on another core mixes them. One lock guards both, and is
// held for one frame of 256 samples at most.
#include <asndlib.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include <xsdk/audio.h>
#include <xsdk/log.h>
#include <xsdk/thread.h>

namespace
{
    const int kVoices = 16;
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
    pthread_mutex_t sLock = PTHREAD_MUTEX_INITIALIZER;
    pthread_t sThread;
    volatile bool sRunning = false;

    struct Hold
    {
        Hold() { pthread_mutex_lock(&sLock); }
        ~Hold() { pthread_mutex_unlock(&sLock); }
    };

    bool valid(int voice) { return voice >= 0 && voice < kVoices; }

    void mix(Voice& v, float* l, float* r)
    {
        if(!v.playing || v.paused)
            return;
        const float dl = (v.left - v.nowLeft) / XSDK_AUDIO_FRAME_SAMPLES, dr = (v.right - v.nowRight) / XSDK_AUDIO_FRAME_SAMPLES;
        for(int i = 0; i < XSDK_AUDIO_FRAME_SAMPLES; ++i)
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

    void* playAll(void*)
    {
        static float l[XSDK_AUDIO_FRAME_SAMPLES], r[XSDK_AUDIO_FRAME_SAMPLES];
        while(sRunning)
        {
            float* frame;
            const NTSTATUS status = xsdk_audio_next_frame(100, &frame);
            if(status == STATUS_IO_TIMEOUT)
                continue;
            if(!NT_SUCCESS(status))
                break;
            memset(l, 0, sizeof(l));
            memset(r, 0, sizeof(r));
            {
                Hold hold;
                for(int i = 0; i < kVoices; ++i)
                    mix(sVoices[i], l, r);
            }
            memset(frame, 0, XSDK_AUDIO_FRAME_FLOATS * sizeof(float));
            for(int i = 0; i < XSDK_AUDIO_FRAME_SAMPLES; ++i)
            {
                frame[XSDK_AUDIO_FRONT_LEFT * XSDK_AUDIO_FRAME_SAMPLES + i] = soft(l[i]);
                frame[XSDK_AUDIO_FRONT_RIGHT * XSDK_AUDIO_FRAME_SAMPLES + i] = soft(r[i]);
            }
            xsdk_audio_queue_frame();
        }
        return NULL;
    }

    void stopAll()
    {
        if(!sRunning)
            return;
        sRunning = false;
        xsdk_audio_close();
        pthread_join(sThread, NULL);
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
        v.step = static_cast<double>(hz) / XSDK_AUDIO_RATE_HZ;
        v.left = v.nowLeft = left / 255.0f;
        v.right = v.nowRight = right / 255.0f;
        v.looping = looping;
        v.playing = true;
    }
}

void ASND_Init(void)
{
    if(sRunning)
        return;
    const NTSTATUS status = xsdk_audio_open(0);
    if(!NT_SUCCESS(status))
    {
        xsdk_log_write("sound: could not open it, 0x%08X", static_cast<unsigned int>(status));
        return;
    }
    sRunning = true;
    if(pthread_create(&sThread, NULL, playAll, NULL))
    {
        sRunning = false;
        xsdk_audio_close();
        return;
    }
    xsdk_thread_place(xsdk_pthread_handle(sThread), 4);
    atexit(stopAll);
}

void ASND_StopVoice(int voice) { if(valid(voice)) { Hold hold; sVoices[voice].playing = false; } }
void ASND_PauseVoice(int voice, int paused) { if(valid(voice)) { Hold hold; sVoices[voice].paused = paused != 0; } }
int ASND_StatusVoice(int voice) { return valid(voice) && sVoices[voice].playing ? SND_WORKING : SND_UNUSED; }
void ASND_SetVoice(int voice, int, int hz, int, void* data, int bytes, int left, int right, void (*)(int)) { start(voice, hz, data, bytes, left, right, false); }
void ASND_SetInfiniteVoice(int voice, int, int hz, int, void* data, int bytes, int left, int right) { start(voice, hz, data, bytes, left, right, true); }
void ASND_ChangePitchVoice(int voice, int hz) { if(valid(voice)) { Hold hold; sVoices[voice].step = static_cast<double>(hz) / XSDK_AUDIO_RATE_HZ; } }
void ASND_ChangeVolumeVoice(int voice, int left, int right)
{
    if(!valid(voice))
        return;
    Hold hold;
    sVoices[voice].left = left / 255.0f;
    sVoices[voice].right = right / 255.0f;
}
