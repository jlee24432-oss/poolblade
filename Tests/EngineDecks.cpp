// CD Blade's decks: played, cued, looped, matched, mixed, scratched, and left alone.
#include "Check.h"
#include "Core/Rekordbox.h"
#include "Engine/DeckMidi.h"
#include "Engine/Decks.h"
#include "Engine/DeckWords.h"
#include <set>

using namespace lb;
using namespace lbtest;

namespace
{
constexpr double kRate = 48000;

AssetPtr make (double seconds, const std::function<float (int, int)>& f)
{
    auto a = std::make_shared<AudioAsset>();
    a->audio.setSize (2, (int) (seconds * kRate));
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < a->audio.getNumSamples(); ++i) a->audio.setSample (c, i, f (c, i));
    a->rate = a->fileRate = kRate;
    a->onsets = AssetPool::findOnsets (a->audio, kRate);
    return a;
}
float tone (double hz, int i)
{
    return 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / kRate);
}
// a kick on every beat, and a hat between
AssetPtr beats (double bpm, double first, double seconds)
{
    return make (seconds,
                 [=] (int, int i)
                 {
                     const double t = i / kRate - first, b = 60 / bpm;
                     if (t < 0) return 0.0f;
                     const double p = std::fmod (t, b), h = std::fmod (t + b / 2, b);
                     const auto kick = (float) (std::sin (6.2832 * (50 * p + 8 * (1 - std::exp (-p * 30)))) * std::exp (-p * 14));
                     const auto hat = (float) (std::sin (i * 2.1) * std::sin (i * 1.37) * std::exp (-h * 90));
                     return 0.7f * kick + 0.2f * hat;
                 });
}
struct Rig
{
    Decks d;
    Rig()
    {
        d.prepare (kRate);
        d.level = 0.8f;
        for (auto& s : d.deck)
        {
            s.fader = 1.0f;
            s.keyLock = false;
        }
    }
    DeckTrack* put (int i, AssetPtr a, double bpm = 0, double first = 0)
    {
        auto t = std::make_unique<DeckTrack> (a);
        t->bpm = bpm;
        t->first = first;
        auto* raw = t.get();
        d.load (i, std::move (t));
        run (64);
        return raw;
    }
    juce::AudioBuffer<float> run (int n, int block = 256, int outs = 2)
    {
        juce::AudioBuffer<float> all (outs, n);
        all.clear();
        for (int at = 0; at < n;)
        {
            const int m = std::min (block, n - at);
            float* p[4] {};
            for (int c = 0; c < outs; ++c) p[c] = all.getWritePointer (c, at);
            d.process (p, outs, m);
            at += m;
        }
        return all;
    }
    double at (int i) { return d.view[i].position; }
};
float worstStep (const juce::AudioBuffer<float>& a)
{
    float w = 0;
    for (int i = 1; i < a.getNumSamples(); ++i) w = std::max (w, std::abs (a.getSample (0, i) - a.getSample (0, i - 1)));
    return w;
}
double pitchOf (const juce::AudioBuffer<float>& a, int from)
{
    int crossings = 0, first = -1, last = 0;
    for (int i = from + 1; i < a.getNumSamples(); ++i)
        if (a.getSample (0, i - 1) < 0 && a.getSample (0, i) >= 0)
        {
            if (first < 0) first = i;
            last = i;
            ++crossings;
        }
    return crossings > 1 ? (crossings - 1) * kRate / (last - first) : 0;
}
}

TEST ("decks: silent until played, then the recording itself, in its place")
{
    Rig r;
    r.put (0, make (10, [] (int c, int i) { return tone (c == 0 ? 220 : 330, i); }));
    CHECK (r.run (4800).getMagnitude (0, 4800) < 1e-6f);
    r.d.send (0, DeckAct::play);
    const auto a = r.run (48000);
    CHECK_NEAR (r.at (0), 1.0, 1e-6);
    CHECK_NEAR (pitchOf (a, 4800), 220, 0.2);
    CHECK (a.getMagnitude (0, 4800, 40000) > 0.3f && a.getMagnitude (0, 48000) < 0.5f);
    r.d.send (0, DeckAct::play);
    const auto b = r.run (9600);
    CHECK_NEAR (r.at (0), 1.0, 1e-6);
    CHECK (b.getMagnitude (0, 4800, 4800) < 1e-3f);
    CHECK (worstStep (b) < 0.05f);      // stopping is not a click
    r.d.load (0, nullptr);
    CHECK (r.run (4800).getMagnitude (0, 2400, 2400) < 1e-3f);
    r.d.collect();
}

TEST ("decks: the same at every block size")
{
    juce::AudioBuffer<float> first;
    for (int block : { 64, 256, 480, 1024 })
    {
        Rig r;
        r.put (0, beats (126, 0.2, 10), 126, 0.2);
        r.d.deck[0].tempo = 0.5f;
        r.d.send (0, DeckAct::play);
        auto a = r.run (96000, block);
        CHECK_NEAR (r.at (0), 2 * 1.04, 1e-4);
        if (first.getNumSamples() == 0)
            first.makeCopyOf (a);
        else
        {
            float worst = 0;
            for (int i = 9600; i < 96000; ++i) worst = std::max (worst, std::abs (a.getSample (0, i) - first.getSample (0, i)));
            CHECK (worst < 0.02f);
        }
    }
}

TEST ("decks: tempo changes the pitch, unless the key is kept; a shift changes only the key")
{
    for (bool lock : { false, true })
        for (float tempo : { -1.0f, 0.75f })
        {
            Rig r;
            r.put (0, make (20, [] (int, int i) { return tone (400, i); }));
            r.d.deck[0].keyLock = lock;
            r.d.deck[0].tempo = tempo;
            r.d.send (0, DeckAct::play);
            const auto a = r.run (96000);
            CHECK_NEAR (r.at (0), 2 * (1 + tempo * 0.08), 1e-3);
            CHECK_NEAR (pitchOf (a, 24000), lock ? 400 : 400 * (1 + tempo * 0.08), 1.5);
        }
    for (float semis : { -5.0f, 2.0f, 7.0f })
    {
        Rig r;
        r.put (0, make (20, [] (int, int i) { return tone (400, i); }));
        r.d.deck[0].keyLock = true;
        r.d.deck[0].shift = semis;
        r.d.send (0, DeckAct::play);
        const auto a = r.run (96000);
        CHECK_NEAR (r.at (0), 2, 1e-3);
        CHECK_NEAR (pitchOf (a, 24000), 400 * std::pow (2.0, semis / 12), 3);
    }
}

