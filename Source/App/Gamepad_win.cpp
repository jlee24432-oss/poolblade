// Windows' two ways of reading a controller: XInput for Xbox pads, the joystick interface for the rest.
#include "App/Gamepad.h"
#include <windows.h>
#include <mmsystem.h>
#include <xinput.h>

#pragma comment(lib, "winmm.lib")

namespace lb
{
namespace
{
using pad::dead;
using pad::set;
constexpr double kSearchMs = 1000;

class XInputSource final : public PadSource
{
public:
    XInputSource()
    {
        for (auto* n : { L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll" })
        {
            module = LoadLibraryExW (n, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (module != nullptr) break;
        }
        if (module != nullptr) get = reinterpret_cast<Get> (reinterpret_cast<void*> (GetProcAddress (module, "XInputGetState")));
    }
    ~XInputSource() override
    {
        if (module != nullptr) FreeLibrary (module);
    }
    PadState read() override
    {
        PadState s;
        if (get == nullptr) return s;
        // asking about empty slots is slow, so they are only asked about now and then
        const double ms = juce::Time::getMillisecondCounterHiRes();
        const bool search = ms >= searchAt;
        if (search) searchAt = ms + kSearchMs;
        XINPUT_STATE all[4] {};
        int moved = -1, first = -1;
        for (DWORD i = 0; i < 4; ++i)
        {
            if (! search && ! present[i]) continue;
            present[i] = get (i, &all[i]) == ERROR_SUCCESS;
            if (! present[i]) continue;
            if (first < 0) first = (int) i;
            const auto& g = all[i].Gamepad;
            if (g.wButtons != 0 || g.bLeftTrigger > 100 || g.bRightTrigger > 100) moved = (int) i;
        }
        // with several, the one whose buttons are used; never changed while a button is down
        if (chosen >= 0 && ! present[chosen]) chosen = -1;
        if (chosen < 0) chosen = first;
        if (moved >= 0 && all[chosen].Gamepad.wButtons == 0) chosen = moved;
        if (chosen < 0) return s;
        {
            const int i = chosen;
            const auto& p = all[i].Gamepad;
            s.connected = true;
            s.name = "Xbox controller " + juce::String ((int) i + 1);
            const auto b = [&] (PadButton k, WORD mask) { set (s, k, (p.wButtons & mask) != 0); };
            b (PadButton::a, XINPUT_GAMEPAD_A);
            b (PadButton::b, XINPUT_GAMEPAD_B);
            b (PadButton::x, XINPUT_GAMEPAD_X);
            b (PadButton::y, XINPUT_GAMEPAD_Y);
            b (PadButton::leftShoulder, XINPUT_GAMEPAD_LEFT_SHOULDER);
            b (PadButton::rightShoulder, XINPUT_GAMEPAD_RIGHT_SHOULDER);
            b (PadButton::back, XINPUT_GAMEPAD_BACK);
            b (PadButton::start, XINPUT_GAMEPAD_START);
            b (PadButton::leftStick, XINPUT_GAMEPAD_LEFT_THUMB);
            b (PadButton::rightStick, XINPUT_GAMEPAD_RIGHT_THUMB);
            b (PadButton::up, XINPUT_GAMEPAD_DPAD_UP);
            b (PadButton::down, XINPUT_GAMEPAD_DPAD_DOWN);
            b (PadButton::left, XINPUT_GAMEPAD_DPAD_LEFT);
            b (PadButton::right, XINPUT_GAMEPAD_DPAD_RIGHT);
            // a trigger resting near the edge must not chatter
            pulled[0] = p.bLeftTrigger > (pulled[0] ? 60 : 100);
            pulled[1] = p.bRightTrigger > (pulled[1] ? 60 : 100);
            set (s, PadButton::leftTrigger, pulled[0]);
            set (s, PadButton::rightTrigger, pulled[1]);
            s.lx = (float) p.sThumbLX / 32768.0f;
            s.ly = (float) p.sThumbLY / 32768.0f;
            s.rx = (float) p.sThumbRX / 32768.0f;
            s.ry = (float) p.sThumbRY / 32768.0f;
            dead (s.lx, s.ly);
            dead (s.rx, s.ry);
        }
        return s;
    }

private:
    using Get = DWORD (WINAPI*) (DWORD, XINPUT_STATE*);
    HMODULE module = nullptr;
    Get get = nullptr;
    bool present[4] {}, pulled[2] {};
    int chosen = -1;
    double searchAt = 0;
};

class WinJoystick final : public PadSource
{
public:
    PadState read() override
    {
        PadState s;
        if (const double ms = juce::Time::getMillisecondCounterHiRes(); ms >= searchAt)
        {
            searchAt = ms + kSearchMs;
            search();
        }
        if (found < 0) return s;
        JOYINFOEX j {};
        j.dwSize = sizeof (j);
        j.dwFlags = JOY_RETURNALL;
        if (joyGetPosEx ((UINT) found, &j) != JOYERR_NOERROR)
        {
            found = -1;
            return s;
        }
        s.connected = true;
        s.name = name;
        auto& raw = rawPad();
        const std::lock_guard<std::mutex> l (raw.lock);
        if (raw.listener)
        {
            for (int i = 0; i < 32; ++i)
                if ((j.dwButtons >> i & 1u) != 0 && (before >> i & 1u) == 0)
                {
                    auto f = std::move (raw.listener);
                    raw.listener = nullptr;
                    juce::MessageManager::callAsync ([f, i] { f (i); });
                    break;
                }
            before = j.dwButtons;
            return s;
        }
        before = j.dwButtons;
        for (int k = 0; k < kPadButtons; ++k)
            if (const int b = raw.map[(size_t) k]; b >= 0) set (s, (PadButton) k, (j.dwButtons >> b & 1u) != 0);
        if (j.dwPOV != JOY_POVCENTERED && j.dwPOV <= 35900)
        {
            const int d = (int) j.dwPOV / 4500;
            set (s, PadButton::up, d == 7 || d == 0 || d == 1);
            set (s, PadButton::right, d >= 1 && d <= 3);
            set (s, PadButton::down, d >= 3 && d <= 5);
            set (s, PadButton::left, d >= 5 && d <= 7);
        }
        auto axis = [] (DWORD v, UINT lo, UINT hi) { return hi > lo ? 2.0f * ((float) v - (float) lo) / (float) (hi - lo) - 1 : 0.0f; };
        s.lx = axis (j.dwXpos, caps.wXmin, caps.wXmax);
        s.ly = -axis (j.dwYpos, caps.wYmin, caps.wYmax);
        if ((caps.wCaps & JOYCAPS_HASZ) != 0) s.rx = axis (j.dwZpos, caps.wZmin, caps.wZmax);
        if ((caps.wCaps & JOYCAPS_HASR) != 0) s.ry = -axis (j.dwRpos, caps.wRmin, caps.wRmax);
        dead (s.lx, s.ly);
        dead (s.rx, s.ry);
        return s;
    }

private:
    void search()
    {
        for (UINT i = 0; i < joyGetNumDevs() && i < 16; ++i)
        {
            JOYINFOEX j {};
            j.dwSize = sizeof (j);
            j.dwFlags = JOY_RETURNBUTTONS;
            if (joyGetPosEx (i, &j) != JOYERR_NOERROR) continue;
            JOYCAPSW c {};
            if (joyGetDevCapsW (i, &c, sizeof (c)) != JOYERR_NOERROR) continue;
            if (found == (int) i) return;
            found = (int) i;
            caps = c;
            name = juce::String (c.szPname);
            if (c.wMid == 0x054c) name = "PlayStation controller";
            if (c.wMid == 0x057e) name = "Switch controller";
            if (! rawPad().taught)
            {
                const std::lock_guard<std::mutex> l (rawPad().lock);
                rawPad().map = defaultPadMap (c.wMid);
            }
            return;
        }
        found = -1;
    }
    int found = -1;
    double searchAt = 0;
    DWORD before = 0;
    JOYCAPSW caps {};
    juce::String name;
};
}

std::unique_ptr<PadSource> makeXInputSource()
{
    return std::make_unique<XInputSource>();
}
std::unique_ptr<PadSource> makeJoystickSource()
{
    return std::make_unique<WinJoystick>();
}
}
