// The ten inside a song: everything the rest of the program does with a device, done with each of them.
#include "Check.h"
#include "Core/Merge.h"
#include "Core/ProjectIO.h"
#include "Engine/Freeze.h"

using namespace lb;
using namespace lbtest;

namespace
{
struct Song
{
    Project p;
    Id track = 0, device = 0, channel = 0;
};
Song song (DeviceKind k)
{
    Song s;
    auto& p = s.p;
    p = emptyProject();
    s.track = p.addTrack ("Mine").id;
    auto& c = p.addChannel (kindInfo (k).instrument ? k : DeviceKind::synth, "Feed");
    c.track = s.track;
    s.channel = c.id;
    s.device = c.inst.id;
    if (! kindInfo (k).instrument)
    {
        auto d = p.makeDevice (k);
        s.device = d.id;
        p.track (s.track)->fx.push_back (d);
    }
    auto* pat = p.editPattern (p.patterns[0]->id);
    for (int i = 0; i < 16; i += 2) pat->notes[s.channel].push_back ({ i * kStep, kStep, 48 + i, 0.8f });
    for (int i = 0; i < 2; ++i) p.lanes[0].clips.push_back (p.makePatternClip (p.patterns[0]->id, i * kPpq * 4));
    CHECK (validate (p).isEmpty());
    return s;
}
juce::AudioBuffer<float> heard (Bench& b, const Project& p, int block = 512)
{
    b.engine.sync (p);
    b.run (4800);
    renderOffline (b.engine, 0, 1, 0, 512);
    return renderOffline (b.engine, 0, 8, 1, block);
}
float apart (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int most = 190000)
{
    float d = 0;
    const int n = std::min ({ a.getNumSamples(), b.getNumSamples(), most });
    CHECK (n > 96000);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i) d = std::max (d, std::abs (a.getSample (c, i) - b.getSample (c, i)));
    return d;
}
}

TEST ("ten in a song: heard, the same every time, at every block size")
{
    for (auto& k : allKinds())
    {
        if (! isOwn (k.kind)) continue;
        Bench b;
        const auto s = song (k.kind);
        const auto one = heard (b, s.p);
        CHECK (one.getMagnitude (0, one.getNumSamples()) > 0.02f && one.getMagnitude (0, one.getNumSamples()) < 2);
        const float again = apart (one, heard (b, s.p)), small = apart (one, heard (b, s.p, 64));
        std::printf ("[%s again %.5f small %.5f] ", k.id, again, small);
        CHECK (again < 0.002f);
        CHECK (small < 0.03f);
    }
}

TEST ("ten in a song: saved, opened, merged, undone and bypassed")
{
    juce::Random r (11);
    for (auto& k : allKinds())
    {
        if (! isOwn (k.kind)) continue;
        Bench b;
        auto s = song (k.kind);
        for (size_t i = 0; i < k.params.size(); ++i) s.p.device (s.device)->params[i] = k.params[i].fromNorm (0.2f + 0.6f * r.nextFloat());
        CHECK (validate (s.p).isEmpty());
        const auto text = toText (s.p);
        const auto back = fromText ({ text.toRawUTF8(), text.getNumBytesAsUTF8() });
        CHECK (back.ok && back.project.device (s.device) != nullptr);
        for (size_t i = 0; i < k.params.size(); ++i)
            CHECK (std::abs (back.project.device (s.device)->params[i] - s.p.device (s.device)->params[i]) < 1e-3f * (k.params[i].max - k.params[i].min));
        CHECK (apart (heard (b, s.p), heard (b, back.project)) < 0.01f);
        // two people at once
        auto mine = s.p, theirs = s.p;
        mine.device (s.device)->params[0] = k.params[0].min;
        theirs.device (s.device)->params[1] = k.params[1].max;
        const auto m = merge (s.p, mine, theirs);
        CHECK (m.device (s.device)->params[0] == k.params[0].min && m.device (s.device)->params[1] == k.params[1].max);
        // undo gives the same song back
        Document doc;
        doc.replace (s.p, {});
        doc.edit ("turn", [&] (Project& p) { p.device (s.device)->params[0] = k.params[0].max; });
        doc.undo();
        CHECK (doc.get().device (s.device)->params[0] == s.p.device (s.device)->params[0]);
        if (! k.instrument)
        {
            // off, it is as if it were not there (but for its lateness, which the rest waits for)
            auto off = s.p, none = s.p;
            off.device (s.device)->bypass = true;
            none.track (s.track)->fx.clear();
            Bench fresh;
            const float d = apart (heard (b, off), heard (fresh, none));
            std::printf ("[%s off %.5f] ", k.id, d);
            CHECK (d < 0.002f);
        }
    }
}