TEST ("decks: the cue button, as on a player")
{
    Rig r;
    r.put (0, beats (120, 0, 30), 120, 0);
    r.d.deck[0].quantise = false;
    r.d.send (0, DeckAct::seek, 3.0);
    r.run (256);
    r.d.send (0, DeckAct::cueDown);      // standing somewhere else: the cue is here now
    r.d.send (0, DeckAct::cueUp);
    r.run (256);
    CHECK_NEAR (r.d.view[0].cue.load(), 3, 0.001);
    CHECK (! r.d.view[0].playing);
    r.d.send (0, DeckAct::cueDown);      // held: it plays
    r.run (24000);
    CHECK (r.d.view[0].playing);
    CHECK_NEAR (r.at (0), 3.5, 0.001);
    r.d.send (0, DeckAct::cueUp);
    r.run (256);
    CHECK (! r.d.view[0].playing);
    CHECK_NEAR (r.at (0), 3, 0.001);
    r.d.send (0, DeckAct::cueDown);      // held, then play: it goes on
    r.run (4800);
    r.d.send (0, DeckAct::play);
    r.d.send (0, DeckAct::cueUp);
    r.run (4800);
    CHECK (r.d.view[0].playing);
    r.d.send (0, DeckAct::cueDown);      // while it plays: back, and stopped
    r.d.send (0, DeckAct::cueUp);
    r.run (256);
    CHECK (! r.d.view[0].playing);
    CHECK_NEAR (r.at (0), 3, 0.001);
}

TEST ("decks: hot cues are set on the beat, jumped to in time, and cleared")
{
    Rig r;
    auto* t = r.put (0, beats (120, 0.1, 60), 120, 0.1);
    r.d.send (0, DeckAct::seek, 4.17);
    r.d.send (0, DeckAct::hotCue, 2);
    r.run (256);
    CHECK_NEAR (t->cues[2].load(), 4.1, 1e-6);
    r.d.send (0, DeckAct::seek, 20.1);
    r.d.send (0, DeckAct::play);
    r.run (4800);      // a tenth of a second into the beat
    r.d.send (0, DeckAct::hotCue, 2);
    r.run (256);
    CHECK_NEAR (r.at (0), 4.1 + 0.1 + 256 / kRate, 1e-4);
    r.d.send (0, DeckAct::clearCue, 2);
    r.run (256);
    CHECK (t->cues[2].load() < 0);
}

TEST ("decks: loops are exact, can be halved, left and gone back to")
{
    Rig r;
    r.put (0, beats (120, 0, 60), 120, 0);
    r.d.send (0, DeckAct::seek, 8.02);
    r.d.send (0, DeckAct::play);
    r.run (256);
    r.d.send (0, DeckAct::beatLoop, 4);
    const auto a = r.run (48000 * 6);
    CHECK (r.d.view[0].looping);
    CHECK_NEAR (r.d.view[0].loopStart.load(), 8, 1e-6);
    CHECK_NEAR (r.d.view[0].loopEnd.load(), 10, 1e-6);
    const double where = 8.02 + 6 + 256 / kRate;
    CHECK_NEAR (r.at (0), 8 + std::fmod (where - 8, 2), 0.001);
    // one round is the next
    float worst = 0;
    for (int i = 48000; i < 96000; ++i) worst = std::max (worst, std::abs (a.getSample (0, i) - a.getSample (0, i + 96000)));
    CHECK (worst < 0.02f);
    r.d.send (0, DeckAct::scaleLoop, 0.5);
    r.run (48000);
    CHECK_NEAR (r.d.view[0].loopEnd.load(), 9, 1e-6);
    CHECK (r.at (0) >= 8 && r.at (0) < 9.01);
    r.d.send (0, DeckAct::beatJump, 8);
    r.run (4800);
    CHECK_NEAR (r.d.view[0].loopStart.load(), 12, 1e-6);
    CHECK (r.at (0) >= 12 && r.at (0) < 13.01);
    r.d.send (0, DeckAct::reloop);
    r.run (96000);
    CHECK (! r.d.view[0].looping && r.at (0) > 13);
    r.d.send (0, DeckAct::reloop);
    r.run (4800);
    CHECK (r.d.view[0].looping && r.at (0) < 13.01);
    r.d.send (0, DeckAct::reloop);
    r.d.send (0, DeckAct::loopIn);
    r.run (72000);
    r.d.send (0, DeckAct::loopOut);
    r.run (256);
    CHECK (r.d.view[0].looping);
    const double len = r.d.view[0].loopEnd - r.d.view[0].loopStart;
    CHECK_NEAR (len / 0.5, std::round (len / 0.5), 1e-6);
}

TEST ("decks: sync makes the tempos the same and the beats fall together, also at half and double")
{
    for (auto [a, b] : { std::pair (124.0, 128.0), { 128.0, 124.0 }, { 140.0, 70.0 }, { 87.0, 174.0 } })
        for (bool lock : { false, true })
        {
            Rig r;
            auto* t0 = r.put (0, beats (a, 0.13, 60), a, 0.13);
            auto* t1 = r.put (1, beats (b, 0.31, 60), b, 0.31);
            r.d.deck[0].tempo = 0.25f;
            for (auto& s : r.d.deck) s.keyLock = lock;
            r.d.send (0, DeckAct::play);
            r.run (70000);
            r.d.send (1, DeckAct::sync);
            r.d.send (1, DeckAct::play);
            r.run (48000 * 8, 480);
            CHECK (r.d.view[1].synced);
            const double p0 = (r.at (0) - 0.13) / t0->grid().beat(), p1 = (r.at (1) - 0.31) / t1->grid().beat();
            const double ratio = r.d.bpmNow (1) / r.d.bpmNow (0);
            CHECK_NEAR (ratio, b / a > 1.5 ? 2 : b / a < 0.67 ? 0.5 : 1, 1e-6);
            const double x = ratio > 1.5 ? p0 * 2 - p1 : p0 - p1 / (ratio < 0.67 ? 1 : 1);
            // at half the tempo, one of its beats meets every other one of theirs
            const double off = ratio < 0.67 ? std::abs (p0 / 2 - p1 - std::round (p0 / 2 - p1)) : std::abs (x - std::round (x));
            CHECK (off < 0.02 || std::abs (off - 0.5) < 0.02);
            if (ratio > 0.67) CHECK (off < 0.02);
        }
}

