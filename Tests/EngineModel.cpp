// The project model: editing, undo, saving, damage.
#include "Check.h"
using namespace lb;
using namespace lbtest;

namespace
{
juce::MemoryBlock bytes (const juce::String& s)
{
    return { s.toRawUTF8(), s.getNumBytesAsUTF8() };
}

Project randomProject (juce::Random& r)
{
    Project p = Project::blank();
    p.bpm = 60 + r.nextDouble() * 140;
    const int channels = r.nextInt (12), tracks = r.nextInt (8);
    for (int i = 0; i < tracks; ++i)
    {
        auto& t = p.addTrack ("T" + juce::String (r.nextInt()) + juce::String::fromUTF8 (" \xc3\xa9\xe2\x99\xab"), r.nextBool());
        t.gain = r.nextFloat();
        t.pan = r.nextFloat() * 2 - 1;
        const Id id = t.id;
        for (int k = r.nextInt (4); --k >= 0;)
        {
            auto d = p.makeDevice ((DeviceKind) ((int) DeviceKind::eq + r.nextInt (7)));
            for (size_t q = 0; q < d.params.size(); ++q) d.params[q] = kindInfo (d.kind).params[q].fromNorm (r.nextFloat());
            const Id side = p.tracks[(size_t) r.nextInt ((int) p.tracks.size())].id;
            if (side != 1 && p.canRoute (side, id)) d.sidechain = side;
            p.track (id)->fx.push_back (d);
        }
        const Id to = p.tracks[(size_t) r.nextInt ((int) p.tracks.size())].id;
        if (to != 1 && p.canRoute (id, to)) p.track (id)->sends.push_back ({ to, r.nextFloat() });
    }
    for (int i = 0; i < channels; ++i)
    {
        auto& c = p.addChannel ((DeviceKind) ((int) DeviceKind::sampler + r.nextInt (3)), "C" + juce::String (i));
        c.track = p.tracks[(size_t) r.nextInt ((int) p.tracks.size())].id;
        if (r.nextInt (5) == 0)
        {
            c.inst.kind = DeviceKind::plugin;
            c.inst.plugin = { "VST3-X-" + juce::String (r.nextInt()), "X", "V", "C:\\x.vst3", r.nextInt(), true };
            c.inst.params.clear();
            juce::MemoryBlock b;
            for (int k = r.nextInt (300); --k >= 0;) b.append ("\xff\x00\x7f", 3);
            if (! b.isEmpty()) c.inst.state = std::make_shared<juce::MemoryBlock> (b);
        }
    }
    for (int i = r.nextInt (5); --i >= 0;)
    {
        auto& pat = p.addPattern ("P");
        pat.swing = r.nextFloat();
        for (auto& c : p.channels)
            for (int k = r.nextInt (20); --k >= 0;) pat.notes[c.id].push_back ({ r.nextInt (3840), 1 + r.nextInt (960), r.nextInt (128), 0.01f + 0.99f * r.nextFloat() });
        for (auto& [id, n] : pat.notes) sortNotes (n);
    }
    for (auto& l : p.lanes)
        for (int k = r.nextInt (5); --k >= 0;)
        {
            Clip c = p.makePatternClip (p.patterns[(size_t) r.nextInt ((int) p.patterns.size())]->id, r.nextInt (100000));
            if (r.nextInt (3) == 0)
            {
                c.type = ClipType::audio;
                c.pattern = 0;
                c.audio.file = "C:\\audio\\loop.wav";
                c.audio.markers = { { 0, 0.1 }, { 4, 2.1 }, { 8, 4.5 } };
                c.audio.semitones = r.nextFloat() * 24 - 12;
            }
            else if (r.nextInt (3) == 0)
            {
                c.type = ClipType::automation;
                c.pattern = 0;
                c.target = { Target::Kind::trackGain, 1, 0 };
                for (int q = 0; q < 5; ++q) c.points.push_back ({ q * 500, r.nextFloat(), r.nextFloat() * 2 - 1 });
            }
            if (r.nextBool() && c.type != ClipType::automation)
                l.slots[(size_t) r.nextInt ((int) l.slots.size())] = c;
            else
                l.clips.push_back (c);
        }
    validate (p);
    return p;
}
}

TEST ("model: templates are valid and unchanged by validation")
{
    for (auto p : { Project::blank(), Project::houseTemplate(), Project::bassTemplate() })
    {
        const auto before = toText (p);
        CHECK (validate (p).isEmpty());
        CHECK (toText (p) == before);
        CHECK (! p.hasRoutingCycle());
        CHECK (p.songLength() > 0 || p.channels.empty());
    }
}

