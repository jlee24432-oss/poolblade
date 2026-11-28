// Serrated Blade: Loopblade's own big synth. Where every one of its controls sits among the device's parameters, shared by the
// model, the engine and the blade. Original work: its tables, filters and sounds are made here.
#pragma once
#include "Core/Model.h"

namespace lb::ser
{
constexpr int kOscs = 3, kFilters = 2, kEnvs = 4, kLfos = 8, kMacros = 8, kSlots = 32, kRackFieldCount = 48, kLayers = 16;

enum OscField { oOn, oLevel, oPan, oOct, oSemi, oFine, oTable, oPos, oWarp, oWarpAmt, oUnison, oDetune, oBlend, oWidth, oPhase, oRand, oRoute, kOscFields };
enum SubField { sOn, sShape, sOct, sLevel, sPan, sRoute, kSubFields };
enum NoiseField { nOn, nType, nLevel, nPan, nColour, nRoute, kNoiseFields };
// the Rave generator: sixteen layers, each a sample played the way old rave samplers did
enum LayerField { yOn, yLevel, yPan, ySemi, yFine, yChannel, yLow, yHigh, yStart, yLoop, yLoopStart, yLoopEnd, yReverse, yDirty, yBits, yExpand, yExpandAmt, yA, yD, yS, yR,
                  yPitchEnv, yPA, yPD, yPS, yPR, yRoute, kLayerFields };
enum DelayField { dOn, dSync, dTime, dBeats, dFeedback, dVolume, dPong, dSpread, kDelayFields };
enum FilterField { fOn, fType, fCutoff, fRes, fDrive, fKey, fMix, kFilterFields };
enum EnvField { eAttack, eHold, eDecay, eSustain, eRelease, eCurve, kEnvFields };
enum LfoField { lShape, lRate, lSync, lMode, lPhase, lSmooth, lRise, kLfoFields };
enum VoiceField { vPoly, vMono, vLegato, vGlide, vBend, vVel, vLevel, vTune, kVoiceFields };
enum ArpField { aOn, aMode, aRate, aOct, aGate, aSwing, aLatch, kArpFields };
enum SlotField { mSource, mDest, mAmount, mAux, kSlotFields };

constexpr int osc (int i, int f) { return i * kOscFields + f; }
constexpr int kSub = kOscs * kOscFields;
constexpr int kNoise = kSub + kSubFields;
constexpr int kLayer0 = kNoise + kNoiseFields;
constexpr int layer (int i, int f) { return kLayer0 + i * kLayerFields + f; }
constexpr int kDelay0 = kLayer0 + kLayers * kLayerFields;
constexpr int kFilter0 = kDelay0 + kDelayFields;
constexpr int filter (int i, int f) { return kFilter0 + i * kFilterFields + f; }
constexpr int kFilterMode = kFilter0 + kFilters * kFilterFields;
constexpr int kEnv0 = kFilterMode + 1;
constexpr int env (int i, int f) { return kEnv0 + i * kEnvFields + f; }
constexpr int kLfo0 = kEnv0 + kEnvs * kEnvFields;
constexpr int lfo (int i, int f) { return kLfo0 + i * kLfoFields + f; }
constexpr int kMacro0 = kLfo0 + kLfos * kLfoFields;
constexpr int kVoice0 = kMacro0 + kMacros;
constexpr int kArp0 = kVoice0 + kVoiceFields;
constexpr int kFxOn = kArp0 + kArpFields;
constexpr int kFxMix = kFxOn + 1;
constexpr int kRack0 = kFxMix + 1;      // the rack's fields, in RackState's order
constexpr int kSlot0 = kRack0 + kRackFieldCount;
constexpr int slot (int i, int f) { return kSlot0 + i * kSlotFields + f; }
// Added later, after everything above so saved sounds and matrix choices keep their places.
// Each oscillator's way of making sound, and what the other ways need.
enum OscMode { modeTable, modeGranular, modeSpectral, modeMulti, kNumOscModes };
enum OscXField { xMode, xGrainSize, xGrainDensity, xGrainSpray, xGrainPitch, xGrainShape, xGrainSpeed, xGrainSpread,
                 xSpecShift, xSpecStretch, xSpecLow, xSpecHigh, xSpecOddEven, xSpecSmear, xSpecTilt, xSpecPhase, xMultiLoop, kOscXFields };
constexpr int kOscX0 = kSlot0 + kSlots * kSlotFields;
constexpr int oscX (int i, int f) { return kOscX0 + i * kOscXFields + f; }
constexpr int kEnvMode0 = kOscX0 + kOscs * kOscXFields;      // each envelope: from its knobs, or drawn
// the clip sequencer
constexpr int kClips = 8;
enum SeqField { qOn, qMode, qClip, qTranspose, kSeqFields };
constexpr int kSeq0 = kEnvMode0 + kEnvs;
// an equaliser and a three-band compressor after the voices
enum EqField { eqOn, eqLowCut, eqLowFreq, eqLowGain, eqMid1Freq, eqMid1Gain, eqMid1Q, eqMid2Freq, eqMid2Gain, eqMid2Q, eqHighFreq, eqHighGain, eqHighCut, kEqFields };
constexpr int kEq0 = kSeq0 + kSeqFields;
enum MbField { mbOn, mbLowX, mbHighX, mbDepth, mbTime, mbLowDown, mbLowUp, mbLowGain, mbMidDown, mbMidUp, mbMidGain, mbHighDown, mbHighUp, mbHighGain, mbOut, kMbFields };
constexpr int kMb0 = kEq0 + kEqFields;
constexpr int kFxOrder = kMb0 + kMbFields;
// playing: MPE (a channel a note, its own bend, pressure and slide)
constexpr int kMpeOn = kFxOrder + 1;
constexpr int kMpeBend = kMpeOn + 1;
constexpr int kNumParams = kMpeBend + 1;
inline constexpr int kLfoDrawn = 9;      // the LFO shape you draw yourself
extern const char* const kOscModeNames;
extern const char* const kFxOrderNames;

// Shapes drawn by hand, kept in the device's text as key=value lines (lfoDraw1, envDraw1):
// points "x:y:curve" joined by ';'. LFO x runs 0..1 over one cycle; envelope x is milliseconds, and "sus=N" marks
// the point held while the key is down.
struct DrawPoint
{
    float x = 0, y = 0, curve = 0;
};
struct DrawnShape
{
    std::vector<DrawPoint> points;
    int sustain = -1;
};
DrawnShape parseShape (const juce::String&);
juce::String shapeText (const DrawnShape&);
float shapeAt (const DrawnShape&, float x);      // y at x, between the points, bent by their curves
DrawnShape defaultLfoShape();
DrawnShape defaultEnvShape();
// A clip of the sequencer (clip1..clip8): "beats;start:length:key:velocity,..." with times in beats.
struct ClipNote
{
    double start = 0, length = 0.25;
    int key = 60;
    float velocity = 0.8f;
};
struct SeqClip
{
    double beats = 4;
    std::vector<ClipNote> notes;
};
SeqClip parseClip (const juce::String&);
juce::String clipText (const SeqClip&);
// a sample's file name says its note ("Piano C3.wav", "bass_A#1", "pad-60"); -1 when it does not
int noteInName (const juce::String& fileName);

// what can move things
enum Source
{
    srcOff,
    srcEnv1,
    srcLfo1 = srcEnv1 + kEnvs,
    srcMacro1 = srcLfo1 + kLfos,
    srcVelocity = srcMacro1 + kMacros,
    srcNote,
    srcModWheel,
    srcAftertouch,
    srcBend,
    srcRandom,
    srcSlide,      // MPE: up and down on the key (CC 74)
    srcNotePressure,      // MPE: how hard this one key is pressed
    kNumSources
};

inline constexpr int kNumTables = 14;      // built in; then one more: a file of your own
inline constexpr int kTableFile = kNumTables;
extern const char* const kTableNames;
extern const char* const kWarpNames;
extern const char* const kFilterNames;
extern const char* const kLfoShapes;
extern const char* const kSyncNames;
extern const double kSyncBeats[];      // index 0 (free) unused
extern const char* const kDelayBeatNames;
extern const double kDelayBeats[];
enum Warp { wOff, wSync, wBend, wPulse, wMirror, wFlip, wQuantize, wFm, wAm, wPhaseDistort, wFold, kNumWarps };
enum FilterType { ftLow12, ftLow24, ftHigh12, ftHigh24, ftBand, ftNotch, ftPeak, ftLadder, ftCombPlus, ftCombMinus, ftVowel, ftPhase, kNumFilterTypes };

std::vector<ParamInfo> makeParams();
// which parameters the matrix can move: its Dest choices, in order (choice 0 is Off)
const std::vector<int>& destinations();
juce::String sourceName (int);

// The sounds that come with it, as parameter values; names first.
struct Sound
{
    juce::String name, kind;
    std::vector<float> params;
    juce::String files;      // its drawn shapes and clips, as the device's text
};
const std::vector<Sound>& factorySounds();
// A sound to give to someone: its settings and every file it plays (layers, tables, samples, multisample folders) in one
// zip, .serratedshare. Unpacked into a folder of its own under 'into', with the paths pointing there.
bool packShared (const Sound&, const juce::File& target);
bool unpackShared (const juce::File& file, const juce::File& into, Sound& out);
std::vector<float> defaults();
}
