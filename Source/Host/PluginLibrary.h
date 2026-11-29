// Every plug-in on the machine: found, checked in child processes, watched for changes, ready to open.
#pragma once
#include "Core/Os.h"
#include "Host/PluginDevice.h"
#include <functional>
#include <map>
#include <set>

namespace lb
{
// Where a plug-in runs.
enum class Sandbox
{
    usual,      // as Settings says for all plug-ins
    own,        // a process of its own: a crash reaches nothing else
    shared,     // the one shared process: less memory; a crash there takes the plug-ins in it, never Loopblade
    inside      // in Loopblade itself: the least delay, but a crash takes the program down
};

struct PluginEntry
{
    juce::PluginDescription desc;
    bool favourite = false, quarantined = false;
    bool permanent = false;      // came with Loopblade, in its Homebrew folder
    Sandbox sandbox = Sandbox::usual;
    bool hidden = false;         // a newer or built-in copy of the same plug-in is listed instead
    bool hiddenByUser = false;   // put out of sight in the Arsenal; still opens in songs that use it
    juce::StringArray tags;      // the user's own, as many as they like
    int uses = 0;
    juce::int64 lastUsed = 0, firstSeen = 0;
    PluginRef ref() const;
};

class PluginLibrary : private juce::Thread, private juce::AsyncUpdater
{
public:
    // scanner: the program to run with "--scan file output" for each plug-in
    PluginLibrary (juce::File dataFolder, juce::File scanner);
    ~PluginLibrary() override;

    struct Listener
    {
        virtual ~Listener() = default;
        virtual void pluginsChanged() = 0;
        virtual void pluginsArrived (const juce::StringArray& /*names*/) {}
    };
    void addListener (Listener* l) { listeners.add (l); }
    void removeListener (Listener* l) { listeners.remove (l); }

    void start (const juce::StringArray& folders);      // load what is known, scan what changed, then watch
    void setFolders (const juce::StringArray&);
    static juce::StringArray defaultFolders();
    void rescan (bool everything);

    const std::vector<PluginEntry>& entries() const { return list; }
    struct Failure
    {
        juce::String file, reason;
    };
    const std::vector<Failure>& failures() const { return failed; }
    bool isScanning() const { return scanning; }
    juce::File toolsFolder() const { return os::shippedWith (scanner).getChildFile ("Homebrew"); }
    float progress() const { return scanProgress; }
    juce::String scanningName() const;

    const PluginEntry* find (const PluginRef&) const;
    void setFavourite (const PluginRef&, bool);
    void setQuarantined (const PluginRef&, bool);
    void setSandbox (const PluginRef&, Sandbox);      // from the next time it opens
    void setHiddenByUser (const PluginRef&, bool);
    void setTags (const PluginRef&, const juce::StringArray&);
    juce::StringArray allTags() const;      // every tag in use, sorted

    // Which plug-ins get a process of their own.
    enum class Apart
    {
        none,
        outside,      // all but those that came with the program
        all
    };
    Apart apart = Apart::none;
    // where it will run: its own choice, else the setting for all
    Sandbox placeOf (const PluginEntry& e) const
    {
        if (e.sandbox != Sandbox::usual) return e.sandbox;
        return apart == Apart::all || (apart == Apart::outside && ! e.permanent) ? Sandbox::own : Sandbox::inside;
    }
    bool runsApart (const PluginEntry& e) const { return placeOf (e) != Sandbox::inside; }
    juce::StringArray presetFolders (const PluginRef&) const;      // the last is where new ones go

    // Opens a plug-in, restoring state when given. Null with a reason when it cannot.
    std::shared_ptr<PluginDevice> open (const PluginRef&, const Blob& state, juce::String& error);
    juce::String crashedLastTime() const { return crashedName; }
    std::vector<juce::File> presetsFor (const PluginRef&) const;

    // For child processes: returns true and the exit code when the command line asked for a scan.
    static bool runScanIfAsked (const juce::StringArray& args, int& exitCode);
    static bool validXml (const juce::File&);

private:
    void run() override;
    void handleAsyncUpdate() override;
    void load();
    void save();
    void sortOutCopies();
    struct ScanResult
    {
        juce::String file, reason;
        juce::int64 modified = 0;
        std::vector<juce::PluginDescription> found;
    };
    ScanResult scanFile (const juce::File&);
    void scanWith (const char* how, ScanResult&);
    static juce::Array<juce::File> listPlugins (const juce::StringArray& folders);
    static juce::int64 stamp (const juce::File&);

    juce::File folder, scanner, marker;
    juce::AudioPluginFormatManager formats;
    std::vector<PluginEntry> list;
    std::set<juce::String> lone;      // plug-ins that cannot stand a second copy of themselves
    std::vector<Failure> failed;
    std::map<juce::String, juce::int64> seen;      // file -> stamp when last scanned
    juce::String crashedName;
    juce::ListenerList<Listener> listeners;

    mutable juce::CriticalSection lock;
    juce::StringArray folders;
    std::map<juce::String, juce::int64> known;      // the thread's copy of seen
    std::vector<ScanResult> results;
    juce::StringArray goneFiles;
    juce::String current;
    std::atomic<bool> scanning { false }, rescanAll { false };
    std::atomic<float> scanProgress { 0 };
    bool loaded = false, firstScan = false;
    bool unsaved = false, toldAll = true;      // results taken in but not yet written or told (during a long scan)
    juce::uint32 lastTold = 0;
    juce::StringArray arrivedSoFar;
};
}
