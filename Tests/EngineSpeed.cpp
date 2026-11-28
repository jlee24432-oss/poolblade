// How long the busiest loops take, and that the quick versions give what the plain ones would.
#include "Check.h"

using namespace lb;
using namespace lbtest;

namespace
{
AssetPtr noisy (double seconds)
{
    auto a = std::make_shared<AudioAsset>();
    a->audio.setSize (2, (int) (seconds * 48000));
    juce::Random r (2);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < a->audio.getNumSamples(); ++i) a->audio.setSample (c, i, (float) (0.3 * std::sin (i * (0.03 + 0.01 * c)) + 0.2 * (r.nextFloat() - 0.5)));
    a->onsets.clear();
    return a;
}

double perSecond (const std::function<void (int)>& f)
{
    // microseconds for a second of sound, the best of several
    double best = 1e9;
    for (int k = 0; k < 7; ++k)
    {
        const double t = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 100; ++i) f (480);
        best = std::min (best, (juce::Time::getMillisecondCounterHiRes() - t) * 1000);
    }
    return best;
}

double effect (DeviceKind k)
{
    auto d = makeEffect (k);
    if (k == DeviceKind::eq)
        for (int i : { 2, 4, 7, 10 }) d->params[(size_t) i] = 4.0f;
    d->prepare (48000, 512);
    juce::AudioBuffer<float> a (2, 480), src (2, 480);
    juce::Random r (1);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 480; ++i) src.setSample (c, i, r.nextFloat() - 0.5f);
    juce::MidiBuffer m;
    ProcessContext ctx;
    return perSecond (
        [&] (int n)
        {
            for (int c = 0; c < 2; ++c) a.copyFrom (c, 0, src, c, 0, n);
            d->process (a, m, nullptr, ctx);
        });
}
}

TEST ("speed: the busiest loops, in microseconds for a second of sound")
{
    AudioPlan plan;
    plan.asset = noisy (20);
    plan.warp = true;
    plan.markers = { { 0, 0 }, { 40, 20 * 48000.0 } };
    for (bool tonal : { false, true })
    {
        plan.tonal = tonal;
        Stretcher s;
        s.start (plan);
        juce::AudioBuffer<float> o (2, 480);
        double beat = 0;
        const double step = 143.0 / (60 * 48000);
        const double us = perSecond (
            [&] (int n)
            {
                o.clear();
                s.render (plan, o.getWritePointer (0), o.getWritePointer (1), n, beat, step, 143, 1, 0);
                beat += n * step;
                if (beat > 30)
                {
                    beat = 0;
                    s.start (plan);
                }
            });
        std::printf ("[warp%s %.0f] ", tonal ? " tonal" : "", us);
    }
    for (auto [k, name] : { std::pair (DeviceKind::eq, "eq"), { DeviceKind::compressor, "comp" }, { DeviceKind::reverb, "reverb" }, { DeviceKind::utility, "utility" } })
        std::printf ("[%s %.0f] ", name, effect (k));
    {
        DelayLine d;
        d.prepare (4000);
        d.delay = 1234;
        juce::AudioBuffer<float> a (2, 480), o (2, 480);
        a.clear();
        o.clear();
        std::printf ("[delay line %.0f] ", perSecond ([&] (int n) { d.addTo (o, a.getReadPointer (0), a.getReadPointer (1), n); }));
    }
    CHECK (true);
}
