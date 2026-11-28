// The memory of what was heard. Hearing it is the system's own business: Loopback_win.cpp.
#include "Host/Loopback.h"

namespace lb
{
// ================================================================ memory
SoundMemory::SoundMemory (double seconds) : size ((int) (seconds * kRate) / 256 * 256) {}

void SoundMemory::clear()
{
    const std::lock_guard l (lock);
    total = lastSound = 0;
    peak = 0;
}

juce::int64 SoundMemory::end() const
{
    const std::lock_guard l (lock);
    return total;
}
juce::int64 SoundMemory::start() const
{
    const std::lock_guard l (lock);
    return std::max<juce::int64> (0, total - size + kRate / 10);      // the oldest is about to go
}
juce::int64 SoundMemory::quietFor() const
{
    const std::lock_guard l (lock);
    return total - lastSound;
}

void SoundMemory::add (const float* x, int n)
{
    const std::lock_guard l (lock);
    if (ring.empty())
    {
        ring.assign ((size_t) size * 2, 0.0f);
        coarse.assign ((size_t) size / 256 * 2, 0.0f);
    }
    float top = 0;
    for (int i = 0; i < n; ++i, ++total)
    {
        const auto at = (size_t) (total % size);
        const float a = x != nullptr ? x[i * 2] : 0.0f, b = x != nullptr ? x[i * 2 + 1] : 0.0f, m = 0.5f * (a + b);
        ring[at * 2] = a;
        ring[at * 2 + 1] = b;
        auto &lo = coarse[at / 256 * 2], &hi = coarse[at / 256 * 2 + 1];
        if (at % 256 == 0) lo = hi = 0;
        lo = std::min (lo, m);
        hi = std::max (hi, m);
        const float p = std::max (std::abs (a), std::abs (b));
        top = std::max (top, p);
        if (p > 0.0005f) lastSound = total + 1;
    }
    if (top > peak) peak = top;
}

juce::AudioBuffer<float> SoundMemory::get (juce::int64 from, juce::int64 to) const
{
    const std::lock_guard l (lock);
    from = std::max (from, std::max<juce::int64> (0, total - size));
    to = std::min (to, total);
    juce::AudioBuffer<float> out (2, (int) std::max<juce::int64> (0, to - from));
    for (int i = 0; i < out.getNumSamples(); ++i)
    {
        const auto at = (size_t) ((from + i) % size);
        out.setSample (0, i, ring[at * 2]);
        out.setSample (1, i, ring[at * 2 + 1]);
    }
    return out;
}

void SoundMemory::peaks (juce::int64 from, juce::int64 to, std::vector<float>& out, int count) const
{
    const std::lock_guard l (lock);
    out.assign ((size_t) std::max (0, count) * 2, 0.0f);
    if (ring.empty() || to <= from) return;
    const juce::int64 oldest = std::max<juce::int64> (0, total - size);
    for (int k = 0; k < count; ++k)
    {
        const juce::int64 a = from + (to - from) * k / count, b = std::max (a + 1, from + (to - from) * (k + 1) / count);
        float lo = 0, hi = 0;
        for (juce::int64 i = std::max (a, oldest) / 256; i <= (std::min (b, total) - 1) / 256 && i >= 0; ++i)
        {
            const auto at = (size_t) (i % (size / 256));
            lo = std::min (lo, coarse[at * 2]);
            hi = std::max (hi, coarse[at * 2 + 1]);
        }
        out[(size_t) k * 2] = lo;
        out[(size_t) k * 2 + 1] = hi;
    }
}
}
