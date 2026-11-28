// Sample accuracy, latency compensation, session launching, offline rendering.
#include "Check.h"
using namespace lb;
using namespace lbtest;

namespace
{
// one note per sixteenth on a probe, in lane 0
struct Steps
{
    Project p = emptyProject();
    Id channel, device, pattern, clip;
    explicit Steps (int steps = 16)
    {
        channel = addProbe (p);
        device = p.channel (channel)->inst.id;
        pattern = p.patterns[0]->id;
        auto* pat = p.editPattern (pattern);
        for (int i = 0; i < steps; ++i) toggleStep (*pat, channel, i, 60);
        auto c = p.makePatternClip (pattern, 0);
        clip = c.id;
        p.lanes[0].clips.push_back (c);
        validate (p);
    }
};

juce::int64 expected (double beat, double bpm, double rate)
{
    return (juce::int64) std::ceil (beat * 60 * rate / bpm - 1e-3);
}
}

TEST ("timing: every step lands on its sample, at any block size and tempo")
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (double bpm : { 61.7, 120.0, 133.37, 174.0 })
            for (int block : { 1, 17, 64, 480, 512, 1000, 4096 })
            {
                if (block == 1 && (rate != 48000 || bpm != 133.37)) continue;
                Bench b (rate);
                Steps s;
                s.p.bpm = bpm;
                s.p.lanes[0].clips[0].length = kPpq * 16;
                b.engine.sync (s.p);
                b.engine.play();
                b.run ((int) (16.5 * 60 * rate / bpm), block);
                const auto ons = b.probe (s.device).ons();
                CHECK_EQ ((int) ons.size(), 64);
                for (size_t i = 0; i < ons.size(); ++i) CHECK_EQ (ons[i], expected ((double) i * 0.25, bpm, rate));
            }
}

TEST ("timing: a loop neither drifts nor drops nor doubles over an hour")
{
    Bench b;
    Steps s;
    s.p.bpm = 123.456;
    s.p.loop = true;
    s.p.loopStart = 0;
    s.p.loopEnd = kPpq * 4;
    b.engine.sync (s.p);
    b.engine.play();
    const double spb = 60 * 48000 / 123.456;
    juce::AudioBuffer<float> a (2, 512);
    b.run (512);
    auto& probe = b.probe (s.device);
    const juce::int64 total = (juce::int64) (48000.0 * 3600);
    for (juce::int64 at = 512; at < total; at += 512) b.engine.process (nullptr, 0, a.getArrayOfWritePointers(), 2, 512);
    const auto ons = probe.ons();
    CHECK_EQ ((juce::int64) ons.size(), (juce::int64) std::ceil ((double) probe.clock / (spb / 4) - 1e-6));
    juce::int64 worst = 0;
    for (size_t i = 0; i < ons.size(); ++i) worst = std::max<juce::int64> (worst, std::abs (ons[i] - (juce::int64) std::ceil ((double) i * spb / 4 - 1e-3)));
    CHECK (worst <= 1);
    int hanging = 0;
    for (auto& h : probe.hits) hanging += h.on ? 1 : -1;
    CHECK (std::abs (hanging) <= 1);
}

TEST ("timing: tempo changes while playing lose no note")
{
    Bench b;
    Steps s;
    s.p.lanes[0].clips[0].length = kPpq * 4 * 100;
    b.engine.sync (s.p);
    b.engine.play();
    juce::Random r (5);
    for (int i = 0; i < 300; ++i)
    {
        s.p.bpm = 60 + r.nextDouble() * 200;
        b.engine.sync (s.p);
        b.run (1 + r.nextInt (3000), 1 + r.nextInt (700));
    }
    const auto n = b.probe (s.device).ons().size();
    CHECK (std::abs ((int) n - (int) std::floor (b.engine.getBeat() * 4 + 1)) <= 1);
}

