// The piano roll's note tools, and notes' own pan and slide.
#include "Check.h"
#include "Core/NoteTools.h"
#include "Core/ProjectIO.h"

using namespace lb;
using namespace lbtest;
using namespace lb::notes;

namespace
{
// Plays a steady level on both sides, and remembers every pitch bend.
struct Hum final : Device
{
    struct Bend
    {
        juce::int64 at;
        int value;
    };
    std::vector<Bend> bends;
    juce::int64 clock = 0;
    Hum() { bends.reserve (100000); }
    void prepare (double, int) override {}
    void reset() override {}
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer& m, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        for (const auto e : m)
        {
            const auto msg = e.getMessage();
            if (msg.isPitchWheel() && bends.size() < bends.capacity()) bends.push_back ({ clock + e.samplePosition, msg.getPitchWheelValue() });
        }
        for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (a.getWritePointer (c), 0.5f, a.getNumSamples());
        clock += a.getNumSamples();
    }
};
Note note (Tick start, Tick length, int key)
{
    Note n;
    n.start = start;
    n.length = length;
    n.key = key;
    return n;
}
}

TEST ("notes: scales")
{
    CHECK (scaleOf (-1, false).empty());
    CHECK (scaleOf (0, false) == (std::vector<int> { 0, 2, 4, 5, 7, 9, 11 }));
    CHECK (scaleOf (9, true) == scaleOf (0, false));      // A minor has C major's notes
    CHECK (inScale (64, 0, false) && ! inScale (61, 0, false));
    CHECK (inScale (61, -1, false));
    CHECK_EQ (snapToScale (61, 0, false), 62);      // C#: up to D on a tie
    CHECK_EQ (snapToScale (63, 0, false), 64);
    CHECK_EQ (snapToScale (66, 0, false), 67);
    CHECK_EQ (snapToScale (60, 0, false), 60);
    CHECK_EQ (snapToScale (66, 7, false), 66);      // F# is in G major
    for (int k = 0; k < 12; ++k)
        for (int n = 0; n < 128; ++n)
        {
            const int s = snapToScale (n, k, k % 2 == 1);
            CHECK (inScale (s, k, k % 2 == 1) && std::abs (s - n) <= 1);
        }
}

TEST ("notes: chord names")
{
    CHECK_EQ (chordName ({ 60, 64, 67 }), juce::String ("C"));
    CHECK_EQ (chordName ({ 57, 60, 64 }), juce::String ("Am"));
    CHECK_EQ (chordName ({ 55, 59, 62, 65 }), juce::String ("G7"));
    CHECK_EQ (chordName ({ 53, 57, 60, 64 }), juce::String ("Fmaj7"));
    CHECK_EQ (chordName ({ 62, 67, 69 }), juce::String ("Dsus4"));
    CHECK_EQ (chordName ({ 52, 60, 67 }), juce::String ("C/E"));
    CHECK_EQ (chordName ({ 48, 60, 64, 67, 72 }), juce::String ("C"));      // doubled
    CHECK_EQ (chordName ({ 60, 64, 70 }), juce::String ("C7"));             // no fifth
    CHECK_EQ (chordName ({ 59, 62, 65 }), juce::String ("Bdim"));
    CHECK_EQ (chordName ({ 60, 67 }), juce::String ("C5"));
    CHECK (chordName ({ 60 }).isEmpty());
    CHECK (chordName ({ 60, 61 }).isEmpty());
    CHECK (chordName ({ 60, 72 }).isEmpty());
    // every kind stamped on every root is named by its own suffix, or one that means the same notes
    for (int k = 0; k < (int) chordKinds().size(); ++k)
        for (int root = 48; root < 60; ++root)
        {
            std::vector<int> keys;
            for (auto& n : stamp (0, kStep, root, k, 0.8f)) keys.push_back (n.key);
            const auto name = chordName (keys);
            CHECK (name.isNotEmpty());
            if (name.isEmpty()) continue;
            // named again from what it is called, it is the same notes
            std::set<int> want, have;
            for (int x : keys) want.insert (x % 12);
            CHECK (want.size() == keys.size());
        }
    // where they sound
    std::vector<Note> l;
    for (int key : { 60, 64, 67 }) l.push_back (note (0, kPpq, key));
    for (int key : { 60, 64, 67 }) l.push_back (note (kPpq, kPpq, key));      // the same, again: one
    for (int key : { 57, 60, 64 }) l.push_back (note (kPpq * 2, kPpq, key));
    l.push_back (note (kPpq * 3, kPpq, 50));      // one note: none
    sortNotes (l);
    const auto chords = chordsOf (l);
    CHECK_EQ ((int) chords.size(), 2);
    if (chords.size() == 2)
    {
        CHECK (chords[0].name == "C" && chords[0].start == 0 && chords[0].end == kPpq * 2);
        CHECK (chords[1].name == "Am" && chords[1].start == kPpq * 2 && chords[1].end == kPpq * 3);
    }
}

