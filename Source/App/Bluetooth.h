// One button that finds a game controller in pairing mode and pairs it, using Windows' own Bluetooth pairing.
#pragma once
#include <juce_core/juce_core.h>
#include <functional>
#include <memory>

namespace lb
{
class BluetoothPairing
{
public:
    enum class State
    {
        idle,
        noRadio,      // no Bluetooth on this computer, or it is off
        searching,
        pairing,
        paired,
        failed,
        nothingFound
    };
    struct Status
    {
        State state = State::idle;
        juce::String text;
    };

    BluetoothPairing();
    ~BluetoothPairing();
    void start();      // searches for a minute, and pairs the first game controller it meets
    void cancel();
    bool isBusy() const;
    Status status() const;

    // Only things that are game controllers are ever paired: by their advertised kind, or failing that a known name.
    static bool isController (const juce::String& name, juce::uint32 classOfDevice, int appearance);
    static void openWindowsSettings();

private:
    struct Impl;
    std::shared_ptr<Impl> impl;
};
}
