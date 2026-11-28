// Everything the windows act on: the open project, the engine, the plug-ins, the sound card. Message thread only.
#pragma once
#include <deque>
#include "Engine/Tune.h"
#include "Core/Document.h"
#include "Core/Motion.h"
#include "Core/SampleIndex.h"
#include "Engine/Render.h"
#include "Engine/Transcribe.h"
#include "App/CrashLog.h"
#include "App/Perf.h"
#include "App/Surfaces.h"
#include "Host/PluginLibrary.h"
#include <set>
#include <juce_audio_utils/juce_audio_utils.h>

namespace lb
{
// Connects the sound card and MIDI inputs to the engine.
class AudioHost final : public juce::AudioIODeviceCallback, public juce::MidiInputCallback, private juce::ChangeListener
{
public:
    explicit AudioHost (Engine&);
    ~AudioHost() override;
    juce::String start (const juce::XmlElement* saved);      // an error, or empty
    void stop();
    void pause();      // for offline rendering
    void resume();
    struct Devices final : juce::AudioDeviceManager
    {
        void createAudioDeviceTypes (juce::OwnedArray<juce::AudioIODeviceType>&) override;
        static inline std::function<juce::AudioIODeviceType*()> testType;      // tests: a pretend kind of sound card
    } devices;
    // The sound card asked for but not there (unplugged at launch, or since): watched for, and used again when it comes
    // back. Message thread.
    bool isWaitingForDevice() const { return wanted != nullptr; }
    juce::String waitedForName() const;
    bool tryWantedDevice();      // true when it was back and is open again
    void forgetWantedDevice() { wanted.reset(); }
    bool isFallback() const;     // what is open is only standing in for the one wanted
    std::function<void (double)> onRateChanged;
    std::function<void()> onChanged;
    std::function<bool (const juce::String&, const juce::MidiMessage&)> onMidi;      // MIDI threads; true = handled
    void preview (AssetPtr, float gain);                                             // null stops
    void openMidi();
    juce::String useLowestLatency();      // what was chosen, in words
    int getInputLatency() const { return inputLatency; }

    // Voice chat taps: called on the audio thread after the engine.
    struct Extra
    {
        virtual ~Extra() = default;
        virtual void extra (const float* const* in, int ins, float* const* out, int outs, int n, double rate) = 0;
    };
    void setExtra (Extra* e) { extra = e; }
    void setDecks (class Decks* d) { decks = d; }
    SoundTap mixTap;
    SoundTap captureTap;      // what Loopblade plays, for sampling
    SoundTap inputTap;        // the first two inputs, for sampling       // for the mix check
    SoundTap songTap;      // what the song sounds like, for whoever asks for its key
    std::atomic<float> inputPeak { 0 };
    static constexpr int kTunerSize = 4096;
    int inputCount() const { return inputsOpen; }
    float channelPeak (int c) { return c >= 0 && c < Engine::kMostIns ? peaks[c].load (std::memory_order_relaxed) : 0.0f; }
    void tunerSamples (int channel, float* out) const;       // the last kTunerSize
    juce::String useInput (const juce::String& device);      // an error, or empty
    struct Input
    {
        juce::String type, name;
    };
    std::vector<Input> everyInput();      // of every kind of driver; may take a moment
    juce::String useInput (const Input&);
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    Engine& engine;
    std::vector<AssetPtr> previews;      // the last few, so the audio thread never loses one
    std::atomic<const AudioAsset*> previewWanted { nullptr };
    std::atomic<float> previewGain { 0.5f };
    const AudioAsset* previewNow = nullptr;
    int previewAt = 0;
    std::atomic<Extra*> extra { nullptr };
    std::atomic<Decks*> decks { nullptr };
    std::atomic<bool> paused { false };
    juce::CriticalSection prepareLock;
    int inputLatency = 0;
    std::atomic<int> inputsOpen { 0 }, tunerAt { 0 };
    mutable std::atomic<int> tunerChannel { 0 };
    std::atomic<float> peaks[Engine::kMostIns] {};
    std::vector<std::atomic<float>> tunerRing = std::vector<std::atomic<float>> ((size_t) kTunerSize * 2);
    bool attached = false;
    std::unique_ptr<juce::XmlElement> wanted, lastGood;
    juce::String standIn;      // the device opened instead of the wanted one
    int failedTries = 0;
    juce::uint32 nextTry = 0;
    bool trying = false;
};

class PluginWindow;
class LivePilotBridge;
class OscControl;
class AiHub;
class AiChat;
class McpServer;
class DeckBooth;

bool keyToPlugin (juce::AudioProcessor&, int key, bool minor);
class Studio final : private juce::Timer, private Document::Listener, private PluginLibrary::Listener
{
public:
    Studio (juce::File dataFolder, juce::File scanner, bool openAudio);
    ~Studio() override;

