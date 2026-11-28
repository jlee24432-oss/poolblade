#pragma once
#include "LoopbladeLink.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Engine.h"
#include "Library.h"
#include <atomic>
#include <array>

namespace p12
{
struct Note { int tick = 0; int len = kTicksPer16; float vel = 1.0f; int pad = 0; int semis = 0; };
struct FaderPt { int step = 0; float v = 0.5f; };

struct Pattern
{
    int bars = 1;
    std::vector<Note> notes;               // sorted by tick
    std::vector<FaderPt> lanes[kPage1];    // recorded fader moves per param
    int lengthTicks() const { return bars * kTicksPerBar; }
    bool isEmpty() const;
    void clear();
    void insert (const Note& n);
};

struct Project
{
    Pattern pat[kGroups][kPatterns];
    int scene[kScenes][kGroups];
    int song[kSongMax];
    int songLen = 1;
    int curPat[kGroups];
    int curScene = 0;
    float params[kGroups][kPads][kParams];
    SamplePtr samples[kGroups][kPads];
    float groupLevel[kGroups], groupSend[kGroups], groupPitch[kGroups];
    float fader[kGroups][kPage1];          // 0.5 = neutral
    Project() { reset(); }
    void reset();
};

// CC map targets
enum CcTarget { ccNone = 0, ccVolume = 1, ccFader = 2, ccGroupLevel0 = 3, ccSoundParam0 = 10,
                ccKnobX = 40, ccKnobY = 41, ccEncSound = 42, ccEncPattern = 43, ccBpm = 44, ccSwing = 45,
                ccRandom = 46, ccUndo = 47, ccRedo = 48, ccFxX = 49, ccRecord = 50 };

// Undo snapshot of one group's current pattern + sounds
struct Snapshot
{
    int proj = 0, g = 0, pat = 0;
    Pattern pattern;
    float params[kPads][kParams];
    SamplePtr samples[kPads];
    float fxType = 0, fxX = 0, fxY = 0;
};
juce::String ccTargetName (int t);
} // namespace p12

class Punch12Processor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::Timer
{
public:
    Punch12Processor();
    ~Punch12Processor() override { stopTimer(); cancelPendingUpdate(); }

