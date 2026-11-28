// What stands behind CD Blade: the decks, what is on them, the list of songs, the controller, and the recording. Message thread only.
#pragma once
#include "Core/DjLibrary.h"
#include "Engine/AutoMix.h"
#include "Engine/DeckMidi.h"
#include "Engine/DeckWords.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <deque>
#include <mutex>
#include <set>
#include <thread>

namespace lb
{
class Studio;

struct SongFacts
{
    juce::String path;
    double bpm = 0, first = 0, seconds = 0;
    int key = -1, energy = 0;
    bool minor = false, star = false, off = false, known = false;
    bool sure = false;      // its beats come from rekordbox, or were put right by hand
    std::vector<double> parts;
    double cues[kHotCues] { -1, -1, -1, -1, -1, -1, -1, -1 };
    juce::String title, artist;      // as a library has it
    float keySure = 0;               // 0..1, when it was found here
    int key2 = -1;                   // what else it may be
    bool minor2 = false;
    juce::String name() const
    {
        return title.isNotEmpty() ? (artist.isNotEmpty() ? artist + " - " + title : title) : juce::File::createFileWithoutCheckingPath (path).getFileNameWithoutExtension();
    }
    MixFacts mix() const { return { bpm, key, minor, energy }; }
};

struct SetList
{
    juce::String name;
    std::vector<juce::String> paths;
    int beats = 64;      // how long one goes into the next
};

class DeckBooth
{
public:
    explicit DeckBooth (Studio&);
    ~DeckBooth();
    Decks decks;
    DeckMidi midi { decks };

    // ---- songs
    void load (int deck, const juce::File&);
    void eject (int deck);
    int freeDeck() const;
    bool isLoading (int deck) const { return loading[deck].isNotEmpty(); }
    const SongFacts& on (int deck) const { return here[deck]; }
    const std::vector<SongFacts>& songs() const { return list; }
    SongFacts* find (const juce::String& path);
    void setStar (const juce::String& path, bool);
    void setOff (const juce::String& path, bool);
    void rescan();
    bool isScanning() const { return scanning; }
    juce::StringArray folders() const;
    void addFolder (const juce::File&);
    void removeFolder (const juce::String&);
    void analyseAll (bool onlyTempo = false);      // onlyTempo: the ones without a BPM
    void importRekordbox (const juce::File&);      // reads only; in the background
    juce::File rekordboxFile() const;
    void stopAnalysing();
    int toAnalyse() const;
    void analyse (const std::vector<juce::String>&, bool again);
    void setKey (const juce::String& path, int key, bool minor);      // by hand
    void scaleTempo (const juce::String& path, double by);
    int cuePoints (const std::vector<juce::String>&);      // at the parts, where there are none; how many songs got them
    SongFacts factsFor (const juce::String& path, const juce::String& lowerCase) const;
    SongFacts facts (const juce::String& path) const;      // from wherever something is known about it

    // ---- set lists
    std::vector<SetList> sets;
    void setsChanged();      // keeps them
    juce::String freeSetName (const juce::String&) const;
    std::vector<juce::String> bestOrder (std::vector<juce::String>) const;      // the first stays first
    std::vector<MixSong> mixSongs (const std::vector<juce::String>&) const;
    void playSet (const std::vector<juce::String>&, int beats);
    void stopSet();
    bool isPlayingSet() const { return autoMix != nullptr; }
    juce::String setText() const;
    void makeMix (const juce::String& name, const std::vector<juce::String>&, int beats);

    // ---- other libraries: the collection, and drives
    const std::vector<std::shared_ptr<DjLibrary>>& libraries() const { return libs; }
    std::shared_ptr<DjLibrary> collection() const { return box; }
    void lookAtDrives (bool again = false);
    void readLibraries (const juce::Array<juce::File>& roots);
    bool isReading() const { return reading; }
    static juce::Array<juce::File> drives();
    void exportTo (const juce::File& root, std::vector<OutList>);           // adds; never deletes
    void importList (std::shared_ptr<DjLibrary>, int list, bool copy);      // -1: all of it
    OutList outList (const juce::String& name, const std::vector<juce::String>&) const;
    bool isBusy() const { return busy; }
    float busyProgress() const { return busyAt; }
    juce::String busyText;
    void stopBusy() { busyStop = true; }
    juce::File musicFolder;      // where songs from drives are copied to
    bool watchDrives = false;