TEST ("timing: notes end, and none hang after stop, seek or the clip's end")
{
    Bench b;
    Steps s (4);
    s.p.editPattern (s.pattern)->notes[s.channel][0].length = kPpq * 40;
    s.p.editPattern (s.pattern)->notes[s.channel][0].key = 50;
    b.engine.sync (s.p);
    auto balance = [&]
    {
        int on = 0;
        for (auto& h : b.probe (s.device).hits) on += h.on ? 1 : -1;
        return on;
    };
    b.engine.play();
    b.run (5000);
    CHECK (balance() > 0);
    b.engine.seek (2);
    b.run (1000);
    b.engine.stop();
    b.run (1000);
    CHECK_EQ (balance(), 0);
    b.engine.seek (0);
    b.engine.play();
    b.run (48000 * 3);
    CHECK_EQ (balance(), 0);
}

TEST ("timing: swing moves only the off-beat sixteenths")
{
    Bench b;
    Steps s;
    s.p.editPattern (s.pattern)->swing = 1;
    b.engine.sync (s.p);
    b.engine.play();
    b.run (96000);
    const auto ons = b.probe (s.device).ons();
    CHECK_EQ ((int) ons.size(), 16);
    for (size_t i = 0; i < ons.size(); ++i) CHECK_NEAR (ons[i], (double) i * 6000 + (i % 2 == 1 ? 2000 : 0), 1);
}

TEST ("timing: pattern mode loops the selected pattern")
{
    Bench b;
    Steps s;
    b.engine.sync (s.p);
    b.engine.setPatternMode (s.pattern);
    b.engine.play();
    b.run (96000 * 3);
    CHECK_EQ ((int) b.probe (s.device).ons().size(), 48);
}

TEST ("latency: every path arrives together")
{
    for (int trial = 0; trial < 30; ++trial)
    {
        juce::Random r (trial);
        Bench b;
        Steps s (1);
        const int a = 1 + r.nextInt (900), c = 1 + r.nextInt (900);
        b.fakes["lateA"] = [a] { return std::make_shared<Late> (a); };
        b.fakes["lateC"] = [c] { return std::make_shared<Late> (c); };
        const Id ta = s.p.addTrack ("A").id, tc = s.p.addTrack ("C").id, td = s.p.addTrack ("D").id;
        s.p.track (ta)->fx = { fakeFx (s.p, "lateA") };
        s.p.track (tc)->fx = { fakeFx (s.p, "lateC"), fakeFx (s.p, "lateA") };
        s.p.channel (s.channel)->track = ta;
        s.p.track (ta)->sends.push_back ({ tc, 1 });      // ta reaches the master alone and through tc
        for (Id to : { (Id) 1, td })
        {
            const Id id = addProbe (s.p);
            s.p.channel (id)->track = to;
            s.p.editPattern (s.pattern)->notes[id] = { { 0, kStep, 60, 0.8f } };
        }
        b.engine.sync (s.p);
        b.engine.play();
        const auto out = b.run (8000, 1 + r.nextInt (600));
        const int total = a + c + a;
        CHECK_EQ (b.engine.getLatency(), total);
        for (int i = 0; i < 8000; ++i)
        {
            const float want = i == total ? 4.0f : 0.0f;      // four copies of one impulse
            if (std::abs (out.getSample (0, i) - want) > 1e-6f)
            {
                CHECK_NEAR (out.getSample (0, i), want, 1e-6);
                break;
            }
        }
    }
}

TEST ("latency: a side-chain lines up with what it controls")
{
    Bench b;
    Steps s (1);
    b.fakes["late"] = [] { return std::make_shared<Late> (700); };
    b.fakes["side"] = [] { return std::make_shared<SideCopy>(); };
    const Id key = s.p.addTrack ("Key").id, bus = s.p.addTrack ("Bus").id;
    s.p.track (key)->fx = { fakeFx (s.p, "late") };
    s.p.channel (s.channel)->track = key;
    auto d = fakeFx (s.p, "side");
    d.sidechain = key;
    s.p.track (bus)->fx = { d };
    b.engine.sync (s.p);
    b.engine.play();
    const auto out = b.run (4000, 256);
    CHECK_NEAR (out.getSample (0, 700), 2, 1e-6);      // itself and its copy through the side-chain
    CHECK_NEAR (out.getMagnitude (0, 0, 700), 0, 1e-6);
    CHECK_NEAR (out.getMagnitude (0, 701, 3000), 0, 1e-6);
}

