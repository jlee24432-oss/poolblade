#include "SongAnalysis.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numeric>

namespace song
{
const char* const kPartNames[kParts] = { "DRUMS", "BASS", "MUSIC", "VOCAL", "HOOK" };

namespace
{
constexpr double kPi = 3.14159265358979323846;
using Complex = std::complex<float>;

// Plain radix-2 FFT; sizes here are 2048 and 8192.
class Fft
{
public:
    explicit Fft (int size) : n (size), twiddle ((size_t) size / 2), reversed ((size_t) size)
    {
        for (int i = 0; i < n / 2; ++i) twiddle[(size_t) i] = std::polar (1.0f, (float) (-2 * kPi * i / n));
        int bits = 0;
        while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b)
                if (i >> b & 1) r |= 1 << (bits - 1 - b);
            reversed[(size_t) i] = r;
        }
    }
    void run (std::vector<Complex>& x) const
    {
        for (int i = 0; i < n; ++i)
            if (i < reversed[(size_t) i]) std::swap (x[(size_t) i], x[(size_t) reversed[(size_t) i]]);
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len / 2, stride = n / len;
            for (int i = 0; i < n; i += len)
                for (int k = 0; k < half; ++k)
                {
                    const Complex w = twiddle[(size_t) (k * stride)], a = x[(size_t) (i + k)], b = x[(size_t) (i + k + half)];
                    const Complex t (b.real() * w.real() - b.imag() * w.imag(), b.real() * w.imag() + b.imag() * w.real());
                    x[(size_t) (i + k)] = a + t;
                    x[(size_t) (i + k + half)] = a - t;
                }
        }
    }

private:
    int n;
    std::vector<Complex> twiddle;
    std::vector<int> reversed;
};

struct Flux
{
    std::vector<float> all, low;      // onset strength per frame, full band and bass only
    double frameRate = 0;
};

Flux onsetStrength (const Stereo& s, double rate, const std::atomic<bool>* cancel)
{
    constexpr int size = 2048, hop = 441;
    const Fft fft (size);
    std::vector<float> window ((size_t) size);
    for (int i = 0; i < size; ++i) window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * kPi * i / size));
    constexpr int bands = 40;
    std::vector<int> edge ((size_t) bands + 1);
    for (int b = 0; b <= bands; ++b)
    {
        const double lo = 2595 * std::log10 (1 + 30 / 700.0), hi = 2595 * std::log10 (1 + 15000 / 700.0);
        const double hz = 700 * (std::pow (10, (lo + (hi - lo) * b / bands) / 2595) - 1);
        edge[(size_t) b] = std::clamp ((int) std::round (hz * size / rate), b, size / 2 - 1);
    }
    Flux f;
    f.frameRate = rate / hop;
    std::vector<float> previous ((size_t) bands, -20.0f);
    std::vector<Complex> x ((size_t) size);
    for (int start = -size / 2; start + size / 2 < s.size(); start += hop)
    {
        if (cancel != nullptr && *cancel) break;
        for (int i = 0; i < size; ++i)
        {
            const int p = start + i;
            x[(size_t) i] = p >= 0 && p < s.size() ? 0.5f * (s.l[(size_t) p] + s.r[(size_t) p]) * window[(size_t) i] : 0.0f;
        }
        fft.run (x);
        float all = 0, low = 0;
        for (int b = 0; b < bands; ++b)
        {
            float e = 0;
            const int to = std::max (edge[(size_t) b + 1], edge[(size_t) b] + 1);
            for (int k = edge[(size_t) b]; k < to; ++k) e += std::norm (x[(size_t) k]);
            const float level = std::log (e / (float) (to - edge[(size_t) b]) + 1.0e-4f);
            const float rise = std::max (0.0f, level - previous[(size_t) b]);
            previous[(size_t) b] = level;
            all += rise;
            if (b < 5) low += rise;
        }
        f.all.push_back (all / bands);
        f.low.push_back (low / 5);
    }
    // subtract a local average so loud passages do not dominate
    for (auto* v : { &f.all, &f.low })
    {
        const int w = (int) (f.frameRate * 0.8);
        std::vector<float> out (v->size());
        double sum = 0;
        int count = 0;
        for (int i = 0; i < (int) v->size() + w; ++i)
        {
            if (i < (int) v->size())
            {
                sum += (*v)[(size_t) i];
                ++count;
            }
            if (i - 2 * w - 1 >= 0)
            {
                sum -= (*v)[(size_t) (i - 2 * w - 1)];
                --count;
            }
            if (i >= w) out[(size_t) (i - w)] = std::max (0.0f, (*v)[(size_t) (i - w)] - (float) (sum / std::max (1, count)));
        }
        v->swap (out);
    }
    if (! f.all.empty()) f.all[0] = f.low[0] = 0;
    return f;
}

