// Audio to notes, grooves, the metronome and the count-in.
#include "Check.h"
#include "Core/Groove.h"
#include "Core/Merge.h"
#include "Core/ProjectIO.h"
#include "Engine/Transcribe.h"

using namespace lb;
using namespace lbtest;

namespace
{
constexpr double kSr = 48000;

struct Tone
{
    double start, length;
    int key;
    float level = 0.5f;
};

// Plucked or bowed, with overtones.
juce::AudioBuffer<float> play (const std::vector<Tone>& tones, double seconds, int harmonics, double decay)
{
    juce::AudioBuffer<float> b (2, (int) (seconds * kSr));
    b.clear();
    for (auto& t : tones)
    {
        const double hz = 440 * std::exp2 ((t.key - 69) / 12.0);
        const int from = (int) (t.start * kSr), n = (int) (t.length * kSr);
        for (int i = 0; i < n && from + i < b.getNumSamples(); ++i)
        {
            const double s = i / kSr, env = std::min (1.0, s / 0.004) * std::min (1.0, (n - i) / (0.01 * kSr)) * std::exp (-s * decay);
            double x = 0;
            for (int h = 1; h <= harmonics && hz * h < 18000; ++h) x += std::sin (juce::MathConstants<double>::twoPi * hz * h * s + h) / (h * (1 + 0.15 * h));
            for (int c = 0; c < 2; ++c) b.addSample (c, from + i, (float) (x * env * t.level));
        }
    }
    return b;
}

void kick (juce::AudioBuffer<float>& b, double at, float level = 0.8f)
{
    double phase = 0;
    for (int i = 0; i < (int) (0.25 * kSr); ++i)
    {
        const double s = i / kSr, hz = 48 + 130 * std::exp (-s * 35);
        phase += juce::MathConstants<double>::twoPi * hz / kSr;
        const int k = (int) (at * kSr) + i;
        if (k < b.getNumSamples())
            for (int c = 0; c < 2; ++c) b.addSample (c, k, (float) (std::sin (phase) * std::exp (-s * 14)) * level);
    }
}
void noise (juce::AudioBuffer<float>& b, double at, double decay, float level, bool bright, juce::Random& r, float body = 0)
{
    float last = 0, last2 = 0;
    for (int i = 0; i < (int) (0.4 * kSr); ++i)
    {
        const double s = i / kSr;
        float x = r.nextFloat() * 2 - 1;
        if (bright)
        {
            // only the top is left
            const float d = x - 1.8f * last + 0.85f * last2;
            last2 = last;
            last = x;
            x = d * 0.4f;
        }
        x = x * (float) std::exp (-s * decay) + body * (float) (std::sin (juce::MathConstants<double>::twoPi * 190 * s) * std::exp (-s * 25));
        const int k = (int) (at * kSr) + i;
        if (k < b.getNumSamples())
            for (int c = 0; c < 2; ++c) b.addSample (c, k, x * level);
    }
}

Heard hear (const juce::AudioBuffer<float>& b, Listen as)
{
    ListenOptions o;
    o.as = as;
    return transcribe (b, kSr, o);
}

int found (const Heard& h, const std::vector<Tone>& want, double close)
{
    int n = 0;
    for (auto& w : want)
        for (auto& g : h.notes)
            if (g.key == w.key && std::abs (g.start - w.start) < close)
            {
                ++n;
                break;
            }
    return n;
}
}

TEST ("listen: a melody")
{
    for (int harmonics : { 1, 6, 20 })
        for (double decay : { 0.0, 3.0 })
        {
            std::vector<Tone> t;
            const int keys[] = { 60, 64, 67, 72, 71, 67, 62, 48, 50, 55, 36, 84 };
            for (int i = 0; i < 12; ++i) t.push_back ({ 0.1 + 0.3 * i, 0.26, keys[i] });
            const auto h = hear (play (t, 4, harmonics, decay), Listen::melody);
            CHECK (found (h, t, 0.03) >= 11);
            CHECK (h.notes.size() <= 14);
        }
}

