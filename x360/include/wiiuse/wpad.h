// Only what WiiInput.h needs to be read: x360/pad_x360.cpp takes the place of WiiInput.cpp.
#pragma once
#include <gccore.h>
typedef struct { int err; } WPADData;
static inline u32 WPAD_ButtonsHeld(int c) { (void)c; return 0; }
static inline u32 WPAD_ButtonsDown(int c) { (void)c; return 0; }
#define WPAD_BUTTON_MINUS 0x0010
