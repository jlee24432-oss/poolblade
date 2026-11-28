// Takes a finished recording apart: vocals, drums, bass and the rest. Not real time; call it from a background thread.
#pragma once
#include <array>
#include <functional>
#include <juce_audio_basics/juce_audio_basics.h>
#include <memory>

namespace lb
{
enum class Stem
{
    vocals,
    drums,
    bass,
    other,
    count
};
const char* stemName (Stem);

struct Separated
{
    std::array<juce::AudioBuffer<float>, (size_t) Stem::count> stems;      // at 44.1 kHz; added together they are the recording again
    juce::AudioBuffer<float> instrumental;                                 // drums, bass and the rest
    juce::String engine;                                                   // what did the work, in words
    juce::String error;
    bool ok() const { return error.isEmpty(); }
};

struct SeparateOptions
{
    bool four = true;      // false: vocals and instrumental only
    bool useGpu = true;
    juce::File fourModel;                                   // without it drums, bass and the rest are estimated
    int way = 0;                                            // how the two are put together; for measuring
    juce::File model;                                       // the network; without it there are no vocals
    std::function<bool (float, const char*)> progress;      // false stops it
};

constexpr double kStemRate = 44100;
juce::File bundledStemModel();      // beside the program
juce::File bundledFourModel();

Separated separate (const juce::AudioBuffer<float>&, double rate, const SeparateOptions&);

// The parts of it, for tests.
class StemFft      // 5120 points: five times 1024
{
public:
    static constexpr int kSize = 5120, kBins = kSize / 2 + 1;
    StemFft();
    ~StemFft();
    void forward (const float* in, float* re, float* im);             // kSize in, kBins out
    void inverse (const float* re, const float* im, float* out);      // scaled so that it undoes forward

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
// drums and bass out of music without voices
void splitInstrumental (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& drums, juce::AudioBuffer<float>& bass, juce::AudioBuffer<float>& other,
                        const std::function<bool (float)>& progress);
}
