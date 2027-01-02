// What the player wants, from the keyboard or any pad that SDL knows. Takes the place of WiiInput.cpp.
//
// Keys: arrows or WASD drive, Q and E change gear, Enter picks, Esc goes back and pauses.
// Pads, as on the Xbox 360: left stick or D-pad steers, right trigger or A accelerates, left trigger or X brakes and
// reverses, Start pauses, RB and LB change gear; in menus A picks and B goes back.
#include "../wii_stubs/WiiInput.h"
#include "pc.h"

#include <math.h>
#include <SDL.h>

namespace
{
    enum { Up = 1, Down = 2, Left = 4, Right = 8, Accept = 16, Back = 32, Pause = 64, GearUp = 128, GearDown = 256, Gas = 512, Brake = 1024 };
    WiiInput::Controls sControls;
    u32 sPressed = 0;// since the last picture, however short
    bool sTyping = false;
    std::string sTyped;
    SDL_GameController* sPads[4];
    PcMouse sMouse = {}, sMouseNext = {};

    struct Key { SDL_Scancode code; u32 does; bool letter; };
    // By place on the keyboard, so WASD is a square on every one.
    const Key kKeys[] = {
        {SDL_SCANCODE_UP, Up | Gas, false}, {SDL_SCANCODE_DOWN, Down | Brake, false}, {SDL_SCANCODE_LEFT, Left, false}, {SDL_SCANCODE_RIGHT, Right, false},
        {SDL_SCANCODE_W, Up | Gas, true}, {SDL_SCANCODE_S, Down | Brake, true}, {SDL_SCANCODE_A, Left, true}, {SDL_SCANCODE_D, Right, true},
        {SDL_SCANCODE_SPACE, Brake, true}, {SDL_SCANCODE_E, GearUp, true}, {SDL_SCANCODE_Q, GearDown, true},
        {SDL_SCANCODE_RETURN, Accept, false}, {SDL_SCANCODE_KP_ENTER, Accept, false}, {SDL_SCANCODE_ESCAPE, Back | Pause, false},
        {SDL_SCANCODE_PAUSE, Pause, false}};

    struct Button { SDL_GameControllerButton button; u32 does; };
    const Button kButtons[] = {
        {SDL_CONTROLLER_BUTTON_DPAD_UP, Up}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, Down}, {SDL_CONTROLLER_BUTTON_DPAD_LEFT, Left}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, Right},
        {SDL_CONTROLLER_BUTTON_A, Accept | Gas}, {SDL_CONTROLLER_BUTTON_B, Back}, {SDL_CONTROLLER_BUTTON_X, Brake}, {SDL_CONTROLLER_BUTTON_START, Pause},
        {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, GearUp}, {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, GearDown}};

    u32 keyDoes(SDL_Scancode code)
    {
        for(const Key& key : kKeys)
            if(key.code == code)
            {
                if(!sTyping)
                    return key.does;
                return key.letter ? 0 : key.does == Accept ? Pause : key.does & (Back | Pause) ? Back : key.does;
            }
        return 0;
    }

    bool repeat(int slot, bool held, bool pressed)
    {
        static int frames[4];
        frames[slot] = held || pressed ? frames[slot] + 1 : 0;
        return pressed || frames[slot] == 1 || (frames[slot] > 24 && frames[slot] % 6 == 0);
    }

    // Nothing near the middle, then from 0 up to all of it at the edge.
    float axis(int v)
    {
        const float dead = 0.2f, a = fabsf(v / 32767.0f);
        if(a <= dead)
            return 0.0f;
        const float reach = a > 0.96f ? 1.0f : (a - dead) / (0.96f - dead);
        return v < 0 ? -reach : reach;
    }
}

const PcMouse& pcMouse() { return sMouse; }