TEST ("decks: sync follows the other's tempo slider, and pressing it again lets go")
{
    Rig r;
    r.put (0, beats (124, 0, 60), 124, 0);
    r.put (1, beats (126, 0, 60), 126, 0);
    r.d.send (0, DeckAct::play);
    r.d.send (1, DeckAct::play);
    r.d.send (1, DeckAct::sync);
    r.run (4800);
    CHECK_NEAR (r.d.bpmNow (1), 124, 1e-6);
    r.d.deck[0].tempo = 1.0f;
    r.run (48000);
    CHECK_NEAR (r.d.bpmNow (1), 124 * 1.08, 1e-4);
    const double before = r.at (0) / (60.0 / 124) - r.at (1) / (60.0 / 126);
    r.run (48000 * 10);
    const double after = r.at (0) / (60.0 / 124) - r.at (1) / (60.0 / 126);
    CHECK_NEAR (before, after, 0.001);      // they do not drift
    r.d.send (1, DeckAct::sync);
    r.run (4800);
    CHECK_NEAR (r.d.bpmNow (1), 126, 1e-6);
}

TEST ("decks: the platter scratches, stops the music when held, and lets go where it was playing")
{
    Rig r;
    r.put (0, make (60, [] (int, int i) { return tone (300, i); }));
    r.d.send (0, DeckAct::seek, 10);
    r.d.send (0, DeckAct::play);
    r.run (24000);
    r.d.send (0, DeckAct::touch, 1);
    r.run (4800);
    const double held = r.at (0);
    const auto still = r.run (24000);
    CHECK_NEAR (r.at (0), held, 0.005);
    CHECK (still.getMagnitude (0, 12000, 12000) < 0.01f);
    // forward and back by hand
    for (int k = 0; k < 40; ++k)
    {
        r.d.send (0, DeckAct::turn, 0.01);
        r.run (480);
    }
    r.run (9600);
    CHECK_NEAR (r.at (0), held + 0.4, 0.03);
    const double there = r.at (0);
    for (int k = 0; k < 40; ++k)
    {
        r.d.send (0, DeckAct::turn, -0.02);
        r.run (480);
    }
    const auto quiet = r.run (9600);
    CHECK_NEAR (r.at (0), there - 0.8, 0.05);
    CHECK (worstStep (quiet) < 0.1f);
    r.d.send (0, DeckAct::touch, 0);
    const auto on = r.run (24000);
    CHECK (std::abs (r.at (0) - (there - 0.8 + 0.5)) < 0.1);
    CHECK (on.getMagnitude (0, 12000, 12000) > 0.3f);
    CHECK (worstStep (on) < 0.1f);
}

TEST ("decks: a nudge moves the beat a little and then it plays on as before")
{
    Rig r;
    r.put (0, make (60, [] (int, int i) { return tone (300, i); }));
    r.d.send (0, DeckAct::play);
    r.run (48000);
    const double a = r.at (0);
    r.d.send (0, DeckAct::nudge, 0.5);
    r.run (48000);
    const double moved = r.at (0) - a - 1;
    CHECK (moved > 0.002 && moved < 0.05);
    const double b = r.at (0);
    r.run (48000);
    CHECK_NEAR (r.at (0) - b, 1, 1e-4);
}

TEST ("decks: each band is cut to nothing, flat adds up to the sound, and the filter sweeps")
{
    const std::pair<double, int> bands[] = { { 60, 0 }, { 800, 1 }, { 8000, 2 } };
    for (auto [hz, band] : bands)
    {
        Rig r;
        r.put (0, make (20, [hz = hz] (int, int i) { return tone (hz, i); }));
        r.d.send (0, DeckAct::play);
        const float flat = r.run (48000).getMagnitude (0, 24000, 24000);
        CHECK (flat > 0.36f && flat < 0.44f);
        auto& s = r.d.deck[0];
        (band == 0 ? s.low : band == 1 ? s.mid : s.high) = 0.0f;
        const float cut = r.run (48000).getMagnitude (0, 24000, 24000);
        CHECK (cut < flat * 0.12f);
        (band == 0 ? s.low : band == 1 ? s.mid : s.high) = 0.5f;
        s.filter = band == 0 ? 1.0f : 0.0f;
        const float filtered = r.run (48000).getMagnitude (0, 24000, 24000);
        CHECK (filtered < flat * 0.35f);
        s.filter = 0.5f;
        const auto back = r.run (48000);
        CHECK (std::abs (back.getMagnitude (0, 24000, 24000) - flat) < 0.02f);
    }
}

TEST ("decks: crossfader, faders, headphones on outputs three and four")
{
    Rig r;
    r.put (0, make (30, [] (int, int i) { return tone (200, i); }));
    r.put (1, make (30, [] (int, int i) { return tone (3000, i); }));
    r.d.send (0, DeckAct::play);
    r.d.send (1, DeckAct::play);
    for (bool sharp : { false, true })
    {
        r.d.sharpFader = sharp;
        r.d.crossfader = 0.0f;
        CHECK_NEAR (pitchOf (r.run (48000), 24000), 200, 1);
        r.d.crossfader = 1.0f;
        CHECK_NEAR (pitchOf (r.run (48000), 24000), 3000, 5);
        r.d.crossfader = 0.5f;
        CHECK (r.run (48000).getMagnitude (0, 24000, 24000) > 0.7f);
    }
    r.d.deck[0].fader = 0.0f;
    CHECK_NEAR (pitchOf (r.run (48000), 24000), 3000, 5);
    // the one that is faded out, heard beforehand
    r.d.deck[0].headphones = true;
    r.d.phonesMix = 0.0f;
    const auto a = r.run (48000, 256, 4);
    juce::AudioBuffer<float> ears (1, 48000);
    ears.copyFrom (0, 0, a, 2, 0, 48000);
    CHECK_NEAR (pitchOf (ears, 24000), 200, 1);
    CHECK_NEAR (pitchOf (a, 24000), 3000, 5);
}

TEST ("decks: too loud is rounded off, never over")
{
    Rig r;
    for (int i : { 0, 1 })
    {
        r.put (i, make (10, [] (int, int k) { return tone (110, k) * 2.4f; }));
        r.d.deck[i].trim = 1.0f;
        r.d.deck[i].low = 1.0f;
        r.d.send (i, DeckAct::play);
    }
    r.d.level = 1.0f;
    const auto a = r.run (96000);
    CHECK (a.getMagnitude (0, 96000) <= 1.0f);
    for (int i = 0; i < a.getNumSamples(); ++i) CHECK (std::isfinite (a.getSample (0, i)));
}

