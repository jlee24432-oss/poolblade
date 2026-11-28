// What Perf asks Windows: when this process was made, and how much memory a process has.
#include "App/Perf.h"
#include <windows.h>
#include <psapi.h>

#pragma comment(lib, "psapi.lib")

namespace lb::perf
{
double sinceProcessStart()
{
    FILETIME made {}, ended {}, kernel {}, user {}, now {};
    if (! GetProcessTimes (GetCurrentProcess(), &made, &ended, &kernel, &user)) return 0;
    GetSystemTimePreciseAsFileTime (&now);
    const auto ticks = [] (const FILETIME& f) { return ((juce::int64) f.dwHighDateTime << 32) | f.dwLowDateTime; };
    return (double) (ticks (now) - ticks (made)) / 1.0e7;
}

juce::int64 memoryOf (juce::uint32 processId)
{
    const HANDLE p = processId == 0 ? GetCurrentProcess() : OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (p == nullptr) return 0;
    PROCESS_MEMORY_COUNTERS_EX m {};
    const bool ok = GetProcessMemoryInfo (p, reinterpret_cast<PROCESS_MEMORY_COUNTERS*> (&m), sizeof (m)) != FALSE;
    if (processId != 0) CloseHandle (p);
    return ok ? (juce::int64) m.PrivateUsage : 0;
}
}
