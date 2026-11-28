// Every sample on the computer, found by name, kind, tempo and key. Files are only listed: never moved, copied, changed or opened.
#pragma once
#include <atomic>
#include <functional>
#include <map>
#include <juce_core/juce_core.h>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace lb
{
enum class SampleKind : juce::uint8
{
    other,
    kick,
    snare,
    clap,
    hat,
    cymbal,
    tom,
    percussion,
    drumLoop,
    bass,
    keys,
    lead,
    pad,
    guitar,
    strings,
    vocal,
    effect,
    wavetable,
    count
};
juce::String sampleKindName (SampleKind);

struct Sample
{
    juce::String path, name;
    std::string hay;      // what is searched: lower case, name and folders
    juce::int64 size = 0, time = 0;
    float bpm = 0;
    int key = -1;      // 0 = C
    SampleKind kind = SampleKind::other;
    juce::uint8 source = 0;
    bool minor = false, loop = false, cloud = false;      // cloud: its sound is not on this computer yet
    juce::String keyName() const;
};

// A pack whose sound Ableton has encoded for Live alone. Only the first bytes are read.
bool lockedByAbleton (const juce::File&);
juce::File reachable (const juce::File&);      // the same file, however long its path

// What a search asks for: words, words left out, either-or, bpm:, key:, kind:
struct SampleWords
{
    std::vector<std::vector<std::string>> all;      // each: any of them
    std::vector<std::string> none;
    float bpmFrom = 0, bpmTo = 0;
    int key = -1, kind = -1;
    bool minor = false, minorSaid = false;
};
SampleWords readWords (const juce::String&);
bool keyFromText (const juce::String&, int& key, bool& minor);
bool keysGoTogether (int key, bool minor, int other, bool otherMinor);

// Everything that can be told from where a file is and what it is called.
void describeSample (Sample&, const juce::String& underRoot);

struct SampleFolder
{
    juce::String name;
    juce::File folder;
};

// Where the well-known programs and shops keep samples on this computer, and folders that look like collections of them.
std::vector<SampleFolder> usualSampleFolders();

class SampleIndex
{
public:
    explicit SampleIndex (juce::File cacheFile);
    ~SampleIndex();

    struct Contents
    {
        std::vector<SampleFolder> folders;
        std::vector<Sample> samples;
        int duplicates = 0;
        int locked = 0;      // in a form only the program that made them can read: not listed
    };
    using Ptr = std::shared_ptr<const Contents>;
    Ptr get() const;
    int generation() const { return changes; }

    void load();                                                         // what was found last time; quick
    void rescan (std::function<std::vector<SampleFolder>()> where);      // in the background, asking there too; stops one that is running
    void scanNow (const std::vector<SampleFolder>&);                     // blocks
    bool isScanning() const { return scanning; }
    int found() const { return counted; }
    void stop();

    struct Query
    {
        juce::String words;
        int kind = -1, source = -1;
        int shape = 0;      // 0 any, 1 one-shots, 2 loops
        float nearBpm = 0;
        int key = -1;
        const std::set<juce::String>* only = nullptr;      // favourites
        const std::set<juce::String>* off = nullptr;       // left out
        bool onlyOff = false;                              // only those
        std::set<int> offSources;
        // what goes with a key; keyless: also what has none
        int fitKey = -1;
        bool fitMinor = false, sameKey = false, keyless = false;
        const std::map<juce::String, std::pair<int, bool>>* heard = nullptr;      // keys that names do not say
    };
    static std::vector<int> find (const Contents&, const Query&);

private:
    void publish (std::shared_ptr<Contents>);
    void save (const Contents&) const;
    bool scan (const std::vector<SampleFolder>&, Contents&);
    const juce::File cache;
    mutable std::mutex lock;
    Ptr contents = std::make_shared<Contents>();
    std::thread thread;
    std::atomic<bool> quit { false }, scanning { false };
    std::atomic<int> counted { 0 }, changes { 0 };
};
}
