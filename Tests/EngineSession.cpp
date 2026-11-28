// Phase 3: follow actions, clip envelopes, racks, and the complex way of stretching.
#include "Check.h"
#include "Core/Merge.h"
#include "Core/ProjectIO.h"

using namespace lb;
using namespace lbtest;

namespace
{
constexpr int kBeat = 24000;      // samples, at 120 to the minute

Id patternOf (Project& p, const char* name, Tick length, std::initializer_list<std::pair<Tick, int>> notes, Id ch)
{
    auto& pat = p.addPattern (name);
    pat.length = length;
    for (auto [at, key] : notes) pat.notes[ch].push_back ({ at, kStep, key, 0.8f });
    return pat.id;
}

// the loudest sample near the start of each beat
float beatPeak (const juce::AudioBuffer<float>& out, int beat, int ch = 0)
{
    float most = 0;
    for (int i = beat * kBeat - 2; i < beat * kBeat + 64; ++i)
        if (i >= 0 && i < out.getNumSamples()) most = std::max (most, std::abs (out.getSample (ch, i)));
    return most;
}

// how much of one frequency there is (Goertzel), as an amplitude
double amount (const float* x, int n, double hz, double rate)
{
    const double w = 2 * juce::MathConstants<double>::pi * hz / rate, c = 2 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (int i = 0; i < n; ++i)
    {
        const double s = x[i] + c * s1 - s2;
        s2 = s1;
        s1 = s;
    }
    return 2 * std::sqrt (std::max (0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) / n;
}
}

TEST ("session: follow actions launch the next slot on time, by chance, or stop")
{
    for (int round = 0; round < 3; ++round)
    {
        Bench b;
        auto p = emptyProject();
        p.bpm = 120;
        const Id ch = addProbe (p);
        const Id a = patternOf (p, "A", kPpq, { { 0, 60 } }, ch), bb = patternOf (p, "B", kPpq, { { 0, 62 } }, ch);
        auto& lane = p.lanes[0];
        auto first = p.makePatternClip (a, 0), second = p.makePatternClip (bb, 0);
        first.id = p.newId();
        second.id = p.newId();
        if (round == 0)
        {
            first.followA = Follow::next;      // A, B, A, B...
            second.followA = Follow::next;
        }
        if (round == 1)
        {
            first.followA = Follow::again;      // A mostly, now and then B
            first.followB = Follow::next;
            first.followChance = 0.5f;
            second.followA = Follow::first;
        }
        if (round == 2) first.followA = Follow::stop;
        lane.slots[0] = first;
        lane.slots[1] = second;
        validate (p);
        b.engine.sync (p);
        b.engine.play();
        b.engine.launch (lane.id, first.id);
        b.run (kBeat * (round == 1 ? 64 : 8));
        std::vector<Probe::Hit> ons;
        for (auto& h : b.probe (p.channel (ch)->inst.id).hits)
            if (h.on) ons.push_back (h);
        if (round == 0)
        {
            CHECK_EQ ((int) ons.size(), 8);
            for (size_t i = 0; i < ons.size(); ++i)
            {
                CHECK_EQ (ons[i].key, i % 2 == 0 ? 60 : 62);
                CHECK_EQ (ons[i].at, (juce::int64) i * kBeat);      // exactly a beat apart, no gap at the change
            }
        }
        if (round == 1)
        {
            int bs = 0;
            for (auto& h : ons) bs += h.key == 62;
            CHECK ((int) ons.size() == 64);
            CHECK (bs > 8 && bs < 30);      // B about once in three
            for (size_t i = 1; i < ons.size(); ++i)
                if (ons[i - 1].key == 62) CHECK_EQ (ons[i].key, 60);      // B always goes back to the first
        }
        if (round == 2) CHECK_EQ ((int) ons.size(), 1);      // played once, then stopped
        // kept with the song
        const auto t = toText (p);
        const auto r = fromText ({ t.toRawUTF8(), t.getNumBytesAsUTF8() });
        CHECK (r.ok && r.project.lanes[0].slots[0] && r.project.lanes[0].slots[0]->followA == first.followA && r.project.lanes[0].slots[0]->followB == first.followB &&
               r.project.lanes[0].slots[0]->followChance == first.followChance);
    }
}

TEST ("clips: their own envelopes move a control while they play, round again with them")
{
    for (bool session : { true, false })
    {
        Bench b;
        auto p = emptyProject();
        p.bpm = 120;
        const Id ch = addProbe (p);
        const Id pat = patternOf (p, "P", kPpq * 4, { { 0, 60 }, { kPpq, 60 }, { kPpq * 2, 60 }, { kPpq * 3, 60 } }, ch);
        auto c = p.makePatternClip (pat, 0);
        c.id = p.newId();
        c.length = kPpq * 8;
        // silent for the first half of each bar, then heard
        Envelope e;
        e.target = { Target::Kind::channelGain, ch, 0 };
        e.points = { { 0, 0 }, { kPpq * 2 - kStep, 0 }, { kPpq * 2 - kStep + 1, 1 }, { kPpq * 4 - kStep, 1 }, { kPpq * 4 - kStep + 1, 0 } };
        c.envelopes.push_back (e);
        if (session)
            p.lanes[0].slots[0] = c;
        else
            p.lanes[0].clips.push_back (c);
        validate (p);
        b.engine.sync (p);
        b.engine.play();
        if (session) b.engine.launch (p.lanes[0].id, c.id);
        const auto out = b.run (kBeat * 8);
        for (int beat : { 0, 1, 4, 5 }) CHECK (beatPeak (out, beat) < 0.02f);
        for (int beat : { 2, 3, 6, 7 }) CHECK (beatPeak (out, beat) > 0.5f);
        const auto t = toText (p);
        const auto r = fromText ({ t.toRawUTF8(), t.getNumBytesAsUTF8() });
        const auto* back = session ? (r.project.lanes[0].slots[0] ? &*r.project.lanes[0].slots[0] : nullptr) : (r.project.lanes[0].clips.empty() ? nullptr : &r.project.lanes[0].clips[0]);
        CHECK (r.ok && back != nullptr && back->envelopes.size() == 1 && back->envelopes[0].points.size() == 5 && back->envelopes[0].target == e.target);
    }
    // an envelope whose control is gone goes too
    auto p = emptyProject();
    const Id ch = addProbe (p);
    auto c = p.makePatternClip (patternOf (p, "P", kPpq, { { 0, 60 } }, ch), 0);
    c.envelopes.push_back ({ { Target::Kind::device, 9999, 0 }, { { 0, 0.5f } } });
    p.lanes[0].clips.push_back (c);
    validate (p);
    CHECK (p.lanes[0].clips[0].envelopes.empty());
}

TEST ("racks: chains side by side, held to the slowest, at their levels, and macros")
{
    Bench b;
    b.fakes["late"] = [] { return std::make_shared<Late> (64); };
    auto p = emptyProject();
    p.bpm = 120;
    const Id ch = addProbe (p);
    const Id track = p.addTrack ("T").id;
    p.channel (ch)->track = track;
    toggleStep (*p.editPattern (p.patterns[0]->id), ch, 0, 60);
    auto rack = p.makeDevice (DeviceKind::rack);
    rack.labels.resize (16);
    rack.labels[8] = "Dry";
    rack.labels[9] = "Half";
    auto late = fakeFx (p, "late");
    late.rack = rack.id;
    late.chain = 1;
    auto half = p.makeDevice (DeviceKind::utility);
    half.params[0] = -6.0206f;      // half as loud
    half.rack = rack.id;
    half.chain = 1;
    const Id halfId = half.id;
    auto& fx = p.track (track)->fx;
    fx = { half, rack, late };      // members before their rack are moved after it
    validate (p);
    CHECK (fx.size() == 3 && fx[0].kind == DeviceKind::rack && fx[1].id == halfId && fx[2].rack == rack.id);
    const auto peakOf = [&] (const Project& q)
    {
        b.engine.stop();
        b.engine.stop();
        b.engine.sync (q);
        b.engine.setPatternMode (q.patterns[0]->id);
        b.engine.play();
        // the second time round: levels glide, so the first hit after a change may not be there yet
        const auto out = b.run (kBeat * 5);
        return out.getMagnitude (0, kBeat * 4, kBeat);
    };
    // both chains: the dry one held back to meet the late one, so one hit of one and a half
    CHECK_NEAR (peakOf (p), 1.5, 0.01);
    auto q = p;
    q.track (track)->fx[0].params[9] = 0.5f;      // the second chain at half its level
    CHECK_NEAR (peakOf (q), 1.25, 0.01);
    q.track (track)->fx[0].params[17] = 0;      // and off
    CHECK_NEAR (peakOf (q), 1.0, 0.01);
    // a macro moves the utility: at 1 it is as loud as it goes
    q = p;
    q.track (track)->fx[0].maps.push_back ({ 0, halfId, 0, 0.0f, 1.0f });
    q.track (track)->fx[0].params[0] = 1;
    validate (q);
    CHECK_EQ ((int) q.track (track)->fx[0].maps.size(), 1);
    CHECK (peakOf (q) > 10);
    CHECK_NEAR (b.engine.builder.device (halfId)->p (0), 24.0f, 0.01f);
    q.track (track)->fx[0].params[0] = 0;
    CHECK_NEAR (peakOf (q), 1.0, 0.01);      // at 0: -60 dB
    // kept with the song, merged, mended
    const auto t = toText (q);
    const auto r = fromText ({ t.toRawUTF8(), t.getNumBytesAsUTF8() });
    CHECK (r.ok);
    if (r.ok)
    {
        const auto& f = r.project.track (track)->fx;
        CHECK (f.size() == 3 && f[0].maps == q.track (track)->fx[0].maps && f[0].labels[9] == "Half" && f[1].rack == rack.id && f[1].chain == 1);
    }
    auto mine = q, theirs = q;
    mine.track (track)->fx[1].chain = 0;
    theirs.track (track)->fx[0].labels[9] = "Wet";
    const auto both = merge (q, mine, theirs);
    CHECK (both.track (track)->fx[1].chain == 0 && both.track (track)->fx[0].labels[9] == "Wet");
    auto bad = q;
    bad.track (track)->fx[0].maps[0].macro = 40;
    bad.track (track)->fx[1].chain = 99;
    bad.track (track)->fx[2].rack = 123456;
    validate (bad);
    CHECK (bad.track (track)->fx[0].maps[0].macro == 7 && bad.track (track)->fx[1].chain == 7 && bad.track (track)->fx[2].rack == 0);
}

TEST ("warping: the complex mode keeps pitch and level, stretched and squeezed")
{
    auto asset = std::make_shared<AudioAsset>();
    const int n = 48000 * 4;
    asset->audio.setSize (2, n);
    for (int i = 0; i < n; ++i)
    {
        const float x = (float) (0.3 * std::sin (2 * juce::MathConstants<double>::pi * 440 * i / 48000.0) + 0.2 * std::sin (2 * juce::MathConstants<double>::pi * 659.25 * i / 48000.0));
        asset->audio.setSample (0, i, x);
        asset->audio.setSample (1, i, x);
    }
    AudioPlan plan;
    plan.asset = asset;
    plan.warp = true;
    plan.complex = true;
    plan.markers = { { 0, 0 }, { 8, (double) n } };      // eight beats in four seconds: 120 to the minute
    for (double bpm : { 60.0, 120.0, 190.0 })
    {
        Stretcher s;
        s.start (plan);
        const int len = 48000 * 2;
        std::vector<float> l ((size_t) len, 0.0f), r ((size_t) len, 0.0f);
        const double step = bpm / (60 * 48000.0);
        for (int at = 0; at < len; at += 480) s.render (plan, l.data() + at, r.data() + at, 480, 0.2 + at * step, step, bpm, 1, 0);
        // both notes, at their own pitch and level, and nothing in between
        const float* x = l.data() + 9600;
        const int m = 48000;
        const double a440 = amount (x, m, 440, 48000), a659 = amount (x, m, 659.25, 48000), a550 = amount (x, m, 550, 48000);
        CHECK (a440 > 0.25 && a440 < 0.36);
        CHECK (a659 > 0.15 && a659 < 0.25);
        CHECK (a550 < 0.02);
        float step_ = 0;
        for (int i = 1; i < len; ++i) step_ = std::max (step_, std::abs (l[(size_t) i] - l[(size_t) i - 1]));
        CHECK (step_ < 0.12f);      // no clicks: a 659 Hz tone of 0.5 moves at most 0.05 a sample
        CHECK (l == r);
    }
}
