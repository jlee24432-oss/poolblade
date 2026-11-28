// The ten pedals.
#include "Check.h"
#include <juce_dsp/juce_dsp.h>

using namespace lb;
using namespace lbtest;

namespace
{
juce::AudioBuffer<float> through (Device& d, double seconds, double rate, const std::function<float (int)>& in, int block = 480)
{
    const int total = (int) (seconds * rate);
    juce::AudioBuffer<float> all (2, total);
    ProcessContext ctx;
    ctx.rate = rate;
    ctx.bpm = 120;
    ctx.playing = true;
    juce::MidiBuffer midi;
    for (int at = 0; at < total;)
    {
        const int n = std::min (block, total - at);
        juce::AudioBuffer<float> b (2, n);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) b.setSample (c, i, in (at + i));
        ctx.beat = at / rate * 2;
        d.process (b, midi, nullptr, ctx);
        for (int c = 0; c < 2; ++c) all.copyFrom (c, at, b, c, 0, n);
        at += n;
    }
    return all;
}
double at (const juce::AudioBuffer<float>& a, double hz, double rate)
{
    // how much of one frequency there is in the second half
    double re = 0, im = 0;
    const int from = a.getNumSamples() / 2, n = a.getNumSamples() - from;
    for (int i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n), ph = juce::MathConstants<double>::twoPi * hz * i / rate;
        re += a.getSample (0, from + i) * w * std::cos (ph);
        im += a.getSample (0, from + i) * w * std::sin (ph);
    }
    return std::sqrt (re * re + im * im) * 4 / n;
}
std::function<float (int)> sine (double hz, double rate, float level)
{
    return [=] (int i) { return level * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate); };
}
std::shared_ptr<Device> pedal (DeviceKind k, double rate = 48000)
{
    auto d = makeEffect (k);
    d->prepare (rate, kMaxBlock);
    return d;
}
}

TEST ("pedals: ten of them, named, and none makes anything strange")
{
    int count = 0;
    juce::Random r (6);
    for (auto& k : allKinds())
    {
        if (! isPedal (k.kind)) continue;
        ++count;
        CHECK (! k.instrument && k.params.size() >= 4);
        for (double rate : { 44100.0, 48000.0, 96000.0 })
        {
            auto d = pedal (k.kind, rate);
            const auto a = through (*d, 1, rate, sine (110, rate, 0.4f));
            const float peak = a.getMagnitude (0, a.getNumSamples());
            CHECK (peak > 0.03f && peak < 3);
            ProcessContext ctx;
            ctx.rate = rate;
            juce::MidiBuffer midi;
            for (int t = 0; t < 400; ++t)
            {
                for (size_t i = 0; i < d->params.size(); ++i)
                    if (r.nextInt (8) == 0) d->params[i] = d->info->params[i].fromNorm (r.nextFloat());
                juce::AudioBuffer<float> b (2, 1 + r.nextInt (kMaxBlock));
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, (r.nextFloat() - 0.5f) * 2);
                d->process (b, midi, nullptr, ctx);
                CHECK (b.getMagnitude (0, b.getNumSamples()) < 60);
                CHECK (std::isfinite (b.getSample (0, b.getNumSamples() - 1)));
                if (t % 50 == 0) d->reset();
            }
            // silence in, silence out, in the end
            through (*d, 2, rate, [] (int) { return 0.0f; });
            CHECK (through (*d, 0.2, rate, [] (int) { return 0.0f; }).getMagnitude (0, 1000) < 1e-3f);
        }
    }
    CHECK_EQ (count, 10);
}

TEST ("pedals: dirt adds overtones, and blended out it is the sound as it was")
{
    for (auto k : { DeviceKind::overdrive, DeviceKind::distortion, DeviceKind::fuzz })
    {
        auto d = pedal (k);
        d->params[0] = 0.8f;
        const auto a = through (*d, 1, 48000, sine (200, 48000, 0.3f));
        CHECK (at (a, 600, 48000) > at (a, 200, 48000) * 0.05);
        d->params[2] = 0;
        d->reset();
        const auto b = through (*d, 1, 48000, sine (200, 48000, 0.3f));
        const int late = d->latency();
        float off = 0;
        for (int i = 20000; i < 40000; ++i) off = std::max (off, std::abs (b.getSample (0, i) - sine (200, 48000, 0.3f) (i - late)));
        CHECK (off < 0.002f);
        // half and half stays in step: the low note is not thinned out
        d->params[2] = 0.5f;
        d->params[0] = 0.1f;
        CHECK (at (through (*d, 1, 48000, sine (60, 48000, 0.3f)), 60, 48000) > 0.13);
    }
}

