#include "Core/Modulation.h"
#include "Core/Velocity.h"
#include <cmath>

namespace lb
{
namespace
{
constexpr double kBeats[kModRates] = { 64, 32, 16, 8, 4, 2, 1.5, 1, 0.75, 2.0 / 3, 0.5, 1.0 / 3, 0.25, 0.125 };

float eased (float x)
{
    return x * x * (3 - 2 * x);
}
}

double modRateBeats (int i)
{
    return kBeats[juce::jlimit (0, kModRates - 1, i)];
}

juce::String modRateName (int i)
{
    static const char* const n[] = { "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4.", "1/4", "1/8.", "1/4T", "1/8", "1/8T", "1/16", "1/32" };
    return n[juce::jlimit (0, kModRates - 1, i)];
}

juce::String modKindName (Modulator::Kind k)
{
    static const char* const n[] = { "LFO", "Random", "Steps", "Envelope follower" };
    return n[juce::jlimit (0, 3, (int) k)];
}

Modulator newModulator (Modulator::Kind k, const juce::String& name)
{
    Modulator m;
    m.kind = k;
    m.name = name;
    m.bipolar = k != Modulator::Kind::follower;
    if (k == Modulator::Kind::random) m.smooth = 0.2f;
    if (k == Modulator::Kind::steps) m.rate = 4;
    for (int i = 0; i < 16; ++i) m.steps.push_back (i % 4 == 0 ? 1.0f : i % 2 == 0 ? 0.5f : 0.2f);
    return m;
}

float modValue (const Modulator& m, double beat, double seconds, float level)
{
    if (! m.on) return 0;
    if (m.kind == Modulator::Kind::follower)
    {
        const float v = juce::jlimit (0.0f, 1.0f, level);
        return m.bipolar ? v * 2 - 1 : v;
    }
    const double rounds = (m.sync ? beat / modRateBeats (m.rate) : seconds * m.hz) + m.phase;
    const double whole = std::floor (rounds);
    const float x = (float) (rounds - whole);
    float v = 0;      // -1..1
    switch (m.kind)
    {
        case Modulator::Kind::lfo:
        {
            const auto shape = [&] (float t)
            {
                t -= std::floor (t);
                switch (m.shape)
                {
                    case 1: return 1 - 4 * std::abs (t - 0.5f);
                    case 2: return 2 * t - 1;
                    case 3: return 1 - 2 * t;
                    case 4: return t < 0.5f ? 1.0f : -1.0f;
                    default: return std::sin (juce::MathConstants<float>::twoPi * t);
                }
            };
            v = shape (x);
            // corners rounded by looking either side
            if (m.smooth > 0 && m.shape > 0)
            {
                float sum = 0;
                for (int k = -4; k <= 4; ++k) sum += shape (x + (float) k * 0.02f * m.smooth);
                v = sum / 9;
            }
            break;
        }
        case Modulator::Kind::random:
        {
            const auto at = [&] (double r) { return chanceOf ((juce::uint32) (juce::int64) r, m.id) * 2 - 1; };
            v = at (whole);
            if (m.smooth > 0 && x < m.smooth) v = at (whole - 1) + (v - at (whole - 1)) * eased (x / m.smooth);
            break;
        }
        case Modulator::Kind::steps:
        {
            const int n = (int) m.steps.size();
            if (n == 0) return 0;
            const float pos = x * (float) n;
            const int i = std::min (n - 1, (int) pos);
            const float part = pos - (float) i, now = m.steps[(size_t) i], before = m.steps[(size_t) ((i + n - 1) % n)];
            v = now;
            if (m.smooth > 0 && part < m.smooth) v = before + (now - before) * eased (part / m.smooth);
            v = v * 2 - 1;
            break;
        }
        case Modulator::Kind::follower: break;
    }
    return m.bipolar ? v : v * 0.5f + 0.5f;
}
}
