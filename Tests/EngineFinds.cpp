// Finding samples, keeping what was heard, exporting parts, and the words of FX CORE.
#include "Check.h"
#include "Core/SampleIndex.h"
#include "Engine/DeckWords.h"
#include "Engine/FxCore.h"
#include "Host/Loopback.h"
#include <set>

using namespace lb;
using namespace lbtest;

namespace
{
SampleIndex::Contents library()
{
    SampleIndex::Contents c;
    c.folders = { { "One", juce::File ("C:\\One") }, { "Two", juce::File ("C:\\Two") } };
    const auto add = [&c] (const char* name, SampleKind k, float bpm, int key, bool minor, bool loop, int source)
    {
        Sample s;
        s.name = name;
        s.path = juce::String (source == 0 ? "C:\\One\\" : "C:\\Two\\") + name + ".wav";
        s.hay = (juce::String (source == 0 ? "one/" : "two/drums/") + juce::String (name).toLowerCase()).toStdString();
        s.kind = k;
        s.bpm = bpm;
        s.key = key;
        s.minor = minor;
        s.loop = loop;
        s.source = (juce::uint8) source;
        c.samples.push_back (s);
    };
    add ("Deep Kick 01", SampleKind::kick, 0, -1, false, false, 0);         // 0
    add ("Snare Roll", SampleKind::snare, 0, -1, false, false, 0);          // 1
    add ("Snare Tight", SampleKind::snare, 0, -1, false, false, 1);         // 2
    add ("Bass Loop 128 Am", SampleKind::bass, 128, 9, true, true, 0);      // 3
    add ("Chords 124 C", SampleKind::keys, 124, 0, false, true, 0);         // 4
    add ("Lead 140 F#m", SampleKind::lead, 140, 6, true, true, 1);          // 5
    add ("Vox Chop Em", SampleKind::vocal, 0, 4, true, false, 1);           // 6
    add ("Finger Snap", SampleKind::clap, 0, -1, false, false, 1);          // 7
    add ("Clap Big", SampleKind::clap, 0, -1, false, false, 1);             // 8
    add ("Pad Mystery", SampleKind::pad, 0, -1, false, false, 1);           // 9
    return c;
}
std::set<int> search (const juce::String& words, std::function<void (SampleIndex::Query&)> f = {})
{
    static const auto c = library();
    SampleIndex::Query q;
    q.words = words;
    if (f) f (q);
    const auto v = SampleIndex::find (c, q);
    return { v.begin(), v.end() };
}
using Set = std::set<int>;
}

TEST ("samples: words, words left out, either-or, quotes, tempo, key and kind")
{
    CHECK (search ("").size() == 10);
    CHECK (search ("kick deep") == Set { 0 });
    CHECK (search ("snare -roll") == Set { 2 });
    CHECK (search ("clap|snap") == (Set { 7, 8 }));
    CHECK (search ("\"deep kick\"") == Set { 0 });
    CHECK (search ("\"kick deep\"").empty());
    CHECK (search ("bpm:120-130") == (Set { 3, 4 }));
    CHECK (search ("bpm:140") == Set { 5 });
    CHECK (search ("key:Am") == Set { 3 });
    CHECK (search ("key:F#m lead") == Set { 5 });
    CHECK (search ("kind:bass") == Set { 3 });
    // what people call them
    CHECK (search ("bd") == Set { 0 });
    CHECK (search ("vocals") == Set { 6 });
    CHECK (search ("snares") == (Set { 1, 2 }));
    // half typed, and nonsense
    for (auto* t : { "bpm:", "bpm:x-y", "key:", "key:zz", "kind:", "-", "|", "\"", "a:b:c", "key:H", "bpm:-5" }) search (t);
    CHECK (search ("-").empty() == search ("-").empty());
}

TEST ("samples: in key means what sounds well together")
{
    const auto in = [] (int key, bool minor, bool same = false, bool keyless = false)
    {
        return search ("",
                       [=] (SampleIndex::Query& q)
                       {
                           q.fitKey = key;
                           q.fitMinor = minor;
                           q.sameKey = same;
                           q.keyless = keyless;
                       });
    };
    CHECK (in (9, true) == (Set { 3, 4, 6 }));      // A minor: itself, C major, E minor
    CHECK (in (9, true, true) == Set { 3 });
    CHECK (in (9, true, false, true) == (Set { 0, 1, 2, 3, 4, 6, 7, 8, 9 }));
    CHECK (in (6, true) == Set { 5 });
    const std::map<juce::String, std::pair<int, bool>> heard { { "C:\\Two\\Pad Mystery.wav", { 9, true } } };
    CHECK (search ("",
                   [&] (SampleIndex::Query& q)
                   {
                       q.fitKey = 9;
                       q.fitMinor = true;
                       q.heard = &heard;
                   }) == (Set { 3, 4, 6, 9 }));
    // the two ways of saying it agree
    for (int a = 0; a < 12; ++a)
        for (int b = 0; b < 12; ++b)
            for (int m = 0; m < 4; ++m) CHECK (keysGoTogether (a, m & 1, b, m & 2) == (keyMatch (a, m & 1, b, m & 2) >= 85));
    int k = -1;
    bool minor = false;
    CHECK (keyFromText ("Bb", k, minor) && k == 10 && ! minor);
    CHECK (keyFromText ("c#min", k, minor) && k == 1 && minor);
    CHECK (keyFromText ("G major", k, minor) && k == 7 && ! minor);
    CHECK (! keyFromText ("hello", k, minor) && ! keyFromText ("", k, minor));
}

