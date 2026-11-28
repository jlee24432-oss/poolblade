// The tuner: in tune, in time, no clicks, and the voice stays a voice. And the key finder.
#include "Check.h"
#include "Engine/Tune.h"
#include <cmath>

using namespace lb;

namespace
{
// Something like a voice: many partials under a fixed colour.
std::vector<float> sing (const std::function<double (double)>& midi, double seconds, double rate = 48000, double formant = 700)
{
    std::vector<float> out ((size_t) (seconds * rate));
    double ph = 0;
    for (size_t i = 0; i < out.size(); ++i)
    {
        const double hz = 440 * std::pow (2.0, (midi ((double) i / rate) - 69) / 12);
        ph += hz / rate;
        double v = 0;
        for (int h = 1; h * hz < 5000 && h < 30; ++h)
        {
            const double f = h * hz, a = std::exp (-std::pow (std::log2 (f / formant) / 0.8, 2)) + 0.25 / h;
            v += a * std::sin (6.283185307 * h * ph);
        }
        out[i] = (float) (0.12 * v);
    }
    return out;
}
std::unique_ptr<Tune> tuner (std::initializer_list<std::pair<int, float>> set, double rate = 48000)
{
    auto t = std::make_unique<Tune>();
    for (auto& [i, v] : set) t->params[(size_t) i] = v;
    t->prepare (rate, kMaxBlock);
    return t;
}
std::vector<float> through (Tune& t, const std::vector<float>& in, int block = 256, std::vector<float>* heard = nullptr)
{
    std::vector<float> out;
    ProcessContext ctx;
    juce::MidiBuffer midi;
    for (size_t at = 0; at < in.size(); at += (size_t) block)
    {
        const int n = (int) std::min (in.size() - at, (size_t) block);
        juce::AudioBuffer<float> b (2, n);
        for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, in.data() + at, n);
        t.process (b, midi, nullptr, ctx);
        out.insert (out.end(), b.getReadPointer (0), b.getReadPointer (0) + n);
        if (heard != nullptr) heard->push_back (t.heard);
    }
    return out;
}
// by autocorrelation, apart from the tuner's own
double pitchOf (const std::vector<float>& x, double from, double rate = 48000)
{
    const auto s = (size_t) (from * rate);
    const int w = (int) (rate * 0.05);
    double best = -1;
    int lag = 0;
    std::vector<double> r ((size_t) (rate / 70) + 2);
    for (int k = (int) (rate / 900); k < (int) (rate / 70); ++k)
    {
        double a = 0, e0 = 0, e1 = 0;
        for (int i = 0; i < w; ++i)
        {
            a += x[s + (size_t) i] * x[s + (size_t) (i + k)];
            e0 += x[s + (size_t) i] * x[s + (size_t) i];
            e1 += x[s + (size_t) (i + k)] * x[s + (size_t) (i + k)];
        }
        r[(size_t) k] = a / std::sqrt (e0 * e1 + 1e-12);
        best = std::max (best, r[(size_t) k]);
    }
    for (int k = (int) (rate / 900) + 1; k < (int) (rate / 70) - 1; ++k)
        if (r[(size_t) k] > best - 0.03 && r[(size_t) k] >= r[(size_t) k - 1] && r[(size_t) k] >= r[(size_t) k + 1])
        {
            lag = k;
            break;
        }
    if (lag == 0) return 0;
    const double l = r[(size_t) lag - 1], c = r[(size_t) lag], g = r[(size_t) lag + 1], off = 0.5 * (l - g) / (l - 2 * c + g - 1e-12);
    return 69 + 12 * std::log2 (rate / (lag + off) / 440);
}
double brightness (const std::vector<float>& x, double from, double rate = 48000)
{
    // where the middle of the sound's colour is
    double num = 0, den = 0;
    const auto s = (size_t) (from * rate);
    const int n = 4096;
    for (int k = 4; k < 300; ++k)
    {
        double re = 0, im = 0;
        for (int i = 0; i < n; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (6.283185307 * i / n), a = 6.283185307 * k * i / n;
            re += w * x[s + (size_t) i] * std::cos (a);
            im += w * x[s + (size_t) i] * std::sin (a);
        }
        const double e = re * re + im * im;
        num += e * k;
        den += e;
    }
    return num / den * rate / n;
}
}

