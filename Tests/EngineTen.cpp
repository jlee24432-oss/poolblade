// The ten that come with the program.
#include "Check.h"

using namespace lb;
using namespace lbtest;

namespace
{
using In = std::function<float (int)>;
juce::AudioBuffer<float> through (Device& d, double seconds, const In& in, double rate = 48000, int block = 480, int noteOff = -1, const juce::AudioBuffer<float>* key = nullptr)
{
    const int total = (int) (seconds * rate);
    juce::AudioBuffer<float> all (2, total);
    ProcessContext ctx;
    ctx.rate = rate;
    ctx.bpm = 120;
    ctx.playing = true;
    for (int at = 0; at < total; at += block)
    {
        const int n = std::min (block, total - at);
        juce::AudioBuffer<float> b (2, n);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) b.setSample (c, i, in (at + i));
        juce::MidiBuffer midi;
        if (noteOff >= 0 && at == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 57, 0.8f), 0);
        if (noteOff >= at && noteOff < at + n) midi.addEvent (juce::MidiMessage::noteOff (1, 57), noteOff - at);
        ctx.beat = at / rate * 2;
        if (key != nullptr)
        {
            juce::AudioBuffer<float> k (const_cast<float**> (key->getArrayOfReadPointers()), 2, at, n);
            d.process (b, midi, &k, ctx);
        }
        else
            d.process (b, midi, nullptr, ctx);
        for (int c = 0; c < 2; ++c) all.copyFrom (c, at, b, c, 0, n);
    }
    return all;
}
In sine (double hz, float level, double rate = 48000)
{
    return [=] (int i) { return level * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate); };
}
float silence (int)
{
    return 0;
}
DevicePtr make (DeviceKind k, std::initializer_list<std::pair<const char*, float>> set = {}, double rate = 48000)
{
    auto d = kindInfo (k).instrument ? makeInstrument (k) : makeEffect (k);
    for (auto& [id, v] : set)
    {
        bool found = false;
        for (size_t i = 0; i < d->params.size(); ++i)
            if (juce::String (d->info->params[i].id) == id)
            {
                d->params[i] = v;
                found = true;
            }
        CHECK (found);
    }
    d->prepare (rate, kMaxBlock);
    return d;
}
float level (const juce::AudioBuffer<float>& a, double from = 0.5, double to = 1)
{
    const int n = a.getNumSamples();
    return a.getRMSLevel (0, (int) (n * from), (int) (n * (to - from)));
}
float db (float a, float b)
{
    return 20 * std::log10 (std::max (1e-9f, a) / std::max (1e-9f, b));
}
double pitch (const juce::AudioBuffer<float>& a, int from)
{
    int n = 0;
    double first = -1, last = 0;
    for (int i = from + 1; i < a.getNumSamples(); ++i)
    {
        const float x = a.getSample (0, i - 1), y = a.getSample (0, i);
        if (x < 0 && y >= 0)
        {
            last = i - 1 + x / (x - y);
            if (first < 0)
                first = last;
            else
                ++n;
        }
    }
    return n > 0 ? n * 48000.0 / (last - first) : 0;
}
}

