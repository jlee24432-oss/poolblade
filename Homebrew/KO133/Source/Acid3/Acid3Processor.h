#pragma once
// AC3D (formerly ACID-3): a TB-303-style bass line synth + pattern sequencer (brand-free homage).
#include "LoopbladeLink.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Engine.h"
#include "../Library.h"
#include "Acid3Fx.h"
#include <atomic>
#include <array>

namespace a3
{
constexpr int kSteps = 16, kPatterns = 64, kChainMax = 64;
enum Time { tNote = 0, tTie = 1, tRest = 2 };

struct Step
{
    juce::int8 note = 0;     // 0..12 (C .. C')
    juce::int8 oct = 0;      // -1 down, 0, +1 up
    bool acc = false, slide = false;
    juce::int8 time = tNote;
    int midi (int base = 36) const { return base + 12 + oct * 12 + note; }   // default C2 + 12 = C3-ish range
};

struct Pattern
{
    Step s[kSteps];
    int length = 16;
    bool triplet = false;
};

struct Voice
{
    double sr = 44100;
    bool gate = false;
    float logF = 0, logTarget = 0;       // pitch in octaves rel. 440
    double ph = 0;
    float y[4] {}, fbHp = 0, inHp = 0, inHpX = 0;
    float meg = 0, veg = 0, accCap = 0, accGate = 0;
    bool square = false, accented = false;
    void prepare (double rate) { sr = rate; reset(); }
    void reset() { gate = false; y[0] = y[1] = y[2] = y[3] = 0; fbHp = inHp = inHpX = 0; meg = veg = accCap = 0; }
    void noteOn (int note, bool accent, bool slideIn);
    void noteOff() { gate = false; }
    float render (float tune, float cutoff, float reso, float envMod, float decay, float accent, float ext, float oscGain) noexcept;
};
} // namespace a3

class Acid3Processor : public juce::AudioProcessor, private juce::Timer
{
public:
    Acid3Processor();
    ~Acid3Processor() override { stopTimer(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "AC3D"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 6.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    lblink::Inbox lbInbox;      // what Loopblade sends: a sound for a pad
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    float param (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    void setParam (const char* id, float plain);

    // pattern data (guard with `lock`)
    juce::SpinLock lock;
    std::array<a3::Pattern, a3::kPatterns> patterns;
    std::vector<int> chain;                                     // TRACK mode: pattern chain
    std::atomic<int> curPat { 0 }, nextPat { -1 }, chainPos { 0 };
    std::atomic<bool> chainOn { false };

    // transport / ui state
    std::atomic<bool> internalPlay { false }, resetInternal { false }, playingNow { false };
    std::atomic<float> displayBpm { 120 };
    std::atomic<int> curStep { -1 };
    std::atomic<unsigned> gateFlash { 0 };

    // ui actions
    void uiNote (int midiNote, bool on, bool accent = false);   // audition
    void randomPattern (int pat);
    void clearPattern (int pat);
    void copyPattern (int from, int to);
    void shiftPattern (int pat, int dir);
    void transposePattern (int pat, int semis);

    // sampler
    p12::SamplePtr sample;                                      // guard with `lock`
    std::atomic<float> samplePos { -1.0f };
    std::atomic<float> level { 0 };
    bool loadSample (const juce::File&);
    bool randomSample();
    void clearSample();
    // convolver
    bool loadIR (const juce::File&);
    void updateIR (bool force);
    juce::String irName() const { return userIR != nullptr ? userIR->name : juce::String(); }
    // undo / randomise / export
    void pushUndo();
    bool undo();
    bool redo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    void randomSound();
    juce::File exportMidi (int pat);
    int inKey (int note) const;      // the Key and Scale controls

    static int patIndex (int group, int section, int num) { return group * 16 + section * 8 + num; }

private:
    struct Snap { std::array<a3::Pattern, a3::kPatterns> pats; int cur; std::vector<float> vals; p12::SamplePtr smp, ir; };
    Snap takeSnap();
    void applySnap (const Snap&);
    void setSample (p12::SamplePtr);
    void timerCallback() override { updateIR (false); }
    std::vector<Snap> undoStack, redoStack;
    std::vector<p12::SamplePtr> retired;                        // freed on the message thread only
    p12::SamplePtr userIR;
    int irTypeLoaded = -1; float irSizeLoaded = -1; p12::SamplePtr irLoaded;
    std::shared_ptr<p12::SampleLibrary> library;
    a3::SamplerVoice sampler;
    a3::Phaser phaser; a3::HyperDim hyper;
    juce::dsp::Convolution conv;
    juce::AudioBuffer<float> wet;
    float convMixSm = 0, driveSm = 0, volSm = 0;
    struct Ev { int off; int type; int note; bool acc; int slice; };       // 0 note on (retrig), 1 slide on, 2 off
    void loadDefaultPattern();
    a3::Voice voice;
    p12::MasterFx delayFx;
    juce::AudioBuffer<float> sendBuf;
    juce::SpinLock uiLock;
    std::vector<Ev> uiEvents, events;
    double sr = 44100, internalPpq = 0, gateOffPpq = -1;
    bool seqGate = false, prevSlide = false;
    long long lastStepK = -1;
    std::vector<int> heldMidi;
    juce::Random rng;
};
