// Pulls a voice to the notes of a key: the pitch is found, and whole periods of the voice are set closer together or further
// apart, so that its colour stays. And what hears which key a song is in.
#pragma once
#include "Engine/Device.h"
#include "Engine/KeyEar.h"

namespace lb
{
enum TuneParam
{
    kTuneKey,
    kTuneScale,
    kTuneSpeed,
    kTuneHuman,
    kTuneFlex,
    kTuneAmount,
    kTuneVibrato,
    kTuneVibratoRate,
    kTuneShift,
    kTuneFormant,
    kTuneRef,
    kTuneMix,
    kTuneNotes      // and eleven more: C to B, allowed or not
};
constexpr int kTuneScales = 8;
int tuneMask (int key, int scale);      // bit 0 = C

class Tune final : public Device
{
public:
    Tune();
    void prepare (double rate, int maxBlock) override;
    int latency() const override { return delay; }
    void reset() override;
    void process (juce::AudioBuffer<float>&, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override;
    // what it does now, for any thread; 0: nobody sings
    std::atomic<float> heard { 0 }, sung { 0 };

private:
    void detect();
    void grain();
    double refine (double mark, double period) const;
    float at (int c, juce::int64 i) const { return i < 0 || now - i >= size ? 0.0f : ring[c][(size_t) (i & (size - 1))]; }
    float read (int c, double p) const
    {
        const auto i = (juce::int64) std::floor (p);
        const auto f = (float) (p - (double) i);
        return at (c, i) + f * (at (c, i + 1) - at (c, i));
    }
    double rate = 48000;
    int delay = 1200, hop = 240, size = 1 << 15, small = 4;
    juce::int64 now = 0;
    std::vector<float> ring[2], out[2], low, window, diff;
    int lowAt = 0, lowCount = 0, sinceHop = 0;
    float lowSum = 0;
    double period = 0, outAt = 0, mark = 0, last3[3] {};
    bool voiced = false, marked = false;
    // what was found, until the sound it was found in comes out
    struct Look
    {
        bool voiced = false;
        double period = 0;
        float move = 0;
    };
    Look looks[16];
    int lookAt = 0, behind = 2;
    const Look& due() const { return looks[(size_t) ((lookAt - behind + 16) & 15)]; }
    void keep()
    {
        lookAt = (lookAt + 1) & 15;
        looks[(size_t) lookAt] = { voiced && period > 2, period, corr + bend };
    }
    float note = -1, corr = 0, bend = 0, held = 0, vibPhase = 0, mixNow = 1;
};
DevicePtr makeTune();

// ---- hearing a key
class SoundTap      // written by the audio thread, read by any
{
public:
    static constexpr int kSize = 1 << 22;
    void write (const float* const* x, int channels, int n)
    {
        if (! on.load (std::memory_order_acquire)) return;
        auto p = pos.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i, ++p)
            for (int c = 0; c < 2; ++c) ring[c][(size_t) (p & (kSize - 1))].store (x[std::min (c, channels - 1)][i], std::memory_order_relaxed);
        pos.store (p, std::memory_order_release);
    }
    void start();      // message thread
    void stop() { on = false; }
    bool isOn() const { return on; }
    juce::AudioBuffer<float> last (int frames) const;
    juce::int64 heard() const { return pos; }

private:
    std::atomic<bool> on { false };
    std::atomic<juce::int64> pos { 0 };
    std::unique_ptr<std::atomic<float>[]> ring[2];
};
struct KeyPart
{
    double from = 0, to = 0;      // seconds
    int key = -1;
    bool minor = false;
    float sure = 0;
};
struct KeyHeard
{
    HeardKey key;
    double ref = 440, bpm = 0, seconds = 0;
    std::vector<KeyPart> parts;      // where it changes; one when it does not
};
KeyHeard hearSong (const AudioAsset&, bool parts);                // slow
juce::String noteName (int key);                                  // "F#"
int sayKey (const juce::StringArray& choices, int key);           // which of a plug-in's own words mean this note, or -1
int sayScale (const juce::StringArray& choices, bool minor);      // and major or minor
}
