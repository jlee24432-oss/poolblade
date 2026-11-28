// What counts as a game controller. Finding and pairing one is the system's own business: Bluetooth_win.cpp.
#include "App/Bluetooth.h"

namespace lb
{
bool BluetoothPairing::isController (const juce::String& name, juce::uint32 cod, int appearance)
{
    // Bluetooth's own categories: major class 5 is "peripheral", minor 1 and 2 are joystick and gamepad
    const auto major = cod >> 8 & 0x1fu, minor = cod >> 2 & 0x0fu;
    if (major == 5 && (minor == 1 || minor == 2)) return true;
    if (appearance == 0x03c3 || appearance == 0x03c4) return true;      // HID joystick, HID gamepad
    if (cod != 0 && major != 5) return false;                           // it says it is something else
    if (appearance != 0 && (appearance >> 6) != 0x0f) return false;
    static const char* names[] = {
        "xbox wireless controller", "xbox elite", "xbox adaptive", "wireless controller", "dualsense", "dualshock", "pro controller", "joy-con", "8bitdo", "gamepad",
        "game controller",          "stadia",     "gamesir",       "steam controller"
    };
    const auto n = name.toLowerCase();
    for (auto* k : names)
        if (n.contains (k)) return true;
    return false;
}
}