TEST ("latency: editing while playing does not break a delayed path")
{
    Bench b;
    Steps s (16);
    s.p.lanes[0].clips[0].length = kPpq * 64;
    b.fakes["late"] = [] { return std::make_shared<Late> (333); };
    const Id t = s.p.addTrack ("A").id, o = s.p.addTrack ("B").id;
    s.p.track (t)->fx = { fakeFx (s.p, "late") };
    s.p.channel (s.channel)->track = o;      // o is compensated
    b.engine.sync (s.p);
    b.engine.play();
    juce::AudioBuffer<float> all (2, 96000);
    for (int at = 0; at < 96000; at += 500)
    {
        const auto part = b.run (500, 250);
        for (int c = 0; c < 2; ++c) all.copyFrom (c, at, part, c, 0, 500);
        s.p.addPattern ("x");
        b.engine.sync (s.p);
    }
    for (int i = 0; i < 15; ++i) CHECK_NEAR (all.getSample (0, i * 6000 + 333), 1, 1e-6);
}

TEST ("session: launches are quantised to the sample and replace the arrangement")
{
    Bench b;
    Steps s;
    s.p.lanes[0].clips[0].length = kPpq * 64;
    const Id ch2 = addProbe (s.p);
    const Id dev2 = s.p.channel (ch2)->inst.id;
    auto& pat2 = s.p.addPattern ("two");
    pat2.length = kPpq * 2;
    const Id pat2Id = pat2.id;
    pat2.notes[ch2] = { { 0, 100, 62, 0.5f }, { kPpq, 100, 62, 0.5f } };
    s.p.lanes[0].slots[0] = s.p.makePatternClip (pat2Id, 0);
    const Id slot = s.p.lanes[0].slots[0]->id, lane = s.p.lanes[0].id;
    b.engine.sync (s.p);
    b.engine.play();
    b.run (30000, 700);
    b.engine.launch (lane, slot);
    b.run (96000 * 2, 700);
    const auto old = b.probe (s.device).ons();
    const auto fresh = b.probe (dev2).ons();
    CHECK_EQ ((int) old.size(), 16);                    // exactly up to the bar line
    CHECK_EQ (fresh.front(), (juce::int64) 96000);      // the next bar at 120 bpm
    for (size_t i = 0; i < fresh.size(); ++i) CHECK_EQ (fresh[i], (juce::int64) (96000 + 24000 * i));
    b.engine.launch (lane, 0);      // stop the lane at the next bar
    b.run (96000 * 2, 333);
    const auto n = b.probe (dev2).ons().size();
    b.run (96000, 333);
    CHECK_EQ ((int) b.probe (dev2).ons().size(), (int) n);
    CHECK_EQ ((int) b.probe (s.device).ons().size(), 16);      // stopped is not the same as back to arrangement
    b.engine.backToArrangement();
    b.run (96000, 333);
    CHECK (b.probe (s.device).ons().size() > 16);
    Notice note;
    int launched = 0, stopped = 0;
    while (b.engine.nextNotice (note))
    {
        launched += note.kind == Notice::Kind::laneLaunched;
        stopped += note.kind == Notice::Kind::laneStopped;
    }
    CHECK_EQ (launched, 1);
    CHECK (stopped >= 1);
}

TEST ("session: a clip keeps its own loop while the song loops under it")
{
    Bench b;
    Steps s (1);
    s.p.lanes[0].clips.clear();
    s.p.patterns.clear();
    auto& pat = s.p.addPattern ("three beats");
    pat.length = kPpq * 3;
    pat.notes[s.channel] = { { 0, 100, 60, 0.8f } };
    s.p.lanes[0].slots[0] = s.p.makePatternClip (pat.id, 0);
    s.p.loop = true;
    s.p.loopEnd = kPpq * 4;
    validate (s.p);
    b.engine.sync (s.p);
    b.engine.launch (s.p.lanes[0].id, s.p.lanes[0].slots[0]->id);
    b.run (48000 * 12, 511);
    const auto ons = b.probe (s.device).ons();
    CHECK_EQ ((int) ons.size(), 8);
    for (size_t i = 0; i < ons.size(); ++i) CHECK_EQ (ons[i], (juce::int64) (72000 * i));
}