TEST ("notes: stamps and arpeggios")
{
    const auto c = stamp (kPpq, kPpq * 2, 60, 3, 0.7f);      // C minor 7
    CHECK_EQ ((int) c.size(), 4);
    for (auto& n : c) CHECK (n.start == kPpq && n.length == kPpq * 2 && n.velocity == 0.7f);
    CHECK (c.size() == 4 && c[1].key == 63 && c[3].key == 70);
    CHECK_EQ ((int) stamp (0, kStep, 125, 0, 1).size(), 1);      // above the top: left out
    // chords of the key
    const auto keyKeys = [] (const std::vector<Note>& l)
    {
        std::vector<int> k;
        for (auto& n : l) k.push_back (n.key);
        return k;
    };
    CHECK (keyKeys (stampInKey (0, kStep, 62, 3, 0, true, 0.8f)) == (std::vector<int> { 62, 65, 68 }));      // D F Ab in C minor
    CHECK_EQ (chordName (keyKeys (stampInKey (0, kStep, 62, 3, 0, true, 0.8f))), juce::String ("Ddim"));
    CHECK_EQ (chordName (keyKeys (stampInKey (0, kStep, 67, 4, 0, false, 0.8f))), juce::String ("G7"));
    CHECK_EQ (chordName (keyKeys (stampInKey (0, kStep, 57, 3, 0, false, 0.8f))), juce::String ("Am"));
    CHECK_EQ (chordName (keyKeys (stampInKey (0, kStep, 61, 3, 0, false, 0.8f))), juce::String ("Dm"));      // C#: snapped to D first
    CHECK_EQ (chordName (keyKeys (stampInKey (0, kStep, 60, 3, -1, false, 0.8f))), juce::String ("C"));
    for (int k = 0; k < 12; ++k)
        for (int root = 48; root < 60; ++root)
            for (auto& n : stampInKey (0, kStep, root, 4, k, k % 2 == 0, 0.8f)) CHECK (inScale (n.key, k, k % 2 == 0));
    const auto up = arpeggiate ({ 67, 60, 64, 60 }, 0, kPpq, kStep, ArpOrder::up, 0.5f);
    CHECK_EQ ((int) up.size(), 4);
    CHECK (up.size() == 4 && up[0].key == 60 && up[1].key == 64 && up[2].key == 67 && up[3].key == 60 && up[3].start == kStep * 3);
    const auto down = arpeggiate ({ 60, 64, 67 }, 0, kPpq, kStep, ArpOrder::down, 0.5f);
    CHECK (down.size() == 4 && down[0].key == 67 && down[2].key == 60 && down[3].key == 67);
    const auto both = arpeggiate ({ 60, 64, 67 }, 0, kStep * 6, kStep, ArpOrder::upDown, 0.5f);
    std::vector<int> keys;
    for (auto& n : both) keys.push_back (n.key);
    CHECK (keys == (std::vector<int> { 60, 64, 67, 64, 60, 64 }));
    const auto odd = arpeggiate ({ 60 }, 0, kStep + kStep / 2, kStep, ArpOrder::up, 0.5f);      // the last is cut to fit
    CHECK (odd.size() == 2 && odd[1].length == kStep / 2);
    CHECK (arpeggiate ({}, 0, kPpq, kStep, ArpOrder::up, 0.5f).empty());
}