TEST ("pedals: each does what it says")
{
    // squeezer: the loud and the quiet come nearer
    auto s = pedal (DeviceKind::squeezer);
    s->params[0] = 0.8f;
    const double loud = at (through (*s, 1, 48000, sine (220, 48000, 0.5f)), 220, 48000), quiet = at (through (*s, 1, 48000, sine (220, 48000, 0.05f)), 220, 48000);
    CHECK (loud / quiet < 4 && loud / quiet > 1);
    // wah by hand: heel and toe favour different things
    auto w = pedal (DeviceKind::wah);
    w->params[0] = 0;
    w->params[1] = 0;
    const double lowHeel = at (through (*w, 1, 48000, sine (280, 48000, 0.2f)), 280, 48000), highHeel = at (through (*w, 1, 48000, sine (2500, 48000, 0.2f)), 2500, 48000);
    w->params[1] = 1;
    w->reset();
    const double highToe = at (through (*w, 1, 48000, sine (2500, 48000, 0.2f)), 2500, 48000);
    CHECK (lowHeel > highHeel * 4);
    CHECK (highToe > highHeel * 4);
    // touch: harder playing opens it
    w->params[0] = 1;
    w->params[1] = 0.1f;
    w->params[2] = 1;
    w->reset();
    const double soft = at (through (*w, 1, 48000, sine (1500, 48000, 0.005f)), 1500, 48000) / 0.005;
    w->reset();
    const double hard = at (through (*w, 1, 48000, sine (1500, 48000, 0.12f)), 1500, 48000) / 0.12;
    CHECK (hard > soft * 1.5);
    // tremolo: goes down by as much as it is told, so many times a second
    auto t = pedal (DeviceKind::tremolo);
    t->params[0] = 4;
    t->params[2] = 0.8f;
    const auto tr = through (*t, 1, 48000, [] (int) { return 0.5f; });
    float lo = 9, hi = 0;
    int down = 0;
    for (int i = 5000; i < 48000; ++i)
    {
        lo = std::min (lo, tr.getSample (0, i));
        hi = std::max (hi, tr.getSample (0, i));
        down += tr.getSample (0, i - 1) >= 0.3f && tr.getSample (0, i) < 0.3f;
    }
    CHECK_NEAR (hi, 0.5, 0.02);
    CHECK_NEAR (lo, 0.1, 0.02);
    CHECK (down == 3 || down == 4);
    // in time with the song: eighths at 120 are four a second
    t->params[1] = 4;
    const auto ts = through (*t, 1, 48000, [] (int) { return 0.5f; });
    down = 0;
    for (int i = 5000; i < 48000; ++i) down += ts.getSample (0, i - 1) >= 0.3f && ts.getSample (0, i) < 0.3f;
    CHECK (down == 3 || down == 4);
    // chorus: the two sides are not the same
    auto c = pedal (DeviceKind::chorus);
    const auto ch = through (*c, 1, 48000, sine (440, 48000, 0.3f));
    float apart = 0;
    for (int i = 10000; i < 48000; ++i) apart = std::max (apart, std::abs (ch.getSample (0, i) - ch.getSample (1, i)));
    CHECK (apart > 0.05f);
    // flanger and phaser: some of it goes missing, by turns
    for (auto k : { DeviceKind::flanger, DeviceKind::phaser })
    {
        auto f = pedal (k);
        f->params[0] = 1;
        const auto x = through (*f, 2, 48000, sine (1000, 48000, 0.3f));
        float least = 9, most = 0;
        for (int i = 24000; i + 480 < 96000; i += 480)
        {
            const float m = x.getMagnitude (0, i, 480);
            least = std::min (least, m);
            most = std::max (most, m);
        }
        CHECK (least < most * 0.7f);
    }
    // octaver: half and a quarter of the pitch
    for (double hz : { 82.4, 110.0, 164.8 })
    {
        auto o = pedal (DeviceKind::octaver);
        o->params[0] = 1;
        o->params[3] = 0;
        const auto one = through (*o, 2, 48000, sine (hz, 48000, 0.3f));
        CHECK (at (one, hz / 2, 48000) > 0.05);
        CHECK (at (one, hz / 2, 48000) > at (one, hz, 48000));
        o->params[0] = 0;
        o->params[1] = 1;
        o->reset();
        const auto two = through (*o, 2, 48000, sine (hz, 48000, 0.3f));
        CHECK (at (two, hz / 4, 48000) > 0.04);
        o->params[1] = 0;
        o->params[2] = 1;
        o->reset();
        CHECK (at (through (*o, 2, 48000, sine (hz, 48000, 0.3f)), hz * 2, 48000) > 0.03);
    }
}