TEST ("samples: switched off ones are not found, by file or by folder, until they are asked for")
{
    const std::set<juce::String> off { "C:\\One\\Snare Roll.wav" };
    CHECK (search ("snare", [&] (SampleIndex::Query& q) { q.off = &off; }) == Set { 2 });
    CHECK (search ("",
                   [&] (SampleIndex::Query& q)
                   {
                       q.off = &off;
                       q.onlyOff = true;
                   }) == Set { 1 });
    CHECK (search ("snare", [&] (SampleIndex::Query& q) { q.offSources = { 1 }; }) == Set { 1 });
}

TEST ("capture: the last minutes are kept, exactly, and no more")
{
    SoundMemory m (2);      // a small one
    std::vector<float> x (960 * 2);
    float n = 0;
    const auto add = [&] (int blocks)
    {
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < 960; ++i)
            {
                x[(size_t) i * 2] = std::sin (n * 0.01f) * 0.5f;
                x[(size_t) i * 2 + 1] = -x[(size_t) i * 2];
                ++n;
            }
            m.add (x.data(), 960);
        }
    };
    add (50);
    CHECK_EQ (m.end(), (juce::int64) 48000);
    auto a = m.get (1000, 5000);
    CHECK_EQ (a.getNumSamples(), 4000);
    for (int i = 0; i < 4000; ++i) CHECK_NEAR (a.getSample (0, i), std::sin ((float) (1000 + i) * 0.01f) * 0.5f, 1e-5);
    CHECK_NEAR (a.getSample (1, 77), -a.getSample (0, 77), 1e-6);
    add (150);      // twice round
    CHECK (m.start() > 0 && m.end() - m.start() <= 96000);
    a = m.get (m.end() - 48000, m.end());
    CHECK_EQ (a.getNumSamples(), 48000);
    for (int i = 0; i < 48000; i += 7) CHECK_NEAR (a.getSample (0, i), std::sin ((float) (192000 - 48000 + i) * 0.01f) * 0.5f, 1e-5);
    CHECK (m.takePeak() > 0.49f);
    CHECK (m.quietFor() < 10);
    m.add (nullptr, 24000);
    CHECK (m.quietFor() > 23900);
    std::vector<float> p;
    m.peaks (m.end() - 48000, m.end(), p, 100);
    CHECK (p.size() == 200 && p[20] < -0.0f + 0.01f && p[199] < 0.01f);
    m.peaks (-500, 100, p, 10);
    m.peaks (5, 5, p, 10);
    CHECK_EQ (m.get (-100, -50).getNumSamples(), 0);
    CHECK_EQ (m.get (m.end() + 5, m.end() + 10).getNumSamples(), 0);
    m.clear();
    CHECK_EQ (m.end(), (juce::int64) 0);
}

TEST ("capture: Windows lets it listen, and time goes on in silence")
{
    Loopback l;
    const auto e = l.start();
    if (e.isNotEmpty())
    {
        std::printf ("[%s] ", e.toRawUTF8());
        CHECK (! l.isOn());
        return;
    }
    juce::Thread::sleep (2500);
    const double heard = (double) l.memory.end() / SoundMemory::kRate;
    std::printf ("[%.2f s heard, peak %.3f] ", heard, l.memory.takePeak());
    CHECK (heard > 1.2 && heard < 3.5);
    l.stop();
    CHECK (! l.isOn());
    CHECK (l.start().isEmpty());
    l.stop();
}

