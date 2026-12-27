#include "WiiInput.h"
#include <cstring>
#include <ogc/pad.h>
#if defined(WII) || defined(__wii__)
#include "../orig_src/WiiDebugLog.h"
#endif

namespace WiiInput
{
    InputManager& InputManager::getInstance()
    {
        static InputManager instance;
        return instance;
    }
    
    InputManager::InputManager()
    {
        memset(mPrevButtons, 0, sizeof(mPrevButtons));
    }
    
    InputManager::~InputManager()
    {
    }
    
    void InputManager::init()
    {
#ifdef WII
        // Skip WPAD init in Dolphin - causes crash without real Wiimotes.
        // Input will be added later.
#endif
    }
    
    void InputManager::update()
    {
#ifdef WII
        WPAD_ScanPads();
#endif
        
        for (int i = 0; i < 4; i++) {
            WPADData* data = WPAD_Data(i);
            static int sPadLog = 0;
            static u32 sLastHeld = 0;
            if(i == 0 && data && (sPadLog < 2 || (sPadLog < 60 && data->btns_h != sLastHeld)))
            {
                sLastHeld = data->btns_h;
                WiiDebugLog("[WII_PAD] err=%d type=%d btns_h=0x%08x btns_d=0x%08x\n",
                    (int)data->err, data->exp.type, data->btns_h, data->btns_d);
                ++sPadLog;
            }
            if (!data || data->err != WPAD_ERR_NONE) {
                mControllers[i].buttons = 0;
                mControllers[i].buttonsDown = 0;
                mControllers[i].buttonsUp = 0;
                mControllers[i].stickX = 0;
                mControllers[i].stickY = 0;
                mControllers[i].stickMag = 0;
                continue;
            }
            mControllers[i].buttons = data->btns_h;
            // Worked out here, because reading the controllers more than once a
            // frame would lose presses.
            mControllers[i].buttonsDown = data->btns_h & ~mPrevButtons[i];
            mControllers[i].buttonsUp = mPrevButtons[i] & ~data->btns_h;
            mPrevButtons[i] = data->btns_h;

            if (data->exp.type == WPAD_EXP_NUNCHUK) {
                const float ncx = data->exp.nunchuk.js.center.x > 0 ? (float)data->exp.nunchuk.js.center.x : 128.0f;
                const float ncy = data->exp.nunchuk.js.center.y > 0 ? (float)data->exp.nunchuk.js.center.y : 128.0f;
                float nx = ((float)data->exp.nunchuk.js.pos.x - ncx) / 95.0f;
                float ny = ((float)data->exp.nunchuk.js.pos.y - ncy) / 95.0f;
                if (nx > 1.0f) nx = 1.0f; if (nx < -1.0f) nx = -1.0f;
                if (ny > 1.0f) ny = 1.0f; if (ny < -1.0f) ny = -1.0f;
                if (nx > -0.08f && nx < 0.08f) nx = 0.0f;
                if (ny > -0.08f && ny < 0.08f) ny = 0.0f;
                mControllers[i].stickX = nx;
                mControllers[i].stickY = ny;
                mControllers[i].stickMag = data->exp.nunchuk.js.mag;
                mControllers[i].stickAngle = data->exp.nunchuk.js.ang;
            } else if (data->exp.type == WPAD_EXP_CLASSIC) {
                // The Classic Controller's left stick only has 64 steps.
                const float ccx = data->exp.classic.ljs.center.x > 0 ? (float)data->exp.classic.ljs.center.x : 32.0f;
                const float ccy = data->exp.classic.ljs.center.y > 0 ? (float)data->exp.classic.ljs.center.y : 32.0f;
                float cx = ((float)data->exp.classic.ljs.pos.x - ccx) / 26.0f;
                float cy = ((float)data->exp.classic.ljs.pos.y - ccy) / 26.0f;
                if (cx > 1.0f) cx = 1.0f; if (cx < -1.0f) cx = -1.0f;
                if (cy > 1.0f) cy = 1.0f; if (cy < -1.0f) cy = -1.0f;
                if (cx > -0.08f && cx < 0.08f) cx = 0.0f;
                if (cy > -0.08f && cy < 0.08f) cy = 0.0f;
                mControllers[i].stickX = cx;
                mControllers[i].stickY = cy;
                mControllers[i].stickMag = data->exp.classic.ljs.mag;
                mControllers[i].stickAngle = data->exp.classic.ljs.ang;
            } else {
                mControllers[i].stickX = 0;
                mControllers[i].stickY = 0;
                mControllers[i].stickMag = 0;
            }
        }
    }
    
