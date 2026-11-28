// Freezing and bouncing: it must sound the same, rest what it replaces, and come back as it was.
#include "Check.h"
#include "Core/Merge.h"
#include "Core/ProjectIO.h"
#include "Engine/Freeze.h"

using namespace lb;
using namespace lbtest;

namespace
{
struct Files
{
    juce::File dir = juce::File::createTempFile ("freeze");
    Files() { dir.createDirectory(); }
    ~Files() { dir.deleteRecursively(); }
    juce::File next() { return dir.getNonexistentChildFile ("f", ".wav"); }
};

juce::AudioBuffer<float> heard (Bench& b, const Project& p, double to)
{
    b.engine.sync (p);
    b.run (4800);
    renderOffline (b.engine, 0, 1, 0, 512);      // what is left from before
    return renderOffline (b.engine, 0, to, 1, 512);
}

float apart (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int least = 192000)
{
    float d = 0;
    const int n = std::min ({ a.getNumSamples(), b.getNumSamples(), least });
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i) d = std::max (d, std::abs (a.getSample (c, i) - b.getSample (c, i)));
    return d;
}

// false when it could not be
bool freeze (Bench& b, Project& p, Id track, Files& files, double to)
{
    const auto q = onlyTrack (p, track);
    b.engine.sync (q);
    b.run (4800);
    renderOffline (b.engine, 0, 1, 0, 512);
    const auto r = bounce (b.engine, q, track, 0, to, {});
    if (r.result.failed())
    {
        std::printf ("    %s\n", r.result.getErrorMessage().toRawUTF8());
        return false;
    }
    const auto f = files.next();
    if (writeBounce (r, b.engine.getRate(), f).failed()) return false;
    b.engine.assets.loadNow (f.getFullPathName());
    p.track (track)->frozen = { f.getFullPathName(), r.markers, r.length };
    return true;
}

Project song()
{
    auto p = emptyProject();
    p.bpm = 120;
    const Id a = p.addTrack ("Bass").id, r = p.addTrack ("Room", true).id;
    auto& ch = p.addChannel (DeviceKind::synth, "Bass");
    ch.track = a;
    const Id c = ch.id;
    auto d = p.makeDevice (DeviceKind::distortion);
    p.track (a)->fx.push_back (d);
    auto v = p.makeDevice (DeviceKind::delay);
    p.track (a)->fx.push_back (v);
    p.track (a)->gain = 0.6f;
    p.track (a)->pan = -0.4f;
    p.track (a)->sends.push_back ({ r, 0.5f });
    p.track (r)->fx.push_back (p.makeDevice (DeviceKind::reverb));
    auto& pat = p.addPattern ("x");
    const Id pid = pat.id;
    for (int i = 0; i < 4; ++i) pat.notes[c].push_back ({ i * kPpq, kPpq / 2, 40 + i * 3, 0.8f });
    auto& l = p.addLane ("Bass");
    const Id lane = l.id;
    for (int i = 0; i < 2; ++i) p.lane (lane)->clips.push_back (p.makePatternClip (pid, i * kPpq * 4));
    return p;
}
}

TEST ("freeze: a frozen track sounds as it did, with its fader, pan and sends still working")
{
    Bench b;
    Files files;
    auto p = song();
    const Id track = p.channels[0].track;
    CHECK (cannotFreeze (p, track).isEmpty());
    const auto before = heard (b, p, 8);
    CHECK (before.getMagnitude (0, before.getNumSamples()) > 0.05f);
    CHECK (freeze (b, p, track, files, 8));
    const auto after = heard (b, p, 8);
    const float d = apart (before, after);
    std::printf ("[differs by %.6f] ", d);
    CHECK (d < 0.002f);
    // an export takes the tail along
    CHECK (soundingLength (p) > kPpq * 8);
    b.engine.sync (p);
    b.run (4800);
    const auto all = renderOffline (b.engine, 0, (double) soundingLength (p) / kPpq, 1, 512);
    CHECK (apart (before, all, 230000) < 0.02f);
    // its device is asleep: what its knobs say is not heard any more
    auto q = p;
    q.channels[0].inst.params[8] = 60;
    CHECK (apart (after, heard (b, q, 8)) < 1e-4f);
    q = p;
    q.track (track)->gain = 0;
    const auto none = heard (b, q, 8);
    CHECK (none.getMagnitude (0, none.getNumSamples()) < 0.5f * before.getMagnitude (0, before.getNumSamples()));
    q = p;
    q.track (track)->mute = true;
    const auto silent = heard (b, q, 8);
    CHECK (silent.getMagnitude (0, silent.getNumSamples()) < 1e-5f);
    // the device is kept, and unfreezing brings everything back
    CHECK (b.engine.builder.device (p.channels[0].inst.id) != nullptr);
    p.track (track)->frozen = {};
    CHECK (apart (before, heard (b, p, 8)) < 1e-4f);
}