TEST ("ten: ten of them, and nothing they can be told makes anything strange")
{
    int count = 0;
    juce::Random r (9);
    for (auto& k : allKinds())
    {
        if (! isOwn (k.kind)) continue;
        ++count;
        CHECK (k.params.size() >= 5 && juce::String (k.blurb).isNotEmpty());
        float worst = 0;
        for (double rate : { 44100.0, 48000.0, 96000.0 })
        {
            auto d = make (k.kind, {}, rate);
            CHECK (d != nullptr);
            const auto a = through (*d, 1, sine (110, 0.4f, rate), rate, 480, k.instrument ? 1 << 28 : -1);
            const float peak = a.getMagnitude (0, a.getNumSamples());
            CHECK (peak > 0.03f && peak < 2);
            ProcessContext ctx;
            ctx.rate = rate;
            for (int t = 0; t < 500; ++t)
            {
                for (size_t i = 0; i < d->params.size(); ++i)
                    if (r.nextInt (8) == 0) d->params[i] = d->info->params[i].fromNorm (r.nextFloat());
                juce::AudioBuffer<float> b (2, 1 + r.nextInt (kMaxBlock));
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, k.instrument ? 0.0f : (r.nextFloat() - 0.5f) * 2);
                juce::MidiBuffer midi;
                midi.addEvent (r.nextBool() ? juce::MidiMessage::noteOn (1, r.nextInt (128), r.nextFloat()) : juce::MidiMessage::noteOff (1, r.nextInt (128)), 0);
                if (r.nextInt (20) == 0) midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, r.nextBool() ? 127 : 0), 0);
                if (r.nextInt (20) == 0) midi.addEvent (juce::MidiMessage::pitchWheel (1, r.nextInt (16384)), 0);
                ctx.playing = r.nextBool();
                ctx.beat = r.nextDouble() * 500;
                ctx.bpm = 30 + r.nextDouble() * 250;
                d->process (b, midi, nullptr, ctx);
                worst = std::max (worst, b.getMagnitude (0, b.getNumSamples()));
                CHECK (std::isfinite (b.getRMSLevel (0, 0, b.getNumSamples())));
                if (t % 100 == 0) d->reset();
            }
            CHECK (worst < 200);
            d->reset();
            CHECK (through (*d, 0.2, silence, rate).getMagnitude (0, (int) (0.1 * rate)) < 1e-4f);
        }
        std::printf ("[%s %.1f] ", k.id, worst);
    }
    CHECK_EQ (count, 14);      // and Serrated Blade, and the rack
}

TEST ("ten: set to do nothing, they do nothing")
{
    const auto in = [] (int i) { return 0.3f * (float) std::sin (i * 0.031) + 0.2f * (float) std::sin (i * 0.33); };
    const auto off = [&] (DevicePtr d)
    {
        const auto a = through (*d, 1, in);
        float worst = 0;
        for (int i = 12000; i < 48000; ++i) worst = std::max (worst, std::abs (a.getSample (0, i) - in (i - d->latency())));
        return worst;
    };
    CHECK (off (make (DeviceKind::ember, { { "mix", 0.0f }, { "level", 0.0f } })) < 1e-5f);
    CHECK (off (make (DeviceKind::spark, { { "mix", 0.0f }, { "level", 0.0f } })) < 1e-5f);
    CHECK (off (make (DeviceKind::poise, { { "range1", 0.0f }, { "range2", 0.0f }, { "range3", 0.0f } })) < 1e-5f);
    CHECK (off (make (DeviceKind::snap, { { "attack", 0.0f }, { "sustain", 0.0f }, { "round", 0.0f } })) < 1e-5f);
    CHECK (off (make (DeviceKind::vast, { { "mix", 0.0f } })) < 1e-5f);
    CHECK (off (make (DeviceKind::drift, { { "mix", 0.0f } })) < 1e-5f);
    CHECK (off (make (DeviceKind::pulse, { { "depth", 0.0f } })) < 1e-4f);
    // the two that split turn the phase, and change no loudness at any frequency
    for (double hz : { 40.0, 120.0, 250.0, 1000.0, 2500.0, 8000.0, 14000.0 })
    {
        auto c = make (DeviceKind::cinder, { { "mix", 0.0f }, { "level", 0.0f } });
        auto s = make (DeviceKind::strata, { { "mix", 0.0f }, { "level", 0.0f } });
        CHECK_NEAR (db (level (through (*c, 1, sine (hz, 0.3f))), 0.3f / std::sqrt (2.0f)), 0, 0.3);
        CHECK_NEAR (db (level (through (*s, 1, sine (hz, 0.3f))), 0.3f / std::sqrt (2.0f)), 0, 0.1);
    }
}

