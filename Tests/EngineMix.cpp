// Phase 4: width and mono on a track, the EQ on the middle or the sides alone, and an audio clip's own gain curve.
#include "Check.h"
#include "Core/ProjectIO.h"

using namespace lb;
using namespace lbtest;

namespace
{
// a tone on the left alone, as a file
juce::File leftTone (const char* name, float level)
{
    const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
    juce::AudioBuffer<float> b (2, 48000 * 4);
    b.clear();
    for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, level * (float) std::sin (i * 1000 * 6.283185307 / 48000));
    f.deleteFile();
    std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), 48000, 2, 24, {}, 0));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return f;
}

Clip audioClip (Project& p, const juce::File& f)
{
    Clip c;
    c.id = p.newId();
    c.type = ClipType::audio;
    c.length = kPpq * 8;
    c.audio.file = f.getFullPathName();
    c.audio.warp = false;
    c.audio.markers = { { 0, 0 }, { 8, 4 } };
    return c;
}

// the loudest of each side over a stretch
std::pair<float, float> sides (const juce::AudioBuffer<float>& b, int from, int n)
{
    return { b.getMagnitude (0, from, n), b.getMagnitude (1, from, n) };
}
}

TEST ("mixer: a track's width, and mono")
{
    const auto f = leftTone ("lb-left-tone.wav", 0.4f);
    struct Case
    {
        float width;
        bool mono;
        float left, right;      // expected loudest of each side
    };
    // a sound on the left alone is half middle, half side
    for (auto c : { Case { 1, false, 0.4f, 0.0f }, Case { 0, false, 0.2f, 0.2f }, Case { 2, false, 0.6f, 0.2f }, Case { 1.5f, true, 0.2f, 0.2f } })
    {
        Bench b;
        auto p = emptyProject();
        p.bpm = 120;
        const Id t = p.addTrack ("T").id;
        p.track (t)->width = c.width;
        p.track (t)->mono = c.mono;
        p.lanes[0].track = t;
        p.lanes[0].clips.push_back (audioClip (p, f));
        validate (p);
        b.engine.assets.loadNow (f.getFullPathName());
        b.engine.sync (p);
        b.engine.play();
        const auto out = b.run (48000);
        const auto [l, r] = sides (out, 24000, 4800);
        CHECK_NEAR (l, c.left, 0.01);
        CHECK_NEAR (r, c.right, 0.01);
        if (c.width == 0 || c.mono)
            for (int i = 24000; i < 26000; ++i) CHECK_NEAR (out.getSample (0, i), out.getSample (1, i), 1e-5);
    }
    // kept, mended, merged
    auto p = emptyProject();
    const Id t = p.addTrack ("T").id;
    p.track (t)->width = 1.7f;
    p.track (t)->mono = true;
    p.track (t)->folded = true;
    const auto text = toText (p);
    const auto r = fromText ({ text.toRawUTF8(), text.getNumBytesAsUTF8() });
    CHECK (r.ok && r.project.track (t)->width == 1.7f && r.project.track (t)->mono && r.project.track (t)->folded);
    p.track (t)->width = 9;
    validate (p);
    CHECK_EQ (p.track (t)->width, 2.0f);
}

TEST ("mixer: the EQ on the middle alone, or the sides alone")
{
    // a low tone on the left alone: half of it is middle, half is side
    auto run = [] (int mode)
    {
        auto d = makeEffect (DeviceKind::eq);
        d->prepare (48000, 512);
        d->params[0] = 1000;      // low cut at 1 kHz: the 100 Hz tone goes
        d->params[12] = (float) mode;
        juce::AudioBuffer<float> a (2, 512);
        juce::MidiBuffer m;
        ProcessContext ctx;
        float l = 0, r = 0, sum = 0;
        for (int block = 0; block < 60; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                a.setSample (0, i, 0.5f * (float) std::sin ((block * 512 + i) * 100 * 6.283185307 / 48000));
                a.setSample (1, i, 0);
            }
            d->process (a, m, nullptr, ctx);
            if (block >= 40)
            {
                l = std::max (l, a.getMagnitude (0, 0, 512));
                r = std::max (r, a.getMagnitude (1, 0, 512));
                for (int i = 0; i < 512; ++i) sum = std::max (sum, std::abs (a.getSample (0, i) + a.getSample (1, i)));
            }
        }
        return std::tuple (l, r, sum);
    };
    const auto [sl, sr, ss] = run (0);      // both: all of it goes
    CHECK (sl < 0.02f && sr < 0.02f);
    const auto [ml, mr, ms] = run (1);      // the middle goes: what is left is side, opposite on each side
    CHECK_NEAR (ml, 0.25, 0.02);
    CHECK_NEAR (mr, 0.25, 0.02);
    CHECK (ms < 0.02f);
    const auto [xl, xr, xs] = run (2);      // the sides go: what is left is middle, the same on each side
    CHECK_NEAR (xl, 0.25, 0.02);
    CHECK_NEAR (xr, 0.25, 0.02);
    CHECK_NEAR (xs, 0.5, 0.03);
    // an EQ from before has no such control: it works on both, as it did
    auto old = emptyProject();
    auto eq = old.makeDevice (DeviceKind::eq);
    eq.params.resize (12);
    old.tracks[0].fx.push_back (eq);
    validate (old);
    CHECK (old.tracks[0].fx[0].params.size() == 13 && old.tracks[0].fx[0].params[12] == 0);
}

TEST ("clips: an audio clip's own gain curve, round again with its loop")
{
    const auto f = leftTone ("lb-gain-tone.wav", 0.5f);
    Bench b;
    auto p = emptyProject();
    p.bpm = 120;
    auto c = audioClip (p, f);
    c.loopLength = kPpq * 2;      // round every two beats
    Envelope e;
    e.target = { Target::Kind::clipGain, c.id, 0 };
    e.points = { { 0, 0 }, { kPpq * 2, gainToFader (1) } };      // from nothing up to as it was, each time round
    c.envelopes.push_back (e);
    p.lanes[0].clips.push_back (c);
    validate (p);
    CHECK_EQ ((int) p.lanes[0].clips[0].envelopes.size(), 1);
    b.engine.assets.loadNow (f.getFullPathName());
    b.engine.sync (p);
    b.engine.play();
    const auto out = b.run (48000 * 2);      // four beats: twice round
    for (int round = 0; round < 2; ++round)
    {
        const int at = round * 48000;
        CHECK (out.getMagnitude (0, at + 200, 1200) < 0.05f);                   // starts quiet
        // rising all the way, as a fader does: slowly at first
        const float quarter = out.getMagnitude (0, at + 12000, 2400), threeQuarters = out.getMagnitude (0, at + 36000, 2400);
        CHECK (quarter < 0.2f && threeQuarters > quarter * 1.5f && threeQuarters < 0.5f);
        CHECK_NEAR (out.getMagnitude (0, at + 45000, 2400), 0.5, 0.06);       // all of it by the end of the round
    }
    // on a pattern clip, or as automation of its own, it means nothing and goes
    auto bad = p;
    Clip pat = bad.makePatternClip (bad.patterns[0]->id, 0);
    pat.envelopes.push_back (e);
    bad.lanes[1].clips.push_back (pat);
    Clip a;
    a.id = bad.newId();
    a.type = ClipType::automation;
    a.target = e.target;
    a.points = e.points;
    bad.lanes[2].clips.push_back (a);
    validate (bad);
    CHECK (bad.lanes[1].clips[0].envelopes.empty());
    CHECK (bad.lanes[2].clips.empty() || bad.lanes[2].clips[0].target.kind == Target::Kind::none);
}
