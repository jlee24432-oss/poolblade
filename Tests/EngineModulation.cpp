// Modulation: shapes, what it moves, saving and merging.
#include "Check.h"
#include "Core/Merge.h"
#include "Core/Modulation.h"
#include "Core/ProjectIO.h"

using namespace lb;
using namespace lbtest;

TEST ("modulation: shapes")
{
    auto m = newModulator (Modulator::Kind::lfo, "x");
    m.rate = 7;      // a beat
    CHECK_NEAR (modValue (m, 0, 0, 0), 0, 1e-5);
    CHECK_NEAR (modValue (m, 0.25, 0, 0), 1, 1e-5);
    CHECK_NEAR (modValue (m, 8.75, 0, 0), -1, 1e-4);
    m.bipolar = false;
    CHECK_NEAR (modValue (m, 0.25, 0, 0), 1, 1e-5);
    CHECK_NEAR (modValue (m, 0.75, 0, 0), 0, 1e-5);
    m.sync = false;
    m.hz = 2;
    CHECK_NEAR (modValue (m, 99, 0.125, 0), 1, 1e-5);
    m.on = false;
    CHECK_NEAR (modValue (m, 0.1, 0.1, 0), 0, 0);
    auto st = newModulator (Modulator::Kind::steps, "s");
    st.steps = { 0, 1 };
    st.rate = 5;      // two beats
    CHECK_NEAR (modValue (st, 0.5, 0, 0), -1, 1e-5);
    CHECK_NEAR (modValue (st, 1.5, 0, 0), 1, 1e-5);
    auto r = newModulator (Modulator::Kind::random, "r");
    r.smooth = 0;
    r.id = 9;
    CHECK (modValue (r, 3.2, 0, 0) == modValue (r, 3.9, 0, 0));
    CHECK (modValue (r, 3.2, 0, 0) != modValue (r, 4.2, 0, 0));
    juce::Random rnd (2);
    for (int i = 0; i < 20000; ++i)
    {
        auto q = newModulator ((Modulator::Kind) rnd.nextInt (4), "q");
        q.shape = rnd.nextInt (5);
        q.rate = rnd.nextInt (kModRates);
        q.smooth = rnd.nextFloat();
        q.phase = rnd.nextFloat();
        const float v = modValue (q, rnd.nextFloat() * 500 - 10, rnd.nextFloat() * 100, rnd.nextFloat());
        CHECK (v >= -1.0001f && v <= 1.0001f);
    }
}