TEST ("ten: Loom plays in tune, changes shape, stops, and is clean at the top")
{
    auto d = make (DeviceKind::loom, { { "shapeA", 0.0f }, { "blend", 0.0f }, { "spread", 0.0f }, { "sub", 0.0f }, { "sway", 0.0f }, { "cutoff", 18000.0f }, { "bite", 0.0f } });
    CHECK_NEAR (pitch (through (*d, 1, silence, 48000, 480, 1 << 28), 12000), 220, 0.3);
    // other shapes are brighter
    const auto edge = [] (const juce::AudioBuffer<float>& a)
    {
        double e = 0, x = 0;
        for (int i = 12001; i < a.getNumSamples(); ++i)
        {
            const float q = a.getSample (0, i) - a.getSample (0, i - 1);
            e += q * q;
            x += a.getSample (0, i) * a.getSample (0, i);
        }
        return e / x;
    };
    const double soft = edge (through (*d, 1, silence, 48000, 480, 1 << 28));
    auto w = make (DeviceKind::loom, { { "shapeA", 0.6f }, { "blend", 0.0f }, { "spread", 0.0f }, { "sub", 0.0f }, { "sway", 0.0f }, { "cutoff", 18000.0f }, { "bite", 0.0f } });
    CHECK (edge (through (*w, 1, silence, 48000, 480, 1 << 28)) > soft * 5);
    // let go, it ends; and its sides differ when spread
    auto o = make (DeviceKind::loom, { { "spread", 0.6f }, { "release", 50.0f } });
    const auto a = through (*o, 2, silence, 48000, 480, 24000);
    CHECK (a.getMagnitude (0, 4800, 14400) > 0.03f && a.getMagnitude (0, 72000, 20000) < 1e-4f);
    float apart = 0;
    for (int i = 4800; i < 20000; ++i) apart = std::max (apart, std::abs (a.getSample (0, i) - a.getSample (1, i)));
    CHECK (apart > 0.01f);
    // many more notes than voices
    juce::MidiBuffer m;
    for (int k = 30; k < 90; ++k) m.addEvent (juce::MidiMessage::noteOn (1, k, 0.7f), 0);
    juce::AudioBuffer<float> b (2, 480);
    b.clear();
    o->process (b, m, nullptr, {});
    CHECK (std::isfinite (b.getMagnitude (0, 480)));
    // the highest notes keep only what fits: no tones below the one that is played
    auto h = make (DeviceKind::loom, { { "shapeA", 0.6f }, { "blend", 0.0f }, { "spread", 0.0f }, { "sub", 0.0f }, { "sway", 0.0f }, { "cutoff", 18000.0f }, { "bite", 0.0f } });
    juce::MidiBuffer hi;
    hi.addEvent (juce::MidiMessage::noteOn (1, 105, 0.8f), 0);      // 3520 Hz
    juce::AudioBuffer<float> x (2, 48000);
    x.clear();
    for (int i = 0; i < 100; ++i)
    {
        juce::AudioBuffer<float> part (x.getArrayOfWritePointers(), 2, i * 480, 480);
        h->process (part, hi, nullptr, {});
        hi.clear();
    }
    double under = 0, own = 0;
    for (double hz : { 500.0, 1100.0, 1760.0, 2300.0, 3520.0 })
    {
        double re = 0, im = 0;
        for (int i = 12000; i < 44000; ++i)
        {
            const double win = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (i - 12000) / 32000), ph = juce::MathConstants<double>::twoPi * hz * i / 48000;
            re += x.getSample (0, i) * win * std::cos (ph);
            im += x.getSample (0, i) * win * std::sin (ph);
        }
        (hz > 3000 ? own : under) = std::max (hz > 3000 ? own : under, std::sqrt (re * re + im * im));
    }
    CHECK (under < own * 0.003);
}

