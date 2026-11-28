// Renders the project. process() is real-time safe; everything else belongs to the message thread.
#pragma once
#include "Engine/Plan.h"
#include "Engine/Workers.h"

namespace lb
{
// Where recorded input goes. push() is called on the audio thread.
struct InputSink
{
    virtual ~InputSink() = default;
    virtual void push (const float* const* in, int channels, int n, double songBeat) = 0;
};

// Sees every track's finished output while rendering offline.
struct TrackTap
{
    virtual ~TrackTap() = default;
    virtual void track (Id id, const juce::AudioBuffer<float>& audio, int n, int latency) = 0;
};

struct Notice
{
    enum class Kind
    {
        noteOn,
        noteOff,
        controller,
        laneLaunched,
        laneStopped,
        songStopped
    };
    Kind kind = Kind::noteOn;
    Id id = 0, clip = 0;
    int a = 0;
    float value = 0;
    double beat = 0;
};

// A note played by hand, kept for a while whether or not anything is being recorded.
struct PlayedNote
{
    juce::int64 sample = 0;
    double beat = 0;      // while the song plays; otherwise below 0
    Id channel = 0;
    int key = 0;
    float velocity = 0;      // 0: let go
};

class Engine
{
public:
    bool nextPlayed (PlayedNote& n) { return played->pop (n); }      // message thread
    Engine();
    ~Engine();

    // ---- set-up
    void prepare (double rate);      // nothing may be rendering
    double getRate() const { return rate; }
    AssetPool assets;
    PlanBuilder builder;
    Workers workers;
    void sync (const Project&);      // compile and publish
    void pump();                     // free retired plans; call often
    bool hasPlanWaiting() const { return incoming.load() != nullptr; }

    // ---- transport (message thread)
    void play (int countInBeats = 0);      // counted aloud first, with the song standing still
    bool isCountingIn() const { return uiCount > 0; }
    int getCountIn() const { return uiCount; }      // beats still to come
    void stop();      // twice returns to the start
    void seek (double beat);
    void panic();
    void setPatternMode (Id pattern);      // 0 = play the song
    Id getPatternMode() const { return patternMode; }
    void setMetronome (bool on) { metronome = on; }
    bool getMetronome() const { return metronome; }
    struct Click
    {
        float level = 0.35f;
        int division = 1;      // clicks to a beat
        int sound = 0;         // 0 beep, 1 wood, 2 tick
        bool accent = true, onlyRecording = false;
        bool operator== (const Click&) const = default;
    };
    void setClick (const Click&);
    Click getClick() const { return { clickGain, clickDivision, clickSound, clickAccent, clickOnlyRecording }; }
    void launch (Id lane, Id clip);      // clip 0 stops the lane
    void launchNow (Id lane, Id clip);
    void backToArrangement();
    void noteOn (Id channel, int key, float velocity);
    void noteOff (Id channel, int key);
    void setFocus (Id channel) { focus = channel; }
    Id getFocus() const { return focus; }
    void setRecordNotes (bool on) { recordNotes = on; }
    void setSessionRecord (bool on) { sessionRecord = on; }
    bool isSessionRecording() const { return sessionRecord; }
    static constexpr int kMostIns = 32;
    void setInputSink (InputSink* s) { sink = s; }
    float modLevel (Id modulator) const { return builder.modLevel (modulator); }
    bool isPlaying() const { return uiPlaying; }
    double getBeat() const { return uiBeat; }
    double getBpm() const { return uiBpm; }
    float getCpu() const { return cpu; }
    int getLatency() const { return uiLatency; }
    int getBrokenEvents() const { return dropped; }
    int getLatePieces() const { return late; }      // times the disk was not quick enough
    // How the audio thread kept up while playing live: blocks that took longer to make than they last (each one a
    // dropout), and the slowest since last asked, as a share of the time a block lasts.
    int getLateBlocks() const { return lateBlocks.load (std::memory_order_relaxed); }
    float takeWorstLoad() { return worstLoad.exchange (0, std::memory_order_relaxed); }

    // ---- from MIDI threads
    void midiIn (const juce::MidiMessage&);
    // A controller's pad: the pad-th channel of the rack (from 0), at that channel's own pitch, whichever is selected.
    void padIn (int pad, const juce::MidiMessage&);

    // ---- notices for the window
    bool nextNotice (Notice& n) { return notices.pop (n); }

    // ---- audio thread
    void process (const float* const* in, int inChannels, float* const* out, int outChannels, int n);

    // ---- offline: the device must be stopped
    void setOffline (bool o)
    {
        offline = o;
        builder.forEachDevice ([o] (Id, Device& d) { d.setOffline (o); });
    }
    void setTap (TrackTap* t) { tap = t; }
    void resetDevices();
    void setStopAt (double beat) { stopAt = beat; }      // < 0 = never
    // What a singer hears: only while their voice is heard live, and never in a recording or an export.
    struct Booth
    {
        std::atomic<float> music { 1 }, me { 1 }, room { 0 };
    } booth;
    void setLoopOff (bool off) { loopOff = off; }      // while a section is recorded

private:
    struct Command
    {
        enum class Kind
        {
            play,
            stop,
            seek,
            panic,
            pattern,
            launch,
            back,
            note
        };
        Kind kind = Kind::play;
        Id id = 0, clip = 0;
        double value = 0;
        int key = 0;
        bool now = false;
    };
    struct LiveMidi
    {
        juce::uint8 data[3] {};
        juce::int8 pad = -1;      // a pad: the channel of the rack it plays. In the spare byte: the queue lives inside the engine, and engines live on stacks
        int size = 0;
        double ms = 0;
    };
    static_assert (sizeof (LiveMidi) == 16);