float at (const std::vector<float>& v, double pos)
{
    if (pos < 0 || pos >= (double) v.size() - 1) return 0;
    const auto i = (size_t) pos;
    const auto f = (float) (pos - (double) i);
    return v[i] * (1 - f) + v[i + 1] * f;
}

// Average onset strength on a regular grid, with the best starting phase.
double gridScore (const std::vector<float>& v, double period, double& bestPhase)
{
    double best = -1;
    const int phases = std::max (8, (int) std::round (period));
    for (int p = 0; p < phases; ++p)
    {
        const double phase = period * p / phases;
        double sum = 0;
        int n = 0;
        for (double t = phase; t < (double) v.size(); t += period, ++n) sum += at (v, t);
        sum /= std::max (1, n);
        if (sum > best)
        {
            best = sum;
            bestPhase = phase;
        }
    }
    return best;
}

void findTempo (const Flux& f, Info& info)
{
    const auto& v = f.all;
    const int n = (int) v.size();
    if (n < 200) return;
    // autocorrelation, favouring ordinary tempos, with support from half and double time
    const double average = std::accumulate (v.begin(), v.end(), 0.0) / n;
    const auto corr = [&] (int lag)
    {
        double sum = 0;
        for (int i = 0; i + lag < n; ++i) sum += (v[(size_t) i] - average) * (v[(size_t) (i + lag)] - average);
        return sum / (n - lag);
    };
    std::vector<double> ac ((size_t) (f.frameRate * 60 / 64 * 16) + 4, 0.0);
    for (int lag = 1; lag < (int) ac.size() && lag < n / 2; ++lag) ac[(size_t) lag] = corr (lag);
    const auto acAt = [&] (double lag)
    {
        const auto i = (size_t) lag;
        return i + 1 < ac.size() ? ac[i] + (lag - (double) i) * (ac[i + 1] - ac[i]) : 0.0;
    };
    double best = -1, bpm = 120;
    for (double t = 65; t < 190; t += 0.25)
    {
        const double lag = f.frameRate * 60 / t;
        const double prior = std::exp (-0.5 * std::pow (std::log2 (t / 126.0) / 0.75, 2));
        // music repeats in powers of two, so bars count as much as beats; this is what tells 87 from 116
        const double support = acAt (lag) + 0.5 * acAt (2 * lag) + 0.8 * acAt (4 * lag) + 0.9 * acAt (8 * lag) + 0.6 * acAt (16 * lag);
        // if bars two thirds or four thirds as long repeat better, this tempo is off by that ratio
        double wrong = 0;
        for (double bars : { 4.0, 8.0 })
            for (double ratio : { 2.0 / 3, 4.0 / 3 }) wrong += std::max (0.0, acAt (bars * ratio * lag) - acAt (bars * lag));
        const double s = prior * (support - 1.2 * wrong);
        if (s > best)
        {
            best = s;
            bpm = t;
        }
    }
    // refine against a constant grid over the whole song
    double phase = 0, bestScore = -1, fine = bpm;
    for (double step : { 0.1, 0.01 })
    {
        const double range = step == 0.1 ? bpm * 0.025 : 0.12, centre = fine;
        for (double t = centre - range; t <= centre + range; t += step)
        {
            double p = 0;
            const double s = gridScore (v, f.frameRate * 60 / t, p);
            if (s > bestScore)
            {
                bestScore = s;
                fine = t;
                phase = p;
            }
        }
    }
    // a whole-number tempo that scores almost as well is nearly always the truth
    double p = 0;
    const double whole = std::round (fine), s = gridScore (v, f.frameRate * 60 / whole, p);
    if (std::abs (whole - fine) < 0.12 && s > bestScore * 0.985)
    {
        fine = whole;
        phase = p;
        bestScore = s;
    }

    const double mean = std::accumulate (v.begin(), v.end(), 0.0) / n, period = f.frameRate * 60 / fine;
    info.bpm = fine;
    info.tempoConfidence = std::clamp ((bestScore / (mean + 1e-9) - 1.0) / 3.0, 0.0, 1.0);

    // dynamic programming beat tracker, used only when the tempo clearly drifts
    std::vector<double> score ((size_t) n);
    std::vector<int> back ((size_t) n, -1);
    const double sd = std::sqrt (std::inner_product (v.begin(), v.end(), v.begin(), 0.0) / n) + 1e-9;
    for (int i = 0; i < n; ++i)
    {
        double bestPrev = 0;
        int from = -1;
        for (int d = (int) (period * 0.6); d <= (int) (period * 1.6); ++d)
        {
            if (i - d < 0) break;
            const double x = std::log (d / period), c = score[(size_t) (i - d)] - 180 * x * x;
            if (from < 0 || c > bestPrev)
            {
                bestPrev = c;
                from = i - d;
            }
        }
        score[(size_t) i] = v[(size_t) i] / sd + (from >= 0 ? bestPrev : 0);
        back[(size_t) i] = from;
    }
    int last = (int) (std::max_element (score.end() - std::min (n, (int) period + 1), score.end()) - score.begin());
    std::vector<double> tracked;
    for (int i = last; i >= 0; i = back[(size_t) i]) tracked.push_back (i);
    std::reverse (tracked.begin(), tracked.end());
    // a fixed grid wins unless it clearly misses onsets that the tracker finds
    const auto near = [&] (double pos) { return std::max ({ at (v, pos - 2), at (v, pos - 1), at (v, pos), at (v, pos + 1), at (v, pos + 2) }); };
    double trackedScore = 0, gridNear = 0;
    int gridCount = 0;
    for (double b : tracked) trackedScore += near (b);
    for (double b = phase; b < n; b += period, ++gridCount) gridNear += near (b);
    trackedScore /= std::max<size_t> (1, tracked.size());
    gridNear /= std::max (1, gridCount);
    info.steady = tracked.size() < 16 || gridNear > 0.72 * trackedScore;
    info.beats.clear();
    if (info.steady)
        for (double b = phase; b < n; b += period) info.beats.push_back (b / f.frameRate);
    else
    {
        // smooth the frame-quantised positions
        for (size_t b = 0; b < tracked.size(); ++b)
        {
            double sum = 0, weight = 0;
            for (int k = -2; k <= 2; ++k)
            {
                const auto m = (long) b + k;
                if (m < 0 || m >= (long) tracked.size()) continue;
                const double w = k == 0 ? 3 : k * k == 1 ? 2 : 1;
                sum += w * (tracked[(size_t) m] - k * period);
                weight += w;
            }
            info.beats.push_back (sum / weight / f.frameRate);
        }
        std::vector<double> gaps;
        for (size_t i = 1; i < info.beats.size(); ++i) gaps.push_back (info.beats[i] - info.beats[i - 1]);
        std::nth_element (gaps.begin(), gaps.begin() + (long) gaps.size() / 2, gaps.end());
        info.bpm = 60 / gaps[gaps.size() / 2];
    }
}

