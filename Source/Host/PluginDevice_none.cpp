// Calls into a plug-in with no system behind them: a C++ exception is caught, a fault (a bad pointer) is not and takes
// the program with it.
#include "Host/PluginDevice.h"

namespace lb
{
bool canContainFaults() noexcept { return false; }

bool guardedCall (void (*fn) (void*), void* context) noexcept
{
    try
    {
        fn (context);
        return true;
    }
    catch (...)
    {
        return false;
    }
}
}
