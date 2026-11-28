// The parts of the crash log that ask the system nothing: reading old reports, and crashing on purpose for the test.
// Catching a crash and writing it down is the system's own business: CrashLog_win.cpp.
#include "App/CrashLog.h"
#include <algorithm>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <thread>

namespace lb::crash
{
namespace
{
// ---------------------------------------------------------------- on purpose, for the test
volatile int* volatile nowhere = nullptr;
void badPointer()
{
    *nowhere = 42;
}
int deeper (int depth)
{
    volatile char room[4096];
    room[0] = (char) depth;
    if (depth == -1) return 0;
    return deeper (depth + 1) + room[0];
}
}

juce::String summaryOf (const juce::File& text)
{
    juce::String what, where, cause;
    juce::StringArray lines;
    lines.addLines (text.loadFileAsString().substring (0, 48000));
    for (auto& l : lines)
    {
        if (l.startsWith ("What: ")) what = l.substring (6).trim();
        if (l.startsWith ("Where: ") && where.isEmpty()) where = l.substring (7).upToFirstOccurrenceOf (" + ", false, false).trim();
        if (l.startsWith ("Caused in: ")) cause = l.substring (11).upToFirstOccurrenceOf ("  ", false, false).trim();
    }
    if (what.isEmpty()) return "a crash";
    if (cause.isNotEmpty()) where = cause;      // Windows' own code only passed it on
    return where.isEmpty() ? what : what + ", in " + where;
}

std::vector<Report> reports (const juce::File& f)
{
    std::vector<Report> out;
    for (auto& t : f.findChildFiles (juce::File::findFiles, false, "Crash *.txt"))
    {
        Report r;
        r.text = t;
        r.dump = t.withFileExtension ("dmp");
        r.at = t.getLastModificationTime();
        r.what = summaryOf (t);
        out.push_back (r);
    }
    std::sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.at > b.at; });
    return out;
}

void crashOnPurpose (int how)
{
    note ("Crashing on purpose, for a test (" + juce::String (how) + ")");
    switch (how)
    {
        case 2:
        {
            std::thread t ([] { badPointer(); });
            t.join();
            break;
        }
        case 3: throw std::runtime_error ("a test exception that nothing catches");
        case 4: std::terminate();
        case 5: deeper (0); break;
        default: badPointer(); break;
    }
    std::abort();
}
}