TEST ("listen: the same note struck again")
{
    std::vector<Tone> t;
    for (int i = 0; i < 8; ++i) t.push_back ({ 0.05 + 0.25 * i, 0.24, 57 });
    const auto h = hear (play (t, 2.4, 8, 6), Listen::melody);
    CHECK_EQ ((int) h.notes.size(), 8);
    CHECK_EQ (found (h, t, 0.02), 8);
}

TEST ("listen: how hard a note was played")
{
    const auto h = hear (play ({ { 0.1, 0.4, 60, 0.5f }, { 0.8, 0.4, 62, 0.08f } }, 1.5, 6, 2), Listen::melody);
    CHECK_EQ ((int) h.notes.size(), 2);
    if (h.notes.size() == 2) CHECK (h.notes[0].velocity > h.notes[1].velocity + 0.15f);
}

TEST ("listen: chords")
{
    std::vector<Tone> t;
    const int chord[4][4] = { { 48, 60, 64, 67 }, { 45, 57, 60, 64 }, { 53, 57, 60, 65 }, { 43, 59, 62, 67 } };
    for (int c = 0; c < 4; ++c)
        for (int k = 0; k < 4; ++k) t.push_back ({ 0.1 + c * 1.0, 0.9, chord[c][k], 0.2f });
    const auto h = hear (play (t, 4.3, 8, 1.2), Listen::chords);
    const int got = found (h, t, 0.12);
    std::printf ("    chords: %d of 16 found, %d notes written\n", got, (int) h.notes.size());
    CHECK (got >= 14);
    CHECK (h.notes.size() <= 20);
}

TEST ("listen: drums")
{
    juce::Random r (4);
    juce::AudioBuffer<float> b (2, (int) (4.2 * kSr));
    b.clear();
    std::vector<Tone> want;
    for (int beat = 0; beat < 8; ++beat)
    {
        const double at = 0.05 + beat * 0.5;
        if (beat % 2 == 0)
        {
            kick (b, at);
            want.push_back ({ at, 0, heardKick });
        }
        else
        {
            noise (b, at, 16, 0.5f, false, r, 0.6f);
            want.push_back ({ at, 0, heardSnare });
        }
        noise (b, at + 0.25, beat == 7 ? 9.0 : 70.0, 0.3f, true, r);
        want.push_back ({ at + 0.25, 0, beat == 7 ? heardOpenHat : heardClosedHat });
    }
    const auto h = hear (b, Listen::drums);
    const int got = found (h, want, 0.015);
    std::printf ("    drums: %d of 16 found, %d written\n", got, (int) h.notes.size());
    CHECK (got >= 15);
    CHECK (h.notes.size() <= 18);
}

TEST ("listen: what kind of thing it is")
{
    juce::Random r (9);
    juce::AudioBuffer<float> d (2, (int) (4 * kSr));
    d.clear();
    for (int i = 0; i < 8; ++i)
    {
        if (i % 2 == 0)
            kick (d, 0.02 + i * 0.5);
        else
            noise (d, 0.02 + i * 0.5, 16, 0.5f, false, r, 0.6f);
        noise (d, 0.27 + i * 0.5, 60, 0.3f, true, r);
    }
    CHECK (hear (d, Listen::automatic).as == Listen::drums);
    std::vector<Tone> m, c;
    for (int i = 0; i < 10; ++i) m.push_back ({ 0.05 + 0.3 * i, 0.28, 50 + (i * 5) % 17 });
    for (int i = 0; i < 4; ++i)
        for (int k : { 48, 55, 64, 71 }) c.push_back ({ 0.05 + i * 0.8, 0.75, k + i, 0.2f });
    CHECK (hear (play (m, 3.4, 8, 1), Listen::automatic).as == Listen::melody);
    CHECK (hear (play (c, 3.6, 8, 1), Listen::automatic).as == Listen::chords);
}

