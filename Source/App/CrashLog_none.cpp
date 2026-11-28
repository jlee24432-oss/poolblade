// App/CrashLog.h with no system behind it: the log of what Loopblade was doing is kept, but a crash is not caught, so
// no report is written (the system's own crash report, if it has one, still is).
#include "App/CrashLog.h"

namespace lb::crash
{
namespace
{
juce::File& kept()
{
    static juce::File f;
    return f;
}
juce::CriticalSection& logLock()
{
    static juce::CriticalSection l;
    return l;
}
}

void install (const juce::File& f, const juce::String& version)
{
    kept() = f;
    f.createDirectory();
    note ("Loopblade " + version + " started");
}
bool installed() { return false; }
void keepWatching() {}
juce::File folder() { return kept(); }
juce::File logFile() { return kept().getChildFile ("Loopblade log.txt"); }

void note (const juce::String& what)
{
    const juce::ScopedLock l (logLock());
    if (kept() == juce::File()) return;
    logFile().appendText (juce::Time::getCurrentTime().toString (true, true) + "  " + what + "\n");
}
}