TEST ("ten: Ember levels, Spark catches, and both listen to a side-chain")
{
    auto e = make (DeviceKind::ember, { { "squeeze", 0.6f }, { "warm", 0.0f } });
    const float loud = level (through (*e, 4, sine (300, 0.7f)));
    e->reset();
    const float quiet = level (through (*e, 4, sine (300, 0.07f)));
    CHECK (db (loud, quiet) < 14 && db (loud, quiet) > 3);
    // what has been held down for long comes back more slowly
    const auto back = [] (double held)
    {
        auto x = make (DeviceKind::ember, { { "squeeze", 0.6f }, { "warm", 0.0f }, { "recover", 0.8f } });
        const int n = (int) (held * 48000);
        const auto a = through (*x, held + 0.5, [n] (int i) { return (i < n ? 0.8f : 0.02f) * (float) std::sin (i * 0.04); });
        return a.getRMSLevel (0, n + 14400, 4800);
    };
    CHECK (back (0.15) > back (5) * 1.15f);
    // warmth is overtones
    auto q = make (DeviceKind::ember, { { "squeeze", 0.0f }, { "warm", 1.0f } });
    const auto a = through (*q, 1, sine (200, 0.5f));
    double re = 0, im = 0;
    for (int i = 24000; i < 48000; ++i)
    {
        re += a.getSample (0, i) * std::cos (juce::MathConstants<double>::twoPi * 400 * i / 48000);
        im += a.getSample (0, i) * std::sin (juce::MathConstants<double>::twoPi * 400 * i / 48000);
    }
    CHECK (std::sqrt (re * re + im * im) / 12000 > 0.005);
    auto s = make (DeviceKind::spark, { { "drive", 12.0f }, { "ratio", 3.0f }, { "attack", 0.1f }, { "grit", 0.0f } });
    const float hard = level (through (*s, 1, sine (300, 0.8f)));
    s->reset();
    const float hard2 = level (through (*s, 1, sine (300, 0.4f)));
    CHECK (db (hard, hard2) < 1.5f);
    CHECK (s->activity.load() > 8);
    juce::AudioBuffer<float> key (2, 48000);
    for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (key.getWritePointer (c), 0.9f, 48000);
    for (auto k : { DeviceKind::ember, DeviceKind::spark })
    {
        auto d = make (k);
        const float alone = level (through (*d, 1, sine (300, 0.02f)));
        d->reset();
        CHECK (level (through (*d, 1, sine (300, 0.02f), 48000, 480, -1, &key)) < alone * 0.8f);
    }
}

TEST ("ten: Poise moves only past its threshold, and only there")
{
    const auto gain = [] (double hz, float lev)
    {
        auto d = make (DeviceKind::poise, { { "freq2", 1000.0f }, { "gain2", 0.0f }, { "thr2", -30.0f }, { "range2", -12.0f } });
        return db (level (through (*d, 1, sine (hz, lev))), lev / std::sqrt (2.0f));
    };
    CHECK_NEAR (gain (1000, 0.005f), 0, 0.3);
    CHECK (gain (1000, 0.5f) < -9);
    CHECK (std::abs (gain (80, 0.5f)) < 1.2f);
    auto still = make (DeviceKind::poise, { { "freq3", 6000.0f }, { "gain3", 6.0f }, { "range3", 0.0f } });
    CHECK_NEAR (db (level (through (*still, 1, sine (6000, 0.1f))), 0.1f / std::sqrt (2.0f)), 6, 0.3);
}

TEST ("ten: Cinder, Snap, Strata")
{
    // heat in one band leaves the others alone
    const auto over = [] (double hz, const char* band)
    {
        auto d = make (DeviceKind::cinder, { { "low", 0.0f }, { "mid", 0.0f }, { "high", 0.0f }, { band, 0.9f }, { "mix", 1.0f } });
        const auto a = through (*d, 1, sine (hz, 0.5f));
        double re = 0, im = 0;
        for (int i = 24000; i < 48000; ++i)
        {
            re += a.getSample (0, i) * std::cos (juce::MathConstants<double>::twoPi * hz * 3 * i / 48000);
            im += a.getSample (0, i) * std::sin (juce::MathConstants<double>::twoPi * hz * 3 * i / 48000);
        }
        return std::sqrt (re * re + im * im) / 12000;
    };
    CHECK (over (60, "low") > 0.02 && over (60, "high") < 0.002);
    CHECK (over (700, "mid") > 0.02 && over (700, "low") < 0.01);
    // a hit: the front goes up or down, then the rest does
    const auto hit = [] (int i)
    {
        const int t = i % 24000;
        return 0.3f * std::exp (-(float) t / 6000.0f) * (float) std::sin (t * 0.2);
    };
    const auto front = [&] (float attack, float sustain, int from, int n)
    {
        auto d = make (DeviceKind::snap, { { "attack", attack }, { "sustain", sustain }, { "round", 0.0f } });
        return through (*d, 2, hit).getRMSLevel (0, 72000 + from, n);
    };
    CHECK (db (front (12, 0, 30, 400), front (0, 0, 30, 400)) > 3);
    CHECK (db (front (-12, 0, 30, 400), front (0, 0, 30, 400)) < -3);
    CHECK (db (front (0, 12, 9000, 3000), front (0, 0, 9000, 3000)) > 3);
    CHECK (db (front (0, -12, 9000, 3000), front (0, 0, 9000, 3000)) < -3);
    CHECK (std::abs (db (front (0, 12, 30, 400), front (0, 0, 30, 400))) < 1.5f);
    // a steady tone has no front
    auto steady = make (DeviceKind::snap, { { "attack", 12.0f }, { "sustain", 12.0f }, { "round", 0.0f } });
    CHECK (std::abs (db (level (through (*steady, 1, sine (500, 0.3f))), 0.3f / std::sqrt (2.0f))) < 1);
    // loud goes down, quiet comes up, hiss stays
    const auto st = [] (float lev)
    {
        auto d =
            make (DeviceKind::strata, { { "press", 1.0f }, { "raise", 1.0f }, { "mix", 1.0f }, { "level", 0.0f }, { "lowLift", 0.0f }, { "midLift", 0.0f }, { "highLift", 0.0f } });
        return db (level (through (*d, 2, sine (800, lev))), lev / std::sqrt (2.0f));
    };
    CHECK (st (0.8f) < -8);
    CHECK (st (0.004f) > 2);
    CHECK (st (0.0003f) < 1);
}

