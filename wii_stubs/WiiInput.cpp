#include "WiiInput.h"
#include <cstring>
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
            if(sPadLog < 12 && i == 0 && data)
            {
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
            mControllers[i].buttonsDown = data->btns_d;
            mControllers[i].buttonsUp = mPrevButtons[i] & ~data->btns_h;
            mPrevButtons[i] = data->btns_h;

            if (data->exp.type == WPAD_EXP_NUNCHUK) {
                const float ncx = data->exp.nunchuk.js.center.x > 0 ? (float)data->exp.nunchuk.js.center.x : 128.0f;
                const float ncy = data->exp.nunchuk.js.center.y > 0 ? (float)data->exp.nunchuk.js.center.y : 128.0f;
                float nx = ((float)data->exp.nunchuk.js.pos.x - ncx) / 128.0f;
                float ny = ((float)data->exp.nunchuk.js.pos.y - ncy) / 128.0f;
                if (nx > 1.0f) nx = 1.0f; if (nx < -1.0f) nx = -1.0f;
                if (ny > 1.0f) ny = 1.0f; if (ny < -1.0f) ny = -1.0f;
                if (nx > -0.08f && nx < 0.08f) nx = 0.0f;
                if (ny > -0.08f && ny < 0.08f) ny = 0.0f;
                mControllers[i].stickX = nx;
                mControllers[i].stickY = ny;
                mControllers[i].stickMag = data->exp.nunchuk.js.mag;
                mControllers[i].stickAngle = data->exp.nunchuk.js.ang;
            } else if (data->exp.type == WPAD_EXP_CLASSIC) {
                const float ccx = data->exp.classic.ljs.center.x > 0 ? (float)data->exp.classic.ljs.center.x : 128.0f;
                const float ccy = data->exp.classic.ljs.center.y > 0 ? (float)data->exp.classic.ljs.center.y : 128.0f;
                float cx = ((float)data->exp.classic.ljs.pos.x - ccx) / 128.0f;
                float cy = ((float)data->exp.classic.ljs.pos.y - ccy) / 128.0f;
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
    
    void Update()
    {
        InputManager::getInstance().update();
    }
}
