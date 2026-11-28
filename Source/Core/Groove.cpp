#include "Core/Groove.h"
#include <algorithm>
#include <cmath>

namespace lb
{
namespace
{
// Off-beat sixteenths move later by up to a third of a step, as on a drum machine.
Tick swung (Tick at, float swing)
{
    const Tick pos = at % (2 * kStep);
    const double shift = swing * (double) kStep / 3;
    if (pos >= kStep) return at + (Tick) std::lround (shift * (double) (2 * kStep - pos) / (double) kStep);
    return at;
}

// Always the same for the same note, so a render and the next one agree.
float chance (Id channel, const Note& n, juce::uint32 salt)
{
    auto h = (juce::uint32) n.start * 2654435761u ^ (juce::uint32) n.key * 40503u ^ channel * 97531u ^ salt * 668265263u;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    h *= 3266489917u;
    h ^= h >> 16;
    return (float) (h & 0xffffff) / (float) 0x800000 - 1.0f;
}

Groove make (const char* name, int perBeat, std::initializer_list<GrooveStep> steps)
{
    Groove g;
    g.name = name;
    g.perBeat = perBeat;
    g.steps = steps;
    return g;
}

// percent is how far through each pair of steps the second one falls: 50 is straight, 66.7 a triplet
Groove swing (const juce::String& name, int perBeat, float percent)
{
    Groove g;
    g.name = name;
    g.perBeat = perBeat;
    g.steps = { { 0, 1 }, { (percent - 50) / 50, 0.88f } };
    return g;
}
}

const std::vector<Groove>& builtInGrooves()
{
    static const std::vector<Groove> all = []
    {
        std::vector<Groove> v;
        for (int p : { 54, 58, 62, 66, 71 }) v.push_back (swing ("Swing 16ths " + juce::String (p) + "%", 4, (float) p));
        for (int p : { 54, 58, 62, 66, 71 }) v.push_back (swing ("Swing 8ths " + juce::String (p) + "%", 2, (float) p));
        v.push_back (make ("Triplet shuffle", 4, { { 0, 1.1f }, { 0.0f, 0.8f }, { 0.33f, 0.95f }, { 0.33f, 0.75f } }));
        v.push_back (make ("House hats", 4, { { 0, 0.85f }, { 0.08f, 0.7f }, { 0.0f, 1.15f }, { 0.12f, 0.75f } }));
        v.push_back (make ("Garage skip", 4, { { 0, 1.1f }, { 0.3f, 0.75f }, { 0.04f, 0.95f }, { 0.34f, 0.85f }, { 0, 1.05f }, { 0.3f, 0.7f }, { 0.02f, 1 }, { 0.36f, 0.9f } }));
        v.push_back (
            make ("Laid back", 4, { { 0, 1.05f }, { 0.06f, 0.85f }, { 0.05f, 0.95f }, { 0.1f, 0.8f }, { 0.12f, 1.1f }, { 0.1f, 0.85f }, { 0.06f, 0.95f }, { 0.1f, 0.8f } }));
        v.push_back (make ("Drunk hip-hop", 4,
                           { { 0, 1.1f },
                             { 0.22f, 0.75f },
                             { -0.08f, 0.9f },
                             { 0.28f, 0.8f },
                             { 0.14f, 1.1f },
                             { 0.1f, 0.7f },
                             { 0.2f, 0.95f },
                             { 0.16f, 0.75f },
                             { 0.05f, 1 },
                             { 0.26f, 0.8f },
                             { -0.1f, 0.85f },
                             { 0.2f, 0.75f },
                             { 0.18f, 1.1f },
                             { 0.12f, 0.75f },
                             { 0.08f, 0.9f },
                             { 0.3f, 0.85f } }));
        v.push_back (make ("Pushed", 4, { { 0, 1 }, { -0.08f, 0.85f }, { -0.1f, 1 }, { -0.06f, 0.85f } }));
        v.push_back (make ("Breakbeat", 4,
                           { { 0, 1.15f },
                             { 0.1f, 0.7f },
                             { 0.02f, 0.9f },
                             { 0.16f, 0.75f },
                             { 0.06f, 1.15f },
                             { 0.2f, 0.75f },
                             { 0.04f, 0.9f },
                             { 0.22f, 0.85f },
                             { -0.02f, 0.95f },
                             { 0.12f, 0.75f },
                             { -0.04f, 1.1f },
                             { 0.14f, 0.7f },
                             { 0.06f, 1.15f },
                             { 0.18f, 0.75f },
                             { 0.04f, 0.9f },
                             { 0.14f, 0.85f } }));
        v.push_back (make ("Accents only", 4, { { 0, 1.2f }, { 0, 0.7f }, { 0, 0.95f }, { 0, 0.7f } }));
        return v;
    }();
    return all;
}

Note played (const Pattern& p, Id channel, const Note& n)
{
    Note o = n;
    o.start = swung (n.start, p.swing);
    double shift = 0;
    const double step = p.groove.steps.empty() ? (double) kStep : (double) kPpq / p.groove.perBeat;
    if (const auto& g = p.groove; ! g.steps.empty())
    {
        const auto count = (Tick) g.steps.size();
        const double at = (double) n.start / step;
        const auto before = (Tick) std::floor (at + 1e-6);
        const double part = std::max (0.0, at - (double) before);
        // between two steps it moves by something between, so notes never change places
        const float a = g.steps[(size_t) (before % count)].shift, b = g.steps[(size_t) ((before + 1) % count)].shift;
        shift = ((double) a + part * (double) (b - a)) * step * p.grooveTiming;
        const float weight = g.steps[(size_t) (std::llround (at) % count)].velocity;
        o.velocity *= 1 + (weight - 1) * p.grooveVelocity;
    }
    if (p.grooveRandom > 0)
    {
        shift += chance (channel, n, 1) * p.grooveRandom * step * 0.25;
        o.velocity *= 1 + chance (channel, n, 2) * p.grooveRandom * 0.35f;
    }
    o.start = std::max<Tick> (0, o.start + (Tick) std::llround (shift));
    if (p.length > 0) o.start = std::min (o.start, p.length - 1);
    o.velocity = juce::jlimit (0.01f, 1.0f, o.velocity);
    return o;
}

void commitGroove (Pattern& p)
{
    for (auto& [ch, list] : p.notes)
    {
        for (auto& n : list)
            if (n.start < p.length) n = played (p, ch, n);
        sortNotes (list);
    }
    p.swing = 0;
    p.groove = {};
    p.grooveRandom = 0;
}

Groove grooveOf (const std::vector<Hit>& hits, double beats)
{
    Groove g;
    const int steps = juce::jlimit (1, 128, (int) std::lround (beats * 4));
    std::vector<double> shift ((size_t) steps), level ((size_t) steps);
    std::vector<int> count ((size_t) steps);
    double sum = 0;
    int used = 0;
    for (auto& h : hits)
    {
        if (h.beat < -0.125 || ! std::isfinite (h.beat) || ! (h.level >= 0)) continue;
        const double at = h.beat * 4, near = std::round (at);
        const auto i = (size_t) ((juce::int64) near % steps);
        if (near < 0) continue;
        shift[i] += at - near;
        level[i] += h.level;
        ++count[i];
        sum += h.level;
        ++used;
    }
    if (used < 4) return g;
    const double mean = std::max (1e-6, sum / used);
    g.perBeat = 4;
    for (int i = 0; i < steps; ++i)
    {
        const auto k = (size_t) i;
        GrooveStep s;
        if (count[k] > 0)
        {
            s.shift = (float) juce::jlimit (-0.5, 0.5, shift[k] / count[k]);
            s.velocity = (float) juce::jlimit (0.25, 2.0, level[k] / count[k] / mean);
        }
        g.steps.push_back (s);
    }
    return g;
}

Groove grooveOf (const Pattern& p)
{
    std::vector<Hit> hits;
    for (auto& [ch, list] : p.notes)
        for (auto& n : list)
            if (n.start < p.length)
            {
                const auto o = played (p, ch, n);
                hits.push_back ({ (double) o.start / kPpq, o.velocity });
            }
    auto g = grooveOf (hits, (double) p.length / kPpq);
    g.name = p.name.isEmpty() ? juce::String ("From a pattern") : p.name;
    return g;
}
}
