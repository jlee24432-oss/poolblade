// Controllers with no system behind them: none is ever plugged in.
#include "App/Gamepad.h"

namespace lb
{
namespace
{
struct NoPad final : PadSource
{
    PadState read() override { return {}; }
};
}

std::unique_ptr<PadSource> makeXInputSource() { return std::make_unique<NoPad>(); }
std::unique_ptr<PadSource> makeJoystickSource() { return std::make_unique<NoPad>(); }
}