    // LivePilot, when the program has let it in. Off unless the settings say so (livePilot); settings made before it was off
    // by default keep it on.
    void letLivePilotIn (bool);
    bool livePilotWanted() const { return settings.getBoolValue ("livePilot", false); }
    juce::String livePilotStatus() const;
    // OSC (App/Osc.h), as the settings say: oscOn, oscPort, oscNetwork, oscReplyHost, oscReplyPort. Empty when it listens or is off.
    juce::String startOsc();
    OscControl* osc() const { return oscControl.get(); }
    // AI (Phase 8): the tools and their permission (App/AiHub.h), the Copilot's chat (App/AiChat.h), and the MCP server
    // (App/McpServer.h), started as the settings say (mcpOn, mcpPort): off unless turned on. Empty when it listens or is off.
    AiHub& ai() { return *aiHub; }
    AiChat& chat() { return *aiChat; }
    juce::String startMcp();
    McpServer* mcpServer() const { return mcp.get(); }
    // How it is doing (App/Perf.h): frames, sound, memory, updated once a second. The window feeds it its frames.
    perf::Monitor& perf() { return perfMonitor; }

    Document doc;
    Engine engine;
    AudioHost audio { engine };
    PluginLibrary library;
    Recovery recovery;
    juce::PropertiesFile settings;
    const juce::File dataFolder;
    Surfaces surfaces;
    std::unique_ptr<DeckBooth> booth;      // CD Blade
    SampleIndex samples;                   // every sample on the computer
    void rescanSamples();
    void addSampleFolder (const juce::File&);
    juce::StringArray leftOutSampleFolders() const;
    void setLeftOutSampleFolders (const juce::StringArray&);

    struct Watcher
    {
        virtual ~Watcher() = default;
        virtual void studioChanged() {}      // project or selection
        virtual void studioToast (const juce::String&, bool /*warning*/) {}
        virtual void studioTick() {}      // thirty times a second
        virtual void libraryChanged() {}
    };
    void addListener (Watcher* l) { listeners.add (l); }
    void removeListener (Watcher* l) { listeners.remove (l); }
    void toast (const juce::String& s, bool warning = false)
    {
        if (warning) crash::note ("Said: " + s);      // a warning is part of the story, should a crash follow
        listeners.call (&Watcher::studioToast, s, warning);
    }
    void changed() { listeners.call (&Watcher::studioChanged); }

    // ---- selection
    int songNumber = 0;      // another number for every song that is opened: ids repeat from one to the next
    Id channel = 0, pattern = 0, track = 1, lane = 0;
    Id clip = 0;                // in the playlist or the session
    juce::String workFile;      // to be opened in the Sampler section
    void selectChannel (Id);
    void selectPattern (Id);
    void selectTrack (Id);
    const Channel* selectedChannel() const { return doc.get().channel (channel); }
    PatternPtr selectedPattern() const { return doc.get().pattern (pattern); }

