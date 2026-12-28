
#include "NativeInput.h"

#include <cstring>
#include <deque>

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
    #include <windowsx.h>
#elif !defined(__ANDROID__)
    #include <X11/Xlib.h>
    #include <X11/Xutil.h>
    #include <X11/keysym.h>
    #include <X11/XKBlib.h>
#endif

#if !defined(__ANDROID__)

namespace
{
    const int keysCount = 256;

    struct Event
    {
        enum Type { KeyDown, KeyUp, Move, ButtonDown, ButtonUp, Wheel } type;
        int code;           // key or button
        unsigned int text;
        int x, y;
    };

    std::deque<Event> events;
    bool down[keysCount];
    unsigned int typed[keysCount];
    int buttonsDown = 0;

    void push(Event::Type type, int code, unsigned int text, int x, int y)
    {
        Event e;
        e.type = type;
        e.code = code;
        e.text = text;
        e.x = x;
        e.y = y;
        events.push_back(e);
    }

    // The menus take text when a key is let go, so the letter is kept from the
    // moment it was pressed: a shift released first must not change it.
    void key(int code, bool isDown, unsigned int text)
    {
        if(code <= 0 || code >= keysCount || down[code] == isDown)
            return;
        down[code] = isDown;
        if(isDown)
            typed[code] = text;
        push(isDown ? Event::KeyDown : Event::KeyUp, code, typed[code], 0, 0);
    }

    void button(int id, bool isDown, int x, int y)
    {
        const int bit = 1 << id;
        if(((buttonsDown & bit) != 0) == isDown)
            return;
        buttonsDown ^= bit;
        push(isDown ? Event::ButtonDown : Event::ButtonUp, id, 0, x, y);
    }

    void releaseAll(int x, int y)
    {
        for(int q = 0; q < keysCount; ++q)
            key(q, false, 0);
        for(int q = 0; q < 8; ++q)
            button(q, false, x, y);
    }

    void pump();

    class Keyboard : public OIS::Keyboard
    {
    public:
        Keyboard() : OIS::Keyboard("Powerslide", true, 0, NULL) { memset(mKeys, 0, sizeof(mKeys)); }

        virtual void setBuffered(bool buffered) { mBuffered = buffered; }
        virtual OIS::Interface* queryInterface(OIS::Interface::IType) { return NULL; }
        virtual void _initialize() {}

        virtual bool isKeyDown(OIS::KeyCode key) const { return key < keysCount && mKeys[key] != 0; }
        virtual const std::string& getAsString(OIS::KeyCode key)
        {
            mText.assign(1, key < keysCount ? static_cast<char>(typed[key]) : '\0');
            return mText;
        }
        virtual OIS::KeyCode getAsKeyCode(std::string) { return OIS::KC_UNASSIGNED; }
        virtual void copyKeyStates(char keys[256]) const { memcpy(keys, mKeys, sizeof(mKeys)); }

        virtual void capture();

        void handle(const Event& e)
        {
            const bool isDown = e.type == Event::KeyDown;
            mKeys[e.code] = isDown;

            unsigned int modifier = 0;
            if(e.code == OIS::KC_LSHIFT || e.code == OIS::KC_RSHIFT) modifier = Shift;
            if(e.code == OIS::KC_LCONTROL || e.code == OIS::KC_RCONTROL) modifier = Ctrl;
            if(e.code == OIS::KC_LMENU || e.code == OIS::KC_RMENU) modifier = Alt;
            if(isDown) mModifiers |= modifier; else mModifiers &= ~modifier;

            if(!mListener)
                return;
            const OIS::KeyEvent arg(this, static_cast<OIS::KeyCode>(e.code), e.text);
            if(isDown) mListener->keyPressed(arg); else mListener->keyReleased(arg);
        }

    private:
        char mKeys[keysCount];
        std::string mText;
    };

    class Mouse : public OIS::Mouse
    {
    public:
        Mouse() : OIS::Mouse("Powerslide", true, 0, NULL) {}

        virtual void setBuffered(bool buffered) { mBuffered = buffered; }
        virtual OIS::Interface* queryInterface(OIS::Interface::IType) { return NULL; }
        virtual void _initialize() {}
        virtual void capture() {}

        void handle(const Event& e)
        {
            mState.Z.rel = 0;
            mState.X.rel = 0;
            mState.Y.rel = 0;
            if(e.type == Event::Wheel)
            {
                mState.Z.rel = e.code;
                mState.Z.abs += e.code;
            }
            else
            {
                const int x = clamp(e.x, mState.width), y = clamp(e.y, mState.height);
                mState.X.rel = x - mState.X.abs;
                mState.Y.rel = y - mState.Y.abs;
                mState.X.abs = x;
                mState.Y.abs = y;
            }
            if(e.type == Event::ButtonDown) mState.buttons |= 1 << e.code;
            if(e.type == Event::ButtonUp) mState.buttons &= ~(1 << e.code);

            if(!mListener)
                return;
            const OIS::MouseEvent arg(this, mState);
            const OIS::MouseButtonID id = static_cast<OIS::MouseButtonID>(e.code);
            if(e.type == Event::ButtonDown) mListener->mousePressed(arg, id);
            else if(e.type == Event::ButtonUp) mListener->mouseReleased(arg, id);
            else mListener->mouseMoved(arg);
        }