TEST ("modulation: moves a fader, a knob and a plug-in, and lets go of them")
{
    Bench b;
    struct Tone final : Device
    {
        void prepare (double, int) override {}
        void reset() override {}
        std::vector<std::pair<int, float>> moved;
        void automate (int p, float v) override { moved.push_back ({ p, v }); }
        void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
        {
            for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (a.getWritePointer (c), 0.5f, a.getNumSamples());
        }
    };
    b.fakes["tone"] = []
    {
        auto t = std::make_shared<Tone>();
        t->moved.reserve (100000);
        return t;
    };
    auto p = emptyProject();
    const Id ch = addProbe (p, "tone");
    const Id track = p.addTrack ("T").id;
    p.channel (ch)->track = track;
    auto util = p.makeDevice (DeviceKind::utility);
    util.params[0] = 0;
    const Id fx = util.id;
    p.track (track)->fx.push_back (util);
    auto m = newModulator (Modulator::Kind::lfo, "x");
    m.shape = 4;      // square, a beat long
    m.rate = 7;
    m.id = p.newId();
    m.routes.push_back ({ { Target::Kind::trackGain, track, 0 }, -0.5f, 0 });
    m.bipolar = false;
    p.modulators.push_back (m);
    auto n = m;
    n.id = p.newId();
    n.routes = { { { Target::Kind::device, p.channel (ch)->inst.id, 3 }, 0.25f, 0.5f } };
    p.modulators.push_back (n);
    validate (p);
    CHECK_EQ ((int) p.modulators[0].routes.size(), 1);
    b.engine.sync (p);
    b.run (4800);
    b.engine.play();
    const auto a = b.run (48000);
    // the first half of a beat down, the second where it was
    const float low = a.getSample (0, 6000), high = a.getSample (0, 18000);
    CHECK_NEAR (high, 0.5, 0.05);
    CHECK (low < high * 0.5f);
    CHECK_NEAR (a.getSample (0, 24000 + 6000), low, 0.01);
    float step = 0;
    for (int i = 4000; i < 40000; ++i) step = std::max (step, std::abs (a.getSample (0, i) - a.getSample (0, i - 1)));
    CHECK (step < 0.05f);      // no click at the jump
    auto& t = static_cast<Tone&> (*b.made.at (p.channel (ch)->inst.id));
    CHECK (t.moved.size() > 100);
    bool hi = false, mid = false;
    for (auto& [param, v] : t.moved)
    {
        CHECK_EQ (param, 3);
        hi = hi || std::abs (v - 0.75f) < 1e-4f;
        mid = mid || std::abs (v - 0.5f) < 1e-4f;
    }
    CHECK (hi && mid);
    CHECK (std::abs (b.engine.modLevel (p.modulators[0].id)) <= 1);
    // a built-in knob, stopped, and then let go
    p.modulators[0].routes = { { { Target::Kind::device, fx, 0 }, -1.0f, 0 } };
    p.modulators[0].shape = 2;
    p.modulators.pop_back();
    b.engine.sync (p);
    b.engine.stop();
    const auto c = b.run (96000);
    float least = 9, most = 0;
    for (int i = 48000; i < 96000; ++i)
    {
        least = std::min (least, c.getSample (0, i));
        most = std::max (most, c.getSample (0, i));
    }
    CHECK (least < 0.2f && most > 0.35f);
    p.modulators.clear();
    b.engine.sync (p);
    b.run (24000);
    CHECK_NEAR (b.run (4800).getSample (0, 4000), 0.5, 0.02);
}

TEST ("modulation: a follower, and kept with the song")
{
    Bench b;
    auto p = emptyProject();
    const Id ch = addProbe (p);
    auto m = newModulator (Modulator::Kind::follower, "f");
    m.id = p.newId();
    m.source = 1;
    m.attack = 0.1f;
    m.release = 50;
    m.routes.push_back ({ { Target::Kind::channelPan, ch, 0 }, 0.5f, 0.5f });
    p.modulators.push_back (m);
    b.engine.sync (p);
    b.run (4800);
    CHECK_NEAR (b.engine.modLevel (m.id), 0, 0.01);
    b.engine.noteOn (ch, 60, 1);      // one loud sample
    b.run (1024);
    CHECK (b.engine.modLevel (m.id) > 0.2f);
    b.run (48000);
    CHECK (b.engine.modLevel (m.id) < 0.05f);
    const auto t = toText (p);
    const auto r = fromText ({ t.toRawUTF8(), t.getNumBytesAsUTF8() });
    CHECK (r.ok && r.project.modulators == p.modulators);
    auto bad = p;
    auto& x = bad.modulators[0];
    x.hz = NAN;
    x.rate = 900;
    x.steps.assign (5000, 7);
    x.routes.push_back ({ { Target::Kind::trackGain, 777, 0 }, 9, 9 });
    x.routes.push_back ({ { Target::Kind::tempo, 0, 0 }, 1, 1 });
    x.source = 4242;
    validate (bad);
    CHECK_EQ ((int) x.routes.size(), 1);
    CHECK_EQ ((int) x.steps.size(), 64);
    CHECK (x.hz == 1 && x.rate == 13 && x.source == 1);
    auto mine = p, theirs = p;
    mine.title = "mine";
    theirs.modulators[0].phase = 0.5f;
    const auto both = merge (p, mine, theirs);
    CHECK (both.title == "mine" && both.modulators[0].phase == 0.5f);
}