TEST ("listen: silence, noise, nonsense and stopping")
{
    juce::AudioBuffer<float> b (2, 48000);
    b.clear();
    for (auto as : { Listen::automatic, Listen::drums, Listen::melody, Listen::chords }) CHECK (hear (b, as).notes.empty());
    CHECK (hear (juce::AudioBuffer<float> (0, 0), Listen::chords).notes.empty());
    CHECK (hear (juce::AudioBuffer<float> (1, 10), Listen::melody).notes.empty());
    juce::Random r (3);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 48000; ++i) b.setSample (c, i, i % 1000 == 0 ? NAN : r.nextFloat() - 0.5f);
    for (auto as : { Listen::automatic, Listen::drums, Listen::melody, Listen::chords })
        for (auto& n : hear (b, as).notes)
            CHECK (std::isfinite (n.start) && std::isfinite (n.length) && n.length > 0 && n.key >= 0 && n.key <= 127 && n.velocity > 0 && n.velocity <= 1);
    ListenOptions o;
    o.as = Listen::chords;
    int calls = 0;
    o.progress = [&] (float) { return ++calls < 3; };
    CHECK (transcribe (b, kSr, o).notes.empty());
    CHECK (calls == 3);
}

// ================================================================ grooves
TEST ("groove: moves and weighs notes, in order")
{
    Pattern p;
    p.groove = { 0, "x", 4, { { 0, 1 }, { 0.5f, 0.5f } } };
    p.grooveVelocity = 1;
    CHECK_EQ (played (p, 1, { 0, 100, 60, 0.8f }).start, (Tick) 0);
    CHECK_EQ (played (p, 1, { kStep, 100, 60, 0.8f }).start, kStep + kStep / 2);
    CHECK_NEAR (played (p, 1, { kStep, 100, 60, 0.8f }).velocity, 0.4, 1e-6);
    CHECK_EQ (played (p, 1, { kStep / 2, 100, 60, 0.8f }).start, kStep / 2 + kStep / 4);      // half-way between them
    p.grooveTiming = 0;
    CHECK_EQ (played (p, 1, { kStep, 100, 60, 0.8f }).start, kStep);
    p.grooveTiming = 1;
    juce::Random r (2);
    for (auto& g : builtInGrooves())
    {
        p.groove = g;
        p.length = kPpq * 16;
        Tick last = -1;
        for (Tick t = 0; t < p.length; t += 10 + r.nextInt (40))
        {
            const auto o = played (p, 3, { t, 50, 60, 0.7f });
            CHECK (o.start >= last && o.start < p.length && o.velocity > 0 && o.velocity <= 1);
            last = o.start;
        }
    }
    // without one, nothing changes but the old swing
    Pattern q;
    q.swing = 1;
    CHECK_EQ (played (q, 1, { kStep, 100, 60, 0.8f }).start, kStep + kStep / 3);
}

TEST ("groove: chance is the same every time")
{
    Pattern p;
    p.grooveRandom = 1;
    p.length = kPpq * 64;
    int moved = 0;
    for (int i = 1; i < 200; ++i)
    {
        const Note n { i * kStep, 100, 60, 0.6f };
        const auto a = played (p, 5, n), b = played (p, 5, n);
        CHECK (a == b);
        CHECK (std::abs (a.start - n.start) <= kStep / 4 + 1);
        moved += a.start != n.start;
    }
    CHECK (moved > 150);
}

TEST ("groove: taken from a pattern, and written into one")
{
    Pattern p;
    p.groove = builtInGrooves()[3];      // 66% swing
    p.grooveVelocity = 0;
    for (int i = 0; i < 16; ++i) p.notes[1].push_back ({ i * kStep, 60, 60, 0.6f });
    const auto g = grooveOf (p);
    CHECK_EQ ((int) g.steps.size(), 16);
    if (g.steps.size() == 16)
    {
        CHECK_NEAR (g.steps[0].shift, 0, 0.01);
        CHECK_NEAR (g.steps[1].shift, 0.32, 0.01);
        CHECK_NEAR (g.steps[2].shift, 0, 0.01);
    }
    const auto before = p;
    commitGroove (p);
    CHECK (p.groove.steps.empty());
    for (size_t i = 0; i < 16; ++i) CHECK_EQ (p.notes[1][i].start, played (before, 1, before.notes.at (1)[i]).start);
    CHECK (grooveOf (std::vector<Hit> { { 0, 1 } }, 4).steps.empty());
    CHECK (grooveOf (std::vector<Hit> { { NAN, 1 }, { -5, 1 }, { 1, NAN } }, 4).steps.empty());
}

