#include "Engine/Transcribe.h"
#include "Engine/Assets.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <juce_dsp/juce_dsp.h>
#include <numeric>

namespace lb
{
namespace
{
constexpr double kRate = 22050;
constexpr int kHop = 128;      // onsets: 5.8 ms

double keyHz (double key)
{
    return 440 * std::exp2 ((key - 69) / 12);
}

struct Stopped
{
};

struct Job
{
    std::vector<float> x;      // mono, at kRate
    float loudest = 0;
    const ListenOptions& o;
    void at (float p) const
    {
        if (o.progress && ! o.progress (p)) throw Stopped();
    }
};

// Magnitudes of one windowed frame centred on a sample.
class Spectrum
{
public:
    Spectrum (int order, int windowLength) : size (1 << order), fft (order), window ((size_t) windowLength), data ((size_t) size * 2)
    {
        for (int i = 0; i < windowLength; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * ((float) i + 0.5f) / (float) windowLength);
    }
    void run (const std::vector<float>& x, juce::int64 centre, std::vector<float>& mag)
    {
        std::fill (data.begin(), data.end(), 0.0f);
        const auto n = (juce::int64) window.size(), from = centre - n / 2;
        for (juce::int64 i = 0; i < n; ++i)
            if (from + i >= 0 && from + i < (juce::int64) x.size()) data[(size_t) i] = x[(size_t) (from + i)] * window[(size_t) i];
        fft.performFrequencyOnlyForwardTransform (data.data(), true);
        mag.resize ((size_t) size / 2);
        const float scale = 4.0f / (float) n;      // a sine of 1 reads 1
        for (size_t i = 0; i < mag.size(); ++i) mag[i] = data[i] * scale;
    }
    const int size;

private:
    juce::dsp::FFT fft;
    std::vector<float> window, data;
};

// ---------------------------------------------------------------- where things are struck
struct Bands
{
    int frames = 0;
    std::array<std::vector<float>, 3> energy;      // low, middle, high
};

Bands bands (const Job& j)
{
    Bands b;
    b.frames = (int) (j.x.size() / kHop) + 1;
    Spectrum s (9, 512);
    std::vector<float> mag;
    for (auto& e : b.energy) e.resize ((size_t) b.frames);
    const auto bin = [&] (double hz) { return (int) (hz * s.size / kRate + 0.5); };
    const int edges[3][2] = { { 1, bin (170) }, { bin (300), bin (2600) }, { bin (5200), bin (10800) } };
    for (int f = 0; f < b.frames; ++f)
    {
        if (f % 512 == 0) j.at (0.3f * (float) f / (float) b.frames);
        s.run (j.x, (juce::int64) f * kHop, mag);
        for (size_t k = 0; k < 3; ++k)
        {
            float sum = 0;
            for (int i = edges[k][0]; i <= edges[k][1]; ++i) sum += mag[(size_t) i] * mag[(size_t) i];
            b.energy[k][(size_t) f] = sum;
        }
    }
    return b;
}

// Frames where the energy jumps. floor is relative to the loudest.
std::vector<int> jumps (const std::vector<float>& e, float floor, float ratio, int apart)
{
    const int n = (int) e.size();
    const float top = n > 0 ? *std::max_element (e.begin(), e.end()) : 0;
    std::vector<float> rise ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        float before = 0;
        for (int k = 3; k <= 6; ++k) before = std::max (before, i >= k ? e[(size_t) (i - k)] : 0.0f);
        const float now = e[(size_t) i];
        if (now > top * floor && now > before * ratio) rise[(size_t) i] = std::log ((now + top * 1e-6f) / (before + top * 1e-6f));
    }
    std::vector<int> out;
    for (int i = 0; i < n; ++i)
    {
        if (rise[(size_t) i] <= 0) continue;
        bool best = true;
        for (int k = std::max (0, i - 4); k <= std::min (n - 1, i + 4); ++k)
            best = best && (rise[(size_t) k] < rise[(size_t) i] || (rise[(size_t) k] == rise[(size_t) i] && k >= i));
        if (best && (out.empty() || i - out.back() >= apart)) out.push_back (i);
    }
    return out;
}

// The first sample that is properly louder than what came before, near a frame.
double exactStart (const Job& j, int frame)
{
    const auto n = (juce::int64) j.x.size();
    const juce::int64 from = std::max<juce::int64> (0, (juce::int64) frame * kHop - 3 * kHop), to = std::min (n, (juce::int64) frame * kHop + 2 * kHop);
    float quiet = 0, loud = 0;
    for (auto i = std::max<juce::int64> (0, from - 256); i < from; ++i) quiet = std::max (quiet, std::abs (j.x[(size_t) i]));
    for (auto i = from; i < to; ++i) loud = std::max (loud, std::abs (j.x[(size_t) i]));
    const float limit = std::max (quiet * 1.3f, loud * 0.2f);
    if (limit >= loud) return (double) frame * kHop / kRate;
    for (auto i = from; i < to; ++i)
        if (std::abs (j.x[(size_t) i]) > limit) return (double) i / kRate;
    return (double) frame * kHop / kRate;
}

float loudness (float level, float loudest)
{
    const float db = 20 * std::log10 (std::max (1e-6f, level / std::max (1e-6f, loudest)));
    return juce::jlimit (0.08f, 1.0f, 1 + db / 40);
}

// ---------------------------------------------------------------- drums
std::vector<HeardNote> drums (const Job& j)
{
    const auto b = bands (j);
    const auto& low = b.energy[0];
    const auto& mid = b.energy[1];
    const auto& high = b.energy[2];
    const auto topOf = [] (const std::vector<float>& v) { return std::max (1e-12f, *std::max_element (v.begin(), v.end())); };
    const float topLow = topOf (low), topMid = topOf (mid), topHigh = topOf (high), top = std::max ({ topLow, topMid, topHigh });
    const float sense = std::exp2 ((0.5f - j.o.sensitivity) * 4);      // 4 .. 1/4
    struct Strike
    {
        int frame;
        bool band[3];
    };
    std::vector<Strike> strikes;
    for (int k = 0; k < 3; ++k)
    {
        const float own = k == 0 ? topLow : k == 1 ? topMid : topHigh;
        if (own < top * 1e-5f) continue;
        const float floor = (k == 2 ? 0.004f : 0.02f) * sense;
        for (int f : jumps (b.energy[(size_t) k], floor, k == 2 ? 2.5f : 3.0f, 7))
        {
            auto it = std::find_if (strikes.begin(), strikes.end(), [f] (auto& s) { return std::abs (s.frame - f) <= 4; });
            if (it == strikes.end())
            {
                strikes.push_back ({ f, {} });
                it = strikes.end() - 1;
            }
            it->band[k] = true;
            it->frame = std::min (it->frame, f);
        }
    }
    std::sort (strikes.begin(), strikes.end(), [] (auto& a, auto& c) { return a.frame < c.frame; });
    const auto most = [&] (const std::vector<float>& e, int from, int to)
    {
        float m = 0;
        for (int i = std::max (0, from); i <= std::min (b.frames - 1, to); ++i) m = std::max (m, e[(size_t) i]);
        return m;
    };
    std::vector<HeardNote> out;
    const float maxLow = std::sqrt (topLow), maxMid = std::sqrt (topMid), maxHigh = std::sqrt (topHigh);
    for (size_t i = 0; i < strikes.size(); ++i)
    {
        const auto& s = strikes[i];
        const int f = s.frame, next = i + 1 < strikes.size() ? strikes[i + 1].frame : b.frames;
        const int until = std::min (f + 8, std::max (f + 3, next - 2));
        const float l = most (low, f, until), m = most (mid, f, until), h = most (high, f, until);
        // a click at the front of a kick is over at once; a snare's noise goes on
        const int late = std::min (f + 7, std::max (f + 3, next - 2));
        const float midLate = most (mid, late, late + 2), highLate = most (high, late, late + 2);
        const double start = exactStart (j, f);
        const bool kick = s.band[0] && l > topLow * 0.04f * sense && l > m * 0.4f && (! s.band[1] || l > m * 8 || l > topLow * 0.2f);
        const bool snare = s.band[1] && m > topMid * 0.06f * sense && midLate > m * 0.03f && m > h * 0.15f && (! kick || m > l * 0.12f);
        const bool hat = s.band[2] && ! snare && h > topHigh * 0.01f * sense && h > m * 0.4f;
        if (kick) out.push_back ({ start, 0.1, heardKick, loudness (std::sqrt (l), maxLow) });
        if (snare) out.push_back ({ start, 0.1, heardSnare, loudness (std::sqrt (m), maxMid) });
        if (hat)
        {
            const int tail = f + 20;      // 116 ms on
            const bool open = tail < next && most (high, tail, tail + 3) > h * 0.02f && highLate > h * 0.1f;
            out.push_back ({ start, open ? 0.25 : 0.06, open ? heardOpenHat : heardClosedHat, loudness (std::sqrt (h), maxHigh) });
        }
        // something was struck that fits none of them: what it has most of
        if (! kick && ! snare && ! hat)
        {
            const float a = l / topLow, c = m / topMid, d = h / topHigh;
            if (std::max ({ a, c, d }) < 0.15f * sense) continue;
            const int key = a >= c && a >= d ? heardKick : c >= d ? heardSnare : heardClosedHat;
            out.push_back ({ start, 0.1, key, loudness (std::sqrt (std::max ({ a, c, d })), 1) });
        }
    }
    return out;
}

// ---------------------------------------------------------------- one note at a time
constexpr int kPitchHop = 220;      // 10 ms

struct Pitch
{
    float key = 0;      // 0: none
    float level = 0;
    float clear = 1;      // 0 is a perfect tone
};

// How far the sound is from repeating itself after every lag; the first deep dip is the pitch.
std::vector<Pitch> pitches (const Job& j, float from, float span)
{
    const int maxLag = (int) (kRate / keyHz (j.o.lowest)) + 2, minLag = std::max (3, (int) (kRate / keyHz (j.o.highest)) - 1);
    const int w = 1024, n = (int) (j.x.size() / kPitchHop) + 1;
    std::vector<Pitch> out ((size_t) n);
    std::vector<float> seg ((size_t) (w + maxLag + 2)), d ((size_t) maxLag + 2);
    for (int f = 0; f < n; ++f)
    {
        if (f % 64 == 0) j.at (from + span * (float) f / (float) n);
        const int start = f * kPitchHop - (w + maxLag / 2) / 2;
        float power = 0;
        for (size_t i = 0; i < seg.size(); ++i)
        {
            const int k = start + (int) i;
            seg[i] = k >= 0 && k < (int) j.x.size() ? j.x[(size_t) k] : 0.0f;
        }
        for (int i = 0; i < w; ++i) power += seg[(size_t) i] * seg[(size_t) i];
        auto& p = out[(size_t) f];
        p.level = std::sqrt (power / (float) w);
        if (p.level < 0.0008f || p.level < j.loudest * 0.008f) continue;
        float sum = 0;
        d[0] = 1;
        for (int lag = 1; lag <= maxLag + 1; ++lag)
        {
            float s = 0;
            const float *a = seg.data(), *b = seg.data() + lag;
            for (int i = 0; i < w; ++i)
            {
                const float e = a[i] - b[i];
                s += e * e;
            }
            sum += s;
            d[(size_t) lag] = sum > 0 ? s * (float) lag / sum : 1.0f;
        }
        int best = -1;
        for (int lag = minLag; lag <= maxLag; ++lag)
            if (d[(size_t) lag] < 0.14f)
            {
                while (lag + 1 <= maxLag && d[(size_t) lag + 1] < d[(size_t) lag]) ++lag;
                best = lag;
                break;
            }
        if (best < 0)
        {
            best = minLag;
            for (int lag = minLag; lag <= maxLag; ++lag)
                if (d[(size_t) lag] < d[(size_t) best]) best = lag;
        }
        p.clear = d[(size_t) best];
        if (p.clear > 0.2f + 0.2f * j.o.sensitivity) continue;
        const float a = d[(size_t) best - 1], c = d[(size_t) best], e = d[(size_t) best + 1], bottom = a - 2 * c + e;
        const double lag = best + (bottom > 1e-9f ? juce::jlimit (-0.5f, 0.5f, 0.5f * (a - e) / bottom) : 0.0f);
        p.key = (float) (69 + 12 * std::log2 (kRate / lag / 440));
    }
    return out;
}

// Struck again on the same pitch: places where the level jumps.
std::vector<double> attacks (const Job& j)
{
    const int n = (int) (j.x.size() / kHop) + 1;
    std::vector<float> e ((size_t) n);
    for (int f = 0; f < n; ++f)
    {
        float s = 0;
        for (int i = f * kHop - kHop; i < f * kHop + kHop; ++i)
            if (i >= 0 && i < (int) j.x.size()) s += j.x[(size_t) i] * j.x[(size_t) i];
        e[(size_t) f] = s;
    }
    std::vector<double> out;
    for (int f : jumps (e, 0.003f, 1.9f, 8)) out.push_back (exactStart (j, f));
    return out;
}

std::vector<HeardNote> melody (const Job& j, const std::vector<Pitch>& p)
{
    const int n = (int) p.size();
    // steady first: the middle one of five
    std::vector<int> key ((size_t) n, -1);
    for (int f = 0; f < n; ++f)
    {
        std::vector<float> near;
        for (int k = std::max (0, f - 2); k <= std::min (n - 1, f + 2); ++k)
            if (p[(size_t) k].key > 0) near.push_back (p[(size_t) k].key);
        if (p[(size_t) f].key <= 0 && near.size() < 4) continue;
        if (near.empty()) continue;
        std::nth_element (near.begin(), near.begin() + (std::ptrdiff_t) near.size() / 2, near.end());
        key[(size_t) f] = (int) std::lround (near[near.size() / 2]);
    }
    const auto hits = attacks (j);
    std::vector<HeardNote> out;
    const double hop = kPitchHop / kRate;
    const int least = (int) std::ceil (0.05 / hop);
    for (int f = 0; f < n;)
    {
        if (key[(size_t) f] < 0)
        {
            ++f;
            continue;
        }
        // a note goes on through wobbles shorter than 40 ms, and no further than a semitone
        const int k = key[(size_t) f];
        int end = f + 1, same = 1;
        while (end < n)
        {
            if (key[(size_t) end] == k)
            {
                ++end;
                ++same;
                continue;
            }
            int gap = 0;
            while (end + gap < n && gap < 5 && key[(size_t) (end + gap)] != k && (key[(size_t) (end + gap)] < 0 || std::abs (key[(size_t) (end + gap)] - k) <= 1)) ++gap;
            if (gap < 5 && end + gap < n && key[(size_t) (end + gap)] == k)
                end += gap;
            else
                break;
        }
        if (same >= least)
        {
            double start = f * hop, stop = end * hop;
            // pulled to where it was struck
            for (double h : hits)
                if (std::abs (h - start) < 0.06) start = h;
            std::vector<double> cuts { start };
            for (double h : hits)
                if (h > cuts.back() + 0.07 && h < stop - 0.05) cuts.push_back (h);
            cuts.push_back (stop);
            for (size_t c = 0; c + 1 < cuts.size(); ++c)
            {
                float level = 0;
                for (int i = (int) (cuts[c] / hop); i <= std::min (n - 1, (int) (cuts[c + 1] / hop)); ++i) level = std::max (level, p[(size_t) i].level);
                out.push_back ({ cuts[c], cuts[c + 1] - cuts[c], k, loudness (level * 1.6f, j.loudest) });
            }
        }
        f = end;
    }
    for (size_t i = 0; i + 1 < out.size(); ++i) out[i].length = std::max (0.03, std::min (out[i].length, out[i + 1].start - out[i].start));
    std::erase_if (out, [&] (auto& x) { return x.key < j.o.lowest || x.key > j.o.highest; });
    return out;
}

// ---------------------------------------------------------------- several at once
std::vector<HeardNote> chords (const Job& j)
{
    constexpr int kChordHop = 441, kWindow = 4096;      // 20 ms, 186 ms
    const int n = (int) (j.x.size() / kChordHop) + 1, keys = j.o.highest - j.o.lowest + 1;
    Spectrum s (14, kWindow);
    const double perHz = s.size / kRate;
    std::vector<float> mag;
    std::vector<std::vector<float>> level ((size_t) n, std::vector<float> ((size_t) keys));
    constexpr int kHarmonics = 12;
    const auto peakNear = [&] (double hz, double cents, int& at)
    {
        const double r = std::exp2 (cents / 1200);
        const int a = std::max (1, (int) std::floor (hz / r * perHz)), b = std::min ((int) mag.size() - 2, (int) std::ceil (hz * r * perHz));
        float top = 0;
        at = -1;
        for (int i = a; i <= b; ++i)
            if (mag[(size_t) i] > top)
            {
                top = mag[(size_t) i];
                at = i;
            }
        return top;
    };
    float everLoudest = 0;
    for (int f = 0; f < n; ++f)
    {
        if (f % 32 == 0) j.at (0.1f + 0.8f * (float) f / (float) n);
        s.run (j.x, (juce::int64) f * kChordHop, mag);
        const float top = *std::max_element (mag.begin(), mag.end());
        everLoudest = std::max (everLoudest, top);
        if (top < j.loudest * 0.006f || top < 0.0005f) continue;
        float first = 0;
        for (int voice = 0; voice < 8; ++voice)
        {
            int best = -1;
            float bestScore = 0, bestRoot = 0;
            for (int k = 0; k < keys; ++k)
            {
                if (level[(size_t) f][(size_t) k] != 0) continue;
                const double hz = keyHz (j.o.lowest + k);
                int at = -1;
                const float root = peakNear (hz, 35, at);
                if (root < top * 0.03f) continue;
                // its root must be a peak of its own, not the side of another
                if (mag[(size_t) at] < mag[(size_t) at - 1] || mag[(size_t) at] < mag[(size_t) at + 1]) continue;
                float score = 0, largest = root;
                float weight = 1;
                for (int h = 1; h <= kHarmonics && hz * h < kRate * 0.45; ++h, weight *= 0.8f)
                {
                    int x = -1;
                    const float m = h == 1 ? root : peakNear (hz * h, 25, x);
                    largest = std::max (largest, m);
                    score += std::sqrt (m) * weight;
                }
                if (root < largest * 0.12f) continue;
                if (score > bestScore)
                {
                    bestScore = score;
                    bestRoot = root;
                    best = k;
                }
            }
            if (best < 0) break;
            if (first == 0) first = bestScore;
            if (bestScore < first * (0.5f - 0.36f * j.o.sensitivity)) break;
            // take it out, harmonic by harmonic, no more of each than its neighbours make likely
            const double hz = keyHz (j.o.lowest + best);
            const float slope = j.o.lowest + best < 45 ? 1.2f : 0.75f;      // the first overtones of deep notes are often the louder
            float last = 0;
            std::array<float, kHarmonics + 2> have {};
            std::array<int, kHarmonics + 2> where {};
            for (int h = 1; h <= kHarmonics && hz * h < kRate * 0.45; ++h) have[(size_t) h] = peakNear (hz * h, 30, where[(size_t) h]);
            for (int h = 1; h <= kHarmonics && hz * h < kRate * 0.45; ++h)
            {
                const auto i = (size_t) h;
                // louder than its neighbours: the rest of it is another note
                const float smooth = h == 1 ? have[1] : std::min ({ have[i], std::sqrt (have[i - 1] * have[i + 1]) * 1.1f, last * slope });
                last = h == 1 ? smooth : std::max (smooth, last * 0.6f);
                if (where[i] <= 0 || have[i] <= 0) continue;
                const float left = std::max (0.0f, 1 - smooth * 1.02f / have[i]);
                const int reach = (int) std::ceil (2.2 * s.size / kWindow);
                for (int k = std::max (0, where[i] - reach); k <= std::min ((int) mag.size() - 1, where[i] + reach); ++k) mag[(size_t) k] *= left;
            }
            // a semitone beside something stronger is nearly always detuning
            bool beside = false;
            for (int d : { -1, 1 })
                if (best + d >= 0 && best + d < keys) beside = beside || level[(size_t) f][(size_t) (best + d)] > bestRoot * 1.6f;
            level[(size_t) f][(size_t) best] = beside ? -1.0f : bestRoot + 1e-9f;
        }
    }
    j.at (0.92f);
    const auto hits = attacks (j);
    std::vector<HeardNote> out;
    const double hop = kChordHop / kRate;
    for (int k = 0; k < keys; ++k)
    {
        const auto v = [&] (int f) { return f >= 0 && f < n ? level[(size_t) f][(size_t) k] : 0.0f; };
        const float floor = everLoudest * 0.02f;
        for (int f = 0; f < n;)
        {
            if (v (f) <= floor)
            {
                ++f;
                continue;
            }
            int end = f + 1, on = 1;
            while (end < n)
            {
                if (v (end) > floor * 0.5f)
                {
                    ++on;
                    ++end;
                    continue;
                }
                if (v (end + 1) > floor * 0.5f || v (end + 2) > floor * 0.5f || v (end + 3) > floor * 0.5f)
                    ++end;
                else
                    break;
            }
            if (on >= 4 && on * 10 >= (end - f) * 6)
            {
                // the window is long, so a note shows early and lingers
                double start = f * hop, stop = end * hop - 0.03;
                double nearest = 0.13;
                for (double h : hits)
                    if (h > start - 0.04 && h - start < 0.13 && std::abs (h - start - 0.04) < nearest)
                    {
                        nearest = std::abs (h - start - 0.04);
                        start = h;
                    }
                std::vector<double> cuts { start };
                for (double h : hits)
                {
                    if (h < cuts.back() + 0.09 || h > stop - 0.07) continue;
                    // struck again only when this note itself grew
                    const int g = (int) (h / hop);
                    float before = 1e9f, after = 0;
                    for (int i = g - 4; i <= g; ++i) before = std::min (before, v (i) > 0 ? v (i) : before);
                    for (int i = g + 2; i <= g + 7; ++i) after = std::max (after, v (i));
                    if (before < 1e9f && after > before * 1.25f) cuts.push_back (h);
                }
                cuts.push_back (stop);
                for (size_t c = 0; c + 1 < cuts.size(); ++c)
                {
                    float loud = 0;
                    for (int i = (int) (cuts[c] / hop); i <= (int) (cuts[c + 1] / hop); ++i) loud = std::max (loud, v (i));
                    if (cuts[c + 1] - cuts[c] >= 0.06) out.push_back ({ cuts[c], cuts[c + 1] - cuts[c], j.o.lowest + k, loudness (loud, everLoudest) });
                }
            }
            f = end;
        }
    }
    // a faint note an octave or a twelfth over a loud one that starts with it is only an overtone
    std::vector<HeardNote> real;
    for (auto& a : out)
    {
        bool ghost = false;
        for (auto& b : out)
        {
            const int up = a.key - b.key;
            if ((up == 12 || up == 19 || up == 24 || up == 28) && a.start > b.start - 0.06 && a.start + a.length < b.start + b.length + 0.1 && a.velocity < b.velocity - 0.28f)
                ghost = true;
        }
        const bool crumb = a.length < 0.11 && a.velocity < 0.62f;
        if (! ghost && ! crumb) real.push_back (a);
    }
    std::sort (real.begin(), real.end(), [] (auto& a, auto& b) { return a.start < b.start || (a.start == b.start && a.key < b.key); });
    return real;
}

Listen decide (const Job& j, const std::vector<Pitch>& p)
{
    int loud = 0, clear = 0, fair = 0;
    for (auto& f : p)
        if (f.level > j.loudest * 0.05f)
        {
            ++loud;
            if (f.clear < 0.12f) ++clear;
            if (f.clear < 0.35f) ++fair;
        }
    if (loud == 0) return Listen::melody;
    // several notes together also repeat, after a lag that fits them all; but nothing sounds at that pitch
    int real = 0, asked = 0;
    {
        Spectrum fine (13, 4096);
        std::vector<float> m;
        for (size_t i = 0; i < p.size(); i += 3)
        {
            if (p[i].level < j.loudest * 0.05f || p[i].clear >= 0.12f || p[i].key <= 0) continue;
            fine.run (j.x, (juce::int64) i * kPitchHop, m);
            const float top = *std::max_element (m.begin(), m.end());
            float own = 0;
            for (int h = 1; h <= 2; ++h)
            {
                const int bin = (int) std::lround (keyHz (p[i].key) * h * fine.size / kRate);
                for (int k = std::max (1, bin - 2); k <= std::min ((int) m.size() - 1, bin + 2); ++k) own = std::max (own, m[(size_t) k]);
            }
            ++asked;
            real += own > top * 0.15f;
        }
    }
    if (clear * 100 > loud * 62 && real * 10 > asked * 7) return Listen::melody;
    // noise has its energy spread evenly; chords have it in peaks
    Spectrum s (12, 4096);
    std::vector<float> mag;
    double flat = 0;
    int count = 0;
    for (size_t i = 0; i < p.size(); i += 3)
    {
        if (p[i].level < j.loudest * 0.05f) continue;
        s.run (j.x, (juce::int64) i * kPitchHop, mag);
        double logs = 0, sum = 0;
        int bins = 0;
        for (size_t k = 12; k < mag.size() / 2; ++k, ++bins)
        {
            logs += std::log (mag[k] + 1e-9f);
            sum += mag[k] + 1e-9f;
        }
        flat += std::exp (logs / bins) / (sum / bins);
        ++count;
    }
    flat = count > 0 ? flat / count : 0;
    // what is struck dies away between strikes
    int dead = 0;
    for (auto& f : p)
        if (f.level < j.loudest * 0.12f) ++dead;
    const bool gaps = dead * 100 > (int) p.size() * 35;
    if (j.o.notDrums) return clear * 100 > loud * 25 && real * 10 > asked * 7 ? Listen::melody : Listen::chords;
    if (flat > 0.42 || (gaps && flat > 0.2 && fair * 100 < loud * 70)) return Listen::drums;
    return Listen::chords;
}
}