// Twelve pitch classes per beat, from spectral peaks only, with loud partials compressed.
std::vector<std::array<float, 12>> chromaPerBeat (const Stereo& s, double rate, const std::vector<double>& beats)
{
    constexpr int size = 8192;
    const Fft fft (size);
    std::vector<float> window ((size_t) size);
    for (int i = 0; i < size; ++i) window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * kPi * i / size));
    std::vector<std::array<float, 12>> out;
    std::vector<Complex> x ((size_t) size);
    std::vector<float> mag ((size_t) size / 2);
    for (size_t b = 0; b + 1 < beats.size(); ++b)
    {
        std::array<float, 12> c {};
        const int centre = (int) ((beats[b] + beats[b + 1]) * 0.5 * rate);
        for (int i = 0; i < size; ++i)
        {
            const int p = centre - size / 2 + i;
            x[(size_t) i] = p >= 0 && p < s.size() ? 0.5f * (s.l[(size_t) p] + s.r[(size_t) p]) * window[(size_t) i] : 0.0f;
        }
        fft.run (x);
        for (int k = 0; k < size / 2; ++k) mag[(size_t) k] = std::abs (x[(size_t) k]);
        const int from = std::max (3, (int) (60 * size / rate)), to = std::min (size / 2 - 3, (int) (1800 * size / rate));
        for (int k = from; k < to; ++k)
        {
            const float m = mag[(size_t) k];
            if (m <= mag[(size_t) k - 1] || m < mag[(size_t) k + 1]) continue;
            // local contrast separates notes from noise; a parabola gives the exact pitch
            const float around = 0.25f * (mag[(size_t) k - 3] + mag[(size_t) k - 2] + mag[(size_t) k + 2] + mag[(size_t) k + 3]) + 1.0e-6f;
            const float strength = std::log1p (m / around) - 0.7f;
            if (strength <= 0) continue;
            const float a = mag[(size_t) k - 1], d = mag[(size_t) k + 1];
            const double shift = 0.5 * (a - d) / (a - 2 * m + d - 1.0e-9f);
            const double hz = (k + shift) * rate / size, note = 69 + 12 * std::log2 (hz / 440);
            const int pc = ((int) std::round (note) % 12 + 12) % 12;
            const double off = std::abs (note - std::round (note));
            const float bassy = hz < 220 ? 1.3f : 1.0f;
            c[(size_t) pc] += bassy * strength * std::log1p (m) * (float) std::max (0.0, 1 - 2 * off);
        }
        out.push_back (c);
    }
    return out;
}