    void send (const Command&);
    void swapPlan();
    void runCommands();
    void runMidiIn (int n);
    void startAt (double beat);
    void reanchor (double beat);
    double beatAt (juce::int64 s) const { return anchorBeat + ((double) s - anchorSample) * bpm / (60 * rate); }
    double sampleOf (double beat) const { return anchorSample + (beat - anchorBeat) * 60 * rate / bpm; }
    void notify (const Notice& n) { notices.push (n); }
    std::unique_ptr<SpscQueue<PlayedNote, 1024>> played = std::make_unique<SpscQueue<PlayedNote, 1024>>();      // not inside: an engine may live on a stack
    void remember (bool on, Id channel, int key, float velocity, juce::int64 sample)
    {
        played->push ({ sample, playing ? beatAt (sample) : -1.0, channel, key, on ? std::max (0.01f, velocity) : 0.0f });
    }
    void recorded (bool on, Id channel, int key, float velocity, juce::int64 sample);
    int renderChunk (const float* const* in, int inChannels, float* const* out, int outChannels, int offset, int most);
    void applyLaunches();
    void applyFollow (int m);      // follow actions due in the next m samples become launches
    juce::Random chooser { 0x5eed };      // for follow actions: the same song chooses the same way
    void renderRack (PlanTrack&, PlanFx& rack, juce::AudioBuffer<float>& block, int m);
    void runFx (PlanFx&, juce::AudioBuffer<float>& block, juce::MidiBuffer& midi, int m);
    void applyTempo (double beat);
    void gatherMoves (double beat, int m);
    void gatherModulation (double beat, int m);
    template <typename Rt>
    void faderPath (Rt& rt, juce::AudioBuffer<float>& block, int m, float gain, float pan, bool open);
    float fadeGains[kMaxBlock], underGains[kMaxBlock];
    float quick = 0.04f;      // for faders that already move smoothly
    void silenceNotes (bool arrangementOnly);
    void silenceLane (Id lane);
    void emitNotes (int m, double from, double to);
    void emitPattern (const PlanPattern&, double from, double to, double base, double songEnd, Id lane, bool session, int m);
    void startNote (PlanChannel&, int offset, int key, float velocity, float release, double offBeat, Id lane, bool session, float pan = 0, float slide = 0);
    void renderChannel (PlanChannel&, int m);
    void renderTrack (PlanTrack&, int m);
    void renderChannels (int m);
    void renderLanes (int m, double beat);
    static constexpr int kMostInputs = 32;
    const float* inputs[kMostInputs] {};      // of the chunk being rendered
    int inputCount = 0;
    void hearInputs (int m);
    bool boothOn = false;
    int roomLeft = 0;      // samples the room still rings
    float roomNow = 0, meNow = 1;
    juce::Reverb room;
    float dry[kMaxBlock] {}, wetL[kMaxBlock] {}, wetR[kMaxBlock] {};
    void renderTracks (int m);
    void mixEdge (const PlanEdge&, const juce::AudioBuffer<float>& src, juce::AudioBuffer<float>& dst, int m, float gain, int offset = 0);
    void click (float* const* out, int outChannels, int offset, int m, double from, double to, double first, bool startsNew);
    int countChunk (int most) const;
    void beginCount (int beats);
    int offsetOf (double beat, int m) const;

    double rate = 48000;
    ProcessContext ctx;

    // message thread
    Id patternMode = 0;
    std::atomic<Id> focus { 0 };
    std::atomic<bool> metronome { false }, recordNotes { false }, sessionRecord { false }, offline { false };
    std::atomic<double> stopAt { -1 };
    std::atomic<bool> loopOff { false };
    std::atomic<InputSink*> sink { nullptr };
    std::atomic<TrackTap*> tap { nullptr };

    // plans
    std::atomic<Plan*> incoming { nullptr };
    Plan* plan = nullptr;
    Plan* previous = nullptr;
    SpscQueue<Plan*, 64> retired;

    SpscQueue<Command, 1024> commands;
    SpscQueue<LiveMidi, 1024> midiQueue;
    // streamed clips, for asking ahead
    struct Hint
    {
        AudioPlan audio;
        double start = 0, end = 0, offset = 0;
        bool slot = false;
    };
    std::mutex hintLock;      // message and streaming threads
    std::vector<Hint> hints;
    double hintLoopStart = 0, hintLoopEnd = 0;
    bool hintLoop = false;
    void askAhead();
    bool clipReady (const PlanClip&, double pos, double step, int n);
    juce::CriticalSection midiProducers;      // never taken by the audio thread
    SpscQueue<Notice, 4096> notices;

    // audio thread
    bool playing = false, automationDue = true;
    juce::int64 now = 0;
    double anchorBeat = 0, anchorSample = 0, bpm = 120, covered = -1, stoppedAt = 0, sessionOffset = 0;
    double tempoOverride = 0, freeBeat = 0;      // what modulators go by while the song stands still
    Id pattern = 0;
    juce::AudioBuffer<float> laneBuffer { 2, kMaxBlock };
    double clickPhase = 0, clickLevel = 0, clickHz = 1000, clickDecay = 0;
    juce::uint32 clickNoise = 1;
    bool counting = false;
    int countBeats = 0;
    double countAt = 0, countCovered = 0;      // beats since it began
    std::atomic<float> clickGain { 0.35f };
    std::atomic<int> clickDivision { 1 }, clickSound { 0 }, uiCount { 0 };
    std::atomic<bool> clickAccent { true }, clickOnlyRecording { false };

    std::atomic<bool> uiPlaying { false };
    std::atomic<double> uiBeat { 0 }, uiBpm { 120 };
    std::atomic<float> cpu { 0 }, worstLoad { 0 };
    std::atomic<int> uiLatency { 0 }, dropped { 0 }, late { 0 }, lateBlocks { 0 };
};
}