TEST ("session: a recorded performance plays back identically from the playlist")
{
    Bench b;
    Steps s;
    s.p.lanes[0].clips.clear();
    const Id lane = s.p.lanes[0].id;
    s.p.lanes[0].slots[0] = s.p.makePatternClip (s.pattern, 0);
    auto& other = s.p.addPattern ("sparse");
    other.notes[s.channel] = { { 0, 100, 70, 0.8f }, { kPpq * 2, 100, 70, 0.8f } };
    const Id otherId = other.id;
    s.p.lanes[0].slots[1] = s.p.makePatternClip (otherId, 0);
    validate (s.p);
    Document doc (s.p);
    b.engine.sync (doc.get());
    SessionCapture cap;
    cap.begin (0);
    b.engine.setSessionRecord (true);
    auto pump = [&]
    {
        Notice n;
        while (b.engine.nextNotice (n)) cap.notice (n);
    };
    b.engine.play();
    b.run (20000);
    b.engine.launch (lane, doc.get().lanes[0].slots[0]->id);
    b.run (96000 + 60000);
    b.engine.launch (lane, doc.get().lanes[0].slots[1]->id);
    b.run (208000);
    pump();
    const double end = b.engine.getBeat();
    b.engine.stop();
    b.run (512);
    b.engine.setSessionRecord (false);
    const auto live = b.probe (s.device).ons();
    cap.finish (doc, end);
    CHECK_EQ ((int) doc.get().lanes[0].clips.size(), 2);
    if (doc.get().lanes[0].clips.empty()) return;
    CHECK_EQ (doc.get().lanes[0].clips[0].start, (Tick) kPpq * 4);
    Bench c;
    c.engine.sync (doc.get());
    c.engine.play();
    c.run ((int) (end * 24000));
    const auto replay = c.probe (s.device).ons();
    CHECK_EQ ((int) replay.size(), (int) live.size());
    for (size_t i = 0; i < std::min (live.size(), replay.size()); ++i) CHECK_EQ (live[i], replay[i]);
    doc.undo();
    CHECK (doc.get().lanes[0].clips.empty());
}

TEST ("recording: played notes land in the pattern")
{
    Document doc;
    doc.edit ("", [] (Project& p) { addProbe (p); });
    const Id ch = doc.get().channels[0].id, pat = doc.get().patterns[0]->id;
    NoteCapture cap;
    cap.begin (pat, 4, 0.25);
    cap.notice ({ Notice::Kind::noteOn, ch, 0, 64, 0.5f, 1.02 });
    cap.notice ({ Notice::Kind::noteOff, ch, 0, 64, 0, 1.5 });
    cap.notice ({ Notice::Kind::noteOn, ch, 0, 65, 0.5f, 3.9 });
    cap.notice ({ Notice::Kind::noteOff, ch, 0, 65, 0, 0.4 });      // after the pattern went round
    cap.finish (doc, 2);
    const auto& n = doc.get().patterns[0]->notes.at (ch);
    CHECK_EQ ((int) n.size(), 2);
    CHECK_EQ (n[0].start, (Tick) 0);      // 3.9 rounds to the top
    CHECK_EQ (n[1].start, (Tick) kPpq);
    CHECK_NEAR ((double) n[0].length, 0.5 * kPpq, 2);
}

