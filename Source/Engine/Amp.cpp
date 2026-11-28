// An amplifier for guitars and basses: gate, two valve-like stages, tone controls and a loudspeaker.
#include "Engine/Biquad.h"
#include "Engine/Device.h"
#include <algorithm>
#include <juce_dsp/juce_dsp.h>

namespace lb
{
namespace
{
class Amp final : public Device
{
public:
    enum
    {
        model,
        gain,
        bass,
        middle,
        treble,
        presence,
        speaker,
        gate,
        level
    };
    Amp() { setKind (DeviceKind::amp); }
    void prepare (double r, int) override
    {
        rate = r;
        over = std::make_unique<juce::dsp::Oversampling<float>> (1, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
        over->initProcessing ((size_t) kMaxBlock);
        late = (int) std::lround (over->getLatencyInSamples());
        mono.setSize (1, kMaxBlock);
        last[0] = -1;
        reset();
    }
    int latency() const override { return late; }
    void reset() override
    {
        if (over) over->reset();
        for (auto* f : { &tight, &voice, &block, &toneB, &toneM, &toneT, &toneP, &cabH, &cabP, &cabL, &cabL2 }) f->clear();
        env = 0;
        open = 1;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        const int n = a.getNumSamples(), kind = juce::jlimit (0, 3, (int) p (model));
        bool changed = false;
        const float now[] = { (float) kind, p (bass), p (middle), p (treble), p (presence) };
        for (int i = 0; i < 5; ++i)
        {
            changed = changed || std::abs (now[i] - last[i]) > 0.01f;
            last[i] = now[i];
        }
        const bool low = kind == 3;
        if (changed)
        {
            const double big = rate * 4;
            tight.high (low ? 30 : kind == 2 ? 120 : 70, 0.7, rate);
            voice.peak (low ? 700 : 1100, 0.6, kind == 0 ? 1 : kind == 2 ? 8 : 5, rate);
            block.high (low ? 25 : 60, 0.7, big);
            toneB.shelf (low ? 90 : 130, p (bass), false, rate);
            toneM.peak (low ? 450 : 600, 0.7, p (middle), rate);
            toneT.shelf (low ? 2200 : 2800, p (treble), true, rate);
            toneP.peak (4200, 0.8, p (presence), rate);
            cabH.high (low ? 42 : 85, 0.8, rate);
            cabP.peak (low ? 110 : 2600, low ? 1.0 : 1.1, low ? 3 : 4.5, rate);
            cabL.low (low ? 4200 : 5200, 0.9, rate);
            cabL2.low (low ? 5200 : 6200, 0.6, rate);
        }
        auto* m = mono.getWritePointer (0);
        const float shut = p (gate) <= -89.9f ? 0.0f : std::pow (10.0f, p (gate) / 20);
        const float fall = 1 - std::exp (-1 / (float) (0.06 * rate)), grip = 1 - std::exp (-1 / (float) (0.004 * rate));
        for (int i = 0; i < n; ++i)
        {
            float x = 0.5f * (a.getSample (0, i) + a.getSample (1, i));
            env = std::max (std::abs (x), env + fall * (std::abs (x) - env));
            // opens at once, and closes lower than it opened so that a fading note does not stutter
            const float goal = env > shut * (open > 0.5f ? 0.6f : 1.0f) ? 1.0f : 0.0f;
            open += (goal > open ? grip : fall) * (goal - open);
            x *= shut > 0 ? open : 1.0f;
            m[i] = voice.run (tight.run (x));
        }
        static constexpr float most[] = { 14, 90, 420, 40 };
        const float drive = 1 + std::pow (p (gain), 2.0f) * most[kind];
        juce::dsp::AudioBlock<float> b (mono.getArrayOfWritePointers(), 1, (size_t) n);
        auto up = over->processSamplesUp (b);
        auto* u = up.getChannelPointer (0);
        for (size_t i = 0; i < up.getNumSamples(); ++i)
        {
            // a little uneven, as valves are; the second stage only for the louder ones
            float x = u[i] * drive;
            x = x >= 0 ? std::tanh (x) : std::tanh (x * 0.8f) / 0.9f;
            x = block.run (x);
            if (kind == 1 || kind == 2) x = std::tanh (x * (kind == 2 ? 2.6f : 1.5f));
            u[i] = x;
        }
        over->processSamplesDown (b);
        const bool cab = p (speaker) > 0.5f;
        const float out = std::pow (10.0f, p (level) / 20) * 0.6f;
        for (int i = 0; i < n; ++i)
        {
            float x = toneP.run (toneT.run (toneM.run (toneB.run (m[i]))));
            if (cab) x = cabL2.run (cabL.run (cabP.run (cabH.run (x))));
            x *= out;
            a.setSample (0, i, x);
            a.setSample (1, i, x);
        }
    }

private:
    std::unique_ptr<juce::dsp::Oversampling<float>> over;
    juce::AudioBuffer<float> mono;
    ToneFilter tight, voice, block, toneB, toneM, toneT, toneP, cabH, cabP, cabL, cabL2;
    double rate = 48000;
    float last[5] { -1, 0, 0, 0, 0 }, env = 0, open = 1;
    int late = 0;
};
}

DevicePtr makeAmp()
{
    return std::make_shared<Amp>();
}
}