TEST ("ten: Vast rings as long as it is told, wide, and never runs away")
{
    const auto burst = [] (int i) { return i < 2400 ? 0.5f * (float) std::sin (i * 0.1) : 0.0f; };
    const auto fall = [&] (float seconds)
    {
        auto d = make (DeviceKind::vast, { { "decay", seconds }, { "mix", 1.0f }, { "shimmer", 0.0f }, { "damp", 16000.0f }, { "pre", 0.0f } });
        const auto a = through (*d, 4, burst);
        return db (a.getRMSLevel (0, 48000, 9600), a.getRMSLevel (0, 96000, 9600));
    };
    CHECK (fall (1.5f) > 25);      // sixty in a second and a half: forty in the one between
    CHECK (fall (12) < 12 && fall (12) > 1);
    auto d = make (DeviceKind::vast, { { "decay", 4.0f }, { "mix", 1.0f } });
    const auto a = through (*d, 2, burst);
    float apart = 0;
    for (int i = 24000; i < 48000; ++i) apart = std::max (apart, std::abs (a.getSample (0, i) - a.getSample (1, i)));
    CHECK (apart > 0.002f);
    // everything at its most, for twenty seconds of sound, then left alone
    auto m = make (DeviceKind::vast, { { "size", 1.0f }, { "decay", 30.0f }, { "shimmer", 1.0f }, { "mix", 1.0f }, { "damp", 16000.0f }, { "cut", 20.0f } });
    juce::Random r (3);
    through (*m, 20, [&] (int) { return r.nextFloat() - 0.5f; });
    const float after = level (through (*m, 10, silence)), later = level (through (*m, 40, silence));
    std::printf ("[after %.4f later %.4f] ", after, later);
    CHECK (after < 6 && later < after);
    // and rises an octave with shimmer
    auto s = make (DeviceKind::vast, { { "decay", 8.0f }, { "shimmer", 1.0f }, { "mix", 1.0f } });
    const auto b = through (*s, 4, sine (440, 0.3f));
    double re = 0, im = 0;
    for (int i = 96000; i < 192000; ++i)
    {
        re += b.getSample (0, i) * std::cos (juce::MathConstants<double>::twoPi * 880 * i / 48000);
        im += b.getSample (0, i) * std::sin (juce::MathConstants<double>::twoPi * 880 * i / 48000);
    }
    std::printf ("[octave %.5f] ", std::sqrt (re * re + im * im) / 48000);
    CHECK (std::sqrt (re * re + im * im) / 48000 > 0.0005);
}

