#include "Core/Velocity.h"
#include <algorithm>
#include <cmath>

namespace lb
{
namespace
{
constexpr float kLeast = 1.0f / 127;

float hold (float v)
{
    return juce::jlimit (kLeast, 1.0f, v);
}
}

float chanceOf (juce::uint32 seed, juce::uint32 salt)
{
    auto h = seed * 2654435761u ^ salt * 668265263u;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    h *= 3266489917u;
    h ^= h >> 16;
    return (float) (h & 0xffffff) / (float) 0x1000000;
}

float shapedVelocity (const VelocityShape& s, float v)
{
    if (! s.on) return v;
    if (s.mode == 2) return hold (s.outHigh);
    const float low = s.lowest, high = std::min (1.0f, low + std::max (0.001f, s.range));
    if (s.mode == 1 && (v < low - 1e-4f || v > high + 1e-4f)) return -1;
    float x = juce::jlimit (0.0f, 1.0f, (v - low) / std::max (0.001f, high - low));
    // drive bends all of it up or down, compand pushes both halves towards the ends or the middle
    x = std::pow (x, std::exp2 (-2.5f * s.drive));
    if (s.compand != 0)
    {
        const float d = 2 * x - 1, e = std::exp2 (-2.0f * s.compand);
        x = 0.5f + 0.5f * std::copysign (std::pow (std::abs (d), e), d);
    }
    return hold (s.outLow + x * (s.outHigh - s.outLow));
}

bool shapeVelocity (const VelocityShape& s, float& v, juce::uint32 seed)
{
    if (! s.on) return true;
    const float r = shapedVelocity (s, v);
    if (r < 0) return false;
    v = hold (r + (chanceOf (seed, 77) * 2 - 1) * s.random);
    return true;
}

void velocitySet (std::vector<Note>& l, const NoteFilter& chosen, float value)
{
    for (auto& n : l)
        if (chosen (n)) n.velocity = hold (value);
}

void velocityAdd (std::vector<Note>& l, const NoteFilter& chosen, float by)
{
    for (auto& n : l)
        if (chosen (n)) n.velocity = hold (n.velocity + by);
}

void velocityScale (std::vector<Note>& l, const NoteFilter& chosen, float by)
{
    float sum = 0;
    int count = 0;
    for (auto& n : l)
        if (chosen (n))
        {
            sum += n.velocity;
            ++count;
        }
    if (count == 0) return;
    const float mean = sum / (float) count;
    for (auto& n : l)
        if (chosen (n)) n.velocity = hold (mean + (n.velocity - mean) * by);
}

void velocityRandom (std::vector<Note>& l, const NoteFilter& chosen, float amount, juce::uint32 seed)
{
    juce::uint32 i = 0;
    for (auto& n : l)
        if (++i; chosen (n)) n.velocity = hold (n.velocity + (chanceOf (seed, i) * 2 - 1) * amount);
}

void velocityRamp (std::vector<Note>& l, const NoteFilter& chosen, float from, float to)
{
    Tick a = kMaxTick, b = -1;
    for (auto& n : l)
        if (chosen (n))
        {
            a = std::min (a, n.start);
            b = std::max (b, n.start);
        }
    for (auto& n : l)
        if (chosen (n)) n.velocity = hold (b > a ? from + (to - from) * (float) (n.start - a) / (float) (b - a) : from);
}
}