TEST ("model: steps toggle on and off, and share the piano roll's notes")
{
    Pattern p;
    toggleStep (p, 5, 3, 48);
    CHECK (hasStep (p, 5, 3));
    CHECK (! hasStep (p, 5, 2));
    CHECK_EQ ((int) p.notes[5].size(), 1);
    CHECK_EQ (p.notes[5][0].start, 3 * kStep);
    toggleStep (p, 5, 3, 48);
    CHECK (! hasStep (p, 5, 3));
}

TEST ("model: routing loops are refused and repaired")
{
    auto p = emptyProject();
    const Id a = p.addTrack ("a").id, b = p.addTrack ("b").id;
    CHECK (p.canRoute (a, b));
    p.track (a)->output = b;
    CHECK (! p.canRoute (b, a));
    CHECK (! p.canRoute (a, a));
    p.track (b)->sends.push_back ({ a, 1 });
    CHECK (p.hasRoutingCycle());
    CHECK (! validate (p).isEmpty());
    CHECK (! p.hasRoutingCycle());
    auto d = p.makeDevice (DeviceKind::compressor);
    d.sidechain = a;
    p.track (b)->fx.push_back (d);
    CHECK (! p.canRoute (b, a));
}

TEST ("model: automation curves")
{
    std::vector<Point> pts { { 0, 0, 0 }, { 100, 1, 0 }, { 200, 0, 1 }, { 300, 1, 0 } };
    CHECK_NEAR (evaluate (pts, -5), 0, 0);
    CHECK_NEAR (evaluate (pts, 50), 0.5, 1e-6);
    CHECK_NEAR (evaluate (pts, 150), 0.5, 1e-6);
    CHECK (evaluate (pts, 250) < 0.1f);
    CHECK_NEAR (evaluate (pts, 900), 1, 0);
    CHECK_NEAR (evaluate ({}, 5), 0.5, 0);
}

TEST ("model: parameters convert both ways")
{
    for (auto& k : allKinds())
        for (auto& p : k.params)
        {
            CHECK_NEAR (p.toNorm (p.min), 0, 1e-5);
            CHECK_NEAR (p.toNorm (p.max), 1, 1e-5);
            CHECK_NEAR (p.fromNorm (p.toNorm (p.def)), p.def, std::abs (p.def) * 1e-3 + 1e-4);
            CHECK (p.text (p.def).isNotEmpty());
        }
}

TEST ("files: a project survives a round trip exactly")
{
    juce::Random r (42);
    for (int i = 0; i < 60; ++i)
    {
        const auto p = randomProject (r);
        const auto text = toText (p);
        const auto back = fromText (bytes (text));
        CHECK (back.ok);
        CHECK (back.warnings.isEmpty());
        CHECK (toText (back.project) == text);
    }
}

TEST ("files: saving is atomic, keeps a backup and relative paths")
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-save-test");
    dir.deleteRecursively();
    auto p = emptyProject();
    Clip c;
    c.id = p.newId();
    c.type = ClipType::audio;
    c.audio.file = dir.getChildFile ("Audio/take.wav").getFullPathName();
    p.lanes[0].clips.push_back (c);
    const auto f = dir.getChildFile ("song.loopblade");
    CHECK (saveProject (p, f).wasOk());
    CHECK (f.loadFileAsString().contains ("\"Audio/take.wav\""));
    p.bpm = 99;
    CHECK (saveProject (p, f).wasOk());
    CHECK (f.withFileExtension (".bak").existsAsFile());
    const auto again = loadProject (f);
    CHECK (again.ok && again.project.bpm == 99);
    CHECK (again.project.lanes[0].clips[0].audio.file == c.audio.file);
    CHECK_NEAR (loadProject (f.withFileExtension (".bak")).project.bpm, 120, 0);
    CHECK_EQ (dir.getNumberOfChildFiles (juce::File::findFiles), 2);      // no temporary files left
    const auto evil = f.loadFileAsString().replace ("Audio/take.wav", "../../secret.wav");
    CHECK (fromText (bytes (evil), dir).project.lanes[0].clips[0].audio.file.isEmpty());
    dir.deleteRecursively();
}

