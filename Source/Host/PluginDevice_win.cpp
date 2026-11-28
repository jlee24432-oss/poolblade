// Calls into a plug-in survive its faults by Windows' structured exceptions.
#include "Host/PluginDevice.h"
#include <malloc.h>
#include <windows.h>

namespace lb
{
namespace
{
int faultFilter (unsigned long code) noexcept
{
    return code == EXCEPTION_BREAKPOINT ? EXCEPTION_CONTINUE_SEARCH : EXCEPTION_EXECUTE_HANDLER;
}
}

bool canContainFaults() noexcept { return true; }

bool guardedCall (void (*fn) (void*), void* context) noexcept
{
    bool overflowed = false;
    __try
    {
        fn (context);
        return true;
    }
    __except (faultFilter (GetExceptionCode()))
    {
        overflowed = GetExceptionCode() == EXCEPTION_STACK_OVERFLOW;
    }
    if (overflowed) _resetstkoflw();
    return false;
}
}