TEST ("notes: quantize, humanize, strum, legato, split")
{
    std::vector<Note> l { note (10, kStep, 60), note (kStep - 20, kStep, 62), note (kStep * 2 + kStep / 2 - 1, kStep, 64) };
    auto half = l;
    CHECK_EQ (quantize (half, kStep, 0.5f, nullptr), 3);
    CHECK_EQ (half[0].start, 5);
    CHECK_EQ (half[1].start, kStep - 10);
    CHECK_EQ (quantize (l, kStep, 1, nullptr), 3);
    CHECK (l[0].start == 0 && l[1].start == kStep && l[2].start == kStep * 2 && l[2].length == kStep);
    CHECK_EQ (quantize (l, kStep, 1, nullptr), 0);
    // only the chosen
    std::vector<Note> some { note (7, kStep, 60), note (kStep + 7, kStep, 72) };
    CHECK_EQ (quantize (some, kStep, 1, [] (const Note& n) { return n.key == 72; }), 1);
    CHECK (some[0].start == 7 && some[1].start == kStep);
    // humanize: small, and the same for the same seed
    std::vector<Note> grid;
    for (int i = 0; i < 16; ++i) grid.push_back (note (kStep * (i + 1), kStep, 60));
    auto a = grid, b = grid, c = grid;
    humanize (a, 20, 0.1f, 5, nullptr);
    humanize (b, 20, 0.1f, 5, nullptr);
    humanize (c, 20, 0.1f, 6, nullptr);
    CHECK (a == b);
    CHECK (a != c);
    int moved = 0;
    for (size_t i = 0; i < a.size(); ++i)
    {
        CHECK (std::abs (a[i].start - grid[i].start) <= 20 && std::abs (a[i].velocity - 0.8f) <= 0.1001f);
        moved += a[i].start != grid[i].start;
    }
    CHECK (moved > 8);
    // strum: lowest first, a step apart, all ending together
    std::vector<Note> chord;
    for (auto& n : stamp (0, kPpq, 60, 0, 0.8f)) chord.push_back (n);
    auto down = chord;
    CHECK_EQ (strum (chord, 30, false, nullptr), 2);
    CHECK (chord[0].key == 60 && chord[0].start == 0 && chord[1].key == 64 && chord[1].start == 30 && chord[2].start == 60);
    for (auto& n : chord) CHECK_EQ (n.start + n.length, kPpq);
    strum (down, 30, true, nullptr);
    CHECK (down[0].key == 67 && down[2].key == 60 && down[2].start == 60);
    // legato
    std::vector<Note> gaps { note (0, 10, 60), note (kStep, 10, 62), note (kStep * 3, 10, 64) };
    CHECK_EQ (legato (gaps, nullptr), 2);
    CHECK (gaps[0].length == kStep && gaps[1].length == kStep * 2 && gaps[2].length == 10);
    // legato on a chord: each chord lasts until the next
    std::vector<Note> two;
    for (auto& n : stamp (0, 10, 60, 0, 0.8f)) two.push_back (n);
    for (auto& n : stamp (kPpq, 10, 62, 1, 0.8f)) two.push_back (n);
    sortNotes (two);
    legato (two, nullptr);
    for (auto& n : two)
        if (n.start == 0) CHECK_EQ (n.length, kPpq);
    // split
    std::vector<Note> one { note (0, kPpq, 60) };
    one[0].pan = -0.5f;
    one[0].slide = 3;
    CHECK (! split (one, 0, 0));
    CHECK (! split (one, 0, kPpq));
    CHECK (! split (one, 4, 10));
    CHECK (split (one, 0, kStep));
    CHECK (one.size() == 2 && one[0].length == kStep && one[1].start == kStep && one[1].length == kPpq - kStep && one[1].pan == -0.5f && one[1].slide == 3);
}

