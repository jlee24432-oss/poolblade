#include "Engine/Chop.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <juce_dsp/juce_dsp.h>

namespace lb
{
namespace
{
float loudest (const AudioAsset& a, double from, double to)
{
    float m = 0;
    const auto k0 = (size_t) std::max (0.0, from * a.rate / AudioAsset::kPeakSize), k1 = (size_t) std::max (0.0, to * a.rate / AudioAsset::kPeakSize);
    for (size_t k = k0; k <= k1 && k * 2 + 1 < a.peaks.size(); ++k) m = std::max ({ m, -a.peaks[k * 2], a.peaks[k * 2 + 1] });
    return m;
}
}

double toQuiet (const AudioAsset& a, double seconds, double within)
{
    const int at = (int) (seconds * a.rate), reach = (int) (within * a.rate);
    int best = at;
    float least = 1e9f;
    // only backwards, so that nothing of an attack is lost
    for (int k = at; k >= std::max (0, at - reach); --k)
    {
        const float x = std::abs (a.get (0, k)) + std::abs (a.get (1, k));
        if (x < least * 0.98f)
        {
            least = x;
            best = k;
        }
    }
    return best / a.rate;
}

std::vector<double> cutsAtHits (const AudioAsset& a, double from, double to, float sensitivity)
{
    struct Hit
    {
        double at;
        float strength;
    };
    std::vector<Hit> hits;
    for (int o : a.onsets)
    {
        const double t = o / a.rate;
        if (t < from + 0.02 || t > to - 0.02) continue;
        const float before = loudest (a, t - 0.03, t - 0.008), after = loudest (a, t, t + 0.05);
        hits.push_back ({ t, after - 0.7f * before });
    }
    float top = 0;
    for (auto& h : hits) top = std::max (top, h.strength);
    const float need = top * 0.95f * (1 - juce::jlimit (0.0f, 1.0f, sensitivity));
    std::erase_if (hits, [need] (auto& h) { return h.strength < need; });
    if (hits.size() > (size_t) kMostCuts - 1)
    {
        std::nth_element (hits.begin(), hits.begin() + kMostCuts - 1, hits.end(), [] (auto& x, auto& y) { return x.strength > y.strength; });
        hits.resize ((size_t) kMostCuts - 1);
    }
    std::vector<double> out { from };
    for (auto& h : hits) out.push_back (toQuiet (a, h.at));
    std::sort (out.begin(), out.end());
    std::vector<double> apart;
    for (double t : out)
        if (apart.empty() || t - apart.back() > 0.03) apart.push_back (t);
    return apart;
}

std::vector<double> cutsAtBeats (double from, double to, double bpm, double beats)
{
    std::vector<double> out;
    if (! (bpm > 10) || ! (beats > 0)) return { from };
    const double step = beats * 60 / bpm;
    for (int i = 0; i < kMostCuts && from + i * step < to - 0.01; ++i) out.push_back (from + i * step);
    return out;
}

std::vector<double> cutsEqual (double from, double to, int parts)
{
    std::vector<double> out;
    parts = juce::jlimit (1, kMostCuts, parts);
    for (int i = 0; i < parts; ++i) out.push_back (from + (to - from) * i / parts);
    return out;
}

std::vector<Part> bestParts (const AudioAsset& a, double bpm, int most)
{
    std::vector<Part> out;
    if (! (bpm > 40) || a.seconds() < 2) return out;
    const double beat = 60 / bpm;
    // where the beats fall: the offset that the onsets agree on most
    double phase = 0;
    {
        double sx = 0, sy = 0;
        for (int o : a.onsets)
        {
            const double t = o / a.rate, w = loudest (a, t, t + 0.05), x = t / beat * juce::MathConstants<double>::twoPi;
            sx += w * std::cos (x);
            sy += w * std::sin (x);
        }
        phase = std::atan2 (sy, sx) / juce::MathConstants<double>::twoPi * beat;
        if (phase < 0) phase += beat;
        if (beat - phase < 0.02) phase = 0;
    }
    // what each beat is like: loudness and how bright, in quarters
    const int beats = (int) ((a.seconds() - phase) / beat);
    if (beats < 4) return out;
    constexpr int kParts = 4;
    struct Feel
    {
        std::array<float, kParts * 2> v {};
    };
    std::vector<Feel> feel ((size_t) beats);
    float top = 1e-6f;
    for (int b = 0; b < beats; ++b)
        for (int q = 0; q < kParts; ++q)
        {
            const auto i0 = (int) ((phase + (b + q / (double) kParts) * beat) * a.rate), i1 = (int) (i0 + beat * a.rate / kParts);
            double e = 0, d = 0;
            const int skip = std::max (1, (i1 - i0) / 800);
            for (int i = i0; i < i1; i += skip)
            {
                const float x = a.get (0, i) + a.get (1, i), y = a.get (0, i + 1) + a.get (1, i + 1);
                e += x * x;
                d += (y - x) * (y - x);
            }
            auto& f = feel[(size_t) b].v;
            f[(size_t) q] = (float) std::sqrt (e * skip / std::max (1, i1 - i0));
            f[(size_t) (kParts + q)] = e > 1e-9 ? (float) std::sqrt (d / e) : 0.0f;
            top = std::max (top, f[(size_t) q]);
        }
    const auto unlike = [&] (int x, int y)
    {
        if (x < 0 || y < 0 || x >= beats || y >= beats) return 0.5f;
        float s = 0;
        for (size_t q = 0; q < (size_t) kParts; ++q)
        {
            s += std::abs (feel[(size_t) x].v[q] - feel[(size_t) y].v[q]) / top;
            s += 0.5f * std::abs (feel[(size_t) x].v[kParts + q] - feel[(size_t) y].v[kParts + q]);
        }
        return std::min (1.0f, s / kParts);
    };
    std::vector<Part> all;
    for (int bars : { 1, 2, 4 })
        for (int b = 0; b + bars * 4 <= beats; ++b)
        {
            const int n = bars * 4;
            float energy = 0, steady = 0;
            for (int k = b; k < b + n; ++k)
            {
                for (size_t q = 0; q < (size_t) kParts; ++q) energy += feel[(size_t) k].v[q] / top / kParts;
                // the same again half-way through: a phrase that repeats
                if (k - b < n / 2) steady += 1 - unlike (k, k + n / 2);
            }
            energy /= (float) n;
            steady /= (float) (n / 2);
            const float seam = 1 - 0.5f * (unlike (b + n, b) + unlike (b + n - 1, b - 1));
            all.push_back ({ phase + b * beat, phase + (b + n) * beat, bars, juce::jlimit (0.0f, 1.0f, 0.45f * seam + 0.3f * std::sqrt (energy) + 0.25f * steady) });
        }
    std::stable_sort (all.begin(), all.end(), [] (auto& x, auto& y) { return x.score > y.score; });
    for (auto& p : all)
    {
        if ((int) out.size() >= most) break;
        bool near_ = false;
        for (auto& o : out) near_ = near_ || std::min (o.to, p.to) - std::max (o.from, p.from) > 0.5 * (p.to - p.from);
        if (! near_) out.push_back (p);
    }
    for (auto& p : out)
    {
        p.from = std::max (0.0, p.from);
        p.to = std::min (a.seconds(), p.to);
    }
    return out;
}

KeyGuess guessKey (const AudioAsset& a, double from, double to)
{
    KeyGuess g;
    constexpr int order = 14, N = 1 << order;
    const int i0 = (int) (from * a.rate), i1 = (int) std::min (to * a.rate, (double) a.length());
    if (i1 - i0 < N / 4) return g;
    juce::dsp::FFT fft (order);
    std::vector<float> d ((size_t) N * 2);
    std::array<double, 12> chroma {};
    const int step = std::max (N / 2, (i1 - i0) / 120);
    for (int at = i0; at < i1; at += step)
    {
        std::fill (d.begin(), d.end(), 0.0f);
        for (int i = 0; i < N && at + i < i1; ++i)
            d[(size_t) i] = (a.get (0, at + i) + a.get (1, at + i)) * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / N));
        fft.performFrequencyOnlyForwardTransform (d.data(), true);
        std::array<double, 12> here {};
        double sum = 0;
        for (int b = 2; b < N / 2; ++b)
        {
            const double hz = b * a.rate / N;
            if (hz < 60 || hz > 2000) continue;
            // peaks only: noise belongs to no key
            if (d[(size_t) b] <= d[(size_t) b - 1] || d[(size_t) b] < d[(size_t) b + 1]) continue;
            const int key = ((int) std::lround (69 + 12 * std::log2 (hz / 440)) % 12 + 12) % 12;
            here[(size_t) key] += std::sqrt (d[(size_t) b]);
            sum += std::sqrt (d[(size_t) b]);
        }
        if (sum > 0)
            for (size_t k = 0; k < 12; ++k) chroma[k] += here[k] / sum;
    }
    // how well each key's scale explains it (Krumhansl and Kessler's measured profiles)
    static constexpr double major[] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static constexpr double minor[] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    const auto match = [&] (const double* p, int root)
    {
        double mx = 0, my = 0, sxy = 0, sxx = 0, syy = 0;
        for (int k = 0; k < 12; ++k)
        {
            mx += p[k] / 12;
            my += chroma[(size_t) k] / 12;
        }
        for (int k = 0; k < 12; ++k)
        {
            const double x = p[k] - mx, y = chroma[(size_t) ((k + root) % 12)] - my;
            sxy += x * y;
            sxx += x * x;
            syy += y * y;
        }
        return syy > 0 ? sxy / std::sqrt (sxx * syy) : 0.0;
    };
    double best = 0, second = 0;
    for (int root = 0; root < 12; ++root)
        for (bool m : { false, true })
        {
            const double s = match (m ? minor : major, root);
            if (s > best)
            {
                second = best;
                best = s;
                g.key = root;
                g.minor = m;
            }
            else
                second = std::max (second, s);
        }
    g.sure = (float) juce::jlimit (0.0, 1.0, (best - second) * 5);
    if (best < 0.35) g.key = -1;
    return g;
}

bool keysFit (int a, bool aMinor, int b, bool bMinor)
{
    if (a < 0 || b < 0) return true;
    // each minor as its relative major
    const int x = aMinor ? (a + 3) % 12 : a, y = bMinor ? (b + 3) % 12 : b;
    const int d = (x - y + 12) % 12;
    return d == 0 || d == 5 || d == 7;
}
}