    private:
        static int clamp(int value, int size) { return value < 0 ? 0 : value >= size ? size - 1 : value; }
    };

    Keyboard* theKeyboard = NULL;
    Mouse* theMouse = NULL;

    void Keyboard::capture()
    {
        pump();
        while(!events.empty() && theKeyboard)
        {
            const Event e = events.front();
            events.pop_front();
            if(e.type == Event::KeyDown || e.type == Event::KeyUp)
            {
                theKeyboard->handle(e);
            }
            else if(theMouse)
            {
                // A press is always preceded by a move to the same place, so that
                // whatever is under the pointer knows it before it is clicked.
                if(e.type == Event::ButtonDown || e.type == Event::ButtonUp)
                {
                    Event move = e;
                    move.type = Event::Move;
                    theMouse->handle(move);
                }
                if(theMouse)
                    theMouse->handle(e);
            }
        }
    }

#ifdef _WIN32

    HWND theWindow = NULL;
    WNDPROC previousProc = NULL;

    int keyOf(LPARAM lParam)
    {
        const int scan = (lParam >> 16) & 0xff;
        const bool isExtended = (lParam & (1 << 24)) != 0;
        if(scan == 0x45)
            return isExtended ? OIS::KC_NUMLOCK : OIS::KC_PAUSE;
        if(isExtended && scan == 0x36)
            return OIS::KC_RSHIFT;
        return scan | (isExtended ? 0x80 : 0);
    }

    unsigned int textOf(WPARAM wParam, LPARAM lParam)
    {
        BYTE state[256];
        WCHAR text[4] = {0, 0, 0, 0};
        if(!GetKeyboardState(state))
            return 0;
        const int count = ToUnicode(static_cast<UINT>(wParam), (lParam >> 16) & 0xff, state, text, 4, 0);
        return count == 1 ? text[0] : 0;
    }

    void toPicture(int& x, int& y)
    {
        RECT rect;
        if(theMouse && GetClientRect(theWindow, &rect) && rect.right > 0 && rect.bottom > 0)
        {
            x = x * theMouse->getMouseState().width / rect.right;
            y = y * theMouse->getMouseState().height / rect.bottom;
        }
    }

    LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
        switch(message)
        {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if(!(lParam & (1 << 30)))
                key(keyOf(lParam), true, textOf(wParam, lParam));
            break;
        case WM_KEYUP:
        case WM_SYSKEYUP:
            key(keyOf(lParam), false, 0);
            break;
        case WM_MOUSEMOVE:
            toPicture(x, y);
            push(Event::Move, 0, 0, x, y);
            break;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
            SetCapture(window);
            toPicture(x, y);
            button(message == WM_LBUTTONDOWN ? OIS::MB_Left : message == WM_RBUTTONDOWN ? OIS::MB_Right : OIS::MB_Middle, true, x, y);
            break;
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
            toPicture(x, y);
            button(message == WM_LBUTTONUP ? OIS::MB_Left : message == WM_RBUTTONUP ? OIS::MB_Right : OIS::MB_Middle, false, x, y);
            if(!buttonsDown)
                ReleaseCapture();
            break;
        case WM_MOUSEWHEEL:
            push(Event::Wheel, GET_WHEEL_DELTA_WPARAM(wParam), 0, 0, 0);
            break;
        case WM_SETCURSOR:
            // The game draws its own.
            if(LOWORD(lParam) == HTCLIENT)
            {
                SetCursor(NULL);
                return TRUE;
            }
            break;
        case WM_KILLFOCUS:
            if(theMouse)
                releaseAll(theMouse->getMouseState().X.abs, theMouse->getMouseState().Y.abs);
            break;
        }
        return CallWindowProc(previousProc, window, message, wParam, lParam);
    }

    void openWindow(size_t window)
    {
        theWindow = reinterpret_cast<HWND>(window);
        previousProc = reinterpret_cast<WNDPROC>(SetWindowLongPtr(theWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(windowProc)));
    }

    void closeWindow()
    {
        if(theWindow && previousProc && IsWindow(theWindow))
            SetWindowLongPtr(theWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(previousProc));
        theWindow = NULL;
        previousProc = NULL;
    }

    // The messages of the window are read by Ogre, before every frame.
    void pump() {}

