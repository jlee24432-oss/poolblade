#include "Core/Generate.h"
#include <algorithm>
#include <cmath>

namespace lb::gen
{
namespace
{
struct Dice
{
    juce::Random r;
    explicit Dice (juce::uint32 seed, juce::uint32 salt = 0) : r ((juce::int64) seed * 2654435761LL + salt * 97531LL + 12345) {}
    float f() { return r.nextFloat(); }
    bool chance (float p) { return r.nextFloat() < p; }
    int n (int most) { return r.nextInt (std::max (1, most)); }
    int between (int a, int b) { return a + r.nextInt (std::max (1, b - a + 1)); }
    template <typename T>
    const T& pick (const std::vector<T>& v)
    {
        return v[(size_t) r.nextInt ((int) v.size())];
    }
};
constexpr Tick k16 = kStep;

void add (std::vector<Note>& l, Tick at, Tick length, int key, float velocity, Tick most)
{
    if (at < 0 || at >= most || length <= 0) return;
    Note n;
    n.start = at;
    n.length = std::max<Tick> (30, std::min (length, most - at));
    n.key = juce::jlimit (0, 127, key);
    n.velocity = juce::jlimit (0.05f, 1.0f, velocity);
    l.push_back (n);
}

// No key is struck while it still sounds.
void tidy (std::vector<Note>& l)
{
    sortNotes (l);
    std::array<int, 128> last;
    last.fill (-1);
    std::vector<bool> gone (l.size());
    for (size_t i = 0; i < l.size(); ++i)
    {
        auto& before = last[(size_t) l[i].key];
        if (before >= 0)
        {
            auto& b = l[(size_t) before];
            if (b.start == l[i].start)
                gone[(size_t) before] = true;
            else if (b.start + b.length > l[i].start)
                b.length = l[i].start - b.start;
        }
        before = (int) i;
    }
    std::vector<Note> out;
    for (size_t i = 0; i < l.size(); ++i)
        if (! gone[i]) out.push_back (l[i]);
    l = std::move (out);
}
int wrap (int x)
{
    return (x % 12 + 12) % 12;
}
}

// ================================================================ scales and chords
juce::String scaleName (Scale s)
{
    static const char* const n[] = { "Minor", "Major", "Dorian", "Phrygian", "Harmonic minor", "Mixolydian" };
    return n[juce::jlimit (0, 5, (int) s)];
}

const std::vector<int>& scaleSteps (Scale s)
{
    static const std::vector<int> all[] = { { 0, 2, 3, 5, 7, 8, 10 }, { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 9, 10 },
                                            { 0, 1, 3, 5, 7, 8, 10 }, { 0, 2, 3, 5, 7, 8, 11 }, { 0, 2, 4, 5, 7, 9, 10 } };
    return all[juce::jlimit (0, 5, (int) s)];
}

juce::String keyName (int root)
{
    static const char* const n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return n[wrap (root)];
}

int inScale (int key, int root, Scale s)
{
    const auto& steps = scaleSteps (s);
    for (int d = 0; d < 7; ++d)
        for (int way : { -1, 1 })
            if (std::find (steps.begin(), steps.end(), wrap (key + d * way - root)) != steps.end()) return key + d * way;
    return key;
}

juce::String Chord::name() const
{
    const auto has = [this] (int x) { return std::find (above.begin(), above.end(), x) != above.end(); };
    juce::String t = keyName (root);
    const bool minor = has (3) && ! has (4), dim = minor && has (6) && ! has (7);
    if (has (5) && ! has (3) && ! has (4))
        t << (has (10) ? "7sus4" : "sus4");
    else if (has (2) && ! has (3) && ! has (4))
        t << "sus2";
    else
    {
        if (dim)
            t << (has (10) ? "m7b5" : "dim");
        else if (minor)
            t << "m";
        const bool seven = has (10) || has (11);
        juce::String top = has (17) ? "11" : has (14) ? "9" : "7";
        if (! dim && seven)
            t << (has (11) ? "maj" : "") << top;
        else if (has (9) && ! seven)
            t << "6" << (has (14) ? "/9" : "");
        else if (has (14) && ! seven)
            t << "add9";
        if (has (13)) t << "(b9)";
    }
    return t;
}

Chord chordOn (int degree, int root, Scale s, int size)
{
    const auto& steps = scaleSteps (s);
    const int n = (int) steps.size();
    degree = ((degree % n) + n) % n;
    Chord c;
    c.root = wrap (root + steps[(size_t) degree]);
    for (int i = 0; i < juce::jlimit (3, 6, size); ++i)
    {
        const int k = degree + i * 2;
        const int semis = steps[(size_t) (k % n)] + 12 * (k / n) - steps[(size_t) degree];
        // a flat ninth, or a fourth against a major third, sounds wrong in these styles
        if (i == 4 && semis == 13) continue;
        if (i == 5 && semis == 17 && std::find (c.above.begin(), c.above.end(), 4) != c.above.end()) continue;
        c.above.push_back (semis);
    }
    return c;
}

KeyFound findKey (const std::vector<std::pair<int, double>>& notes)
{
    KeyFound best;
    std::array<double, 12> weight {};
    double sum = 0;
    for (auto& [k, w] : notes)
    {
        weight[(size_t) wrap (k)] += w;
        sum += w;
    }
    if (sum <= 0) return best;
    double top = -1, second = -1;
    for (int root = 0; root < 12; ++root)
        for (auto s : { Scale::minor, Scale::major, Scale::dorian, Scale::mixolydian, Scale::phrygian, Scale::harmonicMinor })
        {
            double inside = 0;
            for (int d : scaleSteps (s)) inside += weight[(size_t) wrap (root + d)];
            // the first, the third and the fifth say which of the scales with these notes it is
            const int third = s == Scale::major || s == Scale::mixolydian ? 4 : 3;
            double score = inside / sum + 0.35 * weight[(size_t) root] / sum + 0.2 * weight[(size_t) wrap (root + 7)] / sum + 0.12 * weight[(size_t) wrap (root + third)] / sum;
            if (s != Scale::minor && s != Scale::major) score -= 0.04;      // the plain ones first
            if (score > top)
            {
                second = top;
                top = score;
                best.root = root;
                best.scale = s;
            }
            else
                second = std::max (second, score);
        }
    best.sure = (float) juce::jlimit (0.0, 1.0, (top - second) * 8);
    return best;
}

// ================================================================ house
juce::String houseStyleName (HouseStyle s)
{
    static const char* const n[] = { "Deep", "Soulful", "Classic piano", "Tech", "Progressive", "French filter", "Garage" };
    return n[juce::jlimit (0, 6, (int) s)];
}
juce::String rhythmName (Rhythm r)
{
    static const char* const n[] = { "Goes with the style", "Stabs", "Off the beat", "Held", "Piano", "Skipping" };
    return n[juce::jlimit (0, 5, (int) r)];
}
juce::String voicingName (Voicing v)
{
    static const char* const n[] = { "Close", "Open", "Without the root", "Wide" };
    return n[juce::jlimit (0, 3, (int) v)];
}

std::vector<Chord> houseChords (const HouseWish& w)
{
    Dice d (w.seed, 1);
    const bool minor = w.scale != Scale::major && w.scale != Scale::mixolydian;
    // by degree, counted from 0
    static const std::vector<std::vector<int>> minors[] = { { { 0, 5, 3, 4 }, { 0, 3, 0, 4 }, { 0, 6, 5, 6 }, { 0, 0, 3, 3 }, { 5, 6, 0, 0 }, { 0, 3, 6, 2 } },
                                                            { { 3, 6, 2, 5 }, { 0, 3, 6, 2 }, { 5, 4, 0, 0 }, { 0, 5, 1, 4 }, { 3, 4, 0, 5 } },
                                                            { { 0, 5, 2, 6 }, { 0, 6, 5, 4 }, { 5, 6, 0, 2 }, { 0, 3, 5, 6 } },
                                                            { { 0, 0, 0, 0 }, { 0, 0, 5, 0 }, { 0, 0, 3, 0 }, { 0, 1, 0, 6 } },
                                                            { { 5, 2, 6, 0 }, { 0, 5, 2, 6 }, { 5, 6, 0, 4 }, { 3, 5, 0, 6 } },
                                                            { { 5, 6, 0, 0 }, { 3, 4, 0, 0 }, { 0, 5, 6, 6 }, { 0, 2, 5, 6 } },
                                                            { { 0, 3, 5, 4 }, { 5, 3, 0, 6 }, { 0, 6, 3, 5 }, { 3, 0, 5, 4 } } };
    static const std::vector<std::vector<int>> majors[] = { { { 0, 5, 1, 4 }, { 3, 4, 5, 2 }, { 1, 4, 0, 5 }, { 0, 2, 5, 3 } },
                                                            { { 1, 4, 2, 5 }, { 3, 2, 1, 0 }, { 0, 5, 1, 4 }, { 3, 4, 2, 5 } },
                                                            { { 0, 4, 5, 3 }, { 0, 5, 3, 4 }, { 5, 3, 0, 4 }, { 3, 0, 4, 5 } },
                                                            { { 0, 0, 0, 0 }, { 0, 0, 3, 0 }, { 0, 1, 0, 6 } },
                                                            { { 5, 3, 0, 4 }, { 3, 4, 5, 5 }, { 0, 2, 3, 3 } },
                                                            { { 3, 3, 2, 5 }, { 3, 4, 2, 5 }, { 1, 1, 0, 0 } },
                                                            { { 3, 2, 1, 0 }, { 1, 4, 0, 5 }, { 0, 5, 3, 4 } } };
    const auto& book = (minor ? minors : majors)[juce::jlimit (0, 6, (int) w.style)];
    auto degrees = d.pick (book);
    const int bars = juce::jlimit (1, 16, w.bars);
    std::vector<Chord> out;
    for (int b = 0; b < bars; ++b)
    {
        int degree = degrees[(size_t) (b % (int) degrees.size())];
        // the second time round, something else now and then
        if (b >= (int) degrees.size() && d.chance (w.surprise)) degree = d.n (7);
        int size = juce::jlimit (3, 6, w.size);
        if (d.chance (w.surprise * 0.4f)) size = juce::jlimit (3, 6, size + (d.chance (0.5f) ? 1 : -1));
        auto c = chordOn (degree, w.root, w.scale, size);
        // borrowed and suspended, for those who like it
        if (d.chance (w.surprise * 0.25f) && c.above.size() >= 3 && (c.above[1] == 3 || c.above[1] == 4)) c.above[1] = 5;
        if (b < (int) w.around.size() && ! w.around[(size_t) b].empty())
        {
            // whichever chord of the key goes best with what is there; a little towards the one that was thrown
            double top = -1e9;
            Chord best = c;
            for (int k = 0; k < 7; ++k)
            {
                const auto t = chordOn (k, w.root, w.scale, size);
                double score = k == degree ? 0.12 : 0;
                double all = 0;
                for (auto& [key, len] : w.around[(size_t) b])
                {
                    const int at = wrap (key - t.root);
                    int place = -1;
                    for (size_t i = 0; i < t.above.size(); ++i)
                        if (wrap (t.above[i]) == at) place = (int) i;
                    all += len;
                    score += len * (place >= 0 ? (place == 0 ? 1.0 : place < 3 ? 0.8 : 0.5) : 0.0) - 0;
                    // a semitone against the third or the fifth rubs
                    if (place < 0)
                        for (size_t i = 0; i < std::min<size_t> (3, t.above.size()); ++i)
                            if (wrap (at - t.above[i]) == 1 || wrap (t.above[i] - at) == 1) score -= len * 0.25;
                }
                if (all > 0) score = (score - (k == degree ? 0.12 : 0)) / all + (k == degree ? 0.12 : 0);
                if (score > top)
                {
                    top = score;
                    best = t;
                }
            }
            c = best;
        }
        if (b < (int) w.kept.size() && w.kept[(size_t) b]) c = *w.kept[(size_t) b];
        out.push_back (c);
    }
    return out;
}

std::vector<std::vector<int>> voice (const std::vector<Chord>& chords, Voicing how)
{
    std::vector<std::vector<int>> out;
    std::vector<int> before;
    for (auto& c : chords)
    {
        std::vector<int> tones;
        for (int a : c.above) tones.push_back (wrap (c.root + a));
        if (how == Voicing::rootless && tones.size() > 3) tones.erase (tones.begin());
        // every inversion in every place, and the one whose notes move least
        std::vector<int> best;
        double least = 1e9;
        for (size_t inv = 0; inv < tones.size(); ++inv)
            for (int low = 50; low <= 62; ++low)
            {
                if (wrap (low) != tones[inv]) continue;
                std::vector<int> v { low };
                for (size_t i = 1; i < tones.size(); ++i)
                {
                    const int t = tones[(inv + i) % tones.size()];
                    int k = v.back() + 1;
                    while (wrap (k) != t) ++k;
                    v.push_back (k);
                }
                if (how == Voicing::open && v.size() >= 4)
                {
                    // the second from the top an octave down
                    v[v.size() - 2] -= 12;
                    std::sort (v.begin(), v.end());
                }
                if (how == Voicing::wide && v.size() >= 3)
                {
                    v[1] += 12;
                    std::sort (v.begin(), v.end());
                }
                double cost = 0;
                if (! before.empty())
                    for (int k : v)
                    {
                        int near_ = 99;
                        for (int b : before) near_ = std::min (near_, std::abs (b - k));
                        cost += near_;
                    }
                // not muddy, not shrill
                double mean = 0;
                for (int k : v) mean += k;
                mean /= (double) v.size();
                cost += std::abs (mean - 63) * 0.35;
                if (v.front() < 48) cost += (48 - v.front()) * 2;
                if (v.back() > 84) cost += (v.back() - 84) * 2;
                if (cost < least)
                {
                    least = cost;
                    best = v;
                }
            }
        out.push_back (best);
        before = best;
    }
    return out;
}

HouseIdea house (const HouseWish& w)
{
    HouseIdea o;
    o.chords = houseChords (w);
    const auto keys = voice (o.chords, w.voicing);
    Dice d (w.seed, 2), bd (w.seed, 3), md (w.seed, 4), dd (w.seed, 5);
    const Tick bar = kPpq * juce::jlimit (2, 9, w.beatsPerBar), all = bar * (Tick) o.chords.size();
    auto rhythm = w.rhythm;
    if (rhythm == Rhythm::style)
    {
        static const Rhythm own[] = { Rhythm::stabs, Rhythm::piano, Rhythm::piano, Rhythm::offbeat, Rhythm::held, Rhythm::stabs, Rhythm::skip };
        rhythm = own[juce::jlimit (0, 6, (int) w.style)];
    }
    // ---- where the chords are struck, in sixteenths of a bar; one pattern for the odd bars and one for the even
    static const std::vector<std::vector<int>> stabs { { 0, 3, 6, 10 }, { 2, 5, 8, 11 }, { 0, 6, 10 }, { 3, 6, 11, 14 }, { 0, 3, 8, 11 }, { 2, 7, 10 } };
    static const std::vector<std::vector<int>> skips { { 0, 3, 7, 10, 14 }, { 3, 6, 11 }, { 0, 5, 7, 12, 15 }, { 2, 5, 10, 13 } };
    static const std::vector<std::vector<int>> pianos { { 0, 2, 3, 6, 8, 11, 14 }, { 0, 3, 6, 8, 10, 13 }, { 0, 3, 4, 7, 10, 12, 14 }, { 2, 3, 6, 10, 11, 14 } };
    const auto& book = rhythm == Rhythm::skip ? skips : rhythm == Rhythm::piano ? pianos : stabs;
    std::vector<int> odd = d.pick (book), even = d.chance (0.55f) ? odd : d.pick (book);
    if (rhythm == Rhythm::offbeat) odd = even = { 2, 6, 10, 14 };
    if (rhythm == Rhythm::held) odd = even = { 0 };
    for (size_t b = 0; b < o.chords.size(); ++b)
    {
        const auto& hits = b % 2 == 0 ? odd : even;
        for (size_t h = 0; h < hits.size(); ++h)
        {
            if (hits[h] * k16 >= bar) continue;
            if (h > 0 && rhythm != Rhythm::offbeat && d.f() > 0.45f + w.busy * 0.9f) continue;      // thinned out
            const Tick at = (Tick) b * bar + hits[h] * k16;
            const int next = h + 1 < hits.size() ? hits[h + 1] : (int) (bar / k16);
            Tick len = rhythm == Rhythm::held ? bar - 20
                                              : std::min<Tick> ((next - hits[h]) * k16 - 20, (rhythm == Rhythm::stabs     ? 2
                                                                                              : rhythm == Rhythm::offbeat ? 2
                                                                                                                          : 3) *
                                                                                                     k16 -
                                                                                                 20);
            const float v = (hits[h] % 4 == 0 ? 0.78f : 0.7f) + d.f() * 0.1f;
            for (size_t i = 0; i < keys[b].size(); ++i) add (o.chordNotes, at, len, keys[b][i], v - 0.03f * (float) i + d.f() * 0.04f, all);
        }
    }
    // ---- bass
    static const std::vector<std::vector<int>> lines {
        { 2, 6, 10, 14 }, { 0, 3, 6, 10, 14 }, { 0, 2, 5, 8, 10, 13 }, { 3, 6, 7, 11, 14 }, { 0, 6, 8, 14 }, { 2, 3, 6, 10, 11, 14 }
    };
    const auto& line = bd.pick (lines);
    for (size_t b = 0; b < o.chords.size(); ++b)
    {
        const auto& c = o.chords[b];
        const int low = 36 + wrap (c.root) - (wrap (c.root) > 7 ? 12 : 0);
        for (size_t h = 0; h < line.size(); ++h)
        {
            if (line[h] * k16 >= bar || (h > 0 && bd.f() > 0.55f + w.busy * 0.7f)) continue;
            int key = low;
            if (h > 0 && bd.chance (0.28f)) key += 12;
            if (h > 0 && bd.chance (0.2f + w.surprise * 0.2f)) key = low + (c.above.size() > 2 ? wrap (c.above[2]) : 7);
            if (h + 1 == line.size() && bd.chance (0.3f))
            {
                // leans into the next one
                const auto& next = o.chords[(b + 1) % o.chords.size()];
                const int to = 36 + wrap (next.root) - (wrap (next.root) > 7 ? 12 : 0);
                key = inScale (to + (bd.chance (0.5f) ? 2 : -2), w.root, w.scale);
            }
            const int next = h + 1 < line.size() ? line[h + 1] : (int) (bar / k16);
            add (o.bass, (Tick) b * bar + line[h] * k16, std::min<Tick> ((next - line[h]) * k16 - 15, k16 * 3), key, 0.82f + bd.f() * 0.12f, all);
        }
    }
    // ---- a tune: a figure of two bars that comes again, over chord tones on the beat
    std::vector<std::pair<int, int>> figure;      // sixteenth, which step of the scale from the chord
    for (int s = 0; s < 32; ++s)
        if (md.f() < (s % 4 == 0 ? 0.28f : s % 2 == 0 ? 0.22f : 0.1f) * (0.5f + w.busy)) figure.push_back ({ s, md.between (-2, 5) });
    if (figure.empty()) figure = { { 0, 2 }, { 6, 4 }, { 10, 3 } };
    for (size_t b = 0; b < o.chords.size(); ++b)
        for (size_t f = 0; f < figure.size(); ++f)
        {
            if (figure[f].first / 16 != (int) (b % 2)) continue;
            const int s = figure[f].first % 16;
            if (s * k16 >= bar) continue;
            const auto& c = o.chords[b];
            int key = 72 + wrap (c.root) - (wrap (c.root) > 6 ? 12 : 0);
            const int up = figure[f].second;
            if (s % 4 == 0)
                key += c.above[(size_t) (((up % (int) c.above.size()) + (int) c.above.size()) % (int) c.above.size())] % 12;
            else
                key = inScale (key + up * 2, w.root, w.scale);
            const int next = f + 1 < figure.size() && figure[f + 1].first / 16 == figure[f].first / 16 ? figure[f + 1].first % 16 : 16;
            add (o.melody, (Tick) b * bar + s * k16, std::min<Tick> ((next - s) * k16 - 20, k16 * 4), key, 0.68f + md.f() * 0.16f, all);
        }
    // ---- an arpeggio
    for (size_t b = 0; b < o.chords.size(); ++b)
    {
        const auto& v = keys[b];
        const int steps = (int) (bar / k16);
        const int way = md.n (3);
        for (int s = 0; s < steps; ++s)
        {
            if (md.f() > 0.55f + w.busy * 0.45f) continue;
            const int n = (int) v.size(), i = way == 0 ? s % n : way == 1 ? n - 1 - s % n : md.n (n);
            add (o.arp, (Tick) b * bar + s * k16, k16 - 20, v[(size_t) i] + 12, 0.55f + (s % 4 == 0 ? 0.15f : 0.0f) + md.f() * 0.1f, all);
        }
    }
    // ---- drums
    const bool garage = w.style == HouseStyle::garage;
    for (Tick b = 0; b < (Tick) o.chords.size(); ++b)
        for (Tick s = 0; s < bar / k16; ++s)
        {
            const Tick at = b * bar + s * k16;
            const bool beat = s % 4 == 0;
            if (garage ? (s == 0 || s == 10 || (s == 7 && dd.chance (0.4f))) : beat) add (o.kick, at, k16, 60, 0.95f, all);
            if (s % 8 == 4) add (o.clap, at, k16, 60, 0.85f, all);
            if (s % 4 == 2) add (o.open, at, k16 * 2, 60, 0.6f, all);
            if (! beat && s % 4 != 2 && dd.f() < 0.35f + w.busy * 0.5f) add (o.hat, at, k16, 60, 0.35f + dd.f() * 0.25f, all);
            if (s % 2 == 1 && dd.f() < w.busy * 0.12f) add (o.clap, at, k16, 60, 0.3f, all);
        }
    for (auto* l : { &o.chordNotes, &o.bass, &o.melody, &o.arp, &o.kick, &o.clap, &o.hat, &o.open }) tidy (*l);
    return o;
}

// ================================================================ dubstep
juce::String dubStyleName (DubStyle s)
{
    static const char* const n[] = { "Brostep", "Riddim", "Deep", "Melodic", "Tearout", "Hybrid" };
    return n[juce::jlimit (0, 5, (int) s)];
}
juce::String dubPartName (DubPart p)
{
    static const char* const n[] = { "Kick", "Snare", "Hats", "Sub", "Bass A", "Bass B", "Bass C", "Lead", "Chords", "Riser" };
    return n[juce::jlimit (0, 9, (int) p)];
}

DubIdea dubstep (const DubWish& w)
{
    DubIdea o;
    const int bars = juce::jlimit (1, 16, w.bars), perBar = juce::jlimit (2, 9, w.beatsPerBar) * 4;
    const Tick bar = kPpq * (perBar / 4), all = bar * bars;
    const auto die = [&w] (DubPart p) { return Dice (w.seeds[(size_t) p], (juce::uint32) p + 50); };
    const auto part = [&o] (DubPart p) -> std::vector<Note>& { return o[(size_t) p]; };
    const bool riddim = w.style == DubStyle::riddim, deep = w.style == DubStyle::deep, melodic = w.style == DubStyle::melodic, tear = w.style == DubStyle::tearout;
    const int low = 24 + wrap (w.root) + (wrap (w.root) < 4 ? 12 : 0);      // E1 .. D#2
    // ---- drums: half time, the snare on the third beat
    {
        auto d = die (DubPart::kick);
        std::vector<int> extra;
        for (int s : { 3, 6, 7, 10, 11, 14 })
            if (d.f() < w.busy * (deep ? 0.25f : 0.42f)) extra.push_back (s);
        for (int b = 0; b < bars; ++b)
        {
            add (part (DubPart::kick), b * bar, k16 * 2, 60, 1.0f, all);
            for (int s : extra)
                if (s < perBar && s != 8 && (b % 2 == 0 || d.chance (0.7f))) add (part (DubPart::kick), b * bar + s * k16, k16, 60, 0.86f, all);
            if (tear && d.chance (0.5f)) add (part (DubPart::kick), b * bar + 12 * k16, k16, 60, 0.9f, all);
        }
    }
    {
        auto d = die (DubPart::snare);
        for (int b = 0; b < bars; ++b)
        {
            add (part (DubPart::snare), b * bar + 8 * k16, k16 * 2, 60, 1.0f, all);
            if (b % 4 == 3 && w.busy > 0.25f)
            {
                // a roll into the next phrase
                const int from = d.chance (0.5f) ? 12 : 14;
                for (int s = from; s < perBar; ++s) add (part (DubPart::snare), b * bar + s * k16, k16, 60, 0.45f + 0.12f * (float) (s - from), all);
            }
            else if (d.f() < w.busy * 0.35f)
                add (part (DubPart::snare), b * bar + (d.chance (0.5f) ? 7 : 15) * k16, k16, 60, 0.35f, all);
        }
    }
    {
        auto d = die (DubPart::hat);
        for (int b = 0; b < bars; ++b)
            for (int s = 0; s < perBar; ++s)
            {
                if (s % 4 == 2 || (s % 2 == 0 && d.f() < 0.5f + w.busy * 0.4f) || (s % 2 == 1 && d.f() < w.busy * 0.25f))
                    add (part (DubPart::hat), b * bar + s * k16, k16, 60, s % 4 == 2 ? 0.6f : 0.4f + d.f() * 0.12f, all);
                if (d.f() < w.busy * 0.05f)
                    for (int t = 1; t < 3; ++t) add (part (DubPart::hat), b * bar + s * k16 + t * k16 / 3, k16 / 3, 60, 0.3f, all);
            }
    }
    // ---- the phrase: who speaks when, in eighths or sixteenths. One bar asks, the next answers, the fourth turns.
    auto d = die (DubPart::bassA);
    auto db = die (DubPart::bassB), dc = die (DubPart::bassC);
    struct Hit
    {
        int at, length, who, step;      // sixteenths; 0 A, 1 B, 2 C; which note
    };
    const auto phrase = [&] (Dice& r, int kind)
    {
        std::vector<Hit> v;
        const int unit = riddim ? 3 : tear ? 1 : 2;
        int at = 0, turn = 0;
        while (at < perBar)
        {
            int len = riddim ? 3 : unit * r.between (1, deep ? 4 : 3);
            if (riddim && at + len > perBar - 2) len = perBar - at;
            if (tear && r.chance (0.5f)) len = r.between (1, 2);
            len = std::min (len, perBar - at);
            const bool rest = r.f() > 0.55f + w.busy * 0.5f && at > 0;
            if (! rest)
            {
                int who = riddim ? (turn % 3 == 2 && r.chance (0.4f) ? 1 : 0) : (kind == 1 ? (r.chance (0.65f) ? 1 : 0) : (r.chance (0.6f) ? 0 : 1));
                if (r.f() < w.wild * 0.3f) who = 2;
                const int step = r.f() < 0.55f ? 0 : r.f() < 0.5f ? (w.scale == Scale::phrygian ? 1 : 2) : r.between (-1, 4);
                v.push_back ({ at, len, who, step });
            }
            at += len;
            ++turn;
        }
        return v;
    };
    const auto ask = phrase (d, 0), answer = phrase (db, 1), turn = phrase (dc, 2);
    const auto& steps = scaleSteps (w.scale);
    const auto keyOf = [&] (int step)
    {
        const int n = (int) steps.size(), oct = (int) std::floor ((double) step / n);
        return low + 12 * oct + steps[(size_t) (step - oct * n)];
    };
    for (int b = 0; b < bars; ++b)
    {
        const auto& v = b % 4 == 3 ? turn : b % 2 == 0 ? ask : answer;
        for (auto& h : v)
        {
            const Tick at = b * bar + h.at * k16, len = h.length * k16 - (deep ? 20 : 12);
            const int key = keyOf (h.step);
            const auto who = h.who == 0 ? DubPart::bassA : h.who == 1 ? DubPart::bassB : DubPart::bassC;
            add (part (who), at, len, key + 12, 0.92f, all);
            // the sub always goes with whoever speaks
            add (part (DubPart::sub), at, len, key, 0.9f, all);
            // stutters
            if (! deep && h.length >= 2 && dc.f() < w.wild * 0.35f)
            {
                auto& l = part (who);
                l.back().length = k16 / 2 - 10;
                for (int s = 1; s < h.length * 2; ++s) add (l, at + s * k16 / 2, k16 / 2 - 10, key + 12, 0.85f, all);
            }
        }
    }
    // ---- chords and a lead
    {
        auto c = die (DubPart::chords);
        static const std::vector<std::vector<int>> ways { { 0, 5, 2, 6 }, { 0, 5, 3, 4 }, { 5, 6, 0, 0 }, { 0, 2, 5, 6 }, { 0, 0, 5, 6 } };
        const auto degrees = c.pick (ways);
        std::vector<Chord> chords;
        for (int b = 0; b < bars; ++b) chords.push_back (chordOn (degrees[(size_t) (b % 4)], w.root, w.scale, melodic ? 5 : 3));
        const auto keys = voice (chords, melodic ? Voicing::wide : Voicing::close);
        for (int b = 0; b < bars; ++b)
            for (int k : keys[(size_t) b])
            {
                if (melodic)
                {
                    for (int s : { 0, 3, 6, 8, 11, 14 })
                        if (s < perBar) add (part (DubPart::chords), b * bar + s * k16, k16 * 2, k, 0.75f, all);
                }
                else
                    add (part (DubPart::chords), b * bar, bar - 30, k, 0.6f, all);
            }
        auto l = die (DubPart::lead);
        int step = l.between (0, 4);
        for (int b = 0; b < bars; ++b)
            for (int s = 0; s < perBar; s += 2)
            {
                if (l.f() > 0.35f + w.busy * 0.4f) continue;
                step = juce::jlimit (-2, 9, step + l.between (-2, 2));
                int key = keyOf (step) + 36;
                if (s == 0) key = keys[(size_t) b].back() + 12;
                add (part (DubPart::lead), b * bar + s * k16, k16 * (l.chance (0.3f) ? 4 : 2) - 20, inScale (key, w.root, w.scale), 0.72f + l.f() * 0.15f, all);
            }
    }
    // ---- a riser over the last half
    add (part (DubPart::riser), std::max<Tick> (0, all - bar * std::min (2, bars)), bar * std::min (2, bars) - 30, 60 + wrap (w.root), 0.7f, all);
    for (auto& l : o) tidy (l);
    return o;
}

std::vector<std::pair<juce::String, float>> growlSound (DubPart part, DubStyle style, juce::uint32 seed, float wild)
{
    Dice d (seed, (juce::uint32) part * 7 + 400);
    const auto near_ = [&] (float v, float by, float lo, float hi) { return juce::jlimit (lo, hi, v + (d.f() * 2 - 1) * by * (0.4f + wild)); };
    const bool riddim = style == DubStyle::riddim, deep = style == DubStyle::deep, tear = style == DubStyle::tearout;
    std::vector<std::pair<juce::String, float>> v;
    const auto set = [&v] (const char* k, float x) { v.push_back ({ k, x }); };
    switch (part)
    {
        case DubPart::sub:
            set ("shape", 0);
            set ("fm", 0);
            set ("rate", 0);
            set ("vowel", 0);
            set ("drive", deep ? 0.15f : 0.08f);
            set ("sub", 1);
            set ("body", 0);
            set ("cutoff", 400);
            set ("detune", 0);
            set ("level", 0.9f);
            break;
        case DubPart::bassA:
            set ("shape", near_ (riddim ? 0.9f : 0.6f, 0.4f, 0, 1));
            set ("fm", near_ (tear ? 0.7f : riddim ? 0.35f : 0.5f, 0.3f, 0, 1));
            set ("ratio", (float) (d.chance (0.5f) ? 1 : d.between (0, 4)));
            set ("rate", (float) (deep ? 3 : riddim ? 5 : d.pick (std::vector<int> { 3, 4, 5, 6, 7 })));
            set ("depth", near_ (0.8f, 0.2f, 0.3f, 1));
            set ("lfo", (float) d.n (3));
            set ("vowel", near_ (0.65f, 0.3f, 0, 1));
            set ("place", d.f());
            set ("cutoff", near_ (1400, 900, 200, 6000));
            set ("res", near_ (0.4f, 0.25f, 0, 0.9f));
            set ("drive", near_ (tear ? 0.75f : 0.5f, 0.2f, 0, 1));
            set ("detune", near_ (0.2f, 0.2f, 0, 1));
            set ("sub", 0);
            set ("body", 1);
            set ("level", 0.62f);
            break;
        case DubPart::bassB:
            set ("shape", near_ (0.3f, 0.3f, 0, 1));
            set ("fm", near_ (0.65f, 0.3f, 0, 1));
            set ("ratio", (float) d.between (1, 5));
            set ("rate", (float) (deep ? 4 : d.pick (std::vector<int> { 4, 6, 7, 8 })));
            set ("depth", near_ (0.7f, 0.3f, 0.2f, 1));
            set ("lfo", (float) d.n (3));
            set ("vowel", near_ (0.85f, 0.2f, 0, 1));
            set ("place", d.f());
            set ("cutoff", near_ (2600, 1500, 300, 9000));
            set ("res", near_ (0.3f, 0.25f, 0, 0.9f));
            set ("drive", near_ (0.6f, 0.25f, 0, 1));
            set ("crush", wild > 0.5f ? d.f() * 0.4f : 0.0f);
            set ("detune", near_ (0.1f, 0.15f, 0, 1));
            set ("sub", 0);
            set ("body", 1);
            set ("level", 0.58f);
            break;
        case DubPart::bassC:
            set ("shape", d.f());
            set ("fm", near_ (0.85f, 0.2f, 0, 1));
            set ("ratio", (float) d.between (2, 6));
            set ("rate", (float) d.pick (std::vector<int> { 0, 7, 8, 9 }));
            set ("depth", near_ (0.6f, 0.4f, 0, 1));
            set ("lfo", 1);
            set ("vowel", near_ (0.5f, 0.5f, 0, 1));
            set ("place", d.f());
            set ("dive", near_ (0.6f, 0.4f, 0, 1));
            set ("cutoff", near_ (5000, 3000, 500, 14000));
            set ("res", near_ (0.5f, 0.3f, 0, 0.9f));
            set ("drive", near_ (0.7f, 0.3f, 0, 1));
            set ("crush", d.f() * wild * 0.6f);
            set ("sub", 0);
            set ("body", 1);
            set ("level", 0.5f);
            break;
        default: break;
    }
    return v;
}
}
