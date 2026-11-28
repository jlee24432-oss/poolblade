#pragma once
#include "LoopbladeLink.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include "Chords.h"
#include "Controls.h"
#include "Effects.h"
#include "Limiter.h"
#include "Patterns.h"
#include "Sampler.h"
#include "SongLibrary.h"
#include "Synth.h"

// Glues the modules together: transport, sequencing, MIDI, parameters and saved state.
class ScrapCatProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    ScrapCatProcessor();
    ~ScrapCatProcessor() override;

    // ---- AudioProcessor
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "SCRAPCAT"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 6.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- parameters
    juce::AudioProcessorValueTreeState apvts;
    lblink::Inbox lbInbox;      // what Loopblade sends: a song to take apart
    juce::RangedAudioParameter* par[kNumParams] {};
    float val (int p) const { return raw[p]->load(); }
    int ival (int p) const { return juce::roundToInt (raw[p]->load()); }
    bool on (int p) const { return raw[p]->load() > 0.5f; }
    void setNorm (int p, float normalised);       // message thread, tells the host
    static float masterGain (float control);      // 0.8 is unity, full is about +6 dB

    // ---- modules
    PatternBank bank;
    MidiMap midi;
    SongLibrary library;
    fx::Rack rack;
    smp::Player player;
    Synth synth;

    // ---- actions (message thread)
    void doAction (int target);
    void pressPad (int pad, bool down);
    void pressSample (int pad, bool down);
    void holdFx (int slot, bool down);
    void preview (Chord);
    void setPadChord (int pad, Chord);
    void deal (int deck);

    void roll();      // suggests chords that could follow the selected pad
    void audition (int card);
    void equip();

    int pattern() const { return juce::jlimit (0, kPatterns - 1, ival (pPattern)); }
    int cellAt (int page, int cell) const { return pattern() * kSteps + page * 16 + cell; }
    void selectPattern (int p) { setNorm (pPattern, (float) ((p + kPatterns) % kPatterns) / (float) (kPatterns - 1)); }
    bool chainActive() const { return on (pChain) && bank.chainLength > 0; }
    int fxPattern() const { return on (pFxShared) ? 0 : pattern(); }      // whose rack is being edited
    void setFx (int slot, int field, float value);
    void setFxStrip (int field, float value);
    void loadRig (int rig);
    void stepRig (int by);
    int shownRig() const { return fx::findRig (bank.rackState (fxPattern()), currentRig); }      // -1 when the user built it
    std::atomic<int> currentRig { 0 };

    void loadSong (const juce::File&);      // the one click: split, find, deal and unfold
    void cancelSong();
    void dealSong();
    void nextSample (int pad);
    void undo();
    void redo();
    std::shared_ptr<const LoadedSong> currentSong() const;
    int keyShift() const;      // semitones that bring the song into the plugin's key; safe on any thread
    bool songBusy() const { return library.busy(); }

    juce::String chordName (Chord c) const { return juce::String (kNoteNames[(c.root + ival (pKey)) % 12]) + kTypes[c.type].name; }
    int rarity (Chord c) const { return c.rarity (ival (pScale)); }
    bool inKey (Chord c) const { return c.inScale (ival (pScale)); }
    juce::File writeMidiFile() const;

    // ---- shared with the display
    std::atomic<uint32_t> loot[kLoot], shown { 0 }, lootFrom { 0 };
    std::atomic<int> lootFit[kLoot], lootSel { -1 }, selPad { 0 }, selSample { 0 };
    std::atomic<bool> run { false }, rec { false }, running { false };
    std::atomic<int> playCell { -1 }, playPattern { 0 }, playBlock { -1 }, xyMode { 0 }, xp { 0 }, hits { 0 }, hitPad { -1 }, midiCount { 0 };
    std::atomic<bool> padDown[kPads];
    std::atomic<uint64_t> noteBits[2];
    std::atomic<double> bpmShown { 120 };
    std::atomic<float> outLevel[2];
    std::atomic<int> fxHeld { 0 };

private:
    // ---- message thread
    void timerCallback() override;
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void rebuildClips();
    void unfoldPatterns (bool separated);
    std::atomic<float>* raw[kNumParams] {};
    std::shared_ptr<const LoadedSong> songNow;
    void setSong (std::shared_ptr<const LoadedSong>);
    juce::CriticalSection songLock;       // never taken on the audio thread
    std::atomic<int> songKey { -1 };      // key + 12 if minor; -1 without a song
    juce::String songFolder;
    bool dealWhenLoaded = false;
    int lastPages = 0, previewTicks = 0;
    juce::ThreadPool clipBuilder { 1 };
    std::atomic<int> clipGeneration { 0 };

    // ---- events from the message thread to the audio thread
    struct Event
    {
        enum Kind
        {
            pad,
            sample,
            previewOn,
            previewOff
        } kind;
        int index;
        bool down;
        uint32_t chord;
    };
    juce::AbstractFifo fifo { 256 };
    Event events[256] {};
    void push (Event);

    // ---- controller moves queued by the audio thread for the message thread
    std::atomic<float> pending[kNumTargets];
    std::atomic<int> actions[kNumTargets];
    std::atomic<int> encoder { 0 };

    // ---- audio thread
    struct Slot      // a chord that is sounding
    {
        bool on = false, direct = false;
        int size = 0, notes[6] {}, bass = -1;
        float velocity = 0.8f;
    };
    static constexpr int kSeqSlot = kPads, kPreviewSlot = kPads + 1;

    void handleMidi (const juce::MidiMessage&, int pos);
    void handleCc (int number, int value, int pos);
    void handleNote (int note, bool down, float velocity, int pos);
    void controlPressed (int target, bool down, float velocity, int pos);
    void drainEvents();
    void slotOn (int slot, Chord, float velocity, int pos);
    void slotOff (int slot, int pos);
    void setSlotDirect (Slot&, bool direct, int pos);
    void pushPad (int pad, bool down, float velocity, int pos);
    void pushSample (int pad, bool down, float velocity);
    int recordingCell() const;
    void noteOn (int note, float velocity, bool bass, int pos);
    void noteOff (int note, bool bass, int pos);
    void allOff (int pos);
    void tickSequencer (int pos);
    void tickArp (int pos);
    void renderChunk (float* left, float* right, int n);
    void refreshNoteBits();
    SynthSettings synthSettings() const;

    double sampleRate = 44100, ppq = 0, freePpq = 0, bpm = 120;
    bool isRunning = false, wasRunning = false, wasArp = false, liveChain = false, arpWasEmpty = true;
    int64_t curStep = -1, sequencerOff = 0, arpIndex = -1, patternStart = 0;
    int livePattern = 0, arpNote = -1, arpCount = 0, rackPattern = -1, sampleShift = 0;
    fx::RackState rackState;
    Slot slots[kPads + 2];
    int noteRefs[2][128] {};      // chord notes and bass notes are counted separately
    int heldLead[128] {};
    int recordStart[kPads] {}, recordCell[kPads] {};
    juce::MidiBuffer midiOut;
    float masterSmooth = 1;
    Limiter limiter;
    juce::Random lootRandom, arpRandom;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScrapCatProcessor)
};
