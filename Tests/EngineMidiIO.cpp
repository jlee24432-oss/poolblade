// MIDI files in and out, and patterns played as one.
#include "Check.h"
#include "Core/MidiIO.h"

using namespace lb;

TEST ("midi: a pattern goes out and comes back the same, drums on ten")
{
    auto p = Project::houseTemplate();
    std::vector<Id> ids;
    for (auto& x : p.patterns) ids.push_back (x->id);
    for (const Id pid : ids)
    {
        const auto pat = p.pattern (pid);
        const auto f = juce::File::createTempFile ("mid");
        CHECK (writePatternMidi (p, *pat, f));
        const auto r = readMidi (f, p.beatsPerBar);
        CHECK (r.problem.isEmpty());
        CHECK_NEAR (r.bpm, p.bpm, 0.01);
        CHECK_EQ ((long long) r.length, (long long) pat->length);
        size_t want = 0;
        for (auto& [c, n] : pat->notes) want += n.size();
        size_t got = 0;
        for (auto& t : r.tracks)
        {
            got += t.notes.size();
            const Channel* c = nullptr;
            for (auto& x : p.channels)
                if (x.name == t.name) c = &x;
            CHECK (c != nullptr);
            if (c == nullptr) continue;
            CHECK_EQ ((int) t.drums, (int) (c->inst.kind == DeviceKind::drums));
            const auto& orig = pat->notes.at (c->id);
            CHECK_EQ (t.notes.size(), orig.size());
            for (size_t i = 0; i < std::min (orig.size(), t.notes.size()); ++i)
            {
                CHECK (t.notes[i].start == orig[i].start && t.notes[i].key == orig[i].key);
                CHECK (std::abs (t.notes[i].length - orig[i].length) <= 1);
                CHECK (std::abs (t.notes[i].velocity - orig[i].velocity) < 0.01f);
            }
        }
        CHECK_EQ (got, want);
        // and back into a song: on the instruments of the same names
        const auto before = p.channels.size();
        const Id id = importMidi (p, r, pat->name + " again", 0);
        CHECK (id != 0 && p.channels.size() == before);
        f.deleteFile();
    }
}

TEST ("midi: files from elsewhere: several channels in one track, no names, and onto one instrument")
{
    juce::MidiFile file;
    file.setTicksPerQuarterNote (96);
    juce::MidiMessageSequence s;
    for (int i = 0; i < 8; ++i)
    {
        s.addEvent (juce::MidiMessage::noteOn (i % 2 == 0 ? 1 : 10, 36 + i, 0.8f), i * 48.0);
        s.addEvent (juce::MidiMessage::noteOff (i % 2 == 0 ? 1 : 10, 36 + i), i * 48.0 + 24);
    }
    s.updateMatchedPairs();
    file.addTrack (s);
    const auto f = juce::File::createTempFile ("mid");
    {
        juce::FileOutputStream o (f);
        file.writeTo (o);
    }
    auto p = Project::blank();
    const auto r = readMidi (f, 4);
    CHECK_EQ ((int) r.tracks.size(), 2);
    CHECK_EQ ((long long) r.length, (long long) kPpq * 4);
    const auto before = p.channels.size();
    CHECK (importMidi (p, r, "Elsewhere", 0) != 0);
    CHECK_EQ (p.channels.size(), before + 2);
    const Id one = p.channels.front().id;
    const Id id = importMidi (p, r, "On one", one);
    CHECK_EQ ((int) p.pattern (id)->notes.at (one).size(), 8);
    CHECK_EQ (p.pattern (id)->notes.at (one)[1].start, kPpq / 2);
    CHECK (validate (p).isEmpty());
    // what is not one
    f.replaceWithText ("MThd but not really");
    CHECK (readMidi (f, 4).problem.isNotEmpty());
    juce::Random rnd (4);
    for (int k = 0; k < (juce::SystemStats::getEnvironmentVariable ("LB_FUZZ", "1") == "1" ? 200 : 0); ++k)
    {
        juce::MemoryOutputStream o;
        file.writeTo (o);
        juce::MemoryBlock b (o.getData(), o.getDataSize());
        for (int j = 0; j < 1 + k % 20; ++j) b[rnd.nextInt ((int) b.getSize())] = (char) rnd.nextInt (256);
        f.replaceWithData (b.getData(), b.getSize());
        const auto x = readMidi (f, 4);
        auto q = Project::blank();
        if (x.problem.isEmpty()) importMidi (q, x, "x", 0);
        CHECK (validate (q).isEmpty());
    }
    f.deleteFile();
    CHECK (isMidiFile ("a.mid") && isMidiFile ("B.MIDI") && ! isMidiFile ("a.wav"));
}

TEST ("midi: patterns that play together become one, each note where it was heard")
{
    auto p = Project::houseTemplate();
    const auto& pats = p.patterns;
    CHECK (pats.size() >= 3);
    const auto beat = pats[0], bass = pats[1];
    // the beat is one bar and repeats; the bass is two
    const Tick bar = p.barLength();
    const Id id = combinePatterns (p, { { beat->id, 0, 0, bar * 2 }, { bass->id, 0, 0, bar * 2 } }, "Both");
    const auto both = p.pattern (id);
    CHECK (both != nullptr && both->length == bar * 2);
    size_t beatNotes = 0;
    for (auto& [c, n] : beat->notes) beatNotes += n.size();
    size_t bassNotes = 0;
    for (auto& [c, n] : bass->notes)
        for (auto& x : n) bassNotes += x.start < bar * 2;
    size_t got = 0;
    for (auto& [c, n] : both->notes) got += n.size();
    CHECK_EQ (got, beatNotes * (size_t) (bar * 2 / beat->length) + bassNotes);
    // from the middle of a clip: what was heard there
    const Id half = combinePatterns (p, { { bass->id, bar, bar * 4, bar } }, "Second bar");
    for (auto& [c, n] : p.pattern (half)->notes)
        for (auto& x : n) CHECK (x.start >= 0 && x.start < bar);
    CHECK (combinePatterns (p, {}, "none") == 0);
    CHECK (validate (p).isEmpty());
}