    // 8 host-visible "selected sound" parameters (MiniLab DAW-mode knobs + screen)
    static constexpr int kSoundMacros = 8;
    static int soundMacroParam (int i) { static const int m[] = { p12::pLevel, p12::pPitch, p12::pLpf, p12::pHpf, p12::pSend, p12::pAtk, p12::pRel, p12::pPan }; return m[i]; }
    static const char* soundMacroId (int i) { static const char* m[] = { "sLevel", "sPitch", "sLpf", "sHpf", "sSend", "sAtk", "sRel", "sPan" }; return m[i]; }
    static const char* soundMacroName (int i) { static const char* m[] = { "Level", "Pitch", "Low Pass", "High Pass", "FX Send", "Attack", "Release", "Pan" }; return m[i]; }
    std::atomic<bool> hostTempo { false };

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "PUNCH-12"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==========================================================================
    juce::AudioProcessorValueTreeState apvts;
    lblink::Inbox lbInbox;      // what Loopblade sends: a sound for a pad
    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    float param (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    void setParam (const char* id, float plainValue);

    // ---- project data: always access under `lock`
    juce::SpinLock lock;
    p12::Project& proj() { return *projects[(size_t) projIdx.load()]; }
    std::atomic<int> projIdx { 0 };
    void selectProject (int i);
    std::unique_ptr<juce::XmlElement> projectToXml (int i);
    void projectFromXml (int i, const juce::XmlElement& x);

    // ---- selection / modes shared with MIDI input
    std::atomic<int> selGroup { 0 }, selPad { 0 };
    std::atomic<bool> keysMode { false }, punchMode { false }, songMode { false };
    std::atomic<int> faderTarget { 0 }; // 0 = DJ filter, 1..12 = sound param (page 1)
    std::atomic<int> octave { 0 };

    // ---- transport / status (UI reads)
    std::atomic<bool> internalPlay { false }, recording { false }, quantize { true }, resetInternal { false };
    std::atomic<bool> playingNow { false };
    std::atomic<float> displayBpm { 120.0f };
    std::atomic<int> curTick[p12::kGroups];
    std::atomic<int> songPos { 0 };
    std::atomic<unsigned> trigCount[p12::kGroups][p12::kPads];
    std::atomic<int> punch { -1 };
    std::atomic<float> punchAmount { 1.0f };
    std::atomic<int> voicesUsed { 0 };

    // ---- MIDI mapping / learn
    std::atomic<int> ccMap[128];
    std::atomic<int> learnTarget { -1 };
    std::atomic<int> lastCC { -1 }, lastCCVal { 0 };
    std::atomic<unsigned> midiActivity { 0 };
    std::atomic<int> lastNote { -1 }, lastNoteCh { 0 };
    std::atomic<float> pendingKnob[2]; // X/Y values from CC for the editor, <0 = none
    void resetCcMap();

    // ---- sampler
    enum SamplerState { smpIdle = 0, smpArmed, smpRecording, smpDone };
    std::atomic<int> samplerState { smpIdle }, samplerSource { 0 }; // 0 = input, 1 = resample
    std::atomic<int> samplerGroup { 0 }, samplerPad { 0 };
    std::atomic<float> inputPeak { 0.0f };
    std::atomic<int> recSamples { 0 };
    p12::SamplePtr takeRecording();
    double getSr() const { return sr; }

    // ---- UI operations
    void uiPadDown (int g, int p, float vel, int semis);
    void uiPadUp (int g, int p, int semis);
    void setFaderValue (float v);          // takes lock
    void setFaderValueLocked (float v);
    float faderDisplayValue();             // takes lock
    void clearPadNotes (int g, int p);
    void clearGroupPattern (int g);
    // Clear sequencers: groupMask bit g = group g. allPatterns = all 99 patterns (else current only).
    // resetLength = also set bars back to 1 and clear fader moves. Returns number of patterns cleared.
    int clearSequences (int groupMask, bool allPatterns, bool resetLength);

    // ---- pad tools (message thread, all undoable)
    void copyPadNotes (int g, int p);
    bool pastePadNotes (int g, int p);
    void copyPadSound (int g, int p);
    bool pastePadSound (int g, int p);
    bool reversePad (int g, int p);
    bool cropPad (int g, int p);
    void nudgePad (int g, int p, int ticks);
    void clearFaderMoves (int g);
    void resetGroupKit (int g);
    bool hasNoteClip() const { return noteClipValid; }
    bool hasSoundClip() const { return soundClipValid; }
    void correctTiming (int g);
    void doublePattern (int g);
    void commitScene();
    void selectScene (int s);
    void toggleStep (int g, int p, int cell);
    void chopPad (int g, int p, bool equal);
    void setSample (int g, int p, p12::SamplePtr s);
    p12::SamplePtr getSample (int g, int p);
    void resetSample (int g, int p);
    static int noteKey (int g, int p, int semis) { return (g << 12) | (p << 7) | juce::jlimit (0, 127, semis + 64); }
    float effectiveParam (int g, int p, int k); // locked by caller

    // ---- randomizer + undo/redo (message thread)
    enum RandomWhat { rndPattern = 0, rndSound = 1, rndFx = 2, rndKit = 3 };
    void pushUndo (int g);
    void randomize (int g, int what);
    bool swapPad (int g, int p, bool withUndo = true);   // replace with a similar sample from the library
    int padCategory (int g, int p);
    std::shared_ptr<p12::SampleLibrary> library;
    bool undo();
    bool redo();
    int undoDepth() const { return (int) undoStack.size(); }
    int redoDepth() const { return (int) redoStack.size(); }
    std::atomic<int> randomWhat { rndKit };   // what MIDI-triggered RANDOM does (follows UI mode)
    std::atomic<unsigned> randomCount { 0 }, undoCount { 0 };

private:
    void timerCallback() override;
    int macroG = -1, macroP = -1, macroProj = -1;
    float macroPushed[kSoundMacros] { -1, -1, -1, -1, -1, -1, -1, -1 };
    void handleAsyncUpdate() override;
    p12::Snapshot capture (int g);
    void restore (const p12::Snapshot& s);
    std::vector<p12::Snapshot> undoStack, redoStack;
    std::vector<p12::Note> noteClip;
    bool noteClipValid = false, soundClipValid = false;
    float soundClipParams[p12::kParams] {};
    p12::SamplePtr soundClipSample;
    p12::SamplePtr writeSampleToDisk (juce::AudioBuffer<float>& buf, double rate, const juce::String& prefix);
    std::atomic<int> pendingAction { 0 }; // bit 1 random, 2 undo, 4 redo (from MIDI)

    struct Ev { int off; int type; int g; int p; float vel; int semis; int len; };
    enum { evNoteOn, evClick, evFader, evNoteOff, evGroupSel, evPunchOn, evPunchOff };
    struct PendingOff { bool used = false; double left = 0; int key = 0; int midiCh = 0; int midiNote = 0; };
    struct RecPending { bool used = false; int key = 0; int g = 0; int pat = 0; int tick = 0; int pad = 0; int semis = 0; double startAbs = 0; };

    void handleMidiIn (juce::MidiBuffer& midi);
    void applyCc (int cc, int val);
    void trigger (int g, int p, float vel, int semis, int len, int off, juce::MidiBuffer& midiOut);
    void noteOff (int key, double absTick, int off, juce::MidiBuffer& midiOut);
    void recordHit (int g, int p, float vel, int semis, double absTick);
    void gatherGroup (int g, int patIdx, double localA, double span, double baseOff, double tps, int n);
    int sceneLenTicks (int sceneIdx);
    int songTotalTicks();
    void addPendingOff (double samples, int key, int midiCh, int midiNote);

    std::array<std::unique_ptr<p12::Project>, p12::kProjects> projects;
    p12::Voice voices[p12::kVoices];
    uint64_t voiceAge = 0;
    p12::MasterFx masterFx, masterFx2;
    p12::PunchFx punchFx;
    p12::DjFilter dj;
    juce::dsp::Compressor<float> masterComp;
    juce::AudioBuffer<float> sendBuf, inBuf, recBuf;
    double sr = 44100.0;
    double internalPpq = 0.0;
    int skipOnce[p12::kGroups][p12::kPads];
    PendingOff offs[256];
    RecPending recPend[32];
    float duckEnv = 0, duckMul = 0.999f;
    std::atomic<bool> killAll { false };

    juce::SpinLock uiLock;
    std::vector<Ev> uiEvents, events;
    std::vector<Ev> midiEvents;

    float clickEnv = 0, clickFreq = 1000, clickPh = 0;
    float volSmooth = 0.8f;
    double blockTickStart = 0, blockTps = 0;
    bool blockPlaying = false;
    int recPos = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Punch12Processor)
};