    bool InputManager::isButtonPressed(uint32_t controller, uint32_t button)
    {
        if (controller >= 4) return false;
        return (mControllers[controller].buttons & button) != 0;
    }
    
    bool InputManager::isButtonJustPressed(uint32_t controller, uint32_t button)
    {
        if (controller >= 4) return false;
        return (mControllers[controller].buttonsDown & button) != 0;
    }
    
    bool InputManager::isButtonJustReleased(uint32_t controller, uint32_t button)
    {
        if (controller >= 4) return false;
        return (mControllers[controller].buttonsUp & button) != 0;
    }
    
    float InputManager::getStickX(uint32_t controller)
    {
        if (controller >= 4) return 0;
        return mControllers[controller].stickX;
    }
    
    float InputManager::getStickY(uint32_t controller)
    {
        if (controller >= 4) return 0;
        return mControllers[controller].stickY;
    }
    
    float InputManager::getStickAngle(uint32_t controller)
    {
        if (controller >= 4) return 0;
        return mControllers[controller].stickAngle;
    }
    
    float InputManager::getStickMagnitude(uint32_t controller)
    {
        if (controller >= 4) return 0;
        return mControllers[controller].stickMag;
    }
    
    float InputManager::getAccelerometerX(uint32_t controller)
    {
        if (controller >= 4) return 0;
        return mControllers[controller].accelX;
    }
    
    float InputManager::getAccelerometerY(uint32_t controller)
    {
        if (controller >= 4) return 0;
        return mControllers[controller].accelY;
    }
    
    float InputManager::getAccelerometerZ(uint32_t controller)
    {
        if (controller >= 4) return 0;
        return mControllers[controller].accelZ;
    }
    
    bool InputManager::isIRValid(uint32_t controller)
    {
        if (controller >= 4) return false;
        return mControllers[controller].irValid;
    }
    
    float InputManager::getIRX(uint32_t controller)
    {
        if (controller >= 4) return 0;
        return mControllers[controller].irX;
    }
    
    float InputManager::getIRY(uint32_t controller)
    {
        if (controller >= 4) return 0;
        return mControllers[controller].irY;
    }
    
    void InputManager::rumble(uint32_t controller, bool on)
    {
        if (controller >= 4) return;
#ifdef WII
        (void)on;
        return;
#endif
        WPAD_Rumble(controller, on ? 1 : 0);
    }
    
    void Init()
    {
        InputManager::getInstance().init();
    }
    
    static Controls sControls;

    static bool repeat(int slot, bool held)
    {
        static int frames[4];
        frames[slot] = held ? frames[slot] + 1 : 0;
        return frames[slot] == 1 || (frames[slot] > 24 && frames[slot] % 6 == 0);
    }