TEST ("groove: is heard, saved, mended and merged")
{
    Bench b;
    auto p = emptyProject();
    const Id ch = addProbe (p);
    auto* pat = p.patterns.empty() ? &p.addPattern ("x") : p.editPattern (p.patterns[0]->id);
    const Id id = pat->id;
    for (int i = 0; i < 4; ++i) pat->notes[ch].push_back ({ i * kStep, 60, 60, 0.6f });
    pat->groove = { 0, "late", 4, { { 0, 1 }, { 0.5f, 1 } } };
    pat->grooveRandom = 0;
    Groove own { p.newId(), "mine", 3, { { 0.1f, 1.5f } } };
    p.grooves.push_back (own);
    b.engine.sync (p);
    b.engine.setPatternMode (id);
    b.engine.play();
    b.run (48000);
    const auto ons = b.probe (p.channel (ch)->inst.id).ons();
    CHECK (ons.size() >= 4);
    if (ons.size() >= 4)
    {
        CHECK_EQ (ons[0], (juce::int64) 0);
        CHECK_EQ (ons[1], (juce::int64) 9000);      // 6000 and half a step
        CHECK_EQ (ons[2], (juce::int64) 12000);
    }
    const auto f = juce::File::createTempFile (".loopblade");
    CHECK (saveProject (p, f).wasOk());
    const auto r = loadProject (f);
    f.deleteFile();
    CHECK (r.ok);
    CHECK (r.project.grooves == p.grooves);
    CHECK (r.project.pattern (id)->groove == p.pattern (id)->groove);
    auto bad = p;
    bad.grooves[0].perBeat = 900;
    bad.grooves[0].steps[0].shift = NAN;
    auto* bp = bad.editPattern (id);
    bp->groove.steps.resize (5000, { 9, -4 });
    bp->grooveTiming = NAN;
    bp->grooveVelocity = -3;
    bp->grooveRandom = 77;
    validate (bad);
    CHECK_EQ (bad.grooves[0].perBeat, 12);
    CHECK (bad.grooves[0].steps[0].shift >= -0.5f);
    CHECK_EQ ((int) bad.pattern (id)->groove.steps.size(), 128);
    CHECK_NEAR (bad.pattern (id)->grooveTiming, 1, 0);
    CHECK_NEAR (bad.pattern (id)->grooveRandom, 1, 0);
    auto mine = p, theirs = p;
    mine.editPattern (id)->grooveTiming = 0.25f;
    theirs.editPattern (id)->groove = builtInGrooves()[0];
    theirs.grooves[0].name = "renamed";
    const auto m = merge (p, mine, theirs);
    CHECK_NEAR (m.pattern (id)->grooveTiming, 0.25, 0);
    CHECK (m.pattern (id)->groove == builtInGrooves()[0]);
    CHECK (m.grooves[0].name == "renamed");
}

// ================================================================ the count-in
namespace
{
std::vector<int> clicks (const juce::AudioBuffer<float>& a)
{
    std::vector<int> at;
    for (int i = 1; i < a.getNumSamples(); ++i)
        if (std::abs (a.getSample (0, i)) > 0.003f)
        {
            at.push_back (i);
            i += 3500;
        }
    return at;
}
}

