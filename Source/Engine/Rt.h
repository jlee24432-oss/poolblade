// Real-time building blocks: queues, delay lines, smoothing, filters. Nothing here allocates after prepare.
#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include "Engine/Simd.h"
#include <cmath>
#include <vector>

namespace lb
{
inline constexpr int kMaxBlock = 512;      // the most one graph pass renders

// One producer, one consumer, no locks.
template <typename T, size_t N>
class SpscQueue
{
    static_assert ((N & (N - 1)) == 0, "size must be a power of two");

public:
    bool push (const T& v)
    {
        const auto h = head.load (std::memory_order_relaxed);
        if (h - tail.load (std::memory_order_acquire) >= N) return false;
        items[h & (N - 1)] = v;
        head.store (h + 1, std::memory_order_release);
        return true;
    }
    bool pop (T& v)
    {
        const auto t = tail.load (std::memory_order_relaxed);
        if (t == head.load (std::memory_order_acquire)) return false;
        v = items[t & (N - 1)];
        tail.store (t + 1, std::memory_order_release);
        return true;
    }
    size_t space() const { return N - (head.load (std::memory_order_acquire) - tail.load (std::memory_order_acquire)); }

private:
    std::array<T, N> items {};
    alignas (64) std::atomic<size_t> head { 0 };
    alignas (64) std::atomic<size_t> tail { 0 };
};

struct DelayLine
{
    juce::AudioBuffer<float> data;
    int size = 0, write = 0, delay = 0;

    void prepare (int maxDelay)
    {
        size = juce::nextPowerOfTwo (std::max (1, maxDelay) + kMaxBlock);
        data.setSize (2, size);
        data.clear();
        write = 0;
    }
    void clear() { data.clear(); }
    // adds src, delayed, into dst
    void addTo (juce::AudioBuffer<float>& dst, const float* l, const float* r, int n)
    {
        const int mask = size - 1;
        const float* in[2] = { l, r };
        // in stretches that neither the writing nor the reading place has to wrap in, and that do not overtake the delay
        for (int done = 0; done < n;)
        {
            const int w = write & mask, rd = (write - delay) & mask;
            const int m = std::min ({ n - done, size - w, size - rd, std::max (1, delay) });
            for (int c = 0; c < 2; ++c)
            {
                auto* d = data.getWritePointer (c);
                juce::FloatVectorOperations::copy (d + w, in[c] + done, m);
                juce::FloatVectorOperations::add (dst.getWritePointer (c) + done, d + rd, m);
            }
            write = (write + m) & mask;
            done += m;
        }
    }
};

struct Smooth
{
    float now = 0, target = 0, coef = 0.005f;
    void prepare (double rate, double ms = 5) { coef = 1.0f - (float) std::exp (-1.0 / (rate * ms * 0.001)); }
    void snap (float v) { now = target = v; }
    float next()
    {
        now += coef * (target - now);
        if (std::abs (target - now) < 1e-6f) now = target;
        return now;
    }
    bool settled() const { return now == target; }
};

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1[2] {}, z2[2] {};
    float run (float x, int ch)
    {
        const double y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return (float) y;
    }
    // both channels at once
    void runStereo (float* l, float* r, int n)
    {
        const __m128d vb0 = _mm_set1_pd (b0), vb1 = _mm_set1_pd (b1), vb2 = _mm_set1_pd (b2), va1 = _mm_set1_pd (a1), va2 = _mm_set1_pd (a2);
        __m128d s1 = _mm_loadu_pd (z1), s2 = _mm_loadu_pd (z2);
        for (int i = 0; i < n; ++i)
        {
            const __m128d x = _mm_cvtps_pd (_mm_unpacklo_ps (_mm_load_ss (l + i), _mm_load_ss (r + i)));
            const __m128d y = _mm_add_pd (_mm_mul_pd (vb0, x), s1);
            s1 = _mm_add_pd (_mm_sub_pd (_mm_mul_pd (vb1, x), _mm_mul_pd (va1, y)), s2);
            s2 = _mm_sub_pd (_mm_mul_pd (vb2, x), _mm_mul_pd (va2, y));
            const __m128 out = _mm_cvtpd_ps (y);
            _mm_store_ss (l + i, out);
            _mm_store_ss (r + i, _mm_shuffle_ps (out, out, 1));
        }
        _mm_storeu_pd (z1, s1);
        _mm_storeu_pd (z2, s2);
    }
    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
    void set (double nb0, double nb1, double nb2, double a0, double na1, double na2)
    {
        b0 = nb0 / a0;
        b1 = nb1 / a0;
        b2 = nb2 / a0;
        a1 = na1 / a0;
        a2 = na2 / a0;
    }
    void identity()
    {
        b0 = 1;
        b1 = b2 = a1 = a2 = 0;
    }
    static double omega (double f, double rate) { return juce::MathConstants<double>::twoPi * juce::jlimit (5.0, rate * 0.49, f) / rate; }
    void lowPass (double f, double q, double rate)
    {
        const double w = omega (f, rate), c = std::cos (w), a = std::sin (w) / (2 * q);
        set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + a, -2 * c, 1 - a);
    }
    void highPass (double f, double q, double rate)
    {
        const double w = omega (f, rate), c = std::cos (w), a = std::sin (w) / (2 * q);
        set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + a, -2 * c, 1 - a);
    }
    void bell (double f, double q, double db, double rate)
    {
        const double A = std::pow (10.0, db / 40), w = omega (f, rate), c = std::cos (w), a = std::sin (w) / (2 * q);
        set (1 + a * A, -2 * c, 1 - a * A, 1 + a / A, -2 * c, 1 - a / A);
    }
    void shelf (bool high, double f, double db, double rate)
    {
        const double A = std::pow (10.0, db / 40), w = omega (f, rate), c = std::cos (w), s = high ? -1.0 : 1.0;
        const double a = std::sin (w) * std::sqrt (0.5), k = 2 * std::sqrt (A) * a;
        set (A * ((A + 1) - s * (A - 1) * c + k), s * 2 * A * ((A - 1) - s * (A + 1) * c), A * ((A + 1) - s * (A - 1) * c - k), (A + 1) + s * (A - 1) * c + k,
             -s * 2 * ((A - 1) + s * (A + 1) * c), (A + 1) + s * (A - 1) * c - k);
    }
};

// Zero-delay state variable filter
struct Svf
{
    float s1 = 0, s2 = 0, g = 0.1f, k = 1, a1 = 1, a2 = 0, a3 = 0;
    void set (float f, float res, double rate)
    {
        g = (float) std::tan (juce::MathConstants<double>::pi * juce::jlimit (10.0, rate * 0.45, (double) f) / rate);
        k = 2.0f - 1.96f * juce::jlimit (0.0f, 1.0f, res);
        a1 = 1 / (1 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    // low, band, high
    std::array<float, 3> run (float x)
    {
        const float v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2 * v1 - s1;
        s2 = 2 * v2 - s2;
        return { v2, v1, x - k * v1 - v2 };
    }
    void reset() { s1 = s2 = 0; }
};

inline float dbToGain (float db)
{
    return std::pow (10.0f, db * 0.05f);
}
inline float gainToDb (float g)
{
    return 20.0f * std::log10 (std::max (g, 1e-6f));
}
}
