// What the parts of the PC version need of each other.
#pragma once
#include <string>

struct SDL_Window;
union SDL_Event;

// The window and its settings (system_pc.cpp).
SDL_Window* pcOpenWindow(bool& inStep);// for Vulkan; inStep: the screen shows 60 pictures a second, as the game draws them
void pcEvents();// once a frame, before the keys and pads are read
bool pcWantsPicture();// F12 was pressed
void pcSavePicture(const void* rgba, int width, int height);// writes it to a file

// Keys and pads (pad_pc.cpp).
void pcInputEvent(const SDL_Event& event);

// The mouse, for the menus. x and y go from 0 to 1 over the window; the rest is what happened since the last frame.
struct PcMouse { float x, y; bool shown, moved, click, back, held; int wheel; };// shown: it was used after the last key or button
const PcMouse& pcMouse();
void pcPointer(bool drawn);// whether the game draws its own, so that the system's is not wanted

bool pcLookNote();// once for each picture, for a while after F10

// While something is typed, letters are letters and Enter is done.
void pcTyping(bool on);
std::string pcTyped();// since the last call; '\b' for Backspace