void findKey (const Stereo& s, double rate, Info& info)
{
    // profiles measured on electronic music (Faraldo et al.), where the minor third, fifth and flat seventh matter most
    static const double major[12] = { 1.00, 0.00, 0.42, 0.00, 0.53, 0.37, 0.00, 0.77, 0.00, 0.38, 0.21, 0.30 };
    static const double minor[12] = { 1.00, 0.00, 0.36, 0.39, 0.00, 0.38, 0.00, 0.74, 0.27, 0.00, 0.42, 0.23 };
    std::array<double, 12> total {};
    for (auto& c : chromaPerBeat (s, rate, info.beats))
    {
        const float sum = std::accumulate (c.begin(), c.end(), 0.0f);
        if (sum < 1.0f) continue;
        for (int i = 0; i < 12; ++i) total[(size_t) i] += c[(size_t) i] / sum;
    }
    double best = -2, second = -2;
    for (int mode = 0; mode < 2; ++mode)
        for (int key = 0; key < 12; ++key)
        {
            const double* profile = mode ? minor : major;
            double mx = 0, my = 0, xy = 0, xx = 0, yy = 0;
            for (int i = 0; i < 12; ++i)
            {
                mx += total[(size_t) i] / 12;
                my += profile[i] / 12;
            }
            for (int i = 0; i < 12; ++i)
            {
                const double a = total[(size_t) ((i + key) % 12)] - mx, b = profile[i] - my;
                xy += a * b;
                xx += a * a;
                yy += b * b;
            }
            const double r = xy / std::sqrt (xx * yy + 1e-12) + (mode ? 0.08 : 0.0);      // most club music is minor
            if (r > best)
            {
                second = best;
                best = r;
                info.key = key;
                info.minor = mode == 1;
            }
            else
                second = std::max (second, r);
        }
    info.keyConfidence = std::clamp ((best - second) * 8, 0.0, 1.0);
}