PitchNow detectPitch (const float* x, int n, double rate)
{
    PitchNow r;
    const int maxLag = std::min ((int) (rate / 38), n / 2 - 2), minLag = std::max (4, (int) (rate / 1400)), w = n - maxLag - 2;
    if (w < 256) return r;
    double power = 0;
    for (int i = 0; i < n; ++i) power += x[i] * x[i];
    r.level = (float) std::sqrt (power / n);
    if (r.level < 0.0015f) return r;
    std::vector<float> d ((size_t) maxLag + 2);
    double sum = 0;
    d[0] = 1;
    for (int lag = 1; lag <= maxLag + 1; ++lag)
    {
        float s = 0;
        for (int i = 0; i < w; ++i)
        {
            const float e = x[i] - x[i + lag];
            s += e * e;
        }
        sum += s;
        d[(size_t) lag] = sum > 0 ? (float) (s * lag / sum) : 1.0f;
    }
    int best = -1;
    for (int lag = minLag; lag <= maxLag; ++lag)
        if (d[(size_t) lag] < 0.12f)
        {
            while (lag + 1 <= maxLag && d[(size_t) lag + 1] < d[(size_t) lag]) ++lag;
            best = lag;
            break;
        }
    if (best < 0) return r;
    const float a = d[(size_t) best - 1], c = d[(size_t) best], e = d[(size_t) best + 1], bottom = a - 2 * c + e;
    const double lag = best + (bottom > 1e-9f ? juce::jlimit (-0.5f, 0.5f, 0.5f * (a - e) / bottom) : 0.0f);
    r.key = (float) (69 + 12 * std::log2 (rate / lag / 440));
    return r;
}