    static void readControls()
    {
        InputManager& in = InputManager::getInstance();
        const WPADData* data = WPAD_Data(0);
        const bool extra = data && data->err == WPAD_ERR_NONE &&
            (data->exp.type == WPAD_EXP_NUNCHUK || data->exp.type == WPAD_EXP_CLASSIC);
        const bool classic = extra && data->exp.type == WPAD_EXP_CLASSIC;
        // Expansion buttons share bits, so only look at the one plugged in.
        const auto held = [&](uint32_t remote, uint32_t nunchuk, uint32_t classicButton)
        {
            return in.isButtonPressed(0, remote | (classic ? classicButton : extra ? nunchuk : 0u));
        };
        const auto pressed = [&](uint32_t remote, uint32_t nunchuk, uint32_t classicButton)
        {
            return in.isButtonJustPressed(0, remote | (classic ? classicButton : extra ? nunchuk : 0u));
        };

        const u32 found = PAD_ScanPads();
        const bool cube = (found & 1u) != 0;
        const u16 cubeHeld = cube ? PAD_ButtonsHeld(0) : 0, cubeDown = cube ? PAD_ButtonsDown(0) : 0;
        float cubeX = cube ? PAD_StickX(0) / 72.0f : 0.0f, cubeY = cube ? PAD_StickY(0) / 72.0f : 0.0f;
        if(cubeX > -0.12f && cubeX < 0.12f) cubeX = 0.0f;
        if(cubeX > 1.0f) cubeX = 1.0f;
        if(cubeX < -1.0f) cubeX = -1.0f;

        float stick = extra ? in.getStickX(0) : 0.0f;
        const float stickY = extra ? in.getStickY(0) : cubeY;
        if(stick == 0.0f)
            stick = cubeX;

        // On its side, the remote's Up points left. With an expansion it is
        // held upright, but Up and Down still steer for anyone used to that.
        const bool padLeft = held(WPAD_BUTTON_UP, 0, WPAD_CLASSIC_BUTTON_LEFT) || (extra && held(WPAD_BUTTON_LEFT, 0, 0)) || (cubeHeld & PAD_BUTTON_LEFT);
        const bool padRight = held(WPAD_BUTTON_DOWN, 0, WPAD_CLASSIC_BUTTON_RIGHT) || (extra && held(WPAD_BUTTON_RIGHT, 0, 0)) || (cubeHeld & PAD_BUTTON_RIGHT);
        static float ramp = 0.0f;
        const float target = (padRight ? 1.0f : 0.0f) - (padLeft ? 1.0f : 0.0f);
        const float step = target == 0.0f || target * ramp < 0.0f ? 0.2f : 0.09f;
        ramp = ramp < target ? (ramp + step > target ? target : ramp + step) : (ramp - step < target ? target : ramp - step);
        sControls.steer = stick != 0.0f ? stick : ramp;

        sControls.accelerate = held(WPAD_BUTTON_2, WPAD_NUNCHUK_BUTTON_Z, WPAD_CLASSIC_BUTTON_A | WPAD_CLASSIC_BUTTON_FULL_R) ||
            (extra && held(WPAD_BUTTON_A, 0, 0)) || (cubeHeld & (PAD_BUTTON_A | PAD_TRIGGER_R));
        sControls.brake = held(WPAD_BUTTON_1, WPAD_NUNCHUK_BUTTON_C, WPAD_CLASSIC_BUTTON_B | WPAD_CLASSIC_BUTTON_FULL_L) ||
            (extra && held(WPAD_BUTTON_B, 0, 0)) || (cubeHeld & (PAD_BUTTON_B | PAD_TRIGGER_L));
        sControls.pause = pressed(WPAD_BUTTON_PLUS | WPAD_BUTTON_HOME, 0, WPAD_CLASSIC_BUTTON_PLUS | WPAD_CLASSIC_BUTTON_HOME) ||
            (cubeDown & PAD_BUTTON_START);

        const bool navLeft = extra ? held(WPAD_BUTTON_LEFT, 0, WPAD_CLASSIC_BUTTON_LEFT) : held(WPAD_BUTTON_UP, 0, 0);
        const bool navRight = extra ? held(WPAD_BUTTON_RIGHT, 0, WPAD_CLASSIC_BUTTON_RIGHT) : held(WPAD_BUTTON_DOWN, 0, 0);
        const bool navUp = extra ? held(WPAD_BUTTON_UP, 0, WPAD_CLASSIC_BUTTON_UP) : held(WPAD_BUTTON_RIGHT, 0, 0);
        const bool navDown = extra ? held(WPAD_BUTTON_DOWN, 0, WPAD_CLASSIC_BUTTON_DOWN) : held(WPAD_BUTTON_LEFT, 0, 0);
        const bool upright = stickY > 0.5f || stickY < -0.5f;
        sControls.left = repeat(0, navLeft || (cubeHeld & PAD_BUTTON_LEFT) || (!upright && stick < -0.5f));
        sControls.right = repeat(1, navRight || (cubeHeld & PAD_BUTTON_RIGHT) || (!upright && stick > 0.5f));
        sControls.up = repeat(2, navUp || (cubeHeld & PAD_BUTTON_UP) || stickY > 0.5f);
        sControls.down = repeat(3, navDown || (cubeHeld & PAD_BUTTON_DOWN) || stickY < -0.5f);
        sControls.accept = pressed(WPAD_BUTTON_2 | WPAD_BUTTON_A, WPAD_NUNCHUK_BUTTON_Z, WPAD_CLASSIC_BUTTON_A) || (cubeDown & PAD_BUTTON_A);
        sControls.back = pressed(WPAD_BUTTON_1 | WPAD_BUTTON_B, WPAD_NUNCHUK_BUTTON_C, WPAD_CLASSIC_BUTTON_B) || (cubeDown & PAD_BUTTON_B);
    }

    const Controls& getControls() { return sControls; }

    void Update()
    {
        InputManager::getInstance().update();
        readControls();
    }
}
