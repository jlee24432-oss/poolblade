#pragma once
#include "Analysis.h"
#include <mutex>

juce::String targetName (int t);

struct Ring
{
    static constexpr int N = 32768; std::vector<float> b = std::vector<float> (N, 0.f); std::atomic<int> w { 0 };
    void push (const float* l, const float* r, int n) { int k = w.load(); for (int i = 0; i < n; ++i) { b[(size_t) k] = 0.5f * (l[i] + r[i]); k = (k + 1) & (N - 1); } w = k; }
    void last (float* out, int n) const { int k = (w.load() - n) & (N - 1); for (int i = 0; i < n; ++i) out[i] = b[(size_t) ((k + i) & (N - 1))]; }
};

class TrivetProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    TrivetProcessor();
    ~TrivetProcessor() override;
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void reset() override { engine.softReset(); }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return par[gp (gBypass)]; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "TRIVET"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return val (gp (rOn)) > 0.5f ? 20.0 : 0.1; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    juce::RangedAudioParameter* par[kNumParams] {};
    float val (int p) const { return raw[p]->load(); }
    void set (int p, float plain);                 // message thread, notifies host
    void setNorm (int p, float n);
    float norm (int p) const { return par[p]->getValue(); }
    std::atomic<int> selBand { 0 };
    int freeBand() const; int addBand (int shape, float f, float g, float q);

    // A/B and undo
    int ab = 0; std::vector<float> slot[2]; void snapshot (std::vector<float>&) const; void recall (const std::vector<float>&); void swapAB(); void copyAB();
    struct Undo { std::vector<float> s; bool planOn; }; std::vector<Undo> undoStack, redoStack; std::vector<float> planBefore; void pushUndo(); void undo(); void redo(); void undoPlan();
    // ease of use
    std::atomic<int> locks { 0 };                  // bit 0 EQ, 1 compressor, 2 reverb: one-click leaves these alone
    bool locked (int param) const;
    float quickGet (int k) const; void quickSet (int k, float v);      // 0 Body, 1 Clarity, 2 Air (-1..1), 3 Squeeze, 4 Space (0..1)
    void updateTrackProperties (const TrackProperties&) override; void nameFromWindow (const juce::String& title); juce::String trackName, ignoredName; bool nameIgnored() const { return useTrackName && planApplied && ignoredName.isNotEmpty() && ignoredName == trackName; } bool useTrackName = true, hostNamed = false; int namedSource() const { return useTrackName ? sourceFromName (trackName) : (int) srcUnknown; }
    static juce::StringArray presetNames(); void applyPreset (int i);
    std::atomic<float> outPeak { 0 };
    // CHECK: listening only. Never saved, and skipped while the host renders a file.
    enum Check { chkOff, chkMono, chkPhone, chkLaptop, chkCar, chkClub, chkSides, chkBand, kChecks }; std::atomic<int> check { 0 }; static juce::StringArray checkNames();

    // one-click and EQ match
    enum Cap { capIdle, capArmed, capRec, capThink }; enum CapKind { kindOneClick, kindReference, kindMatch };
    std::atomic<int> cap { capIdle }, capPos { 0 }; int capLen = 0, capKind = 0; double capStart = 0, capMax = 7.0;
    void startCapture (int kind); void finishCapture(); void cancelCapture() { cap = capIdle; message = "Cancelled."; ++uiRev; }
    Plan plan; int sourceOverride = 0; bool matchLimited() const { return engine.matchLimited; } juce::String message { "Play the track, then press the button. It listens for 7 seconds." }; int uiRev = 0; std::vector<float> refThird;
    void applyPlan (float amount); bool planApplied = false;
    void runAnalysisBlocking (int kind);           // used by the worker and by tests
    void pumpForTest() { timerCallback(); }

    // MIDI map: channel-agnostic (Live collapses channels)
    std::atomic<int> ccMap[128], noteMap[128], learnTarget { -1 }, lastCc { -1 }, learnedFlash { 0 };
    void clearMap(); void miniLabMap(); void forget (int); juce::String mapLabel (int) const; void saveDefaultMap() const; bool loadDefaultMap();
    void doAction (int t);

    Engine engine; Ring pre, post, keyRing; std::atomic<float> grHist[1024], lvHist[1024]; std::atomic<int> histPos { 0 }; std::atomic<bool> keyActive { false };
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
private:
    std::atomic<float>* raw[kNumParams] {}; std::atomic<float> pending[kNumTargets]; std::atomic<int> actions[8]; std::atomic<int> encDelta { 0 };
    std::vector<float> capL, capR, capKL, capKR; float lastAmount = 100; double sr = 48000; bool prepared = false;
    void timerCallback() override; void checkConfig(); void handleMidi (const juce::MidiMessage&);
    std::unique_ptr<juce::Thread> worker; std::atomic<bool> workDone { false }; Plan workPlan; Analysis workAn; std::vector<FitBand> workFit; std::vector<float> workCur; int workNamed = srcUnknown; juce::String workName; std::vector<float> wl, wr; int lastRunPos = 0; double lastRunTime = 0; std::atomic<int> blockCount { 0 };
    void collectWork();
    std::vector<float> zl, zr; SecList chkSec[3]; BQ chkSt[3][2][kMaxSec]; int chkLast = 0; float chkFade = 0; void runCheck (float* l, float* r, int n);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TrivetProcessor)
};