    void autoCues (int deck);
    void matchKey (int deck);      // shifts it to go with the other one
    int heardVersion = 0;          // another number when one more song was listened to
    int version = 0;               // another number when the list has changed

    // ---- recording
    juce::String record (bool);      // an error, or empty
    bool isRecording() const { return recorder.isOpen(); }
    double recordedSeconds() const;
    juce::File lastMix;
    juce::File mixFolder() const;

    // ---- the controller
    juce::String controllerName() const { return port; }
    juce::String controllerText() const;
    bool isDjPort (const juce::String& name) const;
    void setPort (const juce::String& name);      // which port is taught to; empty: only a DDJ
    juce::String taughtPort() const { return taught; }
    bool midiIn (const juce::String& port, const juce::MidiMessage&);      // MIDI thread
    juce::String useSoundCard();                                           // the controller's own, with its headphones; what happened, in words
    int outputs() const;

    void tick();
    void rateChanged (double rate);      // before anything sounds
    void save();
    std::function<void (int deck)> onLoadPressed;
    std::function<void (int by)> onBrowse;

private:
    struct Done
    {
        int deck = -1;      // -1: only looked at
        SongFacts facts;
        AssetPtr asset;
        bool failed = false;
        double at = 0;
        double rate = 0;
    };
    struct Job
    {
        int deck = -1;
        juce::String path;
        SongFacts facts;
        double rate = 48000, at = 0;
        juce::File root;      // a drive with analysis of its own
        DjSong song;
    };
    void doInBackground (const juce::String& words, std::function<std::function<void()>()> work);
    void readSets();
    void put (const SongFacts&);
    void crates();
    void endCrates();
    void indexLibraries();
    std::vector<std::shared_ptr<DjLibrary>> libs, readLibs;
    std::shared_ptr<DjLibrary> box, newBox;
    std::map<juce::String, std::pair<std::weak_ptr<DjLibrary>, int>> inLibrary;
    std::thread driveReader, carrier;
    std::atomic<bool> reading { false }, readDone { false }, busy { false }, busyStop { false }, carried { false };
    std::atomic<float> busyAt { 0 };
    std::function<void()> afterwards;
    juce::String driveNames;
    std::unique_ptr<AutoMix> autoMix;
    std::vector<juce::String> autoPaths;
    juce::uint32 autoAt = 0;
    bool loadFailed[kDecks] {};
    void run();
    void arrived (Done&);
    void readStore();
    std::thread saver;
    std::atomic<bool> savingNow { false };
    void listen (SongFacts&, const AudioAsset&);
    void keepCues (int deck);
    void findController();
    Studio& studio;
    juce::AudioFormatManager formats;
    std::vector<SongFacts> list;
    std::map<juce::String, size_t> index;      // lower-case path
    std::map<juce::String, SongFacts> store;
    SongFacts here[kDecks];
    juce::String loading[kDecks];
    std::thread worker, scanner;
    std::mutex lock;      // message and worker threads
    std::deque<Job> jobs;
    std::vector<Done> done;
    std::atomic<bool> quit { false }, scanning { false };
    std::vector<juce::String> scanned;
    std::atomic<bool> scanReady { false }, importing { false };
    std::thread importer;
    std::vector<SongFacts> imported;
    juce::File importedFrom;
    bool importTold = false;
    std::atomic<bool> importReady { false };
    void takeImported();
    Recorder recorder;
    Recorder* taping = nullptr;
    juce::String port, taught;
    mutable juce::CriticalSection portLock;
    std::unique_ptr<juce::MidiOutput> out;
    std::atomic<int> browseBy { 0 }, loadAsked { 0 };
    std::atomic<bool> taughtSomething { false };
    int ticks = 0;
    bool tempoWanted = false;
    bool dirty = false;
};
}