TEST ("ten in a song: frozen it sounds as it did, unfrozen too; bounced and exported it is there")
{
    const auto dir = juce::File::createTempFile ("ten");
    dir.createDirectory();
    for (auto& k : allKinds())
    {
        if (! isOwn (k.kind)) continue;
        Bench b;
        auto s = song (k.kind);
        const auto live = heard (b, s.p);
        const float itself = apart (live, heard (b, s.p));
        const auto q = onlyTrack (s.p, s.track);
        b.engine.sync (q);
        b.run (4800);
        renderOffline (b.engine, 0, 1, 0, 512);
        const auto r = bounce (b.engine, q, s.track, 0, 8, {});
        CHECK (r.result.wasOk());
        const auto f = dir.getChildFile (juce::String (k.id) + ".wav");
        CHECK (writeBounce (r, 48000, f).wasOk());
        b.engine.assets.loadNow (f.getFullPathName());
        auto frozen = s.p;
        frozen.track (s.track)->frozen = { f.getFullPathName(), r.markers, r.length };
        const float d = apart (live, heard (b, frozen));
        const float u = apart (live, heard (b, s.p));
        std::printf ("[%s %.5f %.5f] ", k.id, d, u);
        CHECK (d < 0.003f + 2 * itself && u < 0.002f + 2 * itself);
        ExportOptions o;
        o.file = dir.getChildFile (juce::String (k.id) + "-mix.wav");
        o.toBeat = 8;
        o.tailSeconds = 1;
        b.engine.sync (s.p);
        b.run (4800);
        CHECK (exportSong (b.engine, s.p, o, {}).wasOk());
        CHECK (o.file.getSize() > 100000);
    }
    dir.deleteRecursively();
}

