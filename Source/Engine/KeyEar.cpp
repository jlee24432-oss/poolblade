#include "Engine/KeyEar.h"
#include <cmath>
#include <juce_dsp/juce_dsp.h>

namespace lb
{
KeyFeel keyFeel (const AudioAsset& a, double from, double to, float* tuning)
{
    KeyFeel out {};
    constexpr int order = 14, N = 1 << order;
    if (a.stream || a.length() < N) return out;
    if (to <= from) to = a.seconds();
    const int i0 = (int) (from * a.rate), i1 = (int) std::min (to * a.rate, (double) a.length());
    juce::dsp::FFT fft (order);
    std::vector<float> d ((size_t) N * 2), window ((size_t) N), mag ((size_t) N / 2);
    for (int i = 0; i < N; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / N);
    struct Peak
    {
        float pitch, size;
        int band;
    };
    std::vector<std::vector<Peak>> frames;
    double tuneRe = 0, tuneIm = 0;
    const int step = std::max (N / 2, (i1 - i0) / 500);
    for (int at = i0; at + N <= i1; at += step)
    {
        for (int i = 0; i < N; ++i) d[(size_t) i] = (a.get (0, at + i) + a.get (1, at + i)) * window[(size_t) i];
        std::fill (d.begin() + N, d.end(), 0.0f);
        fft.performFrequencyOnlyForwardTransform (d.data(), true);
        std::copy (d.begin(), d.begin() + N / 2, mag.begin());
        std::vector<Peak> peaks;
        for (int b = 8; b < N / 2 - 12; ++b)
        {
            const double hz0 = b * a.rate / N;
            if (hz0 < 40) continue;
            if (hz0 > 3500) break;
            const float m = mag[(size_t) b];
            if (m <= mag[(size_t) b - 1] || m < mag[(size_t) b + 1] || m < 1e-4f) continue;
            // stands out from what is round it, so that drums and noise count for little
            float round = 0;
            for (int k = -10; k <= 10; ++k) round += mag[(size_t) (b + k)];
            round /= 21;
            if (m < round * 2.2f) continue;
            const double l = std::log (mag[(size_t) b - 1] + 1e-9), c = std::log (m + 1e-9), r = std::log (mag[(size_t) b + 1] + 1e-9);
            const double off = juce::jlimit (-0.5, 0.5, 0.5 * (l - r) / (l - 2 * c + r - 1e-12));
            const double pitch = 69 + 12 * std::log2 ((b + off) * a.rate / N / 440);
            const float size = std::sqrt (m - round);
            peaks.push_back ({ (float) pitch, size, hz0 < 200 ? 0 : hz0 < 800 ? 1 : 2 });
            if (hz0 > 150)
            {
                tuneRe += size * std::cos (juce::MathConstants<double>::twoPi * pitch);
                tuneIm += size * std::sin (juce::MathConstants<double>::twoPi * pitch);
            }
        }
        frames.push_back (std::move (peaks));
    }
    // a recording that is a little sharp or flat as a whole
    const float tune = (float) (std::atan2 (tuneIm, tuneRe) / juce::MathConstants<double>::twoPi);
    if (tuning != nullptr) *tuning = tune;
    for (auto& f : frames)
    {
        KeyFeel here {};
        float sum[kKeyBands] {};
        for (auto& p : f)
        {
            const float x = p.pitch - tune, near_ = std::round (x), w = 1 - 2 * std::abs (x - near_);
            if (w <= 0.1f) continue;
            here[(size_t) (p.band * 12 + (((int) near_ % 12) + 12) % 12)] += p.size * w;
            sum[p.band] += p.size * w;
        }
        for (int b = 0; b < kKeyBands; ++b)
            if (sum[b] > 0)
            {
                // loud parts say more, but not all
                const float w = std::pow (sum[b], -0.5f);
                for (int k = 0; k < 12; ++k) out[(size_t) (b * 12 + k)] += here[(size_t) (b * 12 + k)] * w;
            }
    }
    for (int b = 0; b < kKeyBands; ++b)
    {
        float sum = 0;
        for (int k = 0; k < 12; ++k) sum += out[(size_t) (b * 12 + k)];
        if (sum > 0)
            for (int k = 0; k < 12; ++k) out[(size_t) (b * 12 + k)] /= sum;
    }
    return out;
}

namespace
{
// Fitted to about 900 songs whose keys a DJ program had named: sixteen units that see the notes from every root in turn.
constexpr int kUnits = 16, kIn = 72;
constexpr double kWeights[] = {
#include "Engine/KeyWeights.inc"
};
static_assert (sizeof (kWeights) / sizeof (double) == (size_t) (kUnits * (kIn + 1) + 2 * kUnits + 2 * kIn + 2));
}

HeardKey keyFrom (const KeyFeel& x)
{
    HeardKey out;
    float any = 0;
    for (float v : x) any += v;
    if (! (any > 0.5f)) return out;
    std::array<double, 24> score {};
    const double *units = kWeights, *outs = units + kUnits * (kIn + 1), *straight = outs + 2 * kUnits;
    for (int root = 0; root < 12; ++root)
    {
        float in[kIn];
        for (int b = 0; b < kKeyBands; ++b)
            for (int k = 0; k < 12; ++k)
            {
                const float v = x[(size_t) (b * 12 + (k + root) % 12)];
                in[b * 12 + k] = v * 12 - 1;
                in[36 + b * 12 + k] = std::sqrt (std::max (0.0f, v) * 12) - 1;
            }
        float h[kUnits];
        for (int u = 0; u < kUnits; ++u)
        {
            double s = units[u * (kIn + 1) + kIn];
            for (int j = 0; j < kIn; ++j) s += units[u * (kIn + 1) + j] * in[j];
            h[u] = (float) std::max (0.0, s);
        }
        for (int m = 0; m < 2; ++m)
        {
            double s = straight[2 * kIn + m];
            for (int u = 0; u < kUnits; ++u) s += outs[m * kUnits + u] * h[u];
            for (int j = 0; j < kIn; ++j) s += straight[m * kIn + j] * in[j];
            score[(size_t) (root * 2 + m)] = s;
        }
    }
    int best = 0, next = -1;
    for (int i = 1; i < 24; ++i)
        if (score[(size_t) i] > score[(size_t) best]) best = i;
    double sum = 0;
    for (int i = 0; i < 24; ++i)
    {
        sum += std::exp (score[(size_t) i] - score[(size_t) best]);
        if (i != best && (next < 0 || score[(size_t) i] > score[(size_t) next])) next = i;
    }
    out.key = best / 2;
    out.minor = best % 2 == 1;
    out.second = next / 2;
    out.secondMinor = next % 2 == 1;
    out.sure = (float) (1 / sum);
    return out;
}

HeardKey hearKey (const AudioAsset& a)
{
    return keyFrom (keyFeel (a));
}
}