    // ---- plug-ins: the quick way in
    Id addPlugin (const PluginRef&);      // an instrument becomes a channel with a mixer track, an effect goes on the selected track
    Id addEffect (Id track, const PluginRef&);
    Id addEffect (Id track, DeviceKind);
    Project homebrewSong() const;      // a starter made of the user's own plug-ins
    Id addInstrument (DeviceKind);
    void replaceInstrument (Id channel, const PluginRef&);
    void removeDevice (Id);
    void openEditor (Id device);
    // where a plug-in's window was in this song, and whether it is pinned: kept with the song, not as an edit to undo
    EditorPlace editorPlace (Id device) const;
    void rememberEditor (Id device, std::optional<juce::Point<int>> at, std::optional<bool> pinned);
    void closeEditor (Id device);
    void closeAllEditors();
    void restartPlugin (Id);      // a crashed one, with its last known settings
    struct AutomateStatus
    {
        juce::String text;
        bool possible = false, bypassed = false;
    };
    AutomateStatus automateStatus (Id device) const;
    // CPU: the share of each block's time a device takes (1 = all of it), and a track's: its effects and the instruments playing into it
    float deviceLoad (Id device) const;
    float trackLoad (Id track) const;
    Target touchedTarget (Id device) const;
    PluginDevice* pluginDevice (Id) const;
    juce::String missingReason (Id device) const;
    // Pulls every plug-in's settings into the project. Some plug-ins hold up their own sound while they are asked, so in the
    // middle of a song only those that were touched are; the rest follow when it stops.
    void gatherStates (bool onlyTouched = false);

    // ---- the last control touched in any plug-in
    struct Touch
    {
        Id device = 0;
        int param = -1;
        juce::String name;
    };
    Touch lastTouch;
    void setSongKey (int key, bool minor);      // also every plug-in with a Key control      // and every tuner of the song; -1: not known
    juce::String songKeyText() const;           // "A minor", or empty
    juce::String catchPlayed();                 // what was just played, as a pattern; an error, or empty
    int notesToCatch() const;
    void automate (const Target&);      // a new automation clip for it
    // Motion (Core/Motion): what it may move on a track (its fader and pan, then its instruments, then its effects) or on
    // one device; its moves into the song as one step to undo; and where: 0 the loop, n bars from the playhead's bar,
    // -1 the loop when it is on, else eight bars from the playhead
    std::vector<motion::Control> motionControls (Id track) const;
    std::vector<motion::Control> deviceControls (Id device) const;
    void applyMotion (const juce::String& what, std::vector<motion::Move>, Tick from, Tick to);
    std::pair<Tick, Tick> motionSpan (int bars) const;
    Id addModulator (Modulator::Kind);
    void modulate (Id modulator, const Target&);
    void unmodulate (Id modulator, const Target&);
    void learn (const Target&);      // the next MIDI knob that moves controls it
    // A knob turned on a keyboard (any thread's message, told here on the window's): learned, bound, or one of the first eight
    void controllerMoved (int cc, float value);
    bool hasBinding (int cc) const;
    // Knob i of eight: a rack's macros on the selected channel's or track's track, else the selected instrument's controls
    void macroKnob (int i, float value);
    bool isLearning() const { return learning.kind != Target::Kind::none; }
    juce::String targetName (const Target&) const;
    float targetValue (const Target&) const;
    void setTarget (const Target&, float norm, bool undoable);
    // Writing automation: while it is on and the song plays, moving a control writes its automation, over what was there
    // since the pass began. Holding Shift while moving leaves the automation alone.
    bool autoWrite = false;
    void setAutoWrite (bool);
    bool writesNow() const;      // on, playing the song, and Shift not held

private:
    void writeInto (Project&, const Target&, float value, float before);
    struct LastWrite
    {
        Target target;
        Tick at = -1;
        float value = 0;
    } lastWrite;

public:
    std::vector<std::pair<int, juce::String>> usefulParams (Id device) const;      // without JUCE's MIDI controller stand-ins

