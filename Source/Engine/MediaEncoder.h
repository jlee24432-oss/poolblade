// MP3 and AAC through the encoders Windows already has.
#pragma once
#include <juce_audio_basics/juce_audio_basics.h>

namespace lb
{
// kbps is a wish; the nearest rate the encoder offers is used. The file's extension decides the kind: mp3 or m4a.
// Reads whatever Windows can (M4A, AAC, WMA, the sound of an MP4), as stereo. Empty when it cannot.
juce::AudioBuffer<float> decodeMedia (const juce::File&, double& rate, juce::int64 maxFrames);

juce::Result encodeMedia (const juce::AudioBuffer<float>&, double rate, const juce::File&, int kbps);
}