TEST ("tune: a voice that is off is on the note, from low to high, at every rate and block size")
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (double base : { 42.0, 48.0, 55.0, 60.0, 67.0, 76.0 })
            for (double off : { -0.4, 0.35 })
            {
                auto t = tuner ({ { kTuneScale, 2.0f }, { kTuneSpeed, 0.0f }, { kTuneHuman, 0.0f }, { kTuneFlex, 0.0f } }, rate);
                const auto out = through (*t, sing ([&] (double) { return base + off; }, 1.2, rate), rate > 90000 ? 1000 : 64);
                for (double at : { 0.4, 0.7, 0.95 })
                {
                    const double got = pitchOf (out, at, rate);
                    CHECK (std::abs (got - base) < 0.08);
                    if (std::abs (got - base) >= 0.08) std::printf (" [%.0f Hz, %.2f: %.3f]", rate, base + off, got);
                }
            }
}

TEST ("tune: notes outside of the key go to the nearest in it, and notes left out are left out")
{
    // D# and C# are not in C major
    auto t = tuner ({ { kTuneKey, 0.0f }, { kTuneScale, 0.0f }, { kTuneSpeed, 0.0f }, { kTuneHuman, 0.0f }, { kTuneFlex, 0.0f } });
    auto out = through (*t, sing ([] (double) { return 63.2; }, 1));
    CHECK (std::abs (pitchOf (out, 0.6) - 64) < 0.08);
    t = tuner ({ { kTuneKey, 0.0f }, { kTuneScale, 0.0f }, { kTuneSpeed, 0.0f }, { kTuneHuman, 0.0f }, { kTuneFlex, 0.0f }, { kTuneNotes + 4, 0.0f } });
    out = through (*t, sing ([] (double) { return 63.2; }, 1));
    CHECK (std::abs (pitchOf (out, 0.6) - 62) < 0.08);
    // nothing allowed: as it was
    t = tuner ({ { kTuneSpeed, 0.0f } });
    for (int i = 0; i < 12; ++i) t->params[(size_t) (kTuneNotes + i)] = 0;
    out = through (*t, sing ([] (double) { return 63.2; }, 1));
    CHECK (std::abs (pitchOf (out, 0.6) - 63.2) < 0.06);
    CHECK_EQ (tuneMask (0, 0), 0b101010110101);
    CHECK_EQ (tuneMask (9, 1), tuneMask (0, 0));      // A minor is C major
}

TEST ("tune: slow tuning keeps the vibrato, quick tuning takes it away, and no amount changes nothing")
{
    const auto voice = sing ([] (double t) { return 60.05 + 0.4 * std::sin (6.2832 * 5.5 * t); }, 2);
    const auto range = [&] (float speed, float amount)
    {
        auto t = tuner ({ { kTuneScale, 2.0f }, { kTuneSpeed, speed }, { kTuneHuman, 0.0f }, { kTuneFlex, 0.0f }, { kTuneAmount, amount } });
        const auto out = through (*t, voice);
        double lo = 99, hi = 0;
        for (double at = 0.8; at < 1.6; at += 0.02)
        {
            const double m = pitchOf (out, at);
            lo = std::min (lo, m);
            hi = std::max (hi, m);
        }
        return std::pair (hi - lo, (hi + lo) / 2);
    };
    const auto quick = range (0, 1), slow = range (300, 1), none = range (0, 0);
    std::printf ("[vibrato: was 0.8, quick %.2f, slow %.2f, none %.2f] ", quick.first, slow.first, none.first);
    CHECK (quick.first < 0.3);
    CHECK (slow.first > 0.45);
    CHECK (std::abs (slow.second - 60) < 0.12);
    CHECK (std::abs (none.second - 60.05) < 0.1 && none.first > 0.6);
}

TEST ("tune: what needs no tuning comes out as it went in, only later")
{
    auto t = tuner ({ { kTuneAmount, 0.0f } });
    juce::Random rnd (4);
    // speech-like: noise, silence and a note
    auto in = sing ([] (double) { return 57.0; }, 1);
    for (size_t i = 0; i < in.size() / 3; ++i) in[i] = i < in.size() / 6 ? (rnd.nextFloat() - 0.5f) * 0.3f : 0.0f;
    const auto out = through (*t, in);
    const auto d = (size_t) t->latency();
    float worst = 0;
    for (size_t i = 4000; i + 4000 < in.size() / 3; ++i) worst = std::max (worst, std::abs (out[i + d] - in[i]));
    CHECK (worst < 0.01f);
    CHECK (t->latency() < 48000 / 35);
    // with no mix it is exact
    t = tuner ({ { kTuneMix, 0.0f } });
    const auto dry = through (*t, in);
    worst = 0;
    for (size_t i = 24000; i + d < in.size(); ++i) worst = std::max (worst, std::abs (dry[i + d] - in[i]));
    CHECK (worst < 0.01f);
}