    // ---- transport
    void togglePlay();
    void stop();
    void setRecording (bool);
    // Records the armed lanes from one place to another: the bars before are heard, and it stops by itself.
    juce::String recordSection (Tick from, Tick to);      // an error, or empty
    struct Section
    {
        bool on = false;
        Tick from = 0, to = 0;
    };
    const Section& section() const { return sectionNow; }
    std::function<void()> onSectionDone;      // stopped by itself
    void hearFrom (Tick from, Tick to);       // plays that far
    bool isRecording() const { return recording; }
    void setMetronome (bool);
    void setClick (const Engine::Click&);
    static constexpr int kCounts[] = { 0, 1, 2, 4 };
    int getCountIn() const;      // bars; before recording
    void setCountIn (int bars);
    bool countsAlways() const { return settings.getBoolValue ("countAlways", false); }

    // ---- audio to notes, in the background
    void toNotes (Id clip, Listen, float sensitivity = 0.5f);
    bool isListening() const { return listening != nullptr; }
    float listeningProgress() const { return listening ? listening->progress.load() : 0.0f; }
    void stopListening();
    Groove grooveFromClip (Id clip);      // the feel of an audio or pattern clip; empty when there is none
    void keepGroove (Groove);
    void looperToClip (Id device);      // what a looper holds, as an audio clip where the playhead is
    void setSongMode (bool);
    bool isSongMode() const { return engine.getPatternMode() == 0; }
    void recordSession (bool);
    void launchScene (int row);
    void armLane (Id);      // or not any more
    bool isArmed (Id l) const { return armed.contains (l); }
    const std::set<Id>& armedLanes() const { return armed; }
    enum class Instrument
    {
        guitar,
        bass,
        vocal,
        acoustic,
        other,
        lead,
        twin,      // the same again, to one side
        harmony,
        adlib
    };
    enum class VoiceChain
    {
        natural,
        pop,
        rap,
        airy,
        warm,
        telephone,
        none
    };
    void setVoiceChain (Id lane, VoiceChain);
    Id addInstrumentLane (Instrument);      // with a mixer track and a sound to start from
    static bool isTake (const Clip&);
    void useTake (Id clip);      // the one it replaces is kept
    // Comping: only this part of a take, from and to in song ticks, goes onto its lane; the rest of what was there stays,
    // and every whole take is still kept among the takes.
    bool compTake (Id clip, Tick from, Tick to);

    // ---- files
    void newProject (Project);
    bool open (const juce::File&);      // all at once: returns when the song and every plug-in in it are open
    // Opening a song a step at a time, so the window stays alive and it can be called off. The file is read at once;
    // then one plug-in opens each tick while the song before plays on; the song changes when the last is open.
    bool beginOpen (const juce::File&);      // false (said in a toast) when the file cannot be read
    bool isOpening() const { return opening != nullptr; }
    float openingProgress() const;
    juce::String openingWhat() const;      // the plug-in opening now, or the song
    void cancelOpen();                     // the song before stays as it was
    std::function<void (bool opened)> onOpenDone;
    // the window's layout: put back when a song has opened, and taken just before one is saved
    std::function<void()> onSongOpened, beforeSave;
    void rememberLayout (const std::vector<WindowPlace>&);      // not an edit to undo
    bool save (const juce::File&);
    bool isExporting() const { return exporting; }
    std::function<void (Id, int)> onFreeze;                   // track; 0 unfreeze, 1 freeze, 2 flatten: for LivePilot
    void beginExport (const Project* instead = nullptr);      // the engine belongs to the rendering thread until endExport
    void endExport();
    juce::File projectFolder() const;
    juce::StringArray recentFiles() const;
    // favourite songs: this computer's, and friends' by friend code and song
    juce::StringArray favouriteSongs() const;
    bool isFavouriteSong (const juce::File&) const;
    void setFavouriteSong (const juce::File&, bool);
    struct FriendSong
    {
        juce::String code, id, title, from;
    };
    std::vector<FriendSong> favouriteFriendSongs() const;
    void setFavouriteFriendSong (const FriendSong&, bool);
    Id addAudioClip (Id lane, Tick start, const juce::File&);
    Clip makeAudioClip (Project&, const juce::File&, Tick start);
    void addSampler (const juce::File&);
    void loadMissingAudio();
    // The browser's audition. With the sample's own tempo, and At song tempo on, it is heard at the song's tempo.
    void preview (const juce::File&, double ownBpm = 0);
    AssetPtr lastPreview;      // what was last heard, for tests
    void stopPreview() { audio.preview (nullptr, 0); }

