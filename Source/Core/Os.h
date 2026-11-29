// The small things Loopblade asks of the system directly, kept in one place so that the rest does not know which system
// it is on. Each system has a file of its own: Os_win.cpp, Os_mac.cpp. Os_none.cpp does without a system.
#pragma once
#include <juce_core/juce_core.h>
#include <functional>

namespace lb::os
{
// ---- this process and its threads
[[noreturn]] void endNow (int code);      // at once: nothing that was loaded is unloaded or told
enum class Pace
{
    lowest,
    belowNormal,
    aboveNormal
};
void paceThisThread (Pace);

// ---- files
juce::File userData();      // where this user's programs keep what is theirs alone (on Windows, AppData\Local)
juce::File userPlugins (const juce::String& kind);      // this user's own plug-ins of a kind: "VST3" or "CLAP"
juce::StringArray sharedPlugins (const juce::String& kind);      // where plug-ins of a kind are installed for everybody
juce::StringArray oldVst2Folders();      // where VST2 plug-ins used to be put; none on a system that never had them
// The folder that holds what comes with a program (its own plug-ins, its models): the folder the program is in, or, for a
// program inside a Mac application, that application's Resources, which is where a Mac wants such things kept.
juce::File shippedWith (const juce::File& program);
bool exists (const juce::String& path);
bool inCloud (const juce::String& path);      // not on this computer: reading it would fetch it
juce::Array<juce::File> removableDrives();     // sticks and cards, not hard disks

struct Entry
{
    juce::String name;
    bool folder = false;
    bool elsewhere = false;                // a folder that is really a link to another place
    bool cloud = false;                    // a file whose content is not on this computer
    juce::int64 size = 0, time = 0;        // bytes; last written, in the system's own milliseconds
};
// Every folder in a folder, and every file whose name ends in one of the endings (whatever its capitals), without opening
// any of them. Files a Mac left behind ("._name") are passed over. each returns false to stop. False when the folder
// cannot be read.
bool list (const juce::String& folder, const juce::StringArray& endings, const std::function<bool (const Entry&)>& each);

// ---- helpers of the audio thread (Engine/Workers)
void* makeSemaphore (int most);      // null when it cannot be made
void freeSemaphore (void*);
void wake (void* semaphore, int howMany);      // returns at once; safe on the audio thread
void sleepOn (void* semaphore);
void* beginAudioWork();      // this thread is as urgent as the sound card's own from now on
void endAudioWork (void*);
}