TEST ("count-in: clicks, then the song on the very sample")
{
    for (int block : { 64, 333, 512, 1024 })
        for (double bpm : { 120.0, 97.3, 174.0 })
        {
            Bench b;
            auto p = emptyProject();
            p.bpm = bpm;
            const Id ch = addProbe (p);
            auto* pat = p.patterns.empty() ? &p.addPattern ("x") : p.editPattern (p.patterns[0]->id);
            const Id id = pat->id;
            pat->notes[ch] = { { 0, 60, 60, 0.6f } };
            b.engine.sync (p);
            b.run (block, block);
            b.engine.setPatternMode (id);
            b.engine.play (4);
            const double beat = 60 * kSr / bpm;
            const auto a = b.run ((int) (beat * 3.9), block);
            CHECK (b.engine.isCountingIn());
            CHECK (! b.engine.isPlaying());
            CHECK_EQ (b.engine.getCountIn(), 1);
            CHECK_NEAR (b.engine.getBeat(), 0, 0);
            const auto at = clicks (a);
            CHECK_EQ ((int) at.size(), 4);
            for (size_t i = 0; i < at.size(); ++i) CHECK_NEAR (at[i], std::ceil ((double) i * beat - 1e-3), 2);
            b.run ((int) beat, block);
            CHECK (b.engine.isPlaying());
            CHECK (! b.engine.isCountingIn());
            const auto ons = b.probe (p.channel (ch)->inst.id).ons();
            CHECK_EQ ((int) ons.size(), 1);
            if (! ons.empty()) CHECK_EQ (ons[0], (juce::int64) block + (juce::int64) std::ceil (4 * beat - 1e-3));
        }
}

TEST ("count-in: stopped half-way, and started from the middle")
{
    Bench b;
    auto p = emptyProject();
    b.engine.sync (p);
    b.engine.seek (8);
    b.run (512);
    b.engine.play (4);
    b.run (30000);
    CHECK (b.engine.isCountingIn());
    b.engine.stop();
    b.run (4096);
    CHECK (! b.engine.isCountingIn() && ! b.engine.isPlaying());
    CHECK_NEAR (b.engine.getBeat(), 8, 0);      // not sent back to the start
    b.engine.play (2);
    b.run (48000 + 24000);
    CHECK (b.engine.isPlaying());
    CHECK_NEAR (b.engine.getBeat(), 9, 1e-6);
    // pressing play again while it counts changes nothing
    b.engine.stop();
    b.run (512);
    b.engine.play (4);
    b.run (512);
    b.engine.play (4);
    b.engine.play();
    b.run (512);
    CHECK (b.engine.isCountingIn());
}

TEST ("count-in: a note played just early is on the beat")
{
    Bench b;
    auto p = emptyProject();
    const Id ch = addProbe (p);
    b.engine.sync (p);
    b.engine.setRecordNotes (true);
    b.run (512);
    b.engine.play (4);
    b.run (48000);
    b.engine.noteOn (ch, 50, 0.5f);      // two beats too soon: only practising
    b.run (44000);
    Notice n;
    while (b.engine.nextNotice (n)) CHECK (n.kind != Notice::Kind::noteOn);
    b.engine.noteOn (ch, 62, 0.5f);
    b.run (4096);
    bool got = false;
    while (b.engine.nextNotice (n))
        if (n.kind == Notice::Kind::noteOn)
        {
            got = true;
            CHECK_EQ (n.a, 62);
            CHECK_NEAR (n.beat, 0, 0);
        }
    CHECK (got);
}

TEST ("metronome: division, level, accent, only while recording")
{
    Bench b;
    auto p = emptyProject();
    b.engine.sync (p);
    b.engine.setMetronome (true);
    Engine::Click c;
    c.division = 4;
    b.engine.setClick (c);
    b.engine.play();
    auto a = b.run (48000);
    const auto at = clicks (a);
    CHECK_EQ ((int) at.size(), 8);      // two beats at 120
    for (size_t i = 0; i < at.size(); ++i) CHECK_NEAR (at[i], 6000.0 * (double) i, 3);
    c.level = 0;
    b.engine.setClick (c);
    b.run (6000);
    CHECK (b.run (48000).getMagnitude (0, 48000) < 1e-4f);
    c.level = 1;
    c.onlyRecording = true;
    b.engine.setClick (c);
    CHECK (b.run (48000).getMagnitude (0, 48000) < 1e-4f);
    b.engine.setRecordNotes (true);
    CHECK (b.run (48000).getMagnitude (0, 48000) > 0.3f);
    for (int s = 0; s < 3; ++s)
    {
        c.sound = s;
        b.engine.setClick (c);
        const auto x = b.run (48000);
        CHECK (x.getMagnitude (0, 48000) > 0.1f);
        CHECK (x.getMagnitude (0, 48000) <= 1.01f);
    }
    CHECK (b.engine.getClick() == c);
}
