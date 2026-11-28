// What the computer is playing, apart from Loopblade itself: a browser, a player, anything. Kept for the last minutes.
#pragma once
#include <atomic>
#include <juce_audio_basics/juce_audio_basics.h>
#include <mutex>
#include <thread>
#include <vector>

namespace lb
{
// The last minutes of something, and parts of it by its own time.
class SoundMemory
{
public:
    static constexpr int kRate = 48000;
    explicit SoundMemory (double seconds = 300);
    void add (const float* interleaved, int frames);      // null: silence
    juce::int64 end() const;                              // frames since the beginning
    juce::int64 start() const;                            // the oldest that is still kept
    juce::AudioBuffer<float> get (juce::int64 from, juce::int64 to) const;
    void peaks (juce::int64 from, juce::int64 to, std::vector<float>& lowHigh, int count) const;
    float takePeak() { return peak.exchange (0); }
    juce::int64 quietFor() const;      // frames of silence up to now
    void clear();

private:
    mutable std::mutex lock;
    std::vector<float> ring;      // interleaved
    juce::int64 total = 0, lastSound = 0;
    int size = 0;
    std::vector<float> coarse;      // lowest and highest of every 256 frames
    std::atomic<float> peak { 0 };
};

class Loopback
{
public:
    ~Loopback();
    juce::String start();      // an error, or empty. Blocks for a moment
    void stop();
    bool isOn() const { return on; }
    juce::String error() const;
    SoundMemory memory;

private:
    void run();
    std::thread thread;
    std::atomic<bool> quit { false }, on { false };
    std::atomic<int> started { 0 };      // 1 running, -1 failed
    mutable std::mutex lock;
    juce::String problem;
};
}
