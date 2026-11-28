#include "Core/NoteTools.h"
#include <algorithm>
#include <map>
#include <set>

namespace lb::notes
{
namespace
{
int pc (int k)
{
    return ((k % 12) + 12) % 12;
}
const char* const kNames[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
bool any (const std::vector<Note>& notes, const Chosen& chosen)
{
    return chosen != nullptr && std::any_of (notes.begin(), notes.end(), chosen);
}
// the chosen notes, or all of them when none are chosen
bool picked (const Note& n, const std::vector<Note>& notes, const Chosen& chosen, bool someChosen)
{
    (void) notes;
    return ! someChosen || chosen (n);
}
}

// ---------------------------------------------------------------- scales
std::vector<int> scaleOf (int key, bool minor)
{
    if (key < 0) return {};
    static const int major[] = { 0, 2, 4, 5, 7, 9, 11 }, natural[] = { 0, 2, 3, 5, 7, 8, 10 };
    std::vector<int> out;
    for (int s : minor ? natural : major) out.push_back (pc (key + s));
    std::sort (out.begin(), out.end());
    return out;
}

bool inScale (int note, int key, bool minor)
{
    if (key < 0) return true;
    const auto s = scaleOf (key, minor);
    return std::find (s.begin(), s.end(), pc (note)) != s.end();
}

int snapToScale (int note, int key, bool minor)
{
    if (key < 0) return note;
    for (int d = 0; d <= 6; ++d)
    {
        if (note + d <= 127 && inScale (note + d, key, minor)) return note + d;
        if (note - d >= 0 && inScale (note - d, key, minor)) return note - d;
    }
    return note;
}

// ---------------------------------------------------------------- chords
const std::vector<ChordKind>& chordKinds()
{
    // most likely first: a set of notes that fits several is called by the first
    static const std::vector<ChordKind> k {
        { "Major", "", { 0, 4, 7 } },
        { "Minor", "m", { 0, 3, 7 } },
        { "Dominant 7", "7", { 0, 4, 7, 10 } },
        { "Minor 7", "m7", { 0, 3, 7, 10 } },
        { "Major 7", "maj7", { 0, 4, 7, 11 } },
        { "Sus 4", "sus4", { 0, 5, 7 } },
        { "Sus 2", "sus2", { 0, 2, 7 } },
        { "Diminished", "dim", { 0, 3, 6 } },
        { "Augmented", "aug", { 0, 4, 8 } },
        { "Half-diminished", "m7b5", { 0, 3, 6, 10 } },
        { "Diminished 7", "dim7", { 0, 3, 6, 9 } },
        { "Major 6", "6", { 0, 4, 7, 9 } },
        { "Minor 6", "m6", { 0, 3, 7, 9 } },
        { "Add 9", "add9", { 0, 2, 4, 7 } },
        { "Minor add 9", "madd9", { 0, 2, 3, 7 } },
        { "Dominant 9", "9", { 0, 2, 4, 7, 10 } },
        { "Major 9", "maj9", { 0, 2, 4, 7, 11 } },
        { "Minor 9", "m9", { 0, 2, 3, 7, 10 } },
        { "Power", "5", { 0, 7 } },
    };
    return k;
}

juce::String chordName (std::vector<int> keys)
{
    if (keys.size() < 2) return {};
    std::sort (keys.begin(), keys.end());
    std::set<int> classes;
    for (int k : keys) classes.insert (pc (k));
    if (classes.size() < 2) return {};
    const int bass = pc (keys.front());
    // each kind on each root that is sounding; a fifth may be left out of a chord of three notes or more
    for (bool exact : { true, false })
        for (auto& kind : chordKinds())
            for (int root : classes)
            {
                std::set<int> want;
                for (int s : kind.steps) want.insert (pc (root + s));
                std::set<int> have = classes;
                if (! exact)
                {
                    if (kind.steps.size() < 4) continue;      // only fuller chords may drop their fifth
                    want.erase (pc (root + 7));
                    have.erase (pc (root + 7));
                }
                if (want != have) continue;
                juce::String name = juce::String (kNames[root]) + kind.suffix;
                if (bass != root) name << "/" << kNames[bass];
                return name;
            }
    return {};
}

std::vector<ChordAt> chordsOf (const std::vector<Note>& notes)
{
    // every place where what sounds can change
    std::set<Tick> edges;
    for (auto& n : notes)
    {
        edges.insert (n.start);
        edges.insert (n.start + n.length);
    }
    std::vector<ChordAt> out;
    for (auto it = edges.begin(); it != edges.end(); ++it)
    {
        const auto next = std::next (it);
        if (next == edges.end()) break;
        std::vector<int> sounding;
        for (auto& n : notes)
            if (n.start <= *it && n.start + n.length >= *next) sounding.push_back (n.key);
        const auto name = chordName (sounding);
        if (name.isEmpty()) continue;
        if (! out.empty() && out.back().name == name && out.back().end == *it)
            out.back().end = *next;      // the same chord, held
        else
            out.push_back ({ *it, *next, name });
    }
    return out;
}

std::vector<Note> stamp (Tick start, Tick length, int root, int kind, float velocity)
{
    std::vector<Note> out;
    const auto& kinds = chordKinds();
    for (int s : kinds[(size_t) juce::jlimit (0, (int) kinds.size() - 1, kind)].steps)
        if (root + s >= 0 && root + s <= 127)
        {
            Note n;
            n.start = start;
            n.length = std::max<Tick> (1, length);
            n.key = root + s;
            n.velocity = velocity;
            out.push_back (n);
        }
    return out;
}

std::vector<Note> stampInKey (Tick start, Tick length, int root, int count, int key, bool minor, float velocity)
{
    count = juce::jlimit (2, 5, count);
    if (key < 0) return stamp (start, length, root, count == 2 ? 18 : count == 3 ? 0 : count == 4 ? 4 : 16, velocity);
    root = snapToScale (root, key, minor);
    std::vector<Note> out;
    int k = root;
    for (int i = 0; i < count; ++i)
    {
        if (k >= 0 && k <= 127)
        {
            Note n;
            n.start = start;
            n.length = std::max<Tick> (1, length);
            n.key = k;
            n.velocity = velocity;
            out.push_back (n);
        }
        // up two notes of the scale: a third
        for (int step = 0; step < 2; ++step)
            do
                ++k;
            while (! inScale (k, key, minor));
    }
    return out;
}

std::vector<Note> arpeggiate (const std::vector<int>& keysIn, Tick start, Tick length, Tick step, ArpOrder order, float velocity)
{
    std::vector<Note> out;
    auto keys = keysIn;
    std::sort (keys.begin(), keys.end());
    keys.erase (std::unique (keys.begin(), keys.end()), keys.end());
    if (keys.empty() || step < 1 || length < 1) return out;
    std::vector<int> run = keys;
    if (order == ArpOrder::down) std::reverse (run.begin(), run.end());
    if (order == ArpOrder::upDown)
        for (int i = (int) keys.size() - 2; i >= 1; --i) run.push_back (keys[(size_t) i]);
    int i = 0;
    for (Tick t = start; t < start + length; t += step, ++i)
    {
        Note n;
        n.start = t;
        n.length = std::min (step, start + length - t);
        n.key = run[(size_t) i % run.size()];
        n.velocity = velocity;
        out.push_back (n);
    }
    return out;
}

// ---------------------------------------------------------------- tools
int quantize (std::vector<Note>& notes, Tick grid, float strength, const Chosen& chosen)
{
    if (grid < 1) return 0;
    const bool some = any (notes, chosen);
    int changed = 0;
    for (auto& n : notes)
    {
        if (! picked (n, notes, chosen, some)) continue;
        const Tick target = (Tick) std::llround ((double) n.start / (double) grid) * grid;
        const Tick to = n.start + (Tick) std::llround ((double) (target - n.start) * juce::jlimit (0.0f, 1.0f, strength));
        if (to != n.start)
        {
            n.start = std::max<Tick> (0, to);
            ++changed;
        }
    }
    sortNotes (notes);
    return changed;
}

int humanize (std::vector<Note>& notes, Tick timing, float velocity, juce::uint32 seed, const Chosen& chosen)
{
    const bool some = any (notes, chosen);
    juce::Random r ((juce::int64) seed);
    int changed = 0;
    for (auto& n : notes)
    {
        if (! picked (n, notes, chosen, some)) continue;
        const Tick dt = timing > 0 ? (Tick) r.nextInt ((int) timing * 2 + 1) - timing : 0;
        const float dv = (r.nextFloat() * 2 - 1) * velocity;
        n.start = std::max<Tick> (0, n.start + dt);
        n.velocity = juce::jlimit (0.01f, 1.0f, n.velocity + dv);
        ++changed;
    }
    sortNotes (notes);
    return changed;
}

int strum (std::vector<Note>& notes, Tick step, bool downward, const Chosen& chosen)
{
    const bool some = any (notes, chosen);
    // the chosen notes that start at the same moment
    std::map<Tick, std::vector<Note*>> together;
    for (auto& n : notes)
        if (picked (n, notes, chosen, some)) together[n.start].push_back (&n);
    int changed = 0;
    for (auto& [at, group] : together)
    {
        if (group.size() < 2) continue;
        std::sort (group.begin(), group.end(), [downward] (Note* a, Note* b) { return downward ? a->key > b->key : a->key < b->key; });
        for (size_t i = 1; i < group.size(); ++i)
        {
            const Tick by = step * (Tick) i;
            group[i]->start += by;
            group[i]->length = std::max<Tick> (1, group[i]->length - by);      // they still end together
            ++changed;
        }
    }
    sortNotes (notes);
    return changed;
}

int legato (std::vector<Note>& notes, const Chosen& chosen)
{
    const bool some = any (notes, chosen);
    sortNotes (notes);
    int changed = 0;
    for (size_t i = 0; i < notes.size(); ++i)
    {
        if (! picked (notes[i], notes, chosen, some)) continue;
        // the next chosen note that starts later
        Tick next = -1;
        for (size_t j = i + 1; j < notes.size(); ++j)
            if (notes[j].start > notes[i].start && picked (notes[j], notes, chosen, some))
            {
                next = notes[j].start;
                break;
            }
        if (next < 0) continue;
        if (notes[i].length != next - notes[i].start)
        {
            notes[i].length = next - notes[i].start;
            ++changed;
        }
    }
    return changed;
}

bool split (std::vector<Note>& notes, size_t index, Tick at)
{
    if (index >= notes.size()) return false;
    auto first = notes[index];
    if (at <= first.start || at >= first.start + first.length) return false;
    auto second = first;
    first.length = at - first.start;
    second.start = at;
    second.length -= first.length;
    notes[index] = first;
    notes.push_back (second);
    sortNotes (notes);
    return true;
}

int toScale (std::vector<Note>& notes, int key, bool minor, const Chosen& chosen)
{
    if (key < 0) return 0;
    const bool some = any (notes, chosen);
    int changed = 0;
    for (auto& n : notes)
        if (picked (n, notes, chosen, some))
            if (const int k = snapToScale (n.key, key, minor); k != n.key)
            {
                n.key = k;
                ++changed;
            }
    sortNotes (notes);
    return changed;
}

// ---------------------------------------------------------------- step pan
float stepPan (const std::vector<Note>& notes, int step)
{
    const Tick at = step * kStep;
    for (auto& n : notes)
        if (n.start >= at && n.start < at + kStep) return n.pan;
    return 0;
}

bool setStepPan (std::vector<Note>& notes, int step, float pan)
{
    const Tick at = step * kStep;
    pan = juce::jlimit (-1.0f, 1.0f, pan);
    bool any_ = false;
    for (auto& n : notes)
        if (n.start >= at && n.start < at + kStep)
        {
            n.pan = pan;
            any_ = true;
        }
    return any_;
}

int panSteps (std::vector<Note>& notes, int steps, PanShape shape, float width, juce::uint32 seed)
{
    juce::Random r ((juce::int64) seed);
    width = juce::jlimit (0.0f, 1.0f, width);
    int changed = 0;
    int lit = 0;      // alternate goes by the steps that sound, not every step
    for (int s = 0; s < steps; ++s)
    {
        float pan = 0;
        switch (shape)
        {
            case PanShape::centre: pan = 0; break;
            case PanShape::alternate: pan = (lit % 2 == 0 ? -1.0f : 1.0f) * width; break;
            case PanShape::spread: pan = steps > 1 ? ((float) s / (float) (steps - 1) * 2 - 1) * width : 0; break;
            case PanShape::random: pan = (r.nextFloat() * 2 - 1) * width; break;
        }
        if (setStepPan (notes, s, pan))
        {
            ++lit;
            ++changed;
        }
    }
    return changed;
}
}
