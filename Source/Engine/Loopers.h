// The two devices that repeat sound: a looper to play into, and one that catches and repeats slices.
#pragma once
#include "Engine/Device.h"

namespace lb
{
class Looper final : public Device
{
public:
    enum State
    {
        stopped,
        recording,
        playing,
        overdubbing
    };
    enum Press      // Device::pressed, as bits; from the window
    {
        pressMain = 1,
        pressStop = 2,
        pressUndo = 4,
        pressClear = 8
    };
    static constexpr double kMost = 64;      // seconds
    Looper();
    void prepare (double rate, int) override;
    void reset() override;      // what was recorded stays
    void process (juce::AudioBuffer<float>&, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override;

    // message thread: what is in it now. Empty while something is being recorded.
    juce::AudioBuffer<float> copy() const;
    int getState() const { return shown.load (std::memory_order_relaxed); }
    float getPlace() const { return place.load (std::memory_order_relaxed); }      // 0..1 round the loop
    double getSeconds() const { return rate > 0 ? length.load (std::memory_order_relaxed) / rate : 0; }
    bool isWaiting() const { return waiting.load (std::memory_order_relaxed); }      // for the next beat or bar

private:
    void enter (int state);
    void request (int state);
    float read (int c, int i) const { return undone[pass[(size_t) i]] != 0 ? before.getReadPointer (c)[i] : buf.getReadPointer (c)[i]; }
    float readAt (int c, double pos) const;
    juce::AudioBuffer<float> buf, before;      // before: as it was ahead of the last overdub to touch a sample
    std::vector<juce::uint16> pass;            // which overdub touched it last
    std::vector<juce::uint8> undone;           // by overdub
    double rate = 48000, pos = 0, recordBeats = 0;
    int state = stopped, wanted = -1, capacity = 0, lastParam = 0, written = 0, target = 0;
    juce::uint16 current = 0;
    bool undoWas = false, clearWas = false;
    float in = 0, out = 0, dry = 1, stepIn = 0.01f, gain = 1;
    std::atomic<int> length { 0 }, shown { stopped };
    std::atomic<float> place { 0 };
    std::atomic<bool> waiting { false };
};

DevicePtr makeBeatRepeat();
}