TEST ("decks: every effect is heard on a deck and on both, switches off, and never runs away")
{
    for (int k = 0; k < (int) Decks::fxList().size(); ++k)
        for (int to : { 0, 2 })
        {
            Rig plain, r;
            for (auto* x : { &plain, &r })
            {
                x->put (0, beats (126, 0, 30), 126, 0);
                x->d.send (0, DeckAct::play);
            }
            r.d.fxKind = k;
            r.d.fxTo = to;
            r.d.fxAmount = 0.8f;
            r.run (48000);
            plain.run (48000);
            r.d.fxOn = true;
            const auto a = r.run (96000), b = plain.run (96000);
            float diff = 0;
            for (int i = 0; i < 96000; ++i) diff = std::max (diff, std::abs (a.getSample (0, i) - b.getSample (0, i)));
            CHECK (diff > 0.02f);
            CHECK (a.getMagnitude (0, 96000) <= 1.0f);
            r.d.fxOn = false;
            r.d.send (0, DeckAct::playOn, 0);
            r.run (48000 * 40, 1024);
            CHECK (r.run (4800).getMagnitude (0, 4800) < 0.002f);
        }
}

TEST ("decks: what is mixed is what is recorded")
{
    struct Catch final : InputSink
    {
        std::vector<float> l;
        void push (const float* const* in, int, int n, double) override { l.insert (l.end(), in[0], in[0] + n); }
    } sink;
    Rig r;
    r.put (0, make (10, [] (int, int i) { return tone (500, i); }));
    r.d.send (0, DeckAct::play);
    r.run (4800);
    r.d.setSink (&sink);
    const auto a = r.run (48000);
    r.d.setSink (nullptr);
    r.run (4800);
    CHECK_EQ ((int) sink.l.size(), 48000);
    float worst = 0;
    for (int i = 0; i < 48000; ++i) worst = std::max (worst, std::abs (sink.l[(size_t) i] - a.getSample (0, i)));
    CHECK (worst < 0.01f);      // the level knob at its middle setting is unity
}

TEST ("decks: hammered from all sides, nothing breaks")
{
    juce::Random rnd (5);
    Rig r;
    for (int i : { 0, 1 }) r.put (i, beats (120 + 4 * i, 0.1, 20), 120 + 4 * i, 0.1);
    for (int k = 0; k < 6000; ++k)
    {
        const int d = rnd.nextInt (2);
        const auto act = (DeckAct) rnd.nextInt ((int) DeckAct::gridHere + 1);
        const double values[] = { rnd.nextDouble() * 2 - 1, (double) rnd.nextInt (9), std::pow (2.0, rnd.nextInt (9) - 4), rnd.nextDouble() * 30 - 3 };
        r.d.send (d, act, values[rnd.nextInt (4)]);
        if (k % 7 == 0)
        {
            auto& s = r.d.deck[d];
            s.tempo = rnd.nextFloat() * 2 - 1;
            s.range = rnd.nextBool() ? 0.5f : 0.06f;
            s.shift = (float) (rnd.nextInt (25) - 12);
            s.keyLock = rnd.nextBool();
            s.quantise = rnd.nextBool();
            s.low = rnd.nextFloat();
            s.filter = rnd.nextFloat();
            r.d.crossfader = rnd.nextFloat();
            r.d.fxKind = rnd.nextInt (20) - 2;
            r.d.fxTo = rnd.nextInt (4) - 1;
            r.d.fxOn = rnd.nextBool();
            r.d.fxAmount = rnd.nextFloat();
        }
        if (k % 500 == 0)
        {
            r.put (d, beats (100 + rnd.nextInt (60), 0, 8), 100 + rnd.nextInt (60), 0);
            r.d.collect();
        }
        const auto a = r.run (1 + rnd.nextInt (600));
        const float top = a.getMagnitude (0, a.getNumSamples());
        CHECK (std::isfinite (top) && top <= 1.0f);
        CHECK (std::isfinite (r.at (d)) && r.at (d) >= 0);
    }
}

TEST ("decks: light enough")
{
    Rig r;
    for (int i : { 0, 1 })
    {
        r.put (i, beats (126, 0.1, 60), 126, 0.1);
        r.d.deck[i].keyLock = true;
        r.d.deck[i].tempo = 0.4f;
        r.d.send (i, DeckAct::play);
    }
    r.d.fxOn = true;
    const double t = juce::Time::getMillisecondCounterHiRes();
    r.run (48000 * 10, 480);
    const double ms = juce::Time::getMillisecondCounterHiRes() - t;
    std::printf ("[%.1f%% of a core] ", ms / 100);
    CHECK (ms < 2500);
}

TEST ("decks: the tempo and the first beat are found, to the thousandth")
{
    for (auto [bpm, first] : { std::pair (126.0, 0.21), { 140.0, 0.05 }, { 87.5, 0.4 }, { 174.0, 0.0 }, { 123.37, 0.3 }, { 100.0, 0.55 } })
    {
        const auto a = beats (bpm, first, 60);
        const auto g = findGrid (*a, std::round (bpm * 1.006));      // the first guess is a little off
        CHECK_NEAR (g.bpm, bpm, 0.02);
        const double d = (first - g.first) / (60 / bpm), off = std::abs (d - std::round (d)) * 60 / bpm;
        std::printf ("[%.2f: %.3f, %.1f ms] ", bpm, g.bpm, off * 1000);
        CHECK (off < 0.012);
    }
    CHECK (findGrid (*make (2, [] (int, int) { return 0.0f; })).bpm == 0);
    CHECK (findGrid (*make (20, [] (int, int) { return 0.0f; }), 120).first >= 0);
}