TEST ("ten in a song: every knob can be automated, and turning one does not click")
{
    for (auto& k : allKinds())
    {
        if (! isOwn (k.kind)) continue;
        Bench b;
        auto s = song (k.kind);
        for (size_t i = 0; i < k.params.size(); ++i)
        {
            auto p = s.p;
            Clip c;
            c.id = p.newId();
            c.type = ClipType::automation;
            c.length = kPpq * 8;
            c.target = { Target::Kind::device, s.device, (int) i };
            c.points = { { 0, 0.1f, 0 }, { kPpq * 8, 0.9f, 0 } };
            p.lanes[1].clips.push_back (c);
            CHECK (validate (p).isEmpty());
            b.engine.sync (p);
            b.run (2400);
            b.engine.seek (0);
            b.engine.play();
            const auto a = b.run (96000, 480);
            CHECK (std::isfinite (a.getRMSLevel (0, 0, 96000)) && a.getMagnitude (0, 96000) < 8);
            CHECK (std::abs (b.engine.builder.device (s.device)->p ((int) i) - k.params[i].fromNorm (0.1f + 0.8f * 0.5f)) < 0.2f * (k.params[i].max - k.params[i].min) + 1);
            b.engine.stop();
            b.engine.stop();
            b.run (2400);
        }
        // a pure tone under knobs that jump: no step a hand's turn would not make
        if (k.instrument) continue;
        for (size_t i = 0; i < k.params.size(); ++i)
        {
            if (k.params[i].curve == ParamInfo::Curve::choice || k.params[i].curve == ParamInfo::Curve::toggle) continue;
            auto d = makeEffect (k.kind);
            d->prepare (48000, kMaxBlock);
            ProcessContext ctx;
            ctx.playing = true;
            juce::MidiBuffer none;
            float last = 0, worst = 0, usual = 0;
            for (int at = 0; at < 300; ++at)
            {
                juce::AudioBuffer<float> x (2, 128);
                for (int n = 0; n < 128; ++n)
                    for (int c = 0; c < 2; ++c) x.setSample (c, n, 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 110 * (at * 128 + n) / 48000));
                if (at > 200 && at % 10 == 0) d->params[i] = k.params[i].fromNorm (at % 20 == 0 ? 0.3f : 0.6f);
                ctx.beat = at * 128 / 24000.0;
                d->process (x, none, nullptr, ctx);
                for (int n = 0; n < 128; ++n)
                {
                    const float v = x.getSample (0, n);
                    (at > 200 ? worst : usual) = std::max (at > 200 ? worst : usual, std::abs (v - last));
                    last = v;
                }
            }
            if (worst > 0.12f + usual * 4) std::printf ("[%s/%s steps %.3f, usually %.3f] ", k.id, k.params[i].id, worst, usual);
            CHECK (worst < 0.12f + usual * 4);
        }
    }
}

TEST ("ten in a song: all ten at once, in time, and light enough")
{
    Bench b;
    auto p = emptyProject();
    // a click through each effect, next to the same click dry: the late ones are waited for
    const Id dry = p.addTrack ("Dry").id, wet = p.addTrack ("Wet").id;
    const Id a = addProbe (p), c = addProbe (p);
    p.channel (a)->track = dry;
    p.channel (c)->track = wet;
    auto ci = p.makeDevice (DeviceKind::cinder);
    for (size_t i = 0; i < 3; ++i) ci.params[i] = 0;
    p.track (wet)->fx.push_back (ci);
    auto* pat = p.editPattern (p.patterns[0]->id);
    pat->notes[a].push_back ({ 0, kStep, 60, 1 });
    pat->notes[c].push_back ({ 0, kStep, 60, 1 });
    p.lanes[0].clips.push_back (p.makePatternClip (p.patterns[0]->id, 0));
    const auto out = heard (b, p);
    int at = 0;
    for (int i = 0; i < 4800; ++i)
        if (std::abs (out.getSample (0, i)) > std::abs (out.getSample (0, at))) at = i;
    CHECK (at <= 3);
    // the cost of each, then of all
    double all = 0;
    for (auto& k : allKinds())
    {
        if (! isOwn (k.kind)) continue;
        auto d = k.instrument ? makeInstrument (k.kind) : makeEffect (k.kind);
        d->prepare (48000, kMaxBlock);
        juce::Random r (1);
        juce::MidiBuffer m;
        if (k.instrument)
            for (int n : { 36, 48, 55, 60, 64, 67, 72, 76 }) m.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 0);
        juce::AudioBuffer<float> x (2, 480);
        ProcessContext ctx;
        double ms = 0;
        for (int i = 0; i < 200; ++i)
        {
            for (int q = 0; q < 2; ++q)
                for (int n = 0; n < 480; ++n) x.setSample (q, n, k.instrument ? 0.0f : 0.2f * (r.nextFloat() - 0.5f));
            const double t = juce::Time::getMillisecondCounterHiRes();
            d->process (x, m, nullptr, ctx);
            if (i >= 100) ms += juce::Time::getMillisecondCounterHiRes() - t;
            m.clear();
        }
        all += ms;
        std::printf ("[%s %.1f%%] ", k.id, ms / 10);
        CHECK (ms < 150);
    }
    std::printf ("[all %.1f%%] ", all / 10);
    CHECK (all < 600);
}
