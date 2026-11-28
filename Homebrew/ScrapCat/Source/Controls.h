#pragma once
#include <juce_core/juce_core.h>
#include <atomic>

// Host parameters. New ones go just before kNumParams, so saved MIDI maps can be migrated (see MidiMap).
enum Param
{
    pCutoff,
    pRes,
    pAttack,
    pRelease,
    pColor,
    pBass,
    pSwing,
    pVolume,
    pSound,
    pKey,
    pScale,
    pDir,
    pPages,
    pArpOn,
    pArpX,
    pArpY,
    pDlyOn,
    pDlyX,
    pDlyY,
    pDckOn,
    pDckX,
    pDckY,
    pSync,
    pKeyPads,
    pSynthOn,
    pPattern,
    pChain,
    pMaster,
    pFxOn,
    pFxCore,
    pFxShared,
    pSampleLevel,
    pPadTarget,
    pUnfold,
    pKeyMatch,
    kNumParams
};
constexpr int kParamsV1 = 25, kParamsV2 = 27;      // how many there were in earlier versions

constexpr int kLoot = 4, kNumChordPads = 16, kNumPatterns = 16, kNumFxSlots = 6, kNumSamplePads = 16;

// Things a controller can move or trigger besides the parameters. Append only.
enum Target
{
    tXyX = kNumParams,
    tXyY,
    tEncPad,
    tPlay,
    tRec,
    tRoll,
    tEquip,
    tFxNext,
    tLoot0,
    tPad0 = tLoot0 + kLoot,
    tPat0 = tPad0 + kNumChordPads,
    tPatPrev = tPat0 + kNumPatterns,
    tPatNext,
    tChainAdd,
    tUndo,
    tRedo,
    tFxTrigger0,
    tFxAmount0 = tFxTrigger0 + kNumFxSlots,
    tRigPrev = tFxAmount0 + kNumFxSlots,
    tRigNext,
    tSample0,
    kNumTargets = tSample0 + kNumSamplePads
};

inline bool inRange (int t, int first, int count)
{
    return t >= first && t < first + count;
}
inline bool isChordPad (int t)
{
    return inRange (t, tPad0, kNumChordPads);
}
inline bool isSamplePad (int t)
{
    return inRange (t, tSample0, kNumSamplePads);
}
inline bool isFxTrigger (int t)
{
    return inRange (t, tFxTrigger0, kNumFxSlots);
}
inline bool isFxAmount (int t)
{
    return inRange (t, tFxAmount0, kNumFxSlots);
}
inline bool isHeld (int t)
{
    return isChordPad (t) || isSamplePad (t) || isFxTrigger (t);
}      // press and release both matter
inline bool isContinuous (int t)
{
    return t < kNumParams || t == tXyX || t == tXyY || isFxAmount (t);
}

extern const char* const kParamIds[kNumParams];
extern const char* const kParamNames[kNumParams];
juce::String targetName (int target);

// Which control each MIDI CC and note drives. Channel-agnostic, because Live merges channels.
class MidiMap
{
public:
    MidiMap() { clear(); }
    std::atomic<int> cc[128], note[128];
    std::atomic<int> learning { -1 }, lastCc { -1 }, learnedCount { 0 };

    void clear();
    void loadMiniLab();
    void forget (int target);
    bool learnCc (int number);      // true if this message was used for learning
    bool learnNote (int number);
    juce::String label (int target, bool lowKeysPlayPads, bool padsPlaySamples) const;

    void saveDefault() const;
    bool loadDefault();
    juce::String ccText() const;
    juce::String noteText() const;
    void fromText (const juce::String& ccs, const juce::String& notes, int version);
    static constexpr int kVersion = 3;

private:
    bool learn (std::atomic<int>& slot);
};