TEST ("decks: keys are named, and what goes with what is what musicians say")
{
    // round the circle: a fifth up is the next number, and the relative has the same one
    CHECK (openKey (0, false) == "1d" && openKey (9, true) == "1m");      // C major, A minor
    CHECK (openKey (7, false) == "2d" && openKey (4, true) == "2m");      // G major, E minor
    CHECK (openKey (5, false) == "12d" && openKey (-1, false).isEmpty());
    std::set<juce::String> all;
    for (int k = 0; k < 12; ++k)
        for (bool m : { false, true }) all.insert (openKey (k, m));
    CHECK_EQ ((int) all.size(), 24);
    CHECK_EQ (keyMatch (0, false, 0, false), 100);
    CHECK (keyMatch (0, false, 9, true) >= 85 && keyMatch (0, false, 7, false) >= 85 && keyMatch (0, false, 5, false) >= 85);
    CHECK (keyMatch (0, false, 6, false) <= 20 && keyMatch (0, false, 1, false) < 50);
    for (int a = 0; a < 12; ++a)
        for (int b = 0; b < 12; ++b)
            for (int t = 1; t < 12; ++t) CHECK_EQ (keyMatch (a, false, b, true), keyMatch ((a + t) % 12, false, (b + t) % 12, true));
    // the smallest shift that makes them go together
    CHECK_EQ (shiftToMatch (0, false, 0, false), 0);
    CHECK_EQ (shiftToMatch (0, false, 1, false), -1);
    CHECK_EQ (shiftToMatch (0, false, 11, false), 1);
    for (int a = 0; a < 12; ++a)
        for (int b = 0; b < 12; ++b)
        {
            const int s = shiftToMatch (a, true, b, false);
            CHECK (std::abs (s) <= 6);
            CHECK (keyMatch (a, true, ((b + s) % 12 + 12) % 12, false) >= 85);
        }
    for (int a = 0; a < 12; ++a)
        for (int b = 0; b < 12; ++b) CHECK (std::abs (shiftToMatch (a, true, b, true)) <= 2);
    CHECK (mixMatch ({ 126, 0, false, 6 }, { 126, 0, false, 6 }) > mixMatch ({ 126, 0, false, 6 }, { 126, 6, false, 6 }));
    CHECK (mixMatch ({ 126, 0, false, 6 }, { 127, 0, false, 6 }) > mixMatch ({ 126, 0, false, 6 }, { 150, 0, false, 6 }));
    CHECK (mixMatch ({ 140, 0, false, 6 }, { 70, 0, false, 6 }) > 80);
    CHECK (mixMatch ({ 126, 0, false, 6 }, { 126, 0, false, 7 }) > mixMatch ({ 126, 0, false, 6 }, { 126, 0, false, 1 }));
}

TEST ("decks: a song's energy and its parts are found")
{
    // quiet, then loud, then quiet, at 120: the changes are at 16 and 48 seconds
    const auto kicks = beats (120, 0, 64);
    const auto song = make (64,
                            [&] (int c, int i)
                            {
                                const double t = i / kRate;
                                const bool drop = t >= 16 && t < 48;
                                return drop ? kicks->audio.getSample (c, i) + 0.25f * (float) std::sin (i * 0.9) * (float) std::sin (i * 0.31) : 0.06f * tone (200, i);
                            });
    const auto parts = findParts (*song, { 120, 0 });
    const auto has = [&] (double t) { return std::any_of (parts.begin(), parts.end(), [t] (double x) { return std::abs (x - t) < 0.3; }); };
    CHECK (! parts.empty() && parts.size() <= (size_t) kHotCues);
    CHECK (has (0) && has (16) && has (48));
    CHECK (std::is_sorted (parts.begin(), parts.end()));
    const auto quiet = make (30, [] (int, int i) { return 0.05f * tone (200, i); });
    const int low = energyOf (*quiet), high = energyOf (*kicks),
              most = energyOf (*make (30, [] (int, int i) { return 0.9f * (float) std::sin (i * 1.7) * (float) std::sin (i * 0.013 * i); }));
    std::printf ("[%d %d %d] ", low, high, most);
    CHECK (low >= 1 && low < high && high < most && most <= 10);
}

// ---------------------------------------------------------------- DDJ-FLX4
namespace
{
juce::MidiMessage raw (int a, int b, int c)
{
    return juce::MidiMessage (a, b, c);
}
}

