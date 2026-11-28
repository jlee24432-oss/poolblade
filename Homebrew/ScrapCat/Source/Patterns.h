#pragma once
#include <juce_data_structures/juce_data_structures.h>
#include <array>
#include <atomic>
#include <vector>
#include "Chords.h"
#include "Effects.h"
#include "Sampler.h"
#include "SongAnalysis.h"

constexpr int kPads = 16, kSteps = 128, kPatterns = 16, kChain = 16, kAllSteps = kPatterns * kSteps, kPages = kSteps / 16;

// Everything the user programs: chord pads, sixteen patterns (chords, samples and effects), and the chain.
// The audio thread reads the atomics; only the message thread edits, saves and undoes.
class PatternBank
{
public:
    PatternBank();

    // ---- chords and steps; a step index is pattern * kSteps + page * 16 + cell
    std::atomic<uint32_t> pads[kPads];
    std::atomic<int> steps[kAllSteps], lens[kAllSteps], sampleSteps[kAllSteps];      // sampleSteps holds one bit per sample pad
    std::atomic<int> length[kPatterns];                                              // in pages of sixteen steps
    Chord padChord (int pad) const { return Chord::unpack (pads[pad].load()); }
    bool used (int pattern) const;
    bool hasChords (int pattern) const;

    // ---- chain
    std::atomic<int> chainPattern[kChain], chainRepeat[kChain], chainLength { 0 };
    int chainBars() const;

    struct Place
    {
        int pattern, index, block;      // block is -1 outside the chain
    };
    // Where a step of the song falls. A chain depends on the song position alone, so it always lands in the same place.
    Place locate (int64_t step, bool chain, int pattern, int64_t patternStart) const;

    // ---- effects, one rack per pattern
    std::atomic<float> rack[kPatterns][fx::kRackFields];
    fx::RackState rackState (int pattern) const;
    void setRack (int pattern, const fx::RackState&);

    // ---- sample pads
    std::array<song::Sample, kPads> samples;      // message thread only
    std::atomic<float> sampleGain[kPads];
    std::atomic<int> sampleSemitones[kPads];
    std::atomic<bool> sampleLoop[kPads];

    // ---- editing (message thread); each call is one undo step
    void clearPage (int pattern, int page, bool samplesOnly);
    void clearPattern (int pattern);
    void copyPattern (int pattern);
    void pastePattern (int pattern);
    bool canPaste() const { return ! clipboard.steps.empty(); }
    void chainAdd (int pattern);
    void chainRemove (int block);
    void chainMove (int block, int by);
    void chainSetRepeat (int block, int times);
    void chainClear();

    void pushUndo();
    bool undo();
    bool redo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }

    void save (juce::ValueTree&) const;
    void load (const juce::ValueTree&, int legacyPages);

private:
    struct Clipboard
    {
        std::vector<int> steps, lens, sampleSteps;
        fx::RackState rack;
        int length = 1;
    };
    struct Snapshot
    {
        std::vector<uint32_t> pads;
        std::vector<int> steps, lens, sampleSteps, length, chain, semitones, loops;
        std::vector<float> racks, gains;
        std::array<song::Sample, kPads> samples;
    };
    Snapshot snapshot() const;
    void restore (const Snapshot&);
    Clipboard clipboard;
    std::vector<Snapshot> undoStack, redoStack;
};
