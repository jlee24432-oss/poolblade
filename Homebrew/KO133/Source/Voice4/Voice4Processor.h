#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "../Engine.h"
#include "../Grain6/Grain6Fx.h"
#include <atomic>
#include <array>

namespace v4
{
constexpr int kFftOrder = 10, kN = 1 << kFftOrder, kHop = kN / 4, kBins = kN / 2 + 1, kMaxVoices = 4, kBands = 16;
enum ApMode { apFm2, apFm1, apAuto, apFix, apFp1 };
enum Scale { scMinor, scChromatic, scMajor };
const char* harmonyName (int t);
const char* keyName (int k);

// Phase-vocoder pitch shifter with spectral-envelope (formant) preservation; renders up to 4 voices from one analysis.
class SpectralShifter
{
public:
    void prepare();
    // push one mono sample, returns one output sample (latency kN)
    float process (float in, const float* ratios, const float* gains, int nVoices, float formantRatio);
    float lastFrameF0 = 0;
private:
    juce::dsp::FFT fft { kFftOrder };
    std::vector<float> window, inFifo, outAccum, frame, outFifo;
    std::vector<float> lastPhase, mag, freq, env;
    std::vector<float> sumPhase[kMaxVoices], sMag, sFreq;
    int inPos = 0, rover = 0;
};

// YIN pitch tracker on a sliding window
struct PitchTracker
{
    void prepare (double sr);
    void push (float x);
    float f0 = 0, confidence = 0;
    double sr = 44100;
    std::vector<float> buf, d, xs;
    int pos = 0, count = 0;
private:
    void analyse();
};

struct VocoderBank
{
    void prepare (double sr);
    float process (float mod, float car);
    p12::SVF m[kBands], c[kBands], m2[kBands], c2[kBands];
    float g[kBands] {}, envM[kBands] {}, envC[kBands] {}, att = 0, rel = 0;
    double sr = 44100;
};
} // namespace v4

class Voice4Processor : public juce::AudioProcessor
{
public:
    Voice4Processor();
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "VOICE-4"; }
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
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    float param (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    void setParam (const char* id, float plain);

    // looper
    enum LoopState { lpEmpty, lpRec, lpPlay, lpOverdub, lpStop };
    std::atomic<int> loopState { lpEmpty };
    std::atomic<int> loopCmd { 0 };       // 1 rec/play, 2 stop, 3 clear, 4 undo/redo, 5 restart
    std::atomic<float> loopBpm { 0 }, displayBpm { 120 }, peak { 0 }, detectedNote { -1 };
    std::atomic<int> heldNotes { 0 };
    bool canUndo = false;

private:
    void handleLoopCmd (int cmd, double bpm);
    float targetForNote (float midi, int& outTargetNote);

    v4::SpectralShifter shifter;
    v4::PitchTracker tracker;
    v4::VocoderBank vocoder;
    g6::Mfx scatter;
    juce::Reverb reverb;
    juce::dsp::Chorus<float> chorus;
    juce::AudioBuffer<float> dly, loop, undoBuf, wet;
    int dlyW = 0;
    p12::SVF lowCutL, lowCutR, echoLp;
    double sr = 44100;
    float gateEnv = 0, gateGain = 1, ratioSm = 1, carPh[v4::kMaxVoices] {}, noiseLp = 0;
    int loopLen = 0, loopPos = 0;
    std::array<int, 128> noteDown {};
    float pitchBend = 0;
    juce::Random rng;
};
