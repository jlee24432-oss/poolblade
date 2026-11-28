// Engine/MediaEncoder.h with no system behind it: no MP3 or M4A is written, and nothing beyond what JUCE reads is read.
#include "Engine/MediaEncoder.h"

namespace lb
{
juce::AudioBuffer<float> decodeMedia (const juce::File&, double&, juce::int64) { return {}; }

juce::Result encodeMedia (const juce::AudioBuffer<float>&, double, const juce::File&, int)
{
    return juce::Result::fail ("Writing MP3 and M4A is not on this system yet. WAV works.");
}
}