// Moves beats[0] to the start of a bar: kicks and chord changes land on the one.
void findDownbeat (const Stereo& s, double rate, const Flux& f, Info& info)
{
    if (info.beats.size() < 16) return;
    const auto chroma = chromaPerBeat (s, rate, info.beats);
    double score[4] {};
    int count[4] {};
    for (size_t b = 1; b < chroma.size(); ++b)
    {
        double change = 0, a = 1e-9, c = 1e-9;
        for (int i = 0; i < 12; ++i)
        {
            change += (double) chroma[b][(size_t) i] * chroma[b - 1][(size_t) i];
            a += (double) chroma[b][(size_t) i] * chroma[b][(size_t) i];
            c += (double) chroma[b - 1][(size_t) i] * chroma[b - 1][(size_t) i];
        }
        change = 1 - change / std::sqrt (a * c);
        const double frame = info.beats[b] * f.frameRate;
        const double kick = std::max ({ at (f.low, frame - 1), at (f.low, frame), at (f.low, frame + 1) });
        const double snare = std::max ({ at (f.all, frame - 1), at (f.all, frame), at (f.all, frame + 1) });
        score[b % 4] += 6 * change + kick - 0.35 * snare;
        ++count[b % 4];
    }
    for (int i = 0; i < 4; ++i) score[i] /= std::max (1, count[i]);
    const int first = (int) (std::max_element (score, score + 4) - score);
    info.beats.erase (info.beats.begin(), info.beats.begin() + first);
}

struct BeatTable
{
    std::vector<float> rms;                       // level per beat
    std::vector<std::array<float, 8>> shape;      // level of each eighth of the beat, as a rhythm fingerprint
};

BeatTable measure (const Stereo& s, double rate, const std::vector<double>& beats)
{
    BeatTable t;
    for (size_t b = 0; b + 1 < beats.size(); ++b)
    {
        std::array<float, 8> shape {};
        double total = 0;
        int n = 0;
        for (int e = 0; e < 8; ++e)
        {
            const double len = (beats[b + 1] - beats[b]) / 8;
            const int from = std::max (0, (int) ((beats[b] + e * len) * rate)), to = std::min (s.size(), (int) ((beats[b] + (e + 1) * len) * rate));
            double sum = 0;
            for (int i = from; i < to; i += 2)
            {
                const double x = 0.5 * ((double) s.l[(size_t) i] * s.l[(size_t) i] + (double) s.r[(size_t) i] * s.r[(size_t) i]);
                sum += x;
            }
            total += sum;
            n += std::max (0, (to - from + 1) / 2);
            shape[(size_t) e] = (float) std::sqrt (sum / std::max (1, (to - from + 1) / 2));
        }
        t.rms.push_back ((float) std::sqrt (total / std::max (1, n)));
        t.shape.push_back (shape);
    }
    return t;
}

float percentile (std::vector<float> v, double p)
{
    if (v.empty()) return 0;
    std::sort (v.begin(), v.end());
    return v[(size_t) std::clamp ((double) (v.size() - 1) * p, 0.0, (double) v.size() - 1)];
}

float cosine (const std::vector<float>& a, const std::vector<float>& b)
{
    double xy = 0, xx = 1e-9, yy = 1e-9;
    for (size_t i = 0; i < std::min (a.size(), b.size()); ++i)
    {
        xy += a[i] * b[i];
        xx += a[i] * a[i];
        yy += b[i] * b[i];
    }
    return (float) (xy / std::sqrt (xx * yy));
}