TEST ("tune: shifted up and down the voice keeps its colour, and its size can be changed without its note")
{
    const auto voice = sing ([] (double) { return 57.0; }, 1.5);
    const auto run = [&] (float shift, float size)
    {
        auto t = tuner ({ { kTuneScale, 2.0f }, { kTuneSpeed, 0.0f }, { kTuneShift, shift }, { kTuneFormant, size } });
        return through (*t, voice);
    };
    const auto plain = run (0, 0), up = run (5, 0), down = run (-5, 0), small = run (0, 5);
    const double b0 = brightness (plain, 0.8);
    CHECK (std::abs (pitchOf (up, 0.8) - 62) < 0.1);
    CHECK (std::abs (pitchOf (down, 0.8) - 52) < 0.1);
    CHECK (std::abs (pitchOf (small, 0.8) - 57) < 0.1);
    std::printf ("[colour %.0f Hz, up %.0f, down %.0f, smaller %.0f] ", b0, brightness (up, 0.8), brightness (down, 0.8), brightness (small, 0.8));
    CHECK (std::abs (brightness (up, 0.8) / b0 - 1) < 0.15);
    CHECK (std::abs (brightness (down, 0.8) / b0 - 1) < 0.15);
    CHECK (brightness (small, 0.8) / b0 > 1.15);
    // and stays about as loud
    const auto rms = [] (const std::vector<float>& x)
    {
        double s = 0;
        for (size_t i = 40000; i < 60000; ++i) s += x[i] * x[i];
        return std::sqrt (s / 20000);
    };
    for (auto* x : { &up, &down, &small }) CHECK (rms (*x) / rms (plain) > 0.6 && rms (*x) / rms (plain) < 1.6);
}

TEST ("tune: no clicks between notes, words and silence")
{
    // a melody with rests and breath
    juce::Random rnd (8);
    auto in = sing ([] (double t) { return 55 + 2.3 * std::floor (t * 3) - 4.2 * std::floor (t * 3 / 4) + 0.3; }, 4);
    for (size_t i = 0; i < in.size(); ++i)
    {
        const double t = (double) i / 48000, part = std::fmod (t * 1.5, 1.0);
        const auto g = (float) juce::jlimit (0.0, 1.0, std::min (part * 20, (0.85 - part) * 20));
        in[i] = in[i] * g + (rnd.nextFloat() - 0.5f) * 0.01f;
    }
    float stepIn = 0, stepOut = 0;
    for (size_t i = 1; i < in.size(); ++i) stepIn = std::max (stepIn, std::abs (in[i] - in[i - 1]));
    for (float speed : { 0.0f, 40.0f })
    {
        auto t = tuner ({ { kTuneScale, 0.0f }, { kTuneSpeed, speed } });
        const auto out = through (*t, in, 111);
        float top = 0;
        for (size_t i = 1; i < out.size(); ++i)
        {
            stepOut = std::max (stepOut, std::abs (out[i] - out[i - 1]));
            top = std::max (top, std::abs (out[i]));
        }
        CHECK (stepOut < stepIn * 2.2f);
        CHECK (top < 1.2f);
    }
    std::printf ("[steepest step %.3f in, %.3f out] ", stepIn, stepOut);
}

