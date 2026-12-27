// What the player wants, from any Xbox 360 pad. Takes the place of WiiInput.cpp.
//
// Left stick or D-pad steers, right trigger or A accelerates, left trigger or X brakes and reverses, Start pauses. With
// manual gears RB is up and LB down.
// In menus A picks and B goes back.
#include "../wii_stubs/WiiInput.h"

#include <math.h>
#include <string.h>
#include <xsdk/kernel.h>
#include <xsdk/xam.h>

namespace WiiInput
{
    namespace
    {
        Controls sControls;
        u32 sBefore = 0;

        bool repeat(int slot, bool held)
        {
            static int frames[4];
            frames[slot] = held ? frames[slot] + 1 : 0;
            return frames[slot] == 1 || (frames[slot] > 24 && frames[slot] % 6 == 0);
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

    void Init() {}
    const Controls& getControls() { return sControls; }

    void Update()
    {
        u32 held = 0;
        bool gas = false, brake = false;
        float x = 0.0f, y = 0.0f;
        for(int i = 0; i < 4; ++i)
        {
            INPUT_STATE pad;
            memset(&pad, 0, sizeof(pad));
            if(XamInputGetState(i, 0, &pad) != ERROR_SUCCESS)
                continue;
            held |= pad.gamepad.buttons;
            gas |= pad.gamepad.right_trigger > 40;
            brake |= pad.gamepad.left_trigger > 40;
            if(x == 0.0f) x = axis(pad.gamepad.thumb_lx);
            if(y == 0.0f) y = axis(pad.gamepad.thumb_ly);
        }
        const u32 down = held & ~sBefore;
        sBefore = held;

        const bool left = (held & INPUT_GAMEPAD_DPAD_LEFT) != 0, right = (held & INPUT_GAMEPAD_DPAD_RIGHT) != 0;
        static float ramp = 0.0f;
        const float target = (right ? 1.0f : 0.0f) - (left ? 1.0f : 0.0f);
        const float step = target == 0.0f || target * ramp < 0.0f ? 0.2f : 0.09f;
        ramp = ramp < target ? fminf(ramp + step, target) : fmaxf(ramp - step, target);
        // Finer near the middle: at speed a little steering is a lot.
        sControls.steer = x != 0.0f ? x * (0.5f + 0.5f * fabsf(x)) : ramp;
        sControls.accelerate = gas || (held & INPUT_GAMEPAD_A);
        sControls.brake = brake || (held & INPUT_GAMEPAD_X);
        sControls.gearUp = (down & INPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
        sControls.gearDown = (down & INPUT_GAMEPAD_LEFT_SHOULDER) != 0;
        sControls.pause = (down & INPUT_GAMEPAD_START) != 0;

        const bool upright = fabsf(y) > 0.5f;
        sControls.left = repeat(0, left || (!upright && x < -0.5f));
        sControls.right = repeat(1, right || (!upright && x > 0.5f));
        sControls.up = repeat(2, (held & INPUT_GAMEPAD_DPAD_UP) || y > 0.5f);
        sControls.down = repeat(3, (held & INPUT_GAMEPAD_DPAD_DOWN) || y < -0.5f);
        sControls.accept = (down & INPUT_GAMEPAD_A) != 0;
        sControls.back = (down & INPUT_GAMEPAD_B) != 0;
    }
}