TEST ("automation: volume follows its points, whatever the block size")
{
    Steps s (1);
    Clip c;
    c.id = s.p.newId();
    c.type = ClipType::automation;
    c.length = kPpq * 16;
    c.target = { Target::Kind::trackGain, 1, 0 };
    c.points = { { 0, 0, 0 }, { kPpq * 8, 1, 0 } };
    s.p.lanes[1].clips.push_back (c);
    s.p.editPattern (s.pattern)->notes[s.channel] = { { kPpq * 2, 100, 60, 0.8f } };
    validate (s.p);
    juce::AudioBuffer<float> first;
    for (int block : { 64, 480, 512, 999 })
    {
        Bench b;
        b.engine.sync (s.p);
        b.engine.play();
        const auto out = b.run (60000, block);
        CHECK_NEAR (out.getSample (0, 48000), faderToGain (0.25f), 0.004);
        if (first.getNumSamples() == 0)
            first = out;
        else
            for (int i = 0; i < 60000; ++i)
                if (std::abs (out.getSample (0, i) - first.getSample (0, i)) > 1e-6f)
                {
                    CHECK_NEAR (out.getSample (0, i), first.getSample (0, i), 1e-6);
                    break;
                }
    }
}

TEST ("automation: tempo moves and still plays every note")
{
    Steps s;
    s.p.lanes[0].clips[0].length = kPpq * 16;
    Clip c;
    c.id = s.p.newId();
    c.type = ClipType::automation;
    c.length = kPpq * 16;
    c.target = { Target::Kind::tempo, 0, 0 };
    c.points = { { 0, 0.2f, 0 }, { kPpq * 16, 0.9f, 0 } };
    s.p.lanes[1].clips.push_back (c);
    validate (s.p);
    std::vector<juce::int64> first;
    for (int block : { 100, 512, 2048 })
    {
        Bench b;
        b.engine.sync (s.p);
        b.engine.play();
        b.run (48000 * 14, block);
        const auto ons = b.probe (s.device).ons();
        CHECK_EQ ((int) ons.size(), 64);
        if (first.empty())
            first = ons;
        else
            for (size_t i = 0; i < std::min (first.size(), ons.size()); ++i) CHECK_EQ (ons[i], first[i]);
    }
}

TEST ("mixer: mute, solo, pan and unity are exact")
{
    Steps s (1);
    const Id a = s.p.addTrack ("A").id, g = s.p.addTrack ("Group").id, o = s.p.addTrack ("Other").id;
    s.p.track (a)->output = g;
    s.p.channel (s.channel)->track = a;
    const Id second = addProbe (s.p);
    s.p.channel (second)->track = o;
    s.p.editPattern (s.pattern)->notes[second] = { { 0, 100, 60, 0.8f } };
    auto level = [&] (const std::function<void (Project&)>& f)
    {
        Project p = s.p;
        f (p);
        validate (p);
        Bench b;
        b.engine.sync (p);
        b.engine.play();
        const auto out = b.run (512);
        return std::pair (out.getSample (0, 0), out.getSample (1, 0));
    };
    CHECK_NEAR (level ([] (Project&) {}).first, 2, 0);
    CHECK_NEAR (level ([&] (Project& p) { p.track (a)->mute = true; }).first, 1, 0);
    CHECK_NEAR (level ([&] (Project& p) { p.track (a)->solo = true; }).first, 1, 0);
    CHECK_NEAR (level ([&] (Project& p) { p.track (g)->solo = true; }).first, 1, 0);      // soloing a group keeps its members
    CHECK_NEAR (level ([&] (Project& p) { p.channel (second)->mute = true; }).first, 1, 0);
    CHECK_NEAR (level ([&] (Project& p) { p.track (o)->pan = 1; }).first, 1, 0);
    CHECK_NEAR (level ([&] (Project& p) { p.track (o)->pan = 1; }).second, 2, 0);
    CHECK_NEAR (level ([&] (Project& p) { p.tracks[0].gain = 0.5f; }).first, 1, 0);
}

TEST ("MIDI routing: one channel's notes also play another, to the sample")
{
    Bench b;
    Steps s (8);
    const Id to = addProbe (s.p);
    s.p.channel (s.channel)->midiTo = to;
    validate (s.p);
    b.engine.sync (s.p);
    b.engine.play();
    b.run (96000, 300);
    const auto x = b.probe (s.device).ons(), y = b.probe (s.p.channel (to)->inst.id).ons();
    CHECK_EQ ((int) x.size(), 8);
    CHECK (x == y);
}

