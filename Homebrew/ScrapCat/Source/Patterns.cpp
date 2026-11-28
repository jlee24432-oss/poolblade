#include "Patterns.h"
using namespace juce;

namespace
{
constexpr size_t kMaxUndo = 40;

template <typename T, size_t N>
String join (const std::atomic<T> (&a)[N])
{
    StringArray s;
    for (auto& x : a) s.add (String (x.load()));
    return s.joinIntoString (",");
}

template <typename Fn>
bool split (const ValueTree& v, const char* id, int count, Fn&& each)
{
    const auto a = StringArray::fromTokens (v[id].toString(), ",", "");
    if (a.size() < count) return false;
    for (int i = 0; i < count; ++i) each (i, a[i]);
    return true;
}
}

PatternBank::PatternBank()
{
    for (auto& a : pads) a = 0;
    for (auto& a : steps) a = -1;
    for (auto& a : lens) a = 4;
    for (auto& a : sampleSteps) a = 0;
    for (auto& a : length) a = 1;
    for (auto& a : chainPattern) a = 0;
    for (auto& a : chainRepeat) a = 1;
    for (int i = 0; i < kPads; ++i)
    {
        sampleGain[i] = 0.75f;
        sampleSemitones[i] = 0;
        sampleLoop[i] = true;
        samples[(size_t) i].beats = 0;
    }
    for (int p = 0; p < kPatterns; ++p) setRack (p, {});
}

bool PatternBank::hasChords (int p) const
{
    for (int i = 0; i < kSteps; ++i)
        if (steps[p * kSteps + i] >= 0) return true;
    return false;
}

bool PatternBank::used (int p) const
{
    for (int i = 0; i < kSteps; ++i)
        if (steps[p * kSteps + i] >= 0 || sampleSteps[p * kSteps + i] != 0) return true;
    return false;
}

int PatternBank::chainBars() const
{
    int bars = 0;
    for (int i = 0; i < chainLength; ++i) bars += length[chainPattern[i]] * chainRepeat[i];
    return bars;
}

PatternBank::Place PatternBank::locate (int64_t step, bool chain, int pattern, int64_t start) const
{
    const auto wrap = [] (int64_t a, int64_t n) { return (int) (((a % n) + n) % n); };
    if (chain)
    {
        // copy first, so an edit half-way through cannot disagree with itself
        const int n = jlimit (0, kChain, chainLength.load());
        int which[kChain], steps16[kChain], span[kChain], total = 0;
        for (int i = 0; i < n; ++i)
        {
            which[i] = jlimit (0, kPatterns - 1, chainPattern[i].load());
            steps16[i] = 16 * jlimit (1, kPages, length[which[i]].load());
            span[i] = steps16[i] * jlimit (1, 8, chainRepeat[i].load());
            total += span[i];
        }
        if (total > 0)
        {
            int x = wrap (step, total);
            for (int i = 0; i < n; ++i)
            {
                if (x < span[i]) return { which[i], x % steps16[i], i };
                x -= span[i];
            }
        }
    }
    return { pattern, wrap (step - start, 16 * jlimit (1, kPages, length[pattern].load())), -1 };
}

fx::RackState PatternBank::rackState (int pattern) const
{
    fx::RackState r;
    for (int f = 0; f < fx::kRackFields; ++f) r.set (f, rack[pattern][f].load (std::memory_order_relaxed));
    return r;
}

void PatternBank::setRack (int pattern, const fx::RackState& r)
{
    for (int f = 0; f < fx::kRackFields; ++f) rack[pattern][f] = r.get (f);
}

// ------------------------------------------------------------------ editing
void PatternBank::clearPage (int pattern, int page, bool samplesOnly)
{
    pushUndo();
    for (int i = 0; i < 16; ++i)
    {
        const int cell = pattern * kSteps + page * 16 + i;
        if (samplesOnly)
            sampleSteps[cell] = 0;
        else
            steps[cell] = -1;
    }
}

void PatternBank::clearPattern (int p)
{
    pushUndo();
    for (int i = 0; i < kSteps; ++i)
    {
        steps[p * kSteps + i] = -1;
        lens[p * kSteps + i] = 4;
        sampleSteps[p * kSteps + i] = 0;
    }
    length[p] = 1;
    setRack (p, {});
}

void PatternBank::copyPattern (int p)
{
    clipboard = {};
    clipboard.length = length[p];
    clipboard.rack = rackState (p);
    for (int i = p * kSteps; i < (p + 1) * kSteps; ++i)
    {
        clipboard.steps.push_back (steps[i]);
        clipboard.lens.push_back (lens[i]);
        clipboard.sampleSteps.push_back (sampleSteps[i]);
    }
}

