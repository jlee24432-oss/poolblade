// Core/Os.h with no system behind it: plain C++ and JUCE only, so it builds anywhere. Slower in places and without the
// audio helpers' urgency, but everything works. A system's own file (Os_win.cpp) takes its place where there is one.
#include "Core/Os.h"
#include <cstdlib>
#include <semaphore>

namespace lb::os
{
void endNow (int code) { std::_Exit (code); }

void paceThisThread (Pace) {}

juce::File userData()
{
    const auto home = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
#if JUCE_MAC
    return home.getChildFile ("Application Support");
#else
    return home;
#endif
}

juce::File userPlugins (const juce::String& kind)
{
#if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Audio").getChildFile ("Plug-Ins").getChildFile (kind);
#else
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("." + kind.toLowerCase());
#endif
}

juce::StringArray sharedPlugins (const juce::String& kind)
{
#if JUCE_MAC
    return { "/Library/Audio/Plug-Ins/" + kind };
#else
    return { "/usr/lib/" + kind.toLowerCase() };
#endif
}

juce::StringArray oldVst2Folders() { return {}; }

bool exists (const juce::String& path) { return juce::File::isAbsolutePath (path) && juce::File (path).exists(); }

bool inCloud (const juce::String&) { return false; }

juce::Array<juce::File> removableDrives() { return {}; }

bool list (const juce::String& folder, const juce::StringArray& endings, const std::function<bool (const Entry&)>& each)
{
    if (! juce::File::isAbsolutePath (folder)) return false;
    const juce::File dir (folder);
    if (! dir.isDirectory()) return false;
    for (const auto& found : juce::RangedDirectoryIterator (dir, false, "*", juce::File::findFilesAndDirectories))
    {
        Entry e;
        e.name = found.getFile().getFileName();
        if (e.name.startsWith ("._")) continue;
        e.folder = found.isDirectory();
        if (! e.folder)
        {
            bool wanted = false;
            for (const auto& ending : endings) wanted = wanted || e.name.endsWithIgnoreCase (ending);
            if (! wanted) continue;
        }
        e.elsewhere = e.folder && found.getFile().isSymbolicLink();
        e.size = found.getFileSize();
        e.time = found.getModificationTime().toMilliseconds();
        if (! each (e)) break;
    }
    return true;
}

namespace
{
struct Sleepers
{
    std::counting_semaphore<> waiting { 0 };
};
}

void* makeSemaphore (int) { return new Sleepers; }
void freeSemaphore (void* s) { delete static_cast<Sleepers*> (s); }
void wake (void* s, int howMany)
{
    if (s != nullptr && howMany > 0) static_cast<Sleepers*> (s)->waiting.release (howMany);
}
void sleepOn (void* s)
{
    if (s != nullptr) static_cast<Sleepers*> (s)->waiting.acquire();
}
void* beginAudioWork() { return nullptr; }
void endAudioWork (void*) {}
}
