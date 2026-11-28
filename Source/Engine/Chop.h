// Cutting recordings up, and finding what in them is worth using.
#pragma once
#include "Engine/Assets.h"

namespace lb
{
constexpr int kMostCuts = 128;

// All in seconds, ascending, the first at the start of the region.
std::vector<double> cutsAtHits (const AudioAsset&, double from, double to, float sensitivity);      // 0 only the strongest .. 1 every one
std::vector<double> cutsAtBeats (double from, double to, double bpm, double beats);
std::vector<double> cutsEqual (double from, double to, int parts);
double toQuiet (const AudioAsset&, double seconds, double within = 0.004);      // the nearest place where a cut does not click

struct Part
{
    double from = 0, to = 0;      // seconds
    int bars = 1;
    float score = 0;      // 0..1
};
// Stretches that loop well and have something going on, best first; they do not overlap much.
std::vector<Part> bestParts (const AudioAsset&, double bpm, int most = 8);

struct KeyGuess
{
    int key = -1;      // 0 = C
    bool minor = false;
    float sure = 0;
};
KeyGuess guessKey (const AudioAsset&, double from, double to);
// Keys that sound well with one: itself, its relative, a fifth up and down.
bool keysFit (int a, bool aMinor, int b, bool bMinor);
}
