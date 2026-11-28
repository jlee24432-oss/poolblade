// Things that move other things by themselves.
#pragma once
#include "Core/Model.h"

namespace lb
{
constexpr int kModRates = 14;
double modRateBeats (int index);      // how long one round takes
juce::String modRateName (int index);

// -1..1, or 0..1 when it only goes up. level: for followers, the loudness they follow, 0..1.
float modValue (const Modulator&, double beat, double seconds, float level);
Modulator newModulator (Modulator::Kind, const juce::String& name);
juce::String modKindName (Modulator::Kind);
}