void pcInputEvent(const SDL_Event& event)
{
    switch(event.type)
    {
    case SDL_MOUSEMOTION:
    case SDL_MOUSEBUTTONDOWN:
    {
        int w = 0, h = 0;
        if(SDL_Window* const window = SDL_GetWindowFromID(event.type == SDL_MOUSEMOTION ? event.motion.windowID : event.button.windowID))
            SDL_GetWindowSize(window, &w, &h);
        if(w < 1 || h < 1)
            break;
        sMouseNext.x = (event.type == SDL_MOUSEMOTION ? event.motion.x : event.button.x) / static_cast<float>(w);
        sMouseNext.y = (event.type == SDL_MOUSEMOTION ? event.motion.y : event.button.y) / static_cast<float>(h);
        sMouseNext.shown = sMouseNext.moved = true;
        if(event.type == SDL_MOUSEBUTTONDOWN)
        {
            sMouseNext.click |= event.button.button == SDL_BUTTON_LEFT;
            sMouseNext.held |= event.button.button == SDL_BUTTON_LEFT;
            sMouseNext.back |= event.button.button == SDL_BUTTON_RIGHT;
        }
        break;
    }
    case SDL_MOUSEBUTTONUP:
        if(event.button.button == SDL_BUTTON_LEFT)
            sMouseNext.held = false;
        break;
    case SDL_MOUSEWHEEL:
        sMouseNext.wheel += event.wheel.y;
        break;
    case SDL_KEYDOWN:
        if(keyDoes(event.key.keysym.scancode))
            sMouseNext.shown = false;
        if(sTyping && event.key.keysym.sym == SDLK_BACKSPACE)
            sTyped += '\b';
        if(!event.key.repeat)
            sPressed |= keyDoes(event.key.keysym.scancode);
        break;
    case SDL_TEXTINPUT:
        if(sTyping)
            sTyped += event.text.text;
        break;
    case SDL_CONTROLLERBUTTONDOWN:
        sMouseNext.shown = false;
        for(const Button& b : kButtons)
            if(b.button == event.cbutton.button)
                sPressed |= b.does;
        break;
    case SDL_CONTROLLERDEVICEADDED:
        for(SDL_GameController*& pad : sPads)
            if(!pad)
            {
                pad = SDL_GameControllerOpen(event.cdevice.which);
                if(pad)
                    SYS_Report("pad: %s", SDL_GameControllerName(pad));
                break;
            }
        break;
    case SDL_CONTROLLERDEVICEREMOVED:
        for(SDL_GameController*& pad : sPads)
            if(pad && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == event.cdevice.which)
            {
                SDL_GameControllerClose(pad);
                pad = NULL;
            }
        break;
    }
}

void pcTyping(bool on)
{
    if(on == sTyping)
        return;
    sTyping = on;
    sTyped.clear();
    if(on)
        SDL_StartTextInput();
    else
        SDL_StopTextInput();
}

std::string pcTyped()
{
    const std::string typed = sTyped;
    sTyped.clear();
    return typed;
}

namespace WiiInput
{
    void Init() {}
    const Controls& getControls() { return sControls; }

    void Update()
    {
        static bool started = false;
        if(!started)
        {
            started = true;
            SDL_StopTextInput();
        }
        pcEvents();
        sMouse = sMouseNext;
        sMouseNext.moved = sMouseNext.click = sMouseNext.back = false;
        sMouseNext.wheel = 0;
        u32 held = 0;
        int count = 0;
        const Uint8* const keys = SDL_GetKeyboardState(&count);
        for(const Key& key : kKeys)
            if(key.code < count && keys[key.code])
                held |= keyDoes(key.code);
        float x = 0.0f, y = 0.0f;
        for(SDL_GameController* const pad : sPads)
        {
            if(!pad)
                continue;
            for(const Button& b : kButtons)
                if(SDL_GameControllerGetButton(pad, b.button))
                    held |= b.does;
            if(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 5000) held |= Gas;
            if(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 5000) held |= Brake;
            if(x == 0.0f) x = axis(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX));
            if(y == 0.0f) y = -axis(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY));
        }
        const u32 down = sPressed;
        sPressed = 0;

        static float ramp = 0.0f;
        const float target = (held & Right ? 1.0f : 0.0f) - (held & Left ? 1.0f : 0.0f);
        const float step = target == 0.0f || target * ramp < 0.0f ? 0.2f : 0.09f;
        ramp = ramp < target ? fminf(ramp + step, target) : fmaxf(ramp - step, target);
        // Finer near the middle: at speed a little steering is a lot.
        sControls.steer = x != 0.0f ? x * (0.5f + 0.5f * fabsf(x)) : ramp;
        sControls.accelerate = (held & Gas) != 0;
        sControls.brake = (held & Brake) != 0;
        sControls.gearUp = (down & GearUp) != 0;
        sControls.gearDown = (down & GearDown) != 0;
        sControls.pause = (down & Pause) != 0;

        const bool upright = fabsf(y) > 0.5f;
        sControls.left = repeat(0, (held & Left) || (!upright && x < -0.5f), (down & Left) != 0);
        sControls.right = repeat(1, (held & Right) || (!upright && x > 0.5f), (down & Right) != 0);
        sControls.up = repeat(2, (held & Up) || y > 0.5f, (down & Up) != 0);
        sControls.down = repeat(3, (held & Down) || y < -0.5f, (down & Down) != 0);
        sControls.accept = (down & Accept) != 0;
        sControls.back = (down & Back) != 0;
    }
}
