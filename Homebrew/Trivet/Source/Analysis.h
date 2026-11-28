#pragma once
#include "Engine.h"

enum Source { srcAuto, srcKick, srcBass, srcPerc, srcHats, srcDrums, srcVocal, srcMelodic, srcPad, srcMix, srcUnknown, kNumSources };
extern const char* const kSourceNames[kNumSources];

constexpr int kThirds = 30;                                  // 20 Hz .. 16 kHz
inline double thirdHz (int i) { return 20.0 * std::pow (2.0, i / 3.0); }

struct Resonance { double f, excess, persist; };
struct Analysis
{
    bool ok = false; juce::String error;
    double fs = 48000, seconds = 0, lufs = -100, peak = -100, crest = 0, lra = 0, corr = 1, sideRel = -100, lowSideRel = -100;
    double third[kThirds] {}, smooth[kThirds] {}, share[6] {}, slope = 0, onsets = 0, sustain = 0, voiced = 0, f0 = 0, f0var = 0, flat = 0, sib = 0, tail = 0, lowEdge = 20, rumble = -100, centroid = 0, dominant = 100;
    int clipped = 0; std::vector<Resonance> res;
    static constexpr int kFeat = 41; double feat[kFeat] {}; double vocalProb = 0, mixProb = 0, typeProb[9] {};      // level-independent features for the vocal classifier
    double score[kNumSources] {}; int source = srcUnknown, ruleSource = srcUnknown, nameHint = 0; double confidence = 0;      // nameHint: 0 none, 1 used, 2 vetoed by the sound
};
juce::String trackFromTitle (const juce::String& windowTitle); // "TRIVET/Vocal 1" gives "Vocal 1"
int sourceFromName (const juce::String& trackName);          // srcUnknown when the name says nothing clear
void applyNameHint (Analysis&, int named);                   // the name leads, the sound can veto
Analysis analyse (const float* L, const float* R, int n, double fs);

struct FitBand { int shape; double f, g, q; };
// fits at most maxBands parametric bands to a target curve (dB at log-spaced hz)
std::vector<FitBand> fitBands (const std::vector<double>& hz, const std::vector<double>& db, int maxBands, double fs);

struct Note { juce::String what, why; };
struct Plan
{
    bool valid = false; std::vector<float> neutral, target; std::vector<Note> notes; juce::StringArray warnings; int source = srcUnknown; double confidence = 0, safety = 1; juce::String summary;
    float value (int i, float amount) const
    {
        const auto& d = pdef (i);
        if (d.type != 'F') return amount > 0.001f ? target[(size_t) i] : neutral[(size_t) i];
        return juce::jlimit (d.lo, d.hi, neutral[(size_t) i] + (target[(size_t) i] - neutral[(size_t) i]) * amount);
    }
};
bool planTouches (int param);                                // routing, latency, trims etc. are never changed by the one-click
Plan makePlan (const Analysis&, const float* L, const float* R, int n, const float* current, int sourceOverride);
