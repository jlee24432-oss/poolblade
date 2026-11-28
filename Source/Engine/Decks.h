// CD Blade: two decks and the mixer between them. process() is for the audio thread; send() and the settings are for any thread.
#pragma once
#include "Engine/Biquad.h"
#include "Engine/FxRack.h"
#include "Engine/Render.h"
#include "Engine/Stretch.h"

namespace lb
{
constexpr int kDecks = 2, kHotCues = 8;

// Where the beats are in a recording.
struct BeatGrid
{
    double bpm = 0;        // 0: not known
    double first = 0;      // seconds
    double beat() const { return bpm > 0 ? 60 / bpm : 0; }
};
BeatGrid findGrid (const AudioAsset&, double bpm = 0);      // bpm: begin from this; slow, not for the message thread

struct DeckTrack
{
    AssetPtr asset;
    AudioPlan plan;      // one beat of it is one second of the file
    std::atomic<double> bpm { 0 }, first { 0 };
    std::atomic<double> cues[kHotCues];      // seconds; below 0: none
    explicit DeckTrack (AssetPtr);
    BeatGrid grid() const { return { bpm.load(), first.load() }; }
    double seconds() const { return asset->seconds(); }
};

enum class DeckAct
{
    play,        // or pause
    playOn,      // value: 1 plays, 0 pauses
    cueDown,
    cueUp,
    hotCue,      // value: which. Set when empty
    clearCue,
    loopIn,
    loopOut,
    reloop,         // leaves the loop, or goes back into it
    beatLoop,       // value: beats. The same again leaves it
    scaleLoop,      // value: times
    beatJump,       // value: beats
    seek,           // value: seconds
    sync,           // on or off
    touch,          // value: 1 the hand is on the platter
    turn,           // value: seconds of sound moved by the hand
    nudge,          // value: how hard, -1..1; fades by itself
    reverse,        // value: 1 while backwards
    callCue,        // value: -1 or 1: the hot cue before or after here
    loopFrom,       // value: beats from where Loop in was pressed
    playCue,        // value: which hot cue; nothing when it is empty
    gridHere        // the nearest beat is here
};

class Decks
{
public:
    Decks();
    ~Decks();
    void prepare (double rate);
    double getRate() const { return rate; }

    struct Settings
    {
        std::atomic<float> tempo { 0 }, range { 0.08f };      // -1..1 of the range
        std::atomic<float> shift { 0 };                       // semitones
        std::atomic<bool> keyLock { true }, quantise { true }, headphones { false };
        std::atomic<float> trim { 0.5f }, high { 0.5f }, mid { 0.5f }, low { 0.5f }, filter { 0.5f }, fader { 0.8f };
    } deck[kDecks];
    std::atomic<float> crossfader { 0.5f }, level { 0.8f }, phones { 0.7f }, phonesMix { 0.5f };
    std::atomic<bool> sharpFader { false };
    // one effect, on a deck or on everything
    std::atomic<int> fxKind { 0 }, fxTo { 2 };      // index into fxList; target 0, 1, 2 = both
    std::atomic<bool> fxOn { false };
    std::atomic<float> fxAmount { 0.5f };
    std::atomic<int> fxBeat { 3 };      // index into kFxBeats: how long it is, in beats of what it is on
    static constexpr int kFxBeatCount = 9;
    static constexpr double kFxBeats[kFxBeatCount] { 0.125, 0.25, 0.5, 1, 2, 4, 8, 16, 32 };
    // one more on each deck, for as long as a pad is held: -1 none, or index into padFxList
    std::atomic<int> padFx[kDecks] { -1, -1 };
    struct PadFx
    {
        const char* name;
        int type, beat;
        float amount;
    };
    static const std::vector<PadFx>& padFxList();
    double fxBpm() const { return fxBpmNow.load (std::memory_order_relaxed); }
    struct Fx
    {
        const char* name;
        int type;
    };
    static const std::vector<Fx>& fxList();

    void send (int deck, DeckAct, double value = 0);      // any thread

    struct View      // any thread; what it was a moment ago, in seconds
    {
        std::atomic<double> position { 0 }, cue { 0 }, loopStart { 0 }, loopEnd { 0 }, speed { 0 }, tempo { 1 };
        std::atomic<bool> playing { false }, looping { false }, synced { false }, touched { false };
        std::atomic<float> peak { 0 };
    } view[kDecks];
    std::atomic<float> masterPeak { 0 };
    double bpmNow (int d) const;      // with the tempo slider
    bool anyPlaying() const { return view[0].playing || view[1].playing; }

    // ---- message thread
    void load (int deck, std::unique_ptr<DeckTrack>);      // null ejects
    DeckTrack* track (int d) const { return shown[d]; }
    void collect();                   // frees what is not played any more
    void setSink (InputSink* s);      // what is mixed, before the master level; waits until the old one is let go
    void stopAll();

    // ---- audio thread: adds to out; outputs three and four are the headphones
    void process (float* const* out, int outs, int n);

private:
    struct Act
    {
        int deck = 0;
        DeckAct act = DeckAct::play;
        double value = 0;
    };
    struct Deck
    {
        DeckTrack* track = nullptr;
        double pos = 0, cue = 0, loopIn = -1, loopOut = -1;      // frames
        bool playing = false, cueing = false, looping = false, synced = false, touched = false, reverse = false;
        double speed = 0, hand = 0, push = 0, beats = 0;
        bool stretching = false, jumped = true;
        Stretcher stretch;
        float last[2] {}, step[2] {};      // a jump leaves no click
        ToneFilter split[2][12];
        float gains[4] {}, filterNow = 0.5f, svf[2][2] {}, faderNow = 0, peak = 0;
    };
    void run (const Act&);
    void jump (Deck&, double frame, bool keepPhase);
    double beatFrames (const Deck&) const;
    double nearestBeat (const Deck&, double frame) const;
    double tempoOf (int d) const;
    double runningTempo (int d) const;      // as the other has it, when they are in sync
    void align (int d);
    void source (int d, float* l, float* r, int n);
    void channel (int d, float* l, float* r, int n);
    void block (float* const* out, int outs, int n);
    void setLoop (Deck&, double from, double beats);

    double rate = 48000;
    Deck decks[kDecks];
    std::atomic<DeckTrack*> wanted[kDecks] {}, used[kDecks] {};
    DeckTrack* shown[kDecks] {};
    std::vector<std::unique_ptr<DeckTrack>> all;
    SpscQueue<Act, 1024> acts;
    juce::CriticalSection producers;      // never taken by the audio thread
    rackfx::Rack rack;
    int rackTo = 2, rackBeat = 3;
    rackfx::Rack padRack[kDecks];
    int padType[kDecks] { -1, -1 };
    std::atomic<double> fxBpmNow { 0 };
    static void setFx (rackfx::RackState&, int type, int beat, float amount, double bpm);
    rackfx::Clock clockOf (int d) const;
    std::atomic<InputSink*> sink { nullptr };
    std::atomic<int> sinkBusy { 0 };
    static constexpr int kMost = 256;
    float buf[kDecks][2][kMost] {}, cueBuf[2][kMost] {}, mix[2][kMost] {};
    float levelNow = 0.8f, cross[kDecks] { 1, 1 };
};
}