TEST ("offline: the same song renders alike at every block size")
{
    for (const auto& p : { Project::houseTemplate(), Project::bassTemplate() })
    {
        juce::AudioBuffer<float> first;
        for (int block : { 512, 64, 333, 2048 })
        {
            Bench b;
            b.engine.sync (p);
            const auto out = renderOffline (b.engine, 0, 8, 0.5, block);
            CHECK (out.getMagnitude (0, out.getNumSamples()) > 0.05f);
            if (first.getNumSamples() == 0)
            {
                first = out;
                continue;
            }
            const int n = std::min (out.getNumSamples(), first.getNumSamples());
            float worst = 0;
            int where = -1;
            for (int i = 0; i < n; ++i)
            {
                const float d = std::abs (out.getSample (0, i) - first.getSample (0, i));
                worst = std::max (worst, d);
                if (d > 1e-3f && where < 0) where = i;
            }
            std::printf ("[%.5f at %d] ", worst, where);
            CHECK (worst < 2e-2f);      // control-rate filters step on block edges; timing must not move
        }
    }
}

TEST ("offline: two renders in a row null, and the start is the first beat")
{
    Bench b;
    Steps s (16);
    s.p.tracks[0].fx.push_back (s.p.makeDevice (DeviceKind::limiter));      // has latency
    b.engine.sync (s.p);
    const auto a = renderOffline (b.engine, 0, 4, 0.2, 512), c = renderOffline (b.engine, 0, 4, 0.2, 512);
    CHECK_EQ (a.getNumSamples(), c.getNumSamples());
    float worst = 0;
    for (int i = 0; i < std::min (a.getNumSamples(), c.getNumSamples()); ++i) worst = std::max (worst, std::abs (a.getSample (0, i) - c.getSample (0, i)));
    CHECK_NEAR (worst, 0, 0);
    for (int i = 0; i < 16; ++i) CHECK (a.getSample (0, i * 6000) > 0.5f);
    CHECK_NEAR (a.getMagnitude (0, 96000, a.getNumSamples() - 96000), 0, 1e-6);      // nothing plays past the end
}

TEST ("offline: stems add up to the mix, sample for sample")
{
    Bench b;
    Steps s (16);
    b.fakes["late"] = [] { return std::make_shared<Late> (401); };
    const Id a = s.p.addTrack ("A").id, o = s.p.addTrack ("B").id;
    s.p.track (a)->fx = { fakeFx (s.p, "late") };
    s.p.channel (s.channel)->track = a;
    const Id second = addProbe (s.p);
    s.p.channel (second)->track = o;
    s.p.editPattern (s.pattern)->notes[second] = { { kStep / 2, 100, 60, 0.8f }, { kPpq, 100, 60, 0.8f } };
    b.engine.sync (s.p);
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-export-test");
    dir.deleteRecursively();
    ExportOptions x;
    x.file = dir.getChildFile ("mix.wav");
    x.format = ExportOptions::Format::wav32f;
    x.stems = true;
    x.toBeat = 4;
    x.tailSeconds = 0.1;
    CHECK (exportSong (b.engine, s.p, x, {}).wasOk());
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    const auto mix = AssetPool::decode (fm, x.file, 48000), one = AssetPool::decode (fm, dir.getChildFile ("mix - A.wav"), 48000),
               two = AssetPool::decode (fm, dir.getChildFile ("mix - B.wav"), 48000);
    CHECK (mix && one && two);
    if (mix && one && two)
    {
        float worst = 0;
        for (int i = 0; i < mix->audio.getNumSamples(); ++i)
            worst = std::max (worst, std::abs (mix->audio.getSample (0, i) - one->audio.getSample (0, i) - two->audio.getSample (0, i)));
        CHECK (worst < 1e-6f);
        CHECK (mix->audio.getSample (0, 0) > 0.9f);
    }
    for (auto f : { ExportOptions::Format::flac24, ExportOptions::Format::wav16, ExportOptions::Format::wav24 })
    {
        x.format = f;
        x.stems = false;
        x.file = dir.getChildFile (juce::String ("again") + x.extension());
        CHECK (exportSong (b.engine, s.p, x, {}).wasOk());
        const auto back = AssetPool::decode (fm, x.file, 48000);
        CHECK (back != nullptr);
        if (back && mix)
        {
            float worst = 0;
            for (int i = 0; i < std::min (back->audio.getNumSamples(), mix->audio.getNumSamples()); ++i)
                worst = std::max (worst, std::abs (juce::jlimit (-1.0f, 1.0f, mix->audio.getSample (0, i)) - back->audio.getSample (0, i)));
            CHECK (worst < 2.5f / 32768);
        }
    }
    ExportOptions none;
    none.file = dir.getChildFile ("none.wav");
    CHECK (exportSong (b.engine, s.p, none, {}).failed());
    dir.deleteRecursively();
}