// Loud, steady, loop-friendly windows on the bar grid, kept different from each other.
void findLoops (const BeatTable& t, const std::vector<std::array<float, 12>>* chroma, int part, int length, int want, std::vector<Sample>& out)
{
    const int n = (int) t.rms.size();
    const float loud = percentile (t.rms, 0.9);
    if (n < length + 4 || loud < 1.0e-4f) return;
    struct Option
    {
        Sample s;
        std::vector<float> print;
    };
    std::vector<Option> options;
    for (int b = 0; b + length <= n; b += 4)
    {
        float mean = 0, lowest = 1.0e9f;
        std::vector<float> print;
        for (int i = 0; i < length; ++i)
        {
            const auto k = (size_t) (b + i);
            mean += t.rms[k] / (float) length;
            lowest = std::min (lowest, t.rms[k]);
            for (float e : t.shape[k]) print.push_back (e / loud);
            if (chroma != nullptr && k < chroma->size())
            {
                float sum = 1.0e-6f;
                for (float c : (*chroma)[k]) sum += c;
                for (float c : (*chroma)[k]) print.push_back (1.5f * c / sum);
            }
        }
        if (mean < 0.25f * loud) continue;
        Sample s;
        s.part = part;
        s.beat = b;
        s.beats = length;
        s.score = std::min (1.2f, mean / loud) + 0.35f * lowest / (mean + 1.0e-9f);
        options.push_back ({ s, print });
    }
    // a part that comes back is more likely to be a hook
    for (auto& a : options)
    {
        float repeats = 0;
        for (auto& b : options)
            if (std::abs (a.s.beat - b.s.beat) >= length) repeats = std::max (repeats, cosine (a.print, b.print));
        a.s.score += 0.4f * repeats;
    }
    std::vector<char> used (options.size(), 0);
    std::vector<size_t> chosen;
    for (int k = 0; k < want; ++k)
    {
        float best = -1.0e9f;
        int pick = -1;
        for (size_t i = 0; i < options.size(); ++i)
        {
            if (used[i]) continue;
            float s = options[i].s.score, same = 0;
            bool overlap = false;
            for (auto c : chosen)
            {
                same = std::max (same, cosine (options[i].print, options[c].print));
                overlap |= std::abs (options[i].s.beat - options[c].s.beat) < length;
            }
            if (overlap) continue;
            s -= 1.3f * same * same;
            if (s > best)
            {
                best = s;
                pick = (int) i;
            }
        }
        if (pick < 0) break;
        used[(size_t) pick] = 1;
        chosen.push_back ((size_t) pick);
        out.push_back (options[(size_t) pick].s);
    }
}

// Vocal phrases: stretches of singing, started on the beat, two to eight beats long.
void findPhrases (const BeatTable& t, int want, std::vector<Sample>& out)
{
    const int n = (int) t.rms.size();
    const float loud = percentile (t.rms, 0.92);
    if (n < 8 || loud < 0.008f) return;
    std::vector<Sample> options;
    const float gate = 0.22f * loud;
    for (int b = 0; b < n;)
    {
        if (t.rms[(size_t) b] < gate)
        {
            ++b;
            continue;
        }
        int end = b;
        while (end < n && t.rms[(size_t) end] >= gate && end - b < 16) ++end;
        // long passages break at their quietest beat
        if (end - b > 8)
        {
            int cut = b + 4;
            for (int i = b + 3; i <= b + 8; ++i)
                if (t.rms[(size_t) i] < t.rms[(size_t) cut]) cut = i;
            end = cut;
        }
        const int len = end - b;
        Sample s;
        s.part = vocals;
        s.beat = b;
        s.beats = len <= 2 ? 2 : len <= 4 ? 4 : 8;
        s.loop = false;
        float mean = 0;
        for (int i = b; i < end; ++i) mean += t.rms[(size_t) i] / (float) len;
        s.score = mean / loud + 0.15f * std::min (4, len) / 4.0f + (b % 4 == 0 ? 0.1f : 0.0f);
        if (b + s.beats < n) options.push_back (s);
        b = std::max (end, b + 1);
    }
    std::sort (options.begin(), options.end(), [] (const Sample& a, const Sample& b) { return a.score > b.score; });
    for (auto& o : options)
    {
        bool near = false;
        for (auto& c : out) near |= std::abs (c.beat - o.beat) < 12;
        if (! near) out.push_back (o);
        if ((int) out.size() >= want) return;
    }
    for (auto& o : options)      // relax the spacing if there were too few
    {
        bool used = false;
        for (auto& c : out) used |= c.beat == o.beat;
        if (! used) out.push_back (o);
        if ((int) out.size() >= want) return;
    }
}