void PatternBank::pastePattern (int p)
{
    if (! canPaste()) return;
    pushUndo();
    for (int i = 0; i < kSteps; ++i)
    {
        steps[p * kSteps + i] = clipboard.steps[(size_t) i];
        lens[p * kSteps + i] = clipboard.lens[(size_t) i];
        sampleSteps[p * kSteps + i] = clipboard.sampleSteps[(size_t) i];
    }
    length[p] = clipboard.length;
    setRack (p, clipboard.rack);
}

void PatternBank::chainAdd (int pattern)
{
    const int n = chainLength;
    if (n > 0 && chainPattern[n - 1] == pattern && chainRepeat[n - 1] < 8)      // the same pattern again = one more repeat
    {
        pushUndo();
        ++chainRepeat[n - 1];
        return;
    }
    if (n >= kChain) return;
    pushUndo();
    chainPattern[n] = pattern;
    chainRepeat[n] = 1;
    chainLength = n + 1;
}

void PatternBank::chainRemove (int block)
{
    const int n = chainLength;
    if (block < 0 || block >= n) return;
    pushUndo();
    for (int k = block; k + 1 < n; ++k)
    {
        chainPattern[k] = chainPattern[k + 1].load();
        chainRepeat[k] = chainRepeat[k + 1].load();
    }
    chainLength = n - 1;
}

void PatternBank::chainMove (int block, int by)
{
    const int other = block + by, n = chainLength;
    if (block < 0 || block >= n || other < 0 || other >= n) return;
    pushUndo();
    const int p = chainPattern[block], r = chainRepeat[block];
    chainPattern[block] = chainPattern[other].load();
    chainRepeat[block] = chainRepeat[other].load();
    chainPattern[other] = p;
    chainRepeat[other] = r;
}

void PatternBank::chainSetRepeat (int block, int times)
{
    if (block < 0 || block >= chainLength) return;
    pushUndo();
    chainRepeat[block] = ((times - 1) % 8 + 8) % 8 + 1;
}

void PatternBank::chainClear()
{
    pushUndo();
    chainLength = 0;
}

// ------------------------------------------------------------------ undo
PatternBank::Snapshot PatternBank::snapshot() const
{
    Snapshot s;
    for (auto& x : pads) s.pads.push_back (x);
    for (auto& x : steps) s.steps.push_back (x);
    for (auto& x : lens) s.lens.push_back (x);
    for (auto& x : sampleSteps) s.sampleSteps.push_back (x);
    for (auto& x : length) s.length.push_back (x);
    s.chain.push_back (chainLength);
    for (int i = 0; i < kChain; ++i)
    {
        s.chain.push_back (chainPattern[i]);
        s.chain.push_back (chainRepeat[i]);
    }
    for (auto& r : rack)
        for (auto& f : r) s.racks.push_back (f);
    for (int i = 0; i < kPads; ++i)
    {
        s.gains.push_back (sampleGain[i]);
        s.semitones.push_back (sampleSemitones[i]);
        s.loops.push_back (sampleLoop[i] ? 1 : 0);
    }
    s.samples = samples;
    return s;
}

void PatternBank::restore (const Snapshot& s)
{
    for (int i = 0; i < kPads; ++i)
    {
        const auto k = (size_t) i;
        pads[i] = s.pads[k];
        sampleGain[i] = s.gains[k];
        sampleSemitones[i] = s.semitones[k];
        sampleLoop[i] = s.loops[k] != 0;
    }
    for (int i = 0; i < kAllSteps; ++i)
    {
        steps[i] = s.steps[(size_t) i];
        lens[i] = s.lens[(size_t) i];
        sampleSteps[i] = s.sampleSteps[(size_t) i];
    }
    for (int i = 0; i < kPatterns; ++i) length[i] = s.length[(size_t) i];
    for (int i = 0; i < kChain; ++i)
    {
        chainPattern[i] = s.chain[(size_t) (1 + 2 * i)];
        chainRepeat[i] = s.chain[(size_t) (2 + 2 * i)];
    }
    chainLength = s.chain[0];
    size_t k = 0;
    for (auto& r : rack)
        for (auto& f : r) f = s.racks[k++];
    samples = s.samples;
}

void PatternBank::pushUndo()
{
    redoStack.clear();
    undoStack.push_back (snapshot());
    if (undoStack.size() > kMaxUndo) undoStack.erase (undoStack.begin());
}

bool PatternBank::undo()
{
    if (undoStack.empty()) return false;
    redoStack.push_back (snapshot());
    restore (undoStack.back());
    undoStack.pop_back();
    return true;
}

bool PatternBank::redo()
{
    if (redoStack.empty()) return false;
    undoStack.push_back (snapshot());
    restore (redoStack.back());
    redoStack.pop_back();
    return true;
}