TEST ("freeze: the tail is kept, a faster tempo stretches it, and a tempo that moves stays in step")
{
    Bench b;
    Files files;
    auto p = song();
    const Id track = p.channels[0].track;
    CHECK (freeze (b, p, track, files, 8));
    CHECK (p.track (track)->frozen.length > kPpq * 8);      // the delay rings on
    // at another tempo the notes are where they should be
    p.bpm = 150;
    auto live = p;
    live.track (track)->frozen = {};
    const auto a = heard (b, live, 8), z = heard (b, p, 8);
    const auto energy = [&] (const juce::AudioBuffer<float>& x, double beat) { return x.getRMSLevel (0, (int) (beat * 60 / 150 * 48000), 6000); };
    for (int k = 0; k < 8; ++k)
    {
        const float e1 = energy (a, k), e2 = energy (z, k);
        CHECK (e2 > e1 * 0.4f && e2 < e1 * 2.5f);
    }
    // a tempo that moves
    auto m = song();
    Clip c;
    c.id = m.newId();
    c.type = ClipType::automation;
    c.target = { Target::Kind::tempo, 0, 0 };
    c.length = kPpq * 8;
    c.points = { { 0, bpmToNorm (100), 0 }, { kPpq * 8, bpmToNorm (160), 0 } };
    auto& l = m.addLane ("tempo");
    l.clips.push_back (c);
    const auto before = heard (b, m, 8);
    CHECK (freeze (b, m, m.channels[0].track, files, 8));
    CHECK (m.track (m.channels[0].track)->frozen.markers.size() > 4);
    const auto after = heard (b, m, 8);
    for (int i = 0; i + 9600 < std::min (before.getNumSamples(), after.getNumSamples()); i += 9600)
    {
        const float e1 = before.getRMSLevel (0, i, 9600), e2 = after.getRMSLevel (0, i, 9600);
        CHECK (std::abs (e1 - e2) < 0.02f + 0.35f * e1);
    }
}