TEST ("files: rubbish is refused with a reason")
{
    for (auto s : { "", "x", "LOOPBLADE", "LOOPBLADE 1\n{}", "LOOPBLADE 99 2 0\n{}", "LOOPBLADE 0 2 0\n{}", "LOOPBLADE 1 2 0\n[]", "LOOPBLADE 1 5 0\nhello", "{\"bpm\":120}" })
    {
        const auto r = fromText (bytes (s));
        CHECK (! r.ok);
        CHECK (r.error.isNotEmpty());
    }
    const juce::String deep = "LOOPBLADE 1 5 0\n" + juce::String::repeatedString ("[", 200000);
    CHECK (! fromText (bytes (deep)).ok);
    const auto text = toText (Project::houseTemplate()).replace ("\"bpm\": 126", "\"bpm\": 9999");
    const auto r = fromText (bytes (text));
    CHECK (r.ok);
    CHECK (! r.warnings.isEmpty());
    CHECK_NEAR (r.project.bpm, kMaxBpm, 0);
}

TEST ("files: 3000 damaged projects never crash and always validate")
{
    juce::Random r (7);
    std::vector<juce::MemoryBlock> base;
    base.reserve (8);
    for (int k = 0; k < 8; ++k) base.push_back (bytes (toText (randomProject (r))));
    int opened = 0;
    for (int i = 0; i < 3000; ++i)
    {
        auto b = base[(size_t) r.nextInt ((int) base.size())];
        const int mode = r.nextInt (5), head = 40;
        auto* d = static_cast<char*> (b.getData());
        if (mode == 0)
            b.setSize ((size_t) r.nextInt ((int) b.getSize()));
        else if (mode == 1)
            for (int k = 1 + r.nextInt (30); --k >= 0;) d[r.nextInt ((int) b.getSize())] = (char) r.nextInt (256);
        else if (mode == 2)      // digits only, so the JSON stays readable
            for (size_t k = head; k < b.getSize(); ++k)
            {
                if (d[k] >= '0' && d[k] <= '9' && r.nextInt (15) == 0) d[k] = "0123456789-e."[r.nextInt (13)];
            }
        else if (mode == 3)
            b.removeSection ((size_t) head + (size_t) r.nextInt ((int) b.getSize() - head), (size_t) r.nextInt (500));
        else
        {
            const int from = head + r.nextInt ((int) b.getSize() - head - 1), n = std::min (r.nextInt (500), (int) b.getSize() - from);
            const juce::MemoryBlock piece (d + from, (size_t) n);
            b.insert (piece.getData(), piece.getSize(), (size_t) r.nextInt ((int) b.getSize()));
        }
        auto res = fromText (b);
        if (! res.ok) continue;
        ++opened;
        CHECK (validate (res.project).isEmpty());
        CHECK (! res.project.hasRoutingCycle());
        if (i % 20 == 0)
        {
            Bench bench;
            bench.engine.sync (res.project);
            bench.engine.play();
            const auto out = bench.run (4096, 333);
            CHECK (std::isfinite (out.getMagnitude (0, 4096)));
        }
    }
    std::printf ("[%d opened] ", opened);
    CHECK (opened > 100);
}

TEST ("undo: random edits undo and redo exactly")
{
    juce::Random r (3);
    Document doc (Project::houseTemplate());
    std::vector<juce::String> history { toText (doc.get()) };
    for (int i = 0; i < 150; ++i)
    {
        doc.edit ("x",
                  [&] (Project& p)
                  {
                      switch (r.nextInt (7))
                      {
                          case 0: p.addChannel (DeviceKind::drums, "d"); break;
                          case 1:
                              if (! p.channels.empty()) p.removeChannel (p.channels[(size_t) r.nextInt ((int) p.channels.size())].id);
                              break;
                          case 2: p.addTrack ("t"); break;
                          case 3: p.removeTrack (p.tracks[(size_t) r.nextInt ((int) p.tracks.size())].id); break;
                          case 4: p.lanes[0].clips.push_back (p.makePatternClip (p.patterns[0]->id, r.nextInt (10000))); break;
                          case 5:
                              if (! p.channels.empty()) toggleStep (*p.editPattern (p.patterns[0]->id), p.channels[0].id, r.nextInt (16), 60);
                              break;
                          default: p.bpm = 60 + r.nextInt (100);
                      }
                  });
        history.push_back (toText (doc.get()));
    }
    for (int i = 149; i >= 0; --i)
    {
        doc.undo();
        CHECK (toText (doc.get()) == history[(size_t) i]);
    }
    CHECK (! doc.canUndo());
    for (int i = 1; i <= 150; ++i)
    {
        doc.redo();
        CHECK (toText (doc.get()) == history[(size_t) i]);
    }
    for (int i = 0; i < 2000; ++i)
    {
        switch (r.nextInt (3))
        {
            case 0: doc.undo(); break;
            case 1: doc.redo(); break;
            default: doc.edit ("b", [&] (Project& p) { p.bpm = 60 + r.nextInt (100); });
        }
        Project copy = doc.get();
        CHECK (validate (copy).isEmpty());
    }
}

