#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Engine.h"
#include <atomic>
#include <array>

namespace b8
{
constexpr int kDrums = 6, kTracks = 8, kSteps = 32, kPatterns = 64;
enum Track { tBD, tSD, tTOM, tCLAP, tCH, tOH, tBASS, tACC };
enum Model { m808, m909, m606 };

struct Step
{
    bool on = false;
    juce::uint8 vel = 100, prob = 100, sub = 1;
    juce::int8 note = 36;   // bass: MIDI note
    bool slide = false;
    bool acc = false;       // bass accent (rhythm accent lives on the ACCENT track)
};

struct Pattern
{
    Step s[kTracks][kSteps];
    int last = 16;          // last step (1..32)
    bool isEmpty() const;
};

struct DrumVoice
{
    bool active = false;
    int track = 0, model = 0;
    double t = 0, sr = 44100;
    float amp = 1, tune = 1, decay = 0.5f;
    double ph = 0, ph2 = 0;
    p12::SVF f1, f2;
    float hp = 0, lp = 0, choke = 1;
    juce::Random rnd;
    void start (int trk, int mdl, float a, float tn, float dc, double rate);
    float render() noexcept;
};

struct BassVoice
{
    double sr = 44100;
    bool gate = false;
    float freq = 55, target = 55, glide = 1;
    double ph = 0;
    float y[4] {}, envF = 0, envA = 0, accentEnv = 0;
    bool square = false;
    void noteOn (int note, bool accent, bool slideIn);
    void noteOff() { gate = false; }
    float render (float cutoff, float reso, float envMod, float decay, float accentAmt) noexcept;
};
} // namespace b8

class Beat8Processor : public juce::AudioProcessor
{
public:
    Beat8Processor();
    ~Beat8Processor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "BEAT-8"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    float param (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    void setParam (const char* id, float plain);

    // pattern data (guard with `lock`)
    juce::SpinLock lock;
    std::array<b8::Pattern, b8::kPatterns> patterns;
    std::atomic<int> curPat { 0 }, nextPat { -1 };
    std::atomic<bool> mute[b8::kTracks];

    // transport / ui state
    std::atomic<bool> internalPlay { false }, recording { false }, resetInternal { false }, playingNow { false };
    std::atomic<float> displayBpm { 120 };
    std::atomic<int> curStep { -1 };
    std::atomic<unsigned> trig[b8::kTracks];
    std::atomic<int> loopStart { -1 }, loopLen { 1 };      // step loop
    std::atomic<bool> fillNow { false }, autoFill { false };
    std::atomic<int> bassOctave { 0 };

    // ui actions
    void uiHit (int track, float vel);                       // audition / real-time record
    void uiBassNote (int note, bool on);                      // KYBD
    void toggleStep (int track, int step);
    void randomRhythm();
    void randomBass();
    int inKey (int note) const;      // the Key and Scale controls
    juce::File exportMidi (int pat);      // drums on channel 10 (General MIDI notes), the bass on 1; for dragging out
    void clearPattern (int track);                            // -1 = all
    void copyPattern (int from, int to);

private:
    struct Ev { int off; int type; int a; float v; int b; };   // type 0 drum, 1 bass on, 2 bass off, 3 ui drum, 4 ui bass on, 5 ui bass off
    void recordHit (int track, float vel, int note, double absStep);
    void triggerDrum (int track, float vel, bool accent);
    b8::DrumVoice voices[b8::kDrums];
    b8::BassVoice bass;
    p12::MasterFx delayFx, reverbFx;
    juce::AudioBuffer<float> sendBuf;
    juce::SpinLock uiLock;
    std::vector<Ev> uiEvents, events;
    double sr = 44100, internalPpq = 0;
    float duck = 0, duckMul = 0.999f;
    int heldBassNote = -1;
    bool bassGateFromSeq = false;
    double bassOffAt = -1;  // samples until scheduled bass gate off
    juce::Random rng;
};
