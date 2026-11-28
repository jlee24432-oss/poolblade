// App/Bluetooth.h with no system behind it: says so, and pairs nothing.
#include "App/Bluetooth.h"

namespace lb
{
struct BluetoothPairing::Impl
{
};

BluetoothPairing::BluetoothPairing() : impl (std::make_shared<Impl>()) {}
BluetoothPairing::~BluetoothPairing() = default;
void BluetoothPairing::start() {}
void BluetoothPairing::cancel() {}
bool BluetoothPairing::isBusy() const { return false; }
BluetoothPairing::Status BluetoothPairing::status() const { return { State::noRadio, "Pairing a controller from here is not on this system yet. Pair it in the computer's own Bluetooth settings." }; }
void BluetoothPairing::openWindowsSettings() {}
}
