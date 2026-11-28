// Instruments and effects as the engine sees them.
#pragma once
#include "Core/Model.h"
#include "Engine/Assets.h"
#include "Engine/Rt.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace lb
{
struct ProcessContext
{
    double rate = 48000, bpm = 120, beat = 0;
    int beatsPerBar = 4;
    bool playing = false, offline = false, loop = false, recording = false;
    double loopStart = 0, loopEnd = 0;
    juce::int64 sample = 0;
};

struct AutoEvent
{
    int at = 0, param = 0;
    float value = 0;
};

class Device
{
public:
    virtual ~Device() = default;
    Device()
    {
        partMidi.ensureSize (8192);
        allMidi.ensureSize (8192);
    }
    Device (const Device&) = delete;
    Device& operator= (const Device&) = delete;

    // message thread, while not being processed
    virtual void prepare (double rate, int maxBlock) = 0;
    virtual int latency() const { return 0; }
    // message thread, at any time: take over the model's values
    virtual void update (const DeviceModel& m, AssetPool&)
    {
        bypass.store (m.bypass, std::memory_order_relaxed);
        for (size_t i = 0; i < m.params.size() && i < params.size(); ++i) params[i].store (m.params[i], std::memory_order_relaxed);
    }
    // audio thread
    virtual void reset() = 0;
    virtual void process (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, const juce::AudioBuffer<float>* sidechain, const ProcessContext&) = 0;
    virtual void automate (int param, float norm)
    {
        if (param >= 0 && param < (int) params.size()) params[(size_t) param].store (info->params[(size_t) param].fromNorm (norm), std::memory_order_relaxed);
    }

    // Audio thread. The same as process, with parameters moving at exact samples: the block is cut where they do.
    virtual void processMoving (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, const juce::AudioBuffer<float>* sidechain, const ProcessContext& ctx,
                                const AutoEvent* events, int count)
    {
        const int n = audio.getNumSamples();
        allMidi.clear();
        for (int from = 0, e = 0; from < n;)
        {
            while (e < count && events[e].at <= from)
            {
                automate (events[e].param, events[e].value);
                ++e;
            }
            const int to = e < count ? std::min (n, events[e].at) : n;
            juce::AudioBuffer<float> part (audio.getArrayOfWritePointers(), audio.getNumChannels(), from, to - from);
            partMidi.clear();
            partMidi.addEvents (midi, from, to - from, -from);
            ProcessContext c = ctx;
            if (ctx.playing)
            {
                c.sample += from;
                c.beat += from * ctx.bpm / (60 * ctx.rate);
            }
            if (sidechain != nullptr)
            {
                // only read, whatever the type says
                float* pointers[2] = { const_cast<float*> (sidechain->getReadPointer (0)), const_cast<float*> (sidechain->getReadPointer (1)) };
                const juce::AudioBuffer<float> side (pointers, 2, from, to - from);
                process (part, partMidi, &side, c);
            }
            else
                process (part, partMidi, nullptr, c);
            allMidi.addEvents (partMidi, 0, to - from, from);
            from = to;
        }
        midi.swapWith (allMidi);
    }
    void run (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, const juce::AudioBuffer<float>* sidechain, const ProcessContext& ctx)
    {
        // how long it took, as a share of the time the block lasts: only a clock read and one store, nothing that waits
        const auto began = juce::Time::getHighResolutionTicks();
        if (moves == 0)
            process (audio, midi, sidechain, ctx);
        else
            processMoving (audio, midi, sidechain, ctx, moving, moves);
        const int n = audio.getNumSamples();
        if (n > 0 && ctx.rate > 0 && ! ctx.offline)
        {
            const double took = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - began), lasts = n / ctx.rate;
            const float share = (float) (took / lasts), was = load.load (std::memory_order_relaxed);
            // rises at once, falls slowly, so a spike can be seen
            load.store (share > was ? share : was + (share - was) * 0.02f, std::memory_order_relaxed);
        }
    }
    std::atomic<float> load { 0 };      // the share of each block's time it takes (1 = all of it), for the CPU meters
    // audio thread: what moves in the coming chunk
    static constexpr int kMostMoves = 96;
    AutoEvent moving[kMostMoves];
    int moves = 0;

    virtual void setOffline (bool) {}      // message thread, while stopped
    float p (int i) const { return params[(size_t) i].load (std::memory_order_relaxed); }
    std::atomic<bool> bypass { false };
    std::atomic<int> pressed { 0 };         // buttons of its panel, for those that have some
    std::atomic<float> activity { 0 };      // gain reduction in dB, for meters
    const KindInfo* info = nullptr;
    std::vector<std::atomic<float>> params;

protected:
    juce::MidiBuffer partMidi, allMidi;
    void setKind (DeviceKind k)
    {
        info = &kindInfo (k);
        params = std::vector<std::atomic<float>> (info->params.size());
        for (size_t i = 0; i < params.size(); ++i) params[i] = info->params[i].def;
    }
};
using DevicePtr = std::shared_ptr<Device>;

DevicePtr makeInstrument (DeviceKind);      // Instruments.cpp
DevicePtr makeEffect (DeviceKind);          // Effects.cpp
DevicePtr makeGrowl();                      // Growl.cpp
DevicePtr makeAmp();                        // Amp.cpp
DevicePtr makePedal (DeviceKind);           // Pedals.cpp
DevicePtr makeTen (DeviceKind);             // Ten.cpp
DevicePtr makeFxCore();                     // FxCore.cpp
DevicePtr makeTune();                       // Tune.cpp
}