TEST ("tune: light enough, and nothing it is told breaks it")
{
    const auto voice = sing ([] (double) { return 50.2; }, 10);
    auto t = tuner ({});
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    through (*t, voice, 128);
    const double load = (juce::Time::getMillisecondCounterHiRes() - t0) / 10000;
    std::printf ("[%.2f%% of a core] ", load * 100);
    CHECK (load < 0.06);
    juce::Random r (2);
    ProcessContext ctx;
    juce::MidiBuffer midi;
    for (double rate : { 22050.0, 44100.0, 192000.0 })
    {
        t = tuner ({}, rate);
        for (int k = 0; k < 1500; ++k)
        {
            for (size_t i = 0; i < t->params.size(); ++i)
                if (r.nextInt (6) == 0) t->params[i] = t->info->params[i].fromNorm (r.nextFloat());
            juce::AudioBuffer<float> b (1 + r.nextInt (2), 1 + r.nextInt (kMaxBlock));
            const float hz = 40 + 1500 * r.nextFloat(), g = r.nextInt (5) == 0 ? 0.0f : 2 * r.nextFloat();
            for (int c = 0; c < b.getNumChannels(); ++c)
                for (int i = 0; i < b.getNumSamples(); ++i)
                    b.setSample (c, i, r.nextInt (4000) == 0 ? std::numeric_limits<float>::quiet_NaN() : g * std::sin (6.2832f * hz * (float) i / (float) rate));
            t->process (b, midi, nullptr, ctx);
            CHECK (std::isfinite (b.getRMSLevel (0, 0, b.getNumSamples())) && b.getMagnitude (0, b.getNumSamples()) < 60);
            if (k % 300 == 0) t->reset();
        }
    }
}

TEST ("tune: changes of key are found where they are, and how far from 440 a recording is")
{
    auto a = std::make_shared<AudioAsset>();
    a->rate = 44100;
    a->audio.setSize (2, 44100 * 120);
    const int chords[4][3] = { { 0, 3, 7 }, { 8, 12, 15 }, { 3, 7, 10 }, { 10, 14, 17 } };
    const double flat = std::pow (2.0, -0.2 / 12);
    std::vector<double> ph (16, 0.0);
    for (int i = 0; i < a->audio.getNumSamples(); ++i)
    {
        const double t = i / 44100.0;
        const int root = t < 64 ? 0 : 3;      // a minor third up, half way
        const auto& c = chords[(int) (t / 2) % 4];
        double v = 0;
        for (int n = 0; n < 3; ++n)
            for (int h = 1; h <= 3; ++h)
            {
                auto& p = ph[(size_t) (n * 3 + h)];
                p += flat * 220 * h * std::pow (2.0, (root + c[n]) / 12.0) / 44100;
                v += 0.1 / h * std::sin (6.283185307 * p);
            }
        ph[0] += flat * 55 * std::pow (2.0, (root + c[0] % 12) / 12.0) / 44100;
        v += 0.25 * std::sin (6.283185307 * ph[0]);
        for (int k = 0; k < 2; ++k) a->audio.setSample (k, i, (float) v);
    }
    const auto h = hearSong (*a, true);
    std::printf ("[A = %.1f Hz, %d parts] ", h.ref, (int) h.parts.size());
    CHECK (std::abs (h.ref - 440 * flat) < 1.2);
    CHECK (h.parts.size() == 2);
    if (h.parts.size() == 2)
    {
        CHECK (std::abs (h.parts[1].from - 64) < 10);
        const auto sig = [] (const KeyPart& x) { return (x.minor ? x.key + 3 : x.key) % 12; };
        CHECK_EQ ((sig (h.parts[1]) - sig (h.parts[0]) + 12) % 12, 3);
    }
}

TEST ("tune: what other tuners call the notes is understood")
{
    CHECK_EQ (sayKey ({ "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 6), 6);
    CHECK_EQ (sayKey ({ "A", "Bb", "B", "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab" }, 10), 1);
    CHECK_EQ (sayKey ({ "Off", "C", "C# / Db", "D" }, 1), 2);
    CHECK_EQ (sayKey ({ "0.00", "0.50", "1.00" }, 1), -1);
    CHECK_EQ (sayScale ({ "Major", "Minor", "Chromatic" }, true), 1);
    CHECK_EQ (sayScale ({ "Chromatic", "Harmonic Minor", "Natural Minor", "Maj" }, true), 2);
    CHECK_EQ (sayScale ({ "Chromatic", "Maj" }, false), 1);
    CHECK_EQ (sayScale ({ "A", "B" }, false), -1);
    SoundTap tap;
    const std::vector<float> x (512, 0.25f);
    const float* p[] = { x.data(), x.data() };
    tap.write (p, 2, 512);      // off: nothing
    tap.start();
    for (int k = 0; k < 10; ++k) tap.write (p, k % 2 + 1, 512);
    CHECK_EQ (tap.last (100000).getNumSamples(), 5120);
    CHECK_NEAR (tap.last (100).getSample (1, 99), 0.25f, 1e-6);
    tap.stop();
}