// ------------------------------------------------------------------ saving
void PatternBank::save (ValueTree& v) const
{
    v.setProperty ("pads", join (pads), nullptr);
    v.setProperty ("patSteps", join (steps), nullptr);
    v.setProperty ("patLens", join (lens), nullptr);
    v.setProperty ("patPages", join (length), nullptr);
    v.setProperty ("patSamples", join (sampleSteps), nullptr);
    v.setProperty ("chainN", chainLength.load(), nullptr);
    v.setProperty ("chainP", join (chainPattern), nullptr);
    v.setProperty ("chainR", join (chainRepeat), nullptr);
    StringArray racks, padText;
    for (auto& r : rack)
        for (auto& f : r) racks.add (String (f.load(), 4));
    v.setProperty ("racks", racks.joinIntoString (","), nullptr);
    for (int i = 0; i < kPads; ++i)
    {
        const auto& s = samples[(size_t) i];
        padText.add (StringArray { String (s.part), String (s.beat), String (s.beats), String (s.loop ? 1 : 0), String (sampleGain[i].load(), 4),
                                   String (sampleSemitones[i].load()), String (sampleLoop[i] ? 1 : 0), String (s.label).removeCharacters ("|;") }
                         .joinIntoString ("|"));
    }
    v.setProperty ("samplePads", padText.joinIntoString (";"), nullptr);
}

void PatternBank::load (const ValueTree& v, int legacyPages)
{
    for (auto& a : steps) a = -1;
    for (auto& a : lens) a = 4;
    for (auto& a : sampleSteps) a = 0;
    for (auto& a : length) a = 1;
    chainLength = 0;
    undoStack.clear();
    redoStack.clear();
    for (int p = 0; p < kPatterns; ++p) setRack (p, {});

    split (v, "pads", kPads, [this] (int i, const String& t) { pads[i] = (uint32_t) t.getIntValue(); });
    if (! v.hasProperty ("patSteps"))      // saved before patterns existed: the one sequence becomes pattern 1
    {
        split (v, "steps", kSteps, [this] (int i, const String& t) { steps[i] = jlimit (-1, kPads - 1, t.getIntValue()); });
        split (v, "lens", kSteps, [this] (int i, const String& t) { lens[i] = jlimit (1, 16, t.getIntValue()); });
        length[0] = jlimit (1, kPages, legacyPages);
    }
    split (v, "patSteps", kAllSteps, [this] (int i, const String& t) { steps[i] = jlimit (-1, kPads - 1, t.getIntValue()); });
    split (v, "patLens", kAllSteps, [this] (int i, const String& t) { lens[i] = jlimit (1, 16, t.getIntValue()); });
    split (v, "patPages", kPatterns, [this] (int i, const String& t) { length[i] = jlimit (1, kPages, t.getIntValue()); });
    split (v, "patSamples", kAllSteps, [this] (int i, const String& t) { sampleSteps[i] = t.getIntValue() & 0xffff; });
    split (v, "chainP", kChain, [this] (int i, const String& t) { chainPattern[i] = jlimit (0, kPatterns - 1, t.getIntValue()); });
    split (v, "chainR", kChain, [this] (int i, const String& t) { chainRepeat[i] = jlimit (1, 8, t.getIntValue()); });
    chainLength = jlimit (0, kChain, (int) v.getProperty ("chainN", 0));
    split (v, "racks", kPatterns * fx::kRackFields,
           [this] (int i, const String& t)
           {
               // go through RackState so out-of-range numbers are caught
               fx::RackState r;
               const int field = i % fx::kRackFields;
               r.set (field, t.getFloatValue());
               rack[i / fx::kRackFields][field] = r.get (field);
           });
    const auto padText = StringArray::fromTokens (v["samplePads"].toString(), ";", "");
    for (int i = 0; i < kPads; ++i)
    {
        auto& s = samples[(size_t) i];
        s = {};
        s.beats = 0;
        sampleGain[i] = 0.75f;
        sampleSemitones[i] = 0;
        sampleLoop[i] = true;
        const auto f = StringArray::fromTokens (i < padText.size() ? padText[i] : String(), "|", "");
        if (f.size() < 8) continue;
        s.part = jlimit (0, song::kParts - 1, f[0].getIntValue());
        s.beat = jlimit (0, 100000, f[1].getIntValue());
        s.beats = jlimit (0, 64, f[2].getIntValue());
        s.loop = f[3].getIntValue() != 0;
        sampleGain[i] = jlimit (0.0f, 1.0f, f[4].getFloatValue());
        sampleSemitones[i] = jlimit (-24, 24, f[5].getIntValue());
        sampleLoop[i] = f[6].getIntValue() != 0;
        s.label = f[7].toStdString();
    }
}