TEST ("undo: a dragged knob is one step, and the stack is bounded")
{
    Document doc;
    for (int i = 0; i < 50; ++i) doc.edit ("Tempo", [i] (Project& p) { p.bpm = 100 + i; }, "bpm");
    CHECK_NEAR (doc.get().bpm, 149, 0);
    doc.undo();
    CHECK_NEAR (doc.get().bpm, 124, 0);
    for (int i = 0; i < 400; ++i) doc.edit ("Tempo", [i] (Project& p) { p.bpm = 100 + i % 50; });
    int n = 0;
    for (; doc.canUndo(); ++n) doc.undo();
    CHECK_EQ (n, (int) Document::kMaxUndo);
}

TEST ("undo: the history lists every step and jumps straight to any of them")
{
    Document doc;
    for (int i = 0; i < 25; ++i) doc.edit ("Tempo " + juce::String (i), [i] (Project& p) { p.bpm = 100 + i; });
    auto names = doc.undoNames();
    CHECK_EQ ((int) names.size(), 25);
    CHECK (names.front() == "Tempo 0" && names.back() == "Tempo 24");
    // twenty back at once: one change for the listeners
    struct Count final : Document::Listener
    {
        int n = 0;
        void projectChanged() override { ++n; }
    } heard;
    doc.addListener (&heard);
    doc.jump (-20);
    CHECK_EQ (heard.n, 1);
    CHECK_NEAR (doc.get().bpm, 104, 0);
    CHECK_EQ ((int) doc.undoNames().size(), 5);
    CHECK ((int) doc.redoNames().size() == 20 && doc.redoNames().front() == "Tempo 5");
    // forward again, part of the way
    doc.jump (7);
    CHECK_NEAR (doc.get().bpm, 111, 0);
    // further than there is: as far as it goes
    doc.jump (-1000);
    CHECK (! doc.canUndo() && doc.get().bpm == Project::blank().bpm);
    doc.jump (1000);
    CHECK (! doc.canRedo() && doc.get().bpm == 124);
    doc.removeListener (&heard);
}

TEST ("files: an older file is brought up to date one version at a time")
{
    // two made-up steps, as later versions would add them: 1 renames a field, 2 adds one
    const std::vector<Migration> steps {
        [] (juce::var& root, juce::StringArray& notes)
        {
            auto* o = root.getDynamicObject();
            o->setProperty ("tempo", o->getProperty ("speed"));
            o->removeProperty ("speed");
            notes.add ("speed is called tempo");
        },
        [] (juce::var& root, juce::StringArray& notes)
        {
            root.getDynamicObject()->setProperty ("swing", 0.5);
            notes.add ("swing added");
        },
    };
    auto from1 = juce::JSON::parse ("{\"speed\": 133}");
    juce::StringArray notes;
    CHECK (migrate (from1, 1, notes, steps).wasOk());
    CHECK ((int) from1["tempo"] == 133 && ! from1.hasProperty ("speed") && (double) from1["swing"] == 0.5);
    CHECK (notes.size() == 2 && notes[0].startsWith ("Version 1 to 2") && notes[1].startsWith ("Version 2 to 3"));
    // from the middle: only the steps after it
    auto from2 = juce::JSON::parse ("{\"tempo\": 90}");
    notes.clear();
    CHECK (migrate (from2, 2, notes, steps).wasOk() && notes.size() == 1 && (double) from2["swing"] == 0.5);
    // the newest: nothing to do; newer than this program: refused
    auto from3 = juce::JSON::parse ("{\"tempo\": 90}");
    notes.clear();
    CHECK (migrate (from3, 3, notes, steps).wasOk() && notes.isEmpty());
    CHECK (migrate (from3, 4, notes, steps).failed());
    CHECK (migrate (from3, 0, notes, steps).failed());
    // the real list matches the version this program writes, and a file of this version loads untouched
    CHECK_EQ ((int) migrations().size(), kFileVersion - 1);
    const auto text = toText (Project::houseTemplate());
    const auto r = fromText (juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()));
    CHECK (r.ok && r.upgraded.isEmpty());
    // a header from the future
    const auto future = "LOOPBLADE " + juce::String (kFileVersion + 1) + text.fromFirstOccurrenceOf (" ", false, false).fromFirstOccurrenceOf (" ", true, false);
    CHECK (! fromText (juce::MemoryBlock (future.toRawUTF8(), future.getNumBytesAsUTF8())).ok);
}