Heard transcribe (const juce::AudioBuffer<float>& in, double rate, const ListenOptions& options)
{
    Heard h;
    h.as = options.as == Listen::automatic ? Listen::melody : options.as;
    if (in.getNumSamples() < 64 || in.getNumChannels() < 1 || ! (rate > 1000)) return h;
    ListenOptions o = options;
    o.sensitivity = juce::jlimit (0.0f, 1.0f, o.sensitivity);
    o.lowest = juce::jlimit (21, 100, o.lowest);
    o.highest = juce::jlimit (o.lowest, 108, o.highest);
    Job j { {}, 0, o };
    try
    {
        j.at (0);
        juce::AudioBuffer<float> both (2, in.getNumSamples());
        for (int c = 0; c < 2; ++c) both.copyFrom (c, 0, in, std::min (c, in.getNumChannels() - 1), 0, in.getNumSamples());
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < both.getNumSamples(); ++i)
                if (! std::isfinite (both.getSample (c, i))) both.setSample (c, i, 0);
        const auto r = resampleAudio (both, rate / kRate, (int) ((double) in.getNumSamples() * kRate / rate));
        j.x.resize ((size_t) r.getNumSamples());
        for (int i = 0; i < r.getNumSamples(); ++i)
        {
            j.x[(size_t) i] = 0.5f * (r.getSample (0, i) + r.getSample (1, i));
            j.loudest = std::max (j.loudest, std::abs (j.x[(size_t) i]));
        }
        if (j.loudest < 1e-4f) return h;      // silence
        std::vector<Pitch> p;
        if (o.as == Listen::automatic || o.as == Listen::melody) p = pitches (j, 0.02f, o.as == Listen::melody ? 0.9f : 0.4f);
        if (o.as == Listen::automatic) h.as = decide (j, p);
        if (h.as == Listen::drums) h.notes = drums (j);
        if (h.as == Listen::melody) h.notes = melody (j, p);
        if (h.as == Listen::chords) h.notes = chords (j);
        j.at (1);
    }
    catch (const Stopped&)
    {
        h.notes.clear();
    }
    return h;
}
}