TEST ("cores: helpers change nothing but the speed")
{
    auto p = Project::houseTemplate();
    const Id pat = p.patterns[0]->id;
    Id last = 0;
    for (int i = 0; i < 40; ++i)
    {
        auto& c = p.addChannel (i % 3 == 0 ? DeviceKind::drums : DeviceKind::synth, "c");
        const Id id = c.id;
        c.gain = 0.1f;
        const Id track = p.addTrack ("t", i % 7 == 0).id;
        p.channel (id)->track = track;
        if (i % 5 == 0) p.track (track)->fx.push_back (p.makeDevice (DeviceKind::reverb));
        if (i % 4 == 0) p.track (track)->fx.push_back (p.makeDevice (DeviceKind::limiter));
        if (last != 0 && i % 3 == 0 && p.canRoute (track, last)) p.track (track)->output = last;
        if (last != 0 && i % 6 == 0 && p.canRoute (track, last)) p.track (track)->sends.push_back ({ last, 0.3f });
        if (last != 0 && i % 8 == 1 && p.canRoute (last, track))
        {
            auto d = p.makeDevice (DeviceKind::compressor);
            d.sidechain = last;
            p.track (track)->fx.push_back (d);
        }
        if (i % 9 == 4) p.channel (id)->midiTo = p.channels[(size_t) i - 2].id;
        for (int s = i % 4; s < 16; s += 3) toggleStep (*p.editPattern (pat), id, s, 48 + i % 24);
        last = track;
    }
    validate (p);
    juce::AudioBuffer<float> alone;
    for (int helpers : { 0, 1, 3, Workers::mostHelpers() })
        for (int block : { 512, 333 })
        {
            Bench b;
            b.engine.workers.setHelpers (helpers);
            b.engine.sync (p);
            b.engine.play();
            const auto out = b.run (48000 * 4, block);
            CHECK (out.getMagnitude (0, out.getNumSamples()) > 0.05f);
            if (alone.getNumSamples() == 0)
            {
                alone = out;
                continue;
            }
            if (block != 512) continue;      // controls step on block edges, so like is compared with like
            float worst = 0;
            for (int i = 0; i < out.getNumSamples(); ++i) worst = std::max (worst, std::abs (out.getSample (0, i) - alone.getSample (0, i)));
            CHECK_NEAR (worst, 0, 0);
        }
}

TEST ("cores: every job runs exactly once, two million times")
{
    Workers w;
    w.setHelpers (Workers::mostHelpers());
    std::vector<std::atomic<int>> hits (64);
    juce::Random r (3);
    juce::int64 total = 0;
    for (int block = 0; block < 3000; ++block)
    {
        w.beginBlock();
        for (int stage = 0; stage < 20; ++stage)
        {
            const int n = 1 + r.nextInt (64);
            for (auto& h : hits) h = 0;
            auto job = [&] (int i) { hits[(size_t) i].fetch_add (1); };
            w.run (n, job);
            for (int i = 0; i < 64; ++i)
                if (hits[(size_t) i] != (i < n ? 1 : 0))
                {
                    CHECK (false);
                    return;
                }
            total += n;
        }
        w.endBlock();
        if (block % 100 == 0) juce::Thread::sleep (1);
    }
    CHECK (total > 1500000);
}