TEST ("export: from bar to bar, with or without the tail, at any rate, chosen tracks, normalised")
{
    Bench b;
    auto p = emptyProject();
    const Id t1 = p.addTrack ("One").id, t2 = p.addTrack ("Two").id;
    for (Id t : { t1, t2 })
    {
        auto& c = p.addChannel (DeviceKind::synth, "S");
        c.track = t;
        auto* pat = p.editPattern (p.patterns[0]->id);
        for (int i = 0; i < 16; i += 4) pat->notes[c.id].push_back ({ i * kStep, kStep, 60, 0.8f });
    }
    for (int i = 0; i < 8; ++i) p.lanes[0].clips.push_back (p.makePatternClip (p.patterns[0]->id, i * kPpq * 4));
    b.engine.sync (p);
    b.run (4800);
    const auto dir = juce::File::createTempFile ("export");
    dir.createDirectory();
    const auto facts = [] (const juce::File& f)
    {
        juce::AudioFormatManager m;
        m.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (m.createReaderFor (f));
        struct
        {
            double seconds = 0, rate = 0;
            float peak = 0;
        } x;
        if (r == nullptr) return x;
        juce::AudioBuffer<float> a (2, (int) r->lengthInSamples);
        r->read (&a, 0, a.getNumSamples(), 0, true, true);
        x.seconds = (double) r->lengthInSamples / r->sampleRate;
        x.rate = r->sampleRate;
        x.peak = a.getMagnitude (0, a.getNumSamples());
        return x;
    };
    ExportOptions o;
    o.file = dir.getChildFile ("part.wav");
    o.fromBeat = 8;      // bar 3
    o.toBeat = 20;       // to the end of bar 5
    o.tailSeconds = 0;
    CHECK (exportSong (b.engine, p, o, {}).wasOk());
    CHECK_NEAR (facts (o.file).seconds, 6, 0.001);      // twelve beats at 120
    CHECK (facts (o.file).peak > 0.01f);
    o.tailSeconds = 2;
    CHECK (exportSong (b.engine, p, o, {}).wasOk());
    CHECK_NEAR (facts (o.file).seconds, 8, 0.001);
    for (double rate : { 44100.0, 96000.0 })
    {
        o.fileRate = rate;
        CHECK (exportSong (b.engine, p, o, {}).wasOk());
        CHECK_NEAR (facts (o.file).rate, rate, 0.1);
        CHECK_NEAR (facts (o.file).seconds, 8, 0.001);
    }
    o.fileRate = 0;
    o.normalise = true;
    CHECK (exportSong (b.engine, p, o, {}).wasOk());
    CHECK_NEAR (facts (o.file).peak, 0.891, 0.002);
    // only the files of one track
    o.file = dir.getChildFile ("stems.wav");
    o.mix = false;
    o.stems = true;
    o.only = { t2 };
    CHECK (exportSong (b.engine, p, o, {}).wasOk());
    CHECK (! o.file.existsAsFile());
    CHECK (dir.getChildFile ("stems - Two.wav").existsAsFile() && ! dir.getChildFile ("stems - One.wav").existsAsFile());
    o.mix = true;
    o.only = {};
    o.normalise = false;
    CHECK (exportSong (b.engine, p, o, {}).wasOk());
    CHECK (o.file.existsAsFile() && dir.getChildFile ("stems - One.wav").existsAsFile());
    dir.deleteRecursively();
}

TEST ("FX CORE: every knob of every effect has a name, a sentence and a value; rigs stay in bounds")
{
    Project p = emptyProject();
    auto d = p.makeDevice (DeviceKind::core);
    std::set<juce::String> names;
    for (int t = 1; t < kCoreEffects; ++t)
    {
        CHECK (names.insert (coreEffect (t)).second);
        CHECK (coreAbout (t).length() > 10 && coreGroupIndex (t) >= 1 && coreGroupIndex (t) <= 6);
        d.params[0] = (float) t;
        for (int w = 1; w <= 3; ++w)
        {
            CHECK (coreKnob (t, w).isNotEmpty() && coreKnobHelp (t, w).length() > 5);
            for (float v : { 0.0f, 0.3f, 0.5f, 1.0f }) CHECK (coreValue (t, w, v).isNotEmpty());
            CHECK (coreParamName (d, w).contains (coreEffect (t)));
        }
        CHECK (! coreParamName (d, 2).equalsIgnoreCase (coreParamName (d, 3)));
    }
    for (int i = 0; i < (int) d.params.size(); ++i) CHECK (coreParamName (d, i).isNotEmpty() && coreParamHelp (d, i).isNotEmpty() && ! coreParamValue (d, i).contains ("nan"));
    std::set<juce::String> rigs;
    for (int r = 0; r < kCoreRigs; ++r)
    {
        rigs.insert (coreRigName (r));
        setCoreRig (d, r);
        CHECK_EQ (findCoreRig (d), r);
        p.tracks[0].fx = { d };
        CHECK (validate (p).isEmpty());
        Bench b;
        auto q = p;
        auto& c = q.addChannel (DeviceKind::synth, "S");
        auto* pat = q.editPattern (q.patterns[0]->id);
        for (int i = 0; i < 16; i += 2) pat->notes[c.id].push_back ({ i * kStep, kStep, 55 + i, 0.9f });
        q.lanes[0].clips.push_back (q.makePatternClip (q.patterns[0]->id, 0));
        b.engine.sync (q);
        const auto a = renderOffline (b.engine, 0, 4, 1, 512);
        const float top = a.getMagnitude (0, a.getNumSamples());
        CHECK (top > 0.005f && top < 4);
    }
    CHECK_EQ ((int) rigs.size(), kCoreRigs);
    d.params[1] = 0.123f;
    CHECK_EQ (findCoreRig (d), -1);
}