TEST ("decks: every control of a DDJ-FLX4 does what is written on it")
{
    Rig r;
    DeckMidi midi (r.d);
    std::vector<std::pair<int, int>> loads;
    int browsed = 0;
    midi.onLoad = [&] (int d) { loads.push_back ({ d, 0 }); };
    midi.onBrowse = [&] (int by) { browsed += by; };
    for (int i : { 0, 1 }) r.put (i, beats (120, 0, 60), 120, 0);
    for (int i : { 0, 1 })
    {
        const int note = 0x90 + i, cc = 0xb0 + i, pads = 0x97 + i * 2;
        CHECK (midi.incoming (raw (note, 0x0b, 127)));
        midi.incoming (raw (note, 0x0b, 0));
        r.run (48000);
        CHECK (r.d.view[i].playing && r.at (i) > 0.9);
        midi.incoming (raw (note, 0x0c, 127));
        midi.incoming (raw (note, 0x0c, 0));
        r.run (256);
        CHECK (! r.d.view[i].playing);
        // fourteen bits: the coarse half, then the fine one
        midi.incoming (raw (cc, 0x00, 127));
        midi.incoming (raw (cc, 0x20, 127));
        CHECK_NEAR (r.d.deck[i].tempo.load(), 1, 0.001);
        midi.incoming (raw (cc, 0x00, 64));
        midi.incoming (raw (cc, 0x20, 0));
        CHECK_NEAR (r.d.deck[i].tempo.load(), 0, 0.001);
        midi.incoming (raw (cc, 0x00, 0));
        midi.incoming (raw (cc, 0x20, 0));
        CHECK_NEAR (r.d.deck[i].tempo.load(), -1, 0.001);
        midi.incoming (raw (cc, 0x00, 64));
        midi.incoming (raw (cc, 0x20, 0));
        const std::pair<int, std::atomic<float>*> knobs[] = {
            { 0x04, &r.d.deck[i].trim }, { 0x07, &r.d.deck[i].high }, { 0x0b, &r.d.deck[i].mid }, { 0x0f, &r.d.deck[i].low }, { 0x13, &r.d.deck[i].fader }
        };
        for (auto& [n, k] : knobs)
        {
            midi.incoming (raw (cc, n, 127));
            midi.incoming (raw (cc, n + 32, 127));
            CHECK_NEAR (k->load(), 1, 1e-6);
            midi.incoming (raw (cc, n, 0));
            midi.incoming (raw (cc, n + 32, 0));
            CHECK_NEAR (k->load(), 0, 1e-6);
            midi.incoming (raw (cc, n, 64));
            midi.incoming (raw (cc, n + 32, 0));
            CHECK_NEAR (k->load(), 0.5, 0.001);
        }
        midi.incoming (raw (0xb6, 0x17 + i, 127));
        CHECK (r.d.deck[i].filter.load() > 0.99f);
        midi.incoming (raw (0xb6, 0x17 + i, 64));
        CHECK_NEAR (r.d.deck[i].filter.load(), 0.5, 0.005);
        midi.incoming (raw (note, 0x54, 127));
        CHECK (r.d.deck[i].headphones);
        midi.incoming (raw (note, 0x54, 0));
        CHECK (r.d.deck[i].headphones);
        // hot cue, loop and jump pads
        r.d.send (i, DeckAct::seek, 8);
        r.run (256);
        midi.incoming (raw (pads, 0x03, 127));
        midi.incoming (raw (pads, 0x03, 0));
        r.run (256);
        CHECK_NEAR (r.d.track (i)->cues[3].load(), 8, 0.001);
        midi.incoming (raw (pads + 1, 0x03, 127));      // with Shift
        r.run (256);
        CHECK (r.d.track (i)->cues[3].load() < 0);
        midi.incoming (raw (note, 0x0b, 127));
        midi.incoming (raw (pads, 0x64, 127));
        r.run (256);
        CHECK (r.d.view[i].looping);
        CHECK_NEAR (r.d.view[i].loopEnd - r.d.view[i].loopStart, 2, 1e-6);
        midi.incoming (raw (pads, 0x64, 127));
        r.run (256);
        CHECK (! r.d.view[i].looping);
        const double was = r.at (i);
        midi.incoming (raw (pads, 0x27, 127));
        r.run (256);
        CHECK (r.at (i) > was + 1);
        // loop buttons
        midi.incoming (raw (note, 0x10, 127));
        r.run (48000);
        midi.incoming (raw (note, 0x11, 127));
        r.run (256);
        CHECK (r.d.view[i].looping);
        const double len = r.d.view[i].loopEnd - r.d.view[i].loopStart;
        midi.incoming (raw (note, 0x51, 127));
        r.run (256);
        CHECK_NEAR (r.d.view[i].loopEnd - r.d.view[i].loopStart, len / 2, 1e-6);
        midi.incoming (raw (note, 0x53, 127));
        r.run (256);
        CHECK_NEAR (r.d.view[i].loopEnd - r.d.view[i].loopStart, len, 1e-6);
        midi.incoming (raw (note, 0x4d, 127));
        r.run (256);
        CHECK (! r.d.view[i].looping);
        // the platter
        midi.incoming (raw (note, 0x36, 127));
        r.run (4800);
        CHECK (r.d.view[i].touched);
        const double p = r.at (i);
        for (int k = 0; k < 30; ++k)
        {
            midi.incoming (raw (cc, 0x22, 64 + 5));
            r.run (480);
        }
        r.run (9600);
        CHECK (r.at (i) > p + 0.2);
        const double q = r.at (i);
        for (int k = 0; k < 30; ++k)
        {
            midi.incoming (raw (cc, 0x22, 64 - 5));
            r.run (480);
        }
        r.run (9600);
        CHECK_NEAR (r.at (i), q - 30 * 5 * 1.8 / 720, 0.05);
        midi.incoming (raw (note, 0x36, 0));
        r.run (4800);
        CHECK (! r.d.view[i].touched);
        midi.incoming (raw (note, 0x60, 127));      // the range of the slider
        CHECK (r.d.deck[i].range.load() > 0.081f || r.d.deck[i].range.load() < 0.079f);
        midi.incoming (raw (0x96, 0x46 + i, 127));
        CHECK_EQ ((int) loads.size(), i + 1);
        CHECK_EQ (loads.back().first, i);
    }
    midi.incoming (raw (0xb6, 0x1f, 127));
    CHECK (r.d.crossfader.load() > 0.99f);
    midi.incoming (raw (0xb6, 0x1f, 0));
    CHECK (r.d.crossfader.load() < 0.01f);
    midi.incoming (raw (0xb6, 0x0c, 127));
    CHECK (r.d.phonesMix.load() > 0.99f);
    midi.incoming (raw (0xb6, 0x40, 1));
    midi.incoming (raw (0xb6, 0x40, 1));
    midi.incoming (raw (0xb6, 0x40, 127));
    CHECK_EQ (browsed, 1);
    midi.incoming (raw (0x94, 0x47, 127));
    CHECK (r.d.fxOn);
    midi.incoming (raw (0x94, 0x47, 0));
    midi.incoming (raw (0x94, 0x47, 127));
    CHECK (! r.d.fxOn);
    midi.incoming (raw (0xb4, 0x02, 127));
    CHECK (r.d.fxAmount.load() > 0.99f);
    const int fx = r.d.fxKind;
    midi.incoming (raw (0x94, 0x63, 127));
    CHECK (r.d.fxKind != fx);
    // sync needs the two to have beats, which they have
    midi.incoming (raw (0x91, 0x58, 127));
    r.run (256);
    CHECK (r.d.view[1].synced);
    // anything else is passed by, and nothing of it hurts
    juce::Random rnd (3);
    for (int k = 0; k < 20000; ++k) midi.incoming (raw (0x80 + rnd.nextInt (0x70), rnd.nextInt (128), rnd.nextInt (128)));
    CHECK (std::isfinite (r.run (4800).getMagnitude (0, 4800)));
}

TEST ("decks: the lights say what is so, and only when it changes")
{
    Rig r;
    DeckMidi midi (r.d);
    std::vector<juce::MidiMessage> sent;
    midi.sendOut = [&] (const juce::MidiMessage& m) { sent.push_back (m); };
    r.put (0, beats (120, 0, 60), 120, 0);
    midi.lights();
    const auto lit = [&] (int status, int note)
    {
        int v = -1;
        for (auto& m : sent)
            if (m.getRawData()[0] == status && m.getRawData()[1] == note) v = m.getRawData()[2];
        return v;
    };
    CHECK_EQ (lit (0x90, 0x0b), 0);
    CHECK_EQ (lit (0x97, 0x02), 0);
    sent.clear();
    midi.lights();
    CHECK (sent.empty());
    r.d.send (0, DeckAct::play);
    r.d.send (0, DeckAct::hotCue, 2);
    r.d.deck[0].headphones = true;
    r.run (256);
    midi.lights();
    CHECK_EQ (lit (0x90, 0x0b), 127);
    CHECK_EQ (lit (0x97, 0x02), 127);
    CHECK_EQ (lit (0x90, 0x54), 127);
    CHECK (sent.size() <= 14);
}

