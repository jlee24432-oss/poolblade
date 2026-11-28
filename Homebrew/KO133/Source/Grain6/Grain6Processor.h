#pragma once
#include "LoopbladeLink.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Engine.h"
#include "../Library.h"
#include "Grain6Fx.h"
#include <atomic>
#include <array>

namespace g6
{
constexpr int kBanks = 8, kPadsPerBank = 6, kSlots = 48, kGranularPad = 48, kSteps = 64, kPatterns = 64, kMaxNotes = 8, kMaxMotion = 4;
constexpr int kSampleVoices = 16, kGrainVoices = 4, kGrains = 40;

enum PadParam { ppCoarse, ppFine, ppLevel, ppStart, ppEnd, ppLofi, ppLofiOn, ppGate, ppLoop, ppReverse, ppPoly, ppPan, ppSendDly, ppSendRev,
                ppBus, ppFltType, ppCutoff, ppReso, ppFltEnv, ppAtk, ppDec, ppSus, ppRel, ppPEnvDepth, ppPEnvDecay, ppSlices, kPadParams };
enum GranParam { grSource, grCoarse, grHeadPos, grSize, grLevel, grSpread, grGrains, grShape, grHeadSpeed, grDetune, grRevProb, grJitter, kGranParams };

float padDefault (int k);
float granDefault (int k);

struct StepNote { juce::uint8 pad = 0; juce::int8 semis = 0; juce::uint8 vel = 100, prob = 100, gate = 80; juce::int8 micro = 0; juce::uint8 sub = 1; };
struct Motion { juce::uint8 pad = 0, knob = 0; float v = 0; };
struct Step { StepNote n[kMaxNotes]; juce::uint8 count = 0; Motion m[kMaxMotion]; juce::uint8 mcount = 0; };
struct Pattern { Step s[kSteps]; int length = 16; bool isEmpty() const; };
struct Slot { p12::SamplePtr s; float p[kPadParams]; };

struct SVoice
{
    bool active = false, released = false;
    int slot = -1, key = 0, bus = 0;
    p12::SamplePtr s;
    double pos = 0, inc = 1, a = 0, b = 1;   // region [a, b) in samples
    bool rev = false, loop = false, gate = false;
    float env = 0, envT = 0, gL = 1, gR = 1, sendD = 0, sendR = 0;
    float atk = 0, dec = 0, sus = 1, relMul = 0.999f, pEnv = 0, pEnvMul = 0.999f, pDepth = 0, baseInc = 1;
    p12::SVF fl, fr; float g = 0, k = 1; int ftype = 0; bool filt = false; float fEnvDepth = 0, cutoff = 1;
    int crushDiv = 1, crushCount = 0; float crushSteps = 0, hl = 0, hr = 0; bool lofi = false;
    uint64_t age = 0;
};

struct Grain { bool on = false; double pos = 0, inc = 1; int len = 0, age = 0; bool rev = false; float gl = 1, gr = 1; };
struct GVoice
{
    bool active = false, released = false;
    int key = 0;
    float semis = 0, env = 0;
    double head = 0, untilNext = 0;
    Grain grains[kGrains];
};
} // namespace g6

class Grain6Processor : public juce::AudioProcessor
{
public:
    Grain6Processor();
    ~Grain6Processor() override = default;
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GRAIN-6"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }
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

    // ---- data (guard with lock)
    juce::SpinLock lock;
    std::array<g6::Slot, g6::kSlots> slots;
    float gran[g6::kGranParams];
    std::array<g6::Pattern, g6::kPatterns> patterns;
    float mfxCtrl[g6::kNumMfx][3];
    std::atomic<int> curPat { 0 }, nextPat { -1 };
    std::atomic<int> mfxType { g6::fxLooper };
    std::atomic<bool> mfxOn { false };
    std::atomic<bool> mute[g6::kSlots + 1];

    // ---- transport / status
    std::atomic<bool> internalPlay { false }, recording { false }, quantize { true }, resetInternal { false }, playingNow { false };
    std::atomic<float> displayBpm { 120 };
    std::atomic<int> curStep { -1 }, selPad { 0 }, bank { 0 };
    std::atomic<int> loopStart { -1 }, loopLen { 1 };
    std::atomic<unsigned> trig[g6::kSlots + 1];
    std::atomic<float> inPeak { 0 };

    // ---- sampling
    enum { smpIdle, smpArmed, smpRec, smpDone };
    std::atomic<int> smpState { smpIdle }, smpSource { 0 }, smpRate { 0 }, smpSlices { 0 }, smpLenBars { 0 }, smpTrigger { 2 };
    std::atomic<bool> smpStereo { true };
    std::atomic<int> smpTarget { 0 }, recCount { 0 };
    void finishSampling();      // message thread

    // ---- ui actions
    int slotOf (int pad) const { return pad >= 6 ? g6::kGranularPad : bank.load() * g6::kPadsPerBank + pad; }
    void uiNote (int slot, int semis, float vel, bool on);
    void toggleStep (int slot, int step);
    void recordMotion (int slot, int knob, float value);
    void clearPattern (int mode, int slot);   // 0 all, 1 pad, 2 motion
    void copyPattern (int from, int to);
    void doubleLength();

    // sample tools (message thread)
    void loadFile (int slot, const juce::File& f);
    bool randomFromLibrary (int slot);
    void snapToZero (int slot);
    void truncate (int slot);
    void normalize (int slot);
    void downsample (int slot);
    void reverseSample (int slot);
    void deleteSample (int slot);
    void chop (int slot, int slices);
    void copySlot (int from, int to);
    void swapSlots (int a, int b);
    std::shared_ptr<p12::SampleLibrary> library;

private:
    struct Ev { int off; int type; int slot; int semis; float vel; int len; };   // type 0 on, 1 off
    void noteOn (int slot, int semis, float vel, int lenSamples);
    void noteOff (int slot, int semis);
    void renderGrains (g6::GVoice& v, float& l, float& r, float& sd, float& sr2, const g6::Slot& src);
    p12::SamplePtr storeSample (juce::AudioBuffer<float>& b, double rate, const juce::String& prefix);
    void recordHit (int slot, int semis, float vel, double absStep);

    g6::SVoice voices[g6::kSampleVoices];
    g6::GVoice gvoices[g6::kGrainVoices];
    uint64_t age = 0;
    g6::Mfx mfx;
    p12::MasterFx delayFx, reverbFx;
    juce::AudioBuffer<float> busA, busB, busFx, sendD, sendRv, inBuf, recBuf;
    struct Off { bool used = false; double left = 0; int slot = 0, semis = 0; } offs[128];
    juce::SpinLock uiLock;
    std::vector<Ev> uiEvents, events;
    double sr = 44100, internalPpq = 0;
    int recPos = 0;
    juce::Random rng;
};