TEST ("recovery: made, saved, killed, reopened, recovered, and twenty steps undone")
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-crash-undo-test");
    dir.deleteRecursively();
    const auto song = dir.getChildFile ("song.loopblade");
    {
        // the first run: a song made and saved, then more work, autosaved twice, and then the program is killed
        Recovery rec (dir.getChildFile ("Recovery"));
        Document doc (Project::houseTemplate());
        for (int i = 0; i < 10; ++i) doc.edit ("Tempo " + juce::String (i), [i] (Project& p) { p.bpm = 100 + i; });
        CHECK (saveProject (doc.get(), song).wasOk());
        doc.markSaved (song);
        for (int i = 10; i < 25; ++i) doc.edit ("Tempo " + juce::String (i), [i] (Project& p) { p.bpm = 100 + i; });
        rec.save (doc.get(), doc.getFile());
        rec.saveHistory (doc);
        for (int i = 25; i < 30; ++i) doc.edit ("Tempo " + juce::String (i), [i] (Project& p) { p.bpm = 100 + i; });
        rec.save (doc.get(), doc.getFile());
        rec.saveHistory (doc);      // only the five new steps are written now
        CHECK_EQ ((int) dir.getChildFile ("Recovery").getChildFile ("History").findChildFiles (juce::File::findFiles, false, "*.step").size(), 30);
        // no closeCleanly: killed
    }
    // the next run: the crash is noticed, the work and its history come back
    Recovery next (dir.getChildFile ("Recovery"));
    CHECK (next.lastRunCrashed());
    const auto f = next.recoveryFile();
    auto r = loadProject (f);
    CHECK (r.ok && r.project.bpm == 129);
    CHECK (next.originalOf (f) == song);
    Document doc;
    doc.replace (std::move (r.project), {});
    auto steps = next.crashedHistory();
    CHECK_EQ ((int) steps.size(), 30);
    doc.restoreHistory (std::move (steps));
    CHECK (doc.isDirty() && doc.undoName() == "Tempo 29");
    // twenty steps back
    for (int i = 0; i < 20; ++i) doc.undo();
    CHECK_NEAR (doc.get().bpm, 109, 0);
    // and the song that was saved before the crash is still as it was
    CHECK (loadProject (song).project.bpm == 109);
    next.closeCleanly();
    CHECK (! dir.getChildFile ("Recovery").getChildFile ("History").exists());
    dir.deleteRecursively();
}

TEST ("recovery: a crash is noticed and the newest autosave found")
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-recovery-test");
    dir.deleteRecursively();
    {
        Recovery a (dir);
        CHECK (! a.lastRunCrashed());
        auto p = emptyProject();
        for (int i = 0; i < 5; ++i)
        {
            p.bpm = 100 + i;
            a.save (p, juce::File ("C:\\song.loopblade"));
            juce::Thread::sleep (15);
        }
    }
    {
        Recovery b (dir);
        CHECK (b.lastRunCrashed());
        const auto f = b.recoveryFile();
        CHECK (f.existsAsFile());
        CHECK_NEAR (loadProject (f).project.bpm, 104, 0);
        CHECK (b.originalOf (f) == juce::File ("C:\\song.loopblade"));
        f.replaceWithText ("LOOPBLADE 1 9 9\nbroken");
        const auto g = b.recoveryFile();
        CHECK (g != f);
        CHECK_NEAR (loadProject (g).project.bpm, 103, 0);
        b.closeCleanly();
    }
    Recovery c (dir);
    CHECK (! c.lastRunCrashed());
    CHECK (! c.recoveryFile().existsAsFile());
    c.closeCleanly();
    dir.deleteRecursively();
}

TEST ("session capture: carving keeps what is outside")
{
    auto p = emptyProject();
    auto& l = p.lanes[0];
    Clip c = p.makePatternClip (p.patterns[0]->id, 0);
    c.length = 10000;
    l.clips = { c };
    carve (l, 3000, 5000, [&] { return p.newId(); });
    CHECK_EQ ((int) l.clips.size(), 2);
    CHECK_EQ (l.clips[0].length, (Tick) 3000);
    CHECK_EQ (l.clips[1].start, (Tick) 5000);
    CHECK_EQ (l.clips[1].offset, (Tick) 5000);
    CHECK_EQ (l.clips[1].length, (Tick) 5000);
    CHECK (l.clips[0].id != l.clips[1].id);
}
