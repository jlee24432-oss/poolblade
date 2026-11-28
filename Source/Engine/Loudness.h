// How loud something sounds to people (ITU-R BS.1770), how wide it is, and where its sound is.
#pragma once
#include "Engine/Assets.h"
#include <array>
#include <deque>

namespace lb
{
constexpr int kMixBands = 8;
const char* mixBandName (int);
using MixBands = std::array<float, kMixBands>;      // dB, against each other: they add up to nothing

class LoudnessMeter
{
public:
    void prepare (double rate);
    void reset();
    void add (const float* l, const float* r, int n);
    double momentary() const { return over (4); }       // the last 0.4 s; -100: silence
    double shortTerm() const { return over (30); }      // the last 3 s
    double integrated() const;                          // all of it, quiet places left out
    float peakDb() const;                               // the highest sample
    float correlation() const;                          // 1 mono, 0 wide, below: cancels in mono
    float lowCorrelation() const;                       // the same below 120 Hz
    MixBands bands() const;
    double seconds() const { return rate > 0 ? (double) count / rate : 0; }

private:
    double over (int steps) const;
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double run (double x)
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    double rate = 48000;
    Biquad shelf[2], high[2], split[kMixBands - 1][2], upper[kMixBands - 1][2];
    double low[2] {}, sum = 0;
    int inStep = 0, step = 4800;
    juce::int64 count = 0;
    std::deque<double> steps;      // mean squares of tenths of a second: the last three seconds
    std::vector<int> blocks;       // how many of 0.4 s at each tenth of a decibel
    std::vector<double> energy;
    float peak = 0;
    double ll = 0, rr = 0, lr = 0, bl = 0, br = 0, blr = 0, band[kMixBands] {};
};

struct MixFactsHeard
{
    double lufs = -100;
    float peak = -100, width = 1, lowWidth = 1;
    MixBands bands {};
    double loudest = 0;      // seconds: where its loudest half minute begins
};
MixFactsHeard hearMix (const AudioAsset&);      // slow
// Plain words about a mix, the most important first; with a reference, against it.
juce::StringArray mixAdvice (const MixFactsHeard& mine, const MixFactsHeard* reference);
}