TEST ("decks: another controller is taught, and remembers")
{
    Rig r;
    DeckMidi midi (r.d);
    midi.setFlx (false);
    r.put (1, beats (120, 0, 60), 120, 0);
    CHECK (! midi.incoming (raw (0x92, 0x20, 127)));
    midi.learn (1, DeckControl::play);
    CHECK (midi.incoming (raw (0x92, 0x20, 127)));
    CHECK (! midi.isLearning());
    midi.incoming (raw (0x92, 0x20, 127));
    r.run (256);
    CHECK (r.d.view[1].playing);
    midi.learn (0, DeckControl::crossfader);
    midi.incoming (raw (0xb3, 0x05, 10));
    midi.incoming (raw (0xb3, 0x05, 127));
    CHECK (r.d.crossfader.load() > 0.99f);
    const auto kept = midi.taught();
    DeckMidi other (r.d);
    other.setFlx (false);
    other.teach (kept);
    other.incoming (raw (0xb3, 0x05, 0));
    CHECK (r.d.crossfader.load() < 0.01f);
    other.teach ("nonsense\n1,2\n9,9,9,9,9\n-4,x,y,z");
    CHECK (! other.incoming (raw (0xb3, 0x05, 0)));
}

TEST ("decks: the pads do what their mode says, on a controller that changes its notes and on one that does not")
{
    Rig r;
    DeckMidi midi (r.d);
    std::vector<juce::MidiMessage> sent;
    midi.sendOut = [&] (const juce::MidiMessage& m) { sent.push_back (m); };
    for (int i : { 0, 1 }) r.put (i, beats (120, 0, 60), 120, 0);
    static constexpr int buttons[] = { 0x1b, 0x1e, 0x20, 0x22, 0x69, 0x6b, 0x6d, 0x6f };
    for (int d : { 0, 1 })
        for (bool changes : { true, false })
        {
            const int note = 0x90 + d, pads = 0x97 + 2 * d;
            const auto base = [&] (PadMode m) { return changes ? (int) m << 4 : 0; };
            for (int m = 0; m < 8; ++m)
            {
                midi.incoming (raw (note, buttons[m], 127));
                midi.incoming (raw (note, buttons[m], 0));
                CHECK_EQ ((int) midi.padMode (d), m);
                midi.lights();
                // one mode is lit, and only one
                std::map<int, int> lit;
                for (auto& x : sent)
                    if (x.getRawData()[0] == note) lit[x.getRawData()[1]] = x.getRawData()[2];
                for (int k = 0; k < 8; ++k) CHECK_EQ (lit[buttons[k]], k == m ? 127 : 0);
            }
            const auto choose = [&] (PadMode m) { midi.incoming (raw (note, buttons[(int) m], 127)); };
            const auto press = [&] (PadMode m, int p)
            {
                midi.incoming (raw (pads, base (m) + p, 127));
                r.run (256);
            };
            r.d.send (d, DeckAct::seek, 10);
            r.run (256);
            choose (PadMode::beatJump);
            static constexpr double jump[] = { -1, 1, -2, 2, -4, 4, -8, 8 };
            for (int p = 0; p < 8; ++p)
            {
                const double was = r.at (d);
                press (PadMode::beatJump, p);
                CHECK_NEAR (r.at (d) - was, jump[p] * 0.5, 1e-6);
            }
            choose (PadMode::hotCue);
            press (PadMode::hotCue, 5);
            CHECK_NEAR (r.d.track (d)->cues[5].load(), 10, 1e-3);
            choose (PadMode::beatLoop);
            press (PadMode::beatLoop, 4);
            CHECK (r.d.view[d].looping);
            press (PadMode::beatLoop, 4);
            CHECK (! r.d.view[d].looping);
            for (auto m : { PadMode::padFx1, PadMode::padFx2 })
            {
                choose (m);
                press (m, 3);
                CHECK_EQ (r.d.padFx[d].load(), m == PadMode::padFx1 ? 3 : 11);
                midi.incoming (raw (pads, base (m) + 3, 0));
                CHECK_EQ (r.d.padFx[d].load(), -1);
            }
            // held while the mode changes: let go
            choose (PadMode::padFx1);
            press (PadMode::padFx1, 0);
            choose (PadMode::keyShift);
            CHECK_EQ (r.d.padFx[d].load(), -1);
            press (PadMode::keyShift, 2);
            CHECK_NEAR (r.d.deck[d].shift.load(), 2, 1e-6);
            press (PadMode::keyShift, 0);
            // chosen on the screen instead
            midi.setPadMode (d, PadMode::beatJump);
            const double was = r.at (d);
            midi.incoming (raw (pads, base (PadMode::keyShift) + 1, 127));
            r.run (256);
            CHECK_NEAR (r.at (d) - was, 0.5, 1e-6);
            choose (PadMode::hotCue);
            midi.incoming (raw (pads, 0x05, 127));
            r.d.send (d, DeckAct::playOn, 0);
            r.d.send (d, DeckAct::clearCue, 5);
            r.run (256);
        }
    CHECK (midi.lastMessage().contains ("127") || midi.lastMessage().contains ("7F"));
}

TEST ("decks: the effect's switch, its beats, the cue buttons and the held loop")
{
    Rig r;
    DeckMidi midi (r.d);
    r.put (0, beats (120, 0, 60), 120, 0);
    midi.incoming (raw (0x94, 0x10, 127));
    CHECK_EQ (r.d.fxTo.load(), 0);
    midi.incoming (raw (0x95, 0x11, 127));      // to the other one, in whichever order
    midi.incoming (raw (0x94, 0x10, 0));
    CHECK_EQ (r.d.fxTo.load(), 1);
    midi.incoming (raw (0x95, 0x11, 0));
    CHECK_EQ (r.d.fxTo.load(), 2);
    for (int k = 0; k < 20; ++k) midi.incoming (raw (0x94, 0x4b, 127));
    CHECK_EQ (r.d.fxBeat.load(), Decks::kFxBeatCount - 1);
    for (int k = 0; k < 20; ++k) midi.incoming (raw (0x94, 0x4a, 127));
    CHECK_EQ (r.d.fxBeat.load(), 0);
    r.d.track (0)->cues[0] = 4;
    r.d.track (0)->cues[1] = 12;
    r.d.send (0, DeckAct::seek, 8);
    r.run (256);
    midi.incoming (raw (0x90, 0x53, 127));
    r.run (256);
    CHECK_NEAR (r.at (0), 12, 1e-6);
    midi.incoming (raw (0x90, 0x51, 127));
    r.run (256);
    CHECK_NEAR (r.at (0), 4, 1e-6);
    r.d.send (0, DeckAct::playOn, 1);
    r.run (256);
    midi.incoming (raw (0x90, 0x10, 127));
    r.run (256);
    juce::Thread::sleep (520);
    midi.lights();
    r.run (256);
    CHECK (r.d.view[0].looping);
    CHECK_NEAR (r.d.view[0].loopEnd - r.d.view[0].loopStart, 2, 1e-6);
    // pressed shortly, it is only where a loop begins
    r.d.send (0, DeckAct::reloop);
    midi.incoming (raw (0x90, 0x10, 127));
    midi.incoming (raw (0x90, 0x10, 0));
    r.run (256);
    juce::Thread::sleep (520);
    midi.lights();
    r.run (256);
    CHECK (! r.d.view[0].looping);
}