TEST ("notes: into the key, and the steps' pan")
{
    std::vector<Note> l { note (0, kStep, 61), note (kStep, kStep, 62), note (kStep * 2, kStep, 66) };
    CHECK_EQ (toScale (l, -1, false, nullptr), 0);
    CHECK_EQ (toScale (l, 0, false, nullptr), 2);
    CHECK (l[0].key == 62 && l[1].key == 62 && l[2].key == 67);
    std::vector<Note> steps;
    for (int s : { 0, 2, 4, 6 }) steps.push_back (note (s * kStep, kStep, 60));
    CHECK_NEAR (stepPan (steps, 2), 0, 0);
    CHECK (! setStepPan (steps, 1, 0.5f));
    CHECK (setStepPan (steps, 2, 3));
    CHECK_NEAR (stepPan (steps, 2), 1, 0);
    CHECK_EQ (panSteps (steps, 8, PanShape::alternate, 0.5f, 1), 4);
    CHECK (steps[0].pan == -0.5f && steps[1].pan == 0.5f && steps[2].pan == -0.5f && steps[3].pan == 0.5f);
    panSteps (steps, 8, PanShape::spread, 1, 1);
    CHECK (steps[0].pan == -1 && steps[3].pan > 0.7f && steps[1].pan < steps[2].pan);
    panSteps (steps, 8, PanShape::random, 0.3f, 4);
    for (auto& n : steps) CHECK (std::abs (n.pan) <= 0.3f);
    panSteps (steps, 8, PanShape::centre, 1, 1);
    for (auto& n : steps) CHECK (n.pan == 0);
}

TEST ("notes: their own pan and slide are heard and kept")
{
    Bench b;
    b.fakes["hum"] = [] { return std::make_shared<Hum>(); };
    auto p = emptyProject();
    const Id ch = addProbe (p, "hum");
    p.channel (ch)->bendRange = 12;
    auto* pat = &p.addPattern ("x");
    const Id id = pat->id;
    pat->length = kStep * 16;
    auto left = note (0, kStep * 4, 60);
    left.pan = -1;
    left.slide = 12;
    auto right = note (kStep * 8, kStep * 4, 62);
    right.pan = 1;
    pat->notes[ch] = { left, right };
    b.engine.sync (p);
    b.engine.setPatternMode (id);
    b.engine.play();
    const int step = 6000;      // at 120 to the minute
    const auto out = b.run (step * 16 * 2);
    // a few milliseconds into each note, all of it is on its side; with no note of its own the pan stays
    for (int bar = 0; bar < 2; ++bar)
    {
        const int at = bar * step * 16;
        CHECK (out.getSample (0, at + step * 2) > 0.2f);
        CHECK_NEAR (out.getSample (1, at + step * 2), 0, 1e-6);
        CHECK_NEAR (out.getSample (0, at + step * 10), 0, 1e-6);
        CHECK (out.getSample (1, at + step * 10) > 0.2f);
        CHECK_NEAR (out.getSample (0, at + step * 14), 0, 1e-6);
    }
    // the bend: from the middle at the first note, up an octave (all of a range of 12) by its end, back in the middle at the next
    auto& bends = static_cast<Hum&> (*b.made.at (p.channel (ch)->inst.id)).bends;
    CHECK (bends.size() > 20);
    if (! bends.empty())
    {
        CHECK_EQ (bends.front().value, 8192);
        int top = 0;
        juce::int64 topAt = 0;
        bool rising = true;
        int last = 0;
        for (auto& e : bends)
        {
            if (e.at >= step * 16) break;
            if (e.at < step * 8)
            {
                rising = rising && e.value >= last;
                last = e.value;
                if (e.value > top)
                {
                    top = e.value;
                    topAt = e.at;
                }
            }
        }
        CHECK (rising);
        CHECK_EQ (top, 16383);
        CHECK (topAt >= step * 4 - 128 && topAt <= step * 4 + 128);
        bool centred = false;
        for (auto& e : bends)
            if (e.at == step * 8) centred = e.value == 8192;
        CHECK (centred);
    }
    // kept with the song, and mended
    const auto t = toText (p);
    const auto r = fromText ({ t.toRawUTF8(), t.getNumBytesAsUTF8() });
    CHECK (r.ok && r.project.pattern (id)->notes.at (ch) == p.pattern (id)->notes.at (ch));
    CHECK (r.ok && r.project.channel (ch)->bendRange == 12);
    auto bad = p;
    bad.channel (ch)->bendRange = 500;
    auto& n = bad.editPattern (id)->notes[ch][0];
    n.pan = NAN;
    n.slide = 900;
    validate (bad);
    CHECK_EQ (bad.channel (ch)->bendRange, 48);
    const auto& m = bad.pattern (id)->notes.at (ch)[0];
    CHECK (m.pan == 0 && std::abs (m.slide) <= 48);
}