    void syncEngine();

private:
    void timerCallback() override;
    void projectChanged() override;
    void pluginsChanged() override;
    void pluginsArrived (const juce::StringArray&) override;
    std::deque<PlayedNote> justPlayed;
    void handleNotice (const Notice&);
    void rememberRecent (const juce::File&);
    struct Listening
    {
        std::atomic<float> progress { 0 };
        std::atomic<bool> stop { false }, done { false };
        Heard heard;
        juce::String error, name;
        Id clip = 0;
        double from = 0;      // seconds into the file
        std::thread thread;
    };
    std::unique_ptr<Listening> listening;
    void writeHeard (const Listening&);
    void finishAudioTake();
    void bindKnobs();

    juce::ListenerList<Watcher> listeners;
    std::map<Id, Blob> keptStates;      // of plug-ins that were removed, for undo
    std::map<Id, juce::String> missing;
    struct Opening;
    std::unique_ptr<Opening> opening;
    std::map<Id, DevicePtr> preopened;      // plug-ins of the song being opened, opened ahead of it
    void stepOpen();
    void finishOpen();
    std::set<Id> reportedCrash;
    std::map<Id, juce::uint32> restarted;
    int ticks = 0;
    bool gatherDue = false;
    std::map<Id, juce::uint32> touches;
    std::vector<std::unique_ptr<PluginWindow>> windows;
    Target learning;
    SessionCapture sessionCapture;
    NoteCapture noteCapture;
    // one recorder to a lane, fed together
    struct Takes final : InputSink
    {
        struct One
        {
            Recorder recorder;
            Id lane = 0;
            int input = 0;
            float gain = 1;
            std::vector<float> scratch[2];
        };
        static constexpr int kMost = 16;
        std::vector<std::unique_ptr<One>> all;      // changed only while nothing is pushed
        std::atomic<int> busy { 0 };
        std::atomic<bool> open { false };
        void push (const float* const* in, int channels, int n, double beat) override;
    };
    Takes takes;
    std::unique_ptr<LivePilotBridge> livePilot;
    std::unique_ptr<OscControl> oscControl;
    std::unique_ptr<AiHub> aiHub;
    std::unique_ptr<AiChat> aiChat;
    std::unique_ptr<McpServer> mcp;
    perf::Monitor perfMonitor;
    void measure();      // once a second
    int droppedBefore = 0;
    double longestNoted = 0;
    juce::uint32 lastDropNote = 0;
    bool libraryChecked = false;
    juce::String livePilotError;
    struct Around
    {
        bool on = false;
        double start = 0, end = 0;
    } around;      // the loop, as it was when recording began
    Section sectionNow;
    double hearUntil = -1;
    std::set<Id> armed;
    void startAudioTakes();
    bool exporting = false;
    Id modeBeforeExport = 0;
    bool recording = false, syncWanted = false, retryMissing = false;
    juce::uint32 lastAutosave = 0;
    juce::uint64 autosavedRevision = 0;
};

// The window around a plug-in's own editor.
class PluginWindow final : public juce::DocumentWindow, private juce::Timer
{
public:
    PluginWindow (Studio&, Id device, PluginDevice&);
    ~PluginWindow() override;
    void closeButtonPressed() override;
    void moved() override;      // kept with the song, so it opens there again
    const Id device;

private:
    void timerCallback() override;
    Studio& studio;
    bool ready = false;
};
}