TEST ("freeze: what cannot be frozen is said, and nothing else is touched")
{
    auto p = song();
    const Id track = p.channels[0].track, room = p.tracks[2].id;
    CHECK (cannotFreeze (p, 1).isNotEmpty() && cannotFreeze (p, room).isNotEmpty() && cannotFreeze (p, 9999).isNotEmpty());
    const Id empty = p.addTrack ("Empty").id;
    CHECK (cannotFreeze (p, empty).isNotEmpty());
    p.track (empty)->output = track;
    CHECK (cannotFreeze (p, track).contains ("Empty"));
    p.track (empty)->output = 1;
    const Id other = p.addChannel (DeviceKind::synth, "Other").id;
    p.channel (other)->track = empty;
    p.channels[0].midiTo = other;
    CHECK (cannotFreeze (p, track).contains ("Other"));
    p.channels[0].midiTo = 0;
    CHECK (cannotFreeze (p, track).isEmpty());
    auto none = p;
    for (auto& l : none.lanes) l.clips.clear();
    CHECK (cannotFreeze (none, track).isNotEmpty());
    // kept, mended and merged
    p.track (track)->frozen = { juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("x.wav").getFullPathName(), { { 0, 0 }, { 4, 2 }, { 8, 3.5 } }, kPpq * 8 };
    const auto t = toText (p);
    const auto r = fromText ({ t.toRawUTF8(), t.getNumBytesAsUTF8() });
    CHECK (r.ok && r.project.track (track)->frozen.length == kPpq * 8 && r.project.track (track)->frozen.markers.size() == 3);
    CHECK (validate (p).isEmpty() && p.track (track)->frozen.on());
    auto bad = p;
    bad.track (track)->frozen.markers[1].seconds = 9;
    validate (bad);
    CHECK (! bad.track (track)->frozen.on());
    bad = p;
    bad.track (1)->frozen = p.track (track)->frozen;
    validate (bad);
    CHECK (! bad.track (1)->frozen.on());
    auto mine = p, theirs = p;
    mine.track (track)->frozen = {};
    theirs.track (track)->gain = 0.3f;
    const auto m = merge (p, mine, theirs);
    CHECK (! m.track (track)->frozen.on() && m.track (track)->gain == 0.3f);
    // it is never written into the song itself
    const auto played = asPlayed (p);
    CHECK (played.lanes.size() == p.lanes.size() + 1 && played.track (track)->fx.empty() && ! p.track (track)->fx.empty());
}

TEST ("bounce: a clip, a pattern and one row of it")
{
    Bench b;
    Files files;
    auto p = song();
    p.track (1)->gain = 0.25f;
    const Id clip = p.lanes.back().clips[0].id;
    const auto q = onlyClip (p, clip);
    b.engine.sync (q);
    b.run (4800);
    const auto r = bounce (b.engine, q, 0, 0, 4, {});
    CHECK (r.result.wasOk() && r.length >= kPpq * 4);
    CHECK (r.audio.getNumSamples() >= 96000);
    CHECK (r.audio.getRMSLevel (0, 0, 4800) > 0.005f);      // it begins at once
    const auto f = files.next();
    CHECK (writeBounce (r, 48000, f).wasOk());
    // put back in its place it sounds like the clip
    auto with = p;
    with.track (1)->gain = 1;
    with.lanes.back().clips.pop_back();
    auto swapped = with;
    swapped.lanes.back().clips.clear();
    swapped.lanes.back().track = 1;
    b.engine.assets.loadNow (f.getFullPathName());
    swapped.lanes.back().clips.push_back (clipOf (swapped, r, f, "b", 0));
    const float d = apart (heard (b, with, 8), heard (b, swapped, 8), 180000);
    std::printf ("[clip differs by %.5f] ", d);
    CHECK (d < 0.01f);
    // a pattern with two rows; one of them alone is quieter than both
    const Id two = p.addChannel (DeviceKind::drums, "Kick").id;
    const Id pid = p.patterns.back()->id;
    p.editPattern (pid)->notes[two].push_back ({ 0, kPpq, 60, 1 });
    const auto both = onlyPattern (p, pid, 0), one = onlyPattern (p, pid, two);
    b.engine.sync (both);
    b.run (4800);
    const auto rb = bounce (b.engine, both, 0, 0, 4, {});
    b.engine.sync (one);
    b.run (4800);
    const auto ro = bounce (b.engine, one, 0, 0, 4, {});
    CHECK (rb.result.wasOk() && ro.result.wasOk());
    std::printf ("[row %.4f both %.4f] ", ro.audio.getRMSLevel (0, 48000, 40000), rb.audio.getRMSLevel (0, 48000, 40000));
    CHECK (ro.audio.getRMSLevel (0, 48000, 40000) < 0.5f * rb.audio.getRMSLevel (0, 48000, 40000));
    // cancelled, and silent
    CHECK (bounce (b.engine, both, 0, 0, 4, [] (float) { return false; }).result.failed());
    auto quiet = onlyPattern (p, pid, 99999);
    b.engine.sync (quiet);
    b.run (4800);
    CHECK (bounce (b.engine, quiet, 0, 0, 4, {}).result.failed());
}