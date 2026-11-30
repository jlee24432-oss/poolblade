// App/Bluetooth.h with no system behind it: says so, and pairs nothing.
#include "App/Bluetooth.h"
#include <atomic>

namespace lb
{
struct BluetoothPairing::Impl
{
    std::atomic<bool> asked { false };
};

BluetoothPairing::BluetoothPairing() : impl (std::make_shared<Impl>()) {}
BluetoothPairing::~BluetoothPairing() = default;
void BluetoothPairing::start() { impl->asked = true; }
void BluetoothPairing::cancel() { impl->asked = false; }
bool BluetoothPairing::isBusy() const { return false; }
// It says so only once pairing has been asked for: said from the start, the window showed it as a warning every time
// the program opened.
BluetoothPairing::Status BluetoothPairing::status() const
{
    return { impl->asked ? State::noRadio : State::idle, "Pairing a controller from here is not on this system yet. Pair it in the computer's own Bluetooth settings." };
}
void BluetoothPairing::openWindowsSettings() {}
}