TEST ("ten: Drift repeats in time, crosses, and Pulse follows the song")
{
    const auto click = [] (int i) { return i < 240 ? 0.5f : 0.0f; };
    auto d = make (DeviceKind::drift, { { "sync", 2.0f }, { "repeat", 0.5f }, { "wobble", 0.0f }, { "age", 0.0f }, { "cross", 1.0f }, { "duck", 0.0f }, { "mix", 1.0f } });
    const auto a = through (*d, 2, click);
    // a beat at 120 is 24000: left first, then right
    CHECK (a.getMagnitude (0, 23900, 1000) > 0.1f && a.getMagnitude (1, 23900, 1000) < 0.01f);
    CHECK (a.getMagnitude (1, 47900, 1000) > 0.05f && a.getMagnitude (0, 47900, 1000) < 0.02f);
    CHECK (a.getMagnitude (0, 5000, 18000) < 0.01f);
    auto all = make (DeviceKind::drift, { { "repeat", 1.1f }, { "age", 1.0f }, { "time", 60.0f }, { "sync", 0.0f }, { "mix", 1.0f } });
    juce::Random r (2);
    CHECK (through (*all, 20, [&] (int) { return r.nextFloat() - 0.5f; }).getMagnitude (0, 48000 * 20) < 5);
    auto p = make (DeviceKind::pulse, { { "rate", 2.0f }, { "shape", 2.0f }, { "depth", 1.0f }, { "smooth", 0.1f }, { "target", 0.0f }, { "offset", 0.0f }, { "wide", 0.0f } });
    const auto g = through (*p, 2, [] (int) { return 0.5f; });
    for (int b = 0; b < 4; ++b)
    {
        CHECK (g.getSample (0, b * 24000 + 9000) > 0.45f);
        CHECK (g.getSample (0, b * 24000 + 21000) < 0.02f);
    }
    auto f = make (DeviceKind::pulse, { { "rate", 2.0f }, { "shape", 2.0f }, { "depth", 1.0f }, { "target", 1.0f } });
    const auto t = through (*f, 2, sine (5000, 0.5f));
    CHECK (t.getMagnitude (0, 33000, 1500) > 0.3f && t.getMagnitude (0, 45000, 1500) < 0.1f);
}

TEST ("FX CORE: every effect does something, stays in bounds, ends, and empty it changes nothing")
{
    const auto in = [] (int i) { return i < 96000 ? 0.4f * (float) std::sin (i * 0.04) * (0.4f + 0.6f * std::exp (-(float) (i % 12000) / 4000.0f)) : 0.0f; };
    const auto empty = [] { return make (DeviceKind::core, { { "type1", 0.0f }, { "type2", 0.0f }, { "type3", 0.0f } }); };
    auto d = empty();
    auto a = through (*d, 1, in);
    for (int i = 0; i < 48000; ++i)
        if (a.getSample (0, i) != in (i))
        {
            CHECK (false);
            break;
        }
    for (int k = 1; k <= 26; ++k)
    {
        auto e = empty();
        e->params[0] = (float) k;
        e->params[1] = 0.8f;
        const auto b = through (*e, 2, in);
        // the mono tone has no side to widen much, but every one is heard
        float diff = 0;
        for (int i = 4800; i < 96000; ++i) diff = std::max (diff, std::abs (b.getSample (0, i) - in (i)));
        if (diff < 0.01f) std::printf ("[%d %.4f] ", k, diff);
        CHECK (diff > 0.01f);
        CHECK (b.getMagnitude (0, 96000) < 4);
        through (*e, 60, silence);
        CHECK (through (*e, 1, silence).getMagnitude (0, 48000) < 2e-3f);
        // an amount of nothing is off, and the tails are what is left
        auto z = empty();
        z->params[0] = (float) k;
        z->params[1] = 0;
        const auto o = through (*z, 1, in);
        float off = 0;
        for (int i = 4800; i < 48000; ++i) off = std::max (off, std::abs (o.getSample (0, i) - in (i)));
        if (off > 0.002f) std::printf ("[%d off %.4f] ", k, off);
        CHECK (off < 0.002f);
    }
    // the dial: left is none of it, right is more
    const auto dial = [&] (float core)
    {
        auto e = empty();
        e->params[0] = 1;
        e->params[1] = 0.4f;
        e->params[24] = core;
        const auto b = through (*e, 1, in);
        double x = 0;
        for (int i = 9600; i < 48000; ++i) x += std::abs (b.getSample (0, i) - in (i));
        return x;
    };
    CHECK (dial (0.0f) < dial (0.5f) && dial (0.5f) < dial (1.0f));
}