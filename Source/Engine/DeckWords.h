// What a song is like, and what goes with it: keys, energy, parts.
#pragma once
#include "Engine/Decks.h"

namespace lb
{
juce::String openKey (int key, bool minor);                              // Open Key notation, 1d..12d and 1m..12m; empty: not known
juce::String keyWords (int key, bool minor);                             // "A minor"
int keyMatch (int key, bool minor, int other, bool otherMinor);          // 0..100; 85 and more sound well together
int shiftToMatch (int key, bool minor, int other, bool otherMinor);      // semitones for the other, as few as will do
int energyOf (const AudioAsset&);                                        // 1 calm .. 10 all out
std::vector<double> findParts (const AudioAsset&, const BeatGrid&);      // seconds: where something changes, at most as many as hot cues

struct MixFacts
{
    double bpm = 0;
    int key = -1;
    bool minor = false;
    int energy = 0;
};
int mixMatch (const MixFacts& playing, const MixFacts& next);      // 0..100
}