#else

    Display* theDisplay = NULL;
    Window theWindow = 0;
    Cursor noCursor = 0;

    // X counts the keys of the kernel from 8. The first 88 are the scan codes that
    // OIS uses, the ones with an E0 in front were numbered anew.
    int keyOf(unsigned int keycode)
    {
        const int code = static_cast<int>(keycode) - 8;
        if(code > 0 && code <= 88)
            return code;
        switch(code)
        {
        case 96:  return OIS::KC_NUMPADENTER;
        case 97:  return OIS::KC_RCONTROL;
        case 98:  return OIS::KC_DIVIDE;
        case 99:  return OIS::KC_SYSRQ;
        case 100: return OIS::KC_RMENU;
        case 102: return OIS::KC_HOME;
        case 103: return OIS::KC_UP;
        case 104: return OIS::KC_PGUP;
        case 105: return OIS::KC_LEFT;
        case 106: return OIS::KC_RIGHT;
        case 107: return OIS::KC_END;
        case 108: return OIS::KC_DOWN;
        case 109: return OIS::KC_PGDOWN;
        case 110: return OIS::KC_INSERT;
        case 111: return OIS::KC_DELETE;
        case 119: return OIS::KC_PAUSE;
        case 125: return OIS::KC_LWIN;
        case 126: return OIS::KC_RWIN;
        case 127: return OIS::KC_APPS;
        }
        return 0;
    }

    unsigned int textOf(XKeyEvent& e)
    {
        char text[8] = {0};
        KeySym symbol = 0;
        const int count = XLookupString(&e, text, sizeof(text), &symbol, NULL);
        return count == 1 ? static_cast<unsigned char>(text[0]) : 0;
    }

    int buttonOf(unsigned int id)
    {
        return id == Button1 ? OIS::MB_Left : id == Button2 ? OIS::MB_Middle : id == Button3 ? OIS::MB_Right :
               id == 8 ? OIS::MB_Button3 : id == 9 ? OIS::MB_Button4 : -1;
    }

    void openWindow(size_t window)
    {
        theDisplay = XOpenDisplay(NULL);
        theWindow = window;
        if(!theDisplay)
            return;

        XSelectInput(theDisplay, theWindow, KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask |
                                            PointerMotionMask | EnterWindowMask | FocusChangeMask);
        // A held key otherwise reports being let go many times a second.
        XkbSetDetectableAutoRepeat(theDisplay, True, NULL);

        // The game draws its own cursor.
        const char empty[1] = {0};
        XColor black;
        memset(&black, 0, sizeof(black));
        Pixmap picture = XCreateBitmapFromData(theDisplay, theWindow, empty, 1, 1);
        noCursor = XCreatePixmapCursor(theDisplay, picture, picture, &black, &black, 0, 0);
        XFreePixmap(theDisplay, picture);
        XDefineCursor(theDisplay, theWindow, noCursor);
        XFlush(theDisplay);
    }

    void closeWindow()
    {
        if(theDisplay)
        {
            XFreeCursor(theDisplay, noCursor);
            XCloseDisplay(theDisplay);
        }
        theDisplay = NULL;
    }

    void pump()
    {
        while(theDisplay && XPending(theDisplay))
        {
            XEvent e;
            XNextEvent(theDisplay, &e);
            switch(e.type)
            {
            case KeyPress:
                key(keyOf(e.xkey.keycode), true, textOf(e.xkey));
                break;
            case KeyRelease:
                key(keyOf(e.xkey.keycode), false, 0);
                break;
            case MotionNotify:
                push(Event::Move, 0, 0, e.xmotion.x, e.xmotion.y);
                break;
            case EnterNotify:
                push(Event::Move, 0, 0, e.xcrossing.x, e.xcrossing.y);
                break;
            case ButtonPress:
            case ButtonRelease:
                if(e.xbutton.button == Button4 || e.xbutton.button == Button5)
                {
                    if(e.type == ButtonPress)
                        push(Event::Wheel, e.xbutton.button == Button4 ? 120 : -120, 0, 0, 0);
                }
                else if(buttonOf(e.xbutton.button) >= 0)
                {
                    button(buttonOf(e.xbutton.button), e.type == ButtonPress, e.xbutton.x, e.xbutton.y);
                }
                break;
            case FocusOut:
                if(theMouse && e.xfocus.mode != NotifyGrab)
                    releaseAll(theMouse->getMouseState().X.abs, theMouse->getMouseState().Y.abs);
                break;
            case MappingNotify:
                XRefreshKeyboardMapping(&e.xmapping);
                break;
            }
        }
    }

#endif
}

void NativeInput::open(size_t window, OIS::Keyboard*& keyboard, OIS::Mouse*& mouse)
{
    memset(down, 0, sizeof(down));
    memset(typed, 0, sizeof(typed));
    events.clear();
    buttonsDown = 0;
    theKeyboard = new Keyboard();
    theMouse = new Mouse();
    keyboard = theKeyboard;
    mouse = theMouse;
    openWindow(window);
}

void NativeInput::close()
{
    closeWindow();
    delete theMouse;
    delete theKeyboard;
    theMouse = NULL;
    theKeyboard = NULL;
}

int NativeInput::desktopHeight()
{
#ifdef _WIN32
    return GetSystemMetrics(SM_CYSCREEN);
#else
    int height = 0;
    if(Display* display = XOpenDisplay(NULL))
    {
        height = DisplayHeight(display, DefaultScreen(display));
        XCloseDisplay(display);
    }
    return height;
#endif
}

#endif
