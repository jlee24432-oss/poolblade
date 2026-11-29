// Core/Os.h on a Mac. Most of it is plain C++ and JUCE, as in Os_none.cpp; what a Mac is asked directly is how urgent a
// thread is, where plug-ins live and which disks can be taken out. The audio helpers have no urgency of their own yet.
#include "Core/Os.h"
#include <cstdlib>
#include <pthread.h>
#include <pthread/qos.h>
#include <semaphore>

namespace lb::os
{
void endNow (int code) { std::_Exit (code); }

// A Mac is told what a thread is for, not given a number: it then keeps that thread's sleeps and wake-ups to time, or
// lets them slide when the work can wait.
void paceThisThread (Pace p)
{
    const auto kind = p == Pace::lowest ? QOS_CLASS_BACKGROUND : p == Pace::belowNormal ? QOS_CLASS_UTILITY : QOS_CLASS_USER_INTERACTIVE;
    pthread_set_qos_class_self_np (kind, 0);
}

juce::File userData()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support");
}

juce::File userPlugins (const juce::String& kind)
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Audio").getChildFile ("Plug-Ins").getChildFile (kind);
}

juce::StringArray sharedPlugins (const juce::String& kind)
{
    return { "/Library/Audio/Plug-Ins/" + kind };
}

// Loopblade.app/Contents/MacOS/Loopblade keeps its things in Loopblade.app/Contents/Resources. A program that is not in
// an application (the tests, a build run from its folder) keeps them beside itself.
juce::File shippedWith (const juce::File& program)
{
    const auto folder = program.getParentDirectory();
    if (folder.getFileName() == "MacOS" && folder.getParentDirectory().getFileName() == "Contents") return folder.getSiblingFile ("Resources");
    return folder;
}

juce::StringArray oldVst2Folders() { return {}; }

bool exists (const juce::String& path) { return juce::File::isAbsolutePath (path) && juce::File (path).exists(); }

bool inCloud (const juce::String&) { return false; }

// every disk shows under /Volumes; the Mac says which of them can be taken out
juce::Array<juce::File> removableDrives()
{
    juce::Array<juce::File> out;
    for (const auto& v : juce::File ("/Volumes").findChildFiles (juce::File::findDirectories, false))
        if (v.isOnRemovableDrive()) out.add (v);
    return out;
}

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
