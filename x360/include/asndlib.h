// The part of the Wii's libasnd that the game uses, mixed by x360/sound_x360.cpp.
#pragma once
#include <gccore.h>
enum { SND_UNUSED, SND_WORKING };
enum { VOICE_MONO_8BIT };
void ASND_Init(void);
static inline void ASND_Pause(int paused) { (void)paused; }
void ASND_StopVoice(int voice);
void ASND_PauseVoice(int voice, int paused);
int ASND_StatusVoice(int voice);
void ASND_SetVoice(int voice, int format, int hz, int delay, void* data, int bytes, int left, int right, void (*done)(int));
void ASND_SetInfiniteVoice(int voice, int format, int hz, int delay, void* data, int bytes, int left, int right);
void ASND_ChangePitchVoice(int voice, int hz);
void ASND_ChangeVolumeVoice(int voice, int left, int right);