// Single drum hits with the most air before them.
void findHits (const BeatTable& t, std::vector<Sample>& out, int want)
{
    std::vector<Sample> options;
    const float loud = percentile (t.rms, 0.9);
    if (loud < 1.0e-4f) return;
    for (int b = 1; b + 1 < (int) t.rms.size(); ++b)
    {
        const auto& s = t.shape[(size_t) b];
        const float attack = s[0] + s[1], before = t.shape[(size_t) (b - 1)][7], after = s[4] + s[5];
        Sample x;
        x.part = drums;
        x.beat = b;
        x.beats = 1;
        x.loop = false;
        x.score = attack / loud - 1.5f * before / loud - 0.5f * after / loud;
        options.push_back (x);
    }
    std::sort (options.begin(), options.end(), [] (const Sample& a, const Sample& b) { return a.score > b.score; });
    for (auto& o : options)
    {
        bool sameBeat = false;
        for (auto& c : out) sameBeat |= c.beats == 1 && c.beat % 4 == o.beat % 4;      // kicks and snares sit on different beats
        if (! sameBeat) out.push_back (o);
        if (--want <= 0) return;
    }
}
}

Info analyse (const Stereo& s, double rate, const std::atomic<bool>* cancel)
{
    Info info;
    const auto flux = onsetStrength (s, rate, cancel);
    if (cancel != nullptr && *cancel) return info;
    findTempo (flux, info);
    findDownbeat (s, rate, flux, info);
    findKey (s, rate, info);
    return info;
}

Candidates findSamples (const Info& info, const Stereo (&parts)[kParts], double rate, bool separated)
{
    Candidates c;
    if (info.beats.size() < 12) return c;
    const auto chroma = chromaPerBeat (parts[separated ? other : mix], rate, info.beats);
    findLoops (measure (parts[mix], rate, info.beats), &chroma, mix, 8, 12, c.row[mix]);
    if (! separated) return c;
    const auto drumTable = measure (parts[drums], rate, info.beats);
    findLoops (drumTable, nullptr, drums, 8, 12, c.row[drums]);
    findHits (drumTable, c.row[drums], 4);
    findLoops (measure (parts[bass], rate, info.beats), nullptr, bass, 8, 10, c.row[bass]);
    findLoops (measure (parts[other], rate, info.beats), &chroma, other, 8, 12, c.row[other]);
    findPhrases (measure (parts[vocals], rate, info.beats), 16, c.row[vocals]);
    return c;
}

std::vector<Sample> dealPads (const Candidates& c)
{
    std::vector<Sample> pads ((size_t) kPads);
    const auto loops = [&] (int part)
    {
        std::vector<Sample> v;
        for (auto& s : c.row[part])
            if (! (part == drums && s.beats == 1)) v.push_back (s);
        return v;
    };
    std::vector<Sample> hits;
    for (auto& s : c.row[drums])
        if (s.beats == 1) hits.push_back (s);
    const auto hooks = loops (mix);
    size_t spare = 0;
    const auto fill = [&] (int first, int count, const std::vector<Sample>& from, size_t skip)
    {
        for (int i = 0; i < count; ++i)
        {
            const size_t k = skip + (size_t) i;
            if (k < from.size())
                pads[(size_t) (first + i)] = from[k];
            else if (! hooks.empty())
                pads[(size_t) (first + i)] = hooks[spare++ % hooks.size()];      // an empty stem borrows from the whole song
            else
                pads[(size_t) (first + i)].beats = 0;
        }
    };
    fill (0, 4, loops (vocals), 0);
    fill (4, 4, loops (drums), 0);
    fill (8, 4, loops (other), 0);
    fill (12, 2, loops (bass), 0);
    fill (14, 1, hooks, 0);
    fill (15, 1, hits, 0);
    int counts[kParts] {}, hitCount = 0;
    for (auto& p : pads)
    {
        if (p.beats == 1)
            p.label = "HIT " + std::to_string (++hitCount);
        else if (p.beats > 0)
            p.label = std::string (kPartNames[p.part]) + " " + std::to_string (++counts[p.part]);
    }
    return pads;
}
}