TEST ("decks: an echo is as many beats long as it says")
{
    for (int beat : { 1, 2, 3, 4 })
    {
        Rig r;
        // one click, and then nothing
        r.put (0, make (30, [] (int, int i) { return i >= 48000 && i < 48100 ? 0.5f : 0.0f; }), 120, 0);
        r.d.send (0, DeckAct::play);
        r.d.fxKind = 0;
        r.d.fxTo = 0;
        r.d.fxOn = true;
        r.d.fxAmount = 1.0f;
        r.d.fxBeat = beat;
        const auto a = r.run (48000 * 5);
        const int wait = (int) (Decks::kFxBeats[beat] * 24000);
        int at = 0;
        float top = 0;
        for (int i = 48000 + 2000; i < 48000 + wait + 2000; ++i)
            if (std::abs (a.getSample (0, i)) > top)
            {
                top = std::abs (a.getSample (0, i));
                at = i;
            }
        CHECK (top > 0.02f);
        CHECK (std::abs (at - 48000 - wait) < 400);
    }
}

TEST ("decks: every pad effect is heard while it is held, and leaves when let go")
{
    for (int k = 0; k < (int) Decks::padFxList().size(); ++k)
    {
        Rig plain, r;
        for (auto* x : { &plain, &r })
        {
            x->put (0, beats (126, 0, 30), 126, 0);
            x->d.send (0, DeckAct::play);
            x->run (48000);
        }
        r.d.padFx[0] = k;
        const auto a = r.run (96000), b = plain.run (96000);
        float diff = 0;
        for (int i = 0; i < 96000; ++i) diff = std::max (diff, std::abs (a.getSample (0, i) - b.getSample (0, i)));
        CHECK (diff > 0.02f);
        CHECK (a.getMagnitude (0, 96000) <= 1.0f);
        r.d.padFx[0] = -1;
        r.run (48000 * 12, 1024);
        plain.run (48000 * 12, 1024);
        const auto c = r.run (48000), e = plain.run (48000);
        float left = 0;
        for (int i = 0; i < 48000; ++i) left = std::max (left, std::abs (c.getSample (0, i) - e.getSample (0, i)));
        CHECK (left < 0.01f);
    }
}

TEST ("decks: a song whose first minute has no drums still has a tempo")
{
    auto song = beats (143, 0, 150);
    auto& x = const_cast<AudioAsset&> (*song).audio;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 65 * 48000; ++i) x.setSample (c, i, 0.1f * std::sin ((float) i * 0.02f));
    CHECK_NEAR (findGrid (*song).bpm, 143, 0.05);
}

TEST ("rekordbox: a collection is read, and nonsense is not")
{
    const auto f = juce::File::createTempFile ("xml");
    f.replaceWithText (R"(<?xml version="1.0" encoding="UTF-8"?><DJ_PLAYLISTS Version="1.0.0"><PRODUCT Name="rekordbox"/><COLLECTION Entries="3">
<TRACK Location="file://localhost/C:/Music/%5bA%5d%20B%20+%20C%20%c3%bc.mp3" AverageBpm="174.00" Tonality="0F#m" Comments="0F#m - 7"><TEMPO Inizio="0.500" Bpm="120.00" Metro="4/4" Battito="3"/>
<POSITION_MARK Type="0" Start="1.5" Num="0"/><POSITION_MARK Type="0" Start="9" Num="-1"/><POSITION_MARK Type="0" Start="-4" Num="3"/><POSITION_MARK Type="0" Start="4" Num="99"/></TRACK>
<TRACK Location="file://localhost/C:/Music/two.mp3" AverageBpm="100.00"><TEMPO Inizio="0" Bpm="99.00" Battito="1"/><TEMPO Inizio="9" Bpm="101.00" Battito="1"/></TRACK>
<TRACK Location="soundcloud:1" AverageBpm="nan"/><TRACK/></COLLECTION></DJ_PLAYLISTS>)");
    const auto a = readRekordbox (f);
    CHECK_EQ ((int) a.size(), 2);
    if (a.size() == 2)
    {
        // the collection was written on Windows: read there it is that path, read elsewhere it is one that is not there
#if JUCE_WINDOWS
        CHECK (a[0].path == juce::String::fromUTF8 ("C:\\Music\\[A] B + C \xc3\xbc.mp3"));
#else
        CHECK (a[0].path == juce::String::fromUTF8 ("/C:/Music/[A] B + C \xc3\xbc.mp3"));
#endif
        CHECK (a[0].steady && a[0].key == 6 && a[0].minor && a[0].energy == 7);
        CHECK_NEAR (a[0].bpm, 120, 1e-9);
        CHECK_NEAR (a[0].first, 1.5, 1e-9);      // the third beat at half a second: the bar before began at -0.5
        CHECK_NEAR (a[0].cues[0], 1.5, 1e-9);
        CHECK (a[0].cues[3] < 0 && a[0].cues[1] < 0);
        CHECK (! a[1].steady);
        CHECK_NEAR (a[1].bpm, 100, 1e-9);
    }
    f.replaceWithText ("<DJ_PLAYLISTS><COLLECTION><TRACK");
    CHECK (readRekordbox (f).empty());
    f.replaceWithText ("hello");
    CHECK (readRekordbox (f).empty());
    f.deleteFile();
    int key = 0;
    bool minor = false;
    CHECK (readKeyName ("Bbm", key, minor) && key == 10 && minor);
    CHECK (readKeyName ("Cb", key, minor) && key == 11 && ! minor);
    CHECK (! readKeyName ("8A", key, minor) || key == 9);
    CHECK (! readKeyName ("hello", key, minor));
}