#include "Engine/Loudness.h"
#include <cmath>

namespace lb
{
namespace
{
constexpr double kEdges[kMixBands - 1] = { 60, 120, 250, 500, 2000, 5000, 10000 };
constexpr double kPi = juce::MathConstants<double>::pi;
double lufsOf (double meanSquare)
{
    return meanSquare > 1e-11 ? -0.691 + 10 * std::log10 (meanSquare) : -100.0;
}
}

const char* mixBandName (int i)
{
    static const char* const n[] = { "Sub", "Bass", "Low mid", "Mid", "Upper mid", "Presence", "High", "Air" };
    return n[juce::jlimit (0, kMixBands - 1, i)];
}

void LoudnessMeter::prepare (double r)
{
    rate = r;
    step = std::max (1, (int) std::lround (rate / 10));
    for (int c = 0; c < 2; ++c)
    {
        // the two filters of BS.1770, worked out for any rate
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196, K = std::tan (kPi * f0 / rate), Vh = std::pow (10.0, G / 20),
                         Vb = std::pow (Vh, 0.4996667741545416), a0 = 1 + K / Q + K * K;
            auto& f = shelf[c];
            f = {};
            f.b0 = (Vh + Vb * K / Q + K * K) / a0;
            f.b1 = 2 * (K * K - Vh) / a0;
            f.b2 = (Vh - Vb * K / Q + K * K) / a0;
            f.a1 = 2 * (K * K - 1) / a0;
            f.a2 = (1 - K / Q + K * K) / a0;
        }
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773, K = std::tan (kPi * f0 / rate), a0 = 1 + K / Q + K * K;
            auto& f = high[c];
            f = {};
            f.b0 = 1;
            f.b1 = -2;
            f.b2 = 1;
            f.a1 = 2 * (K * K - 1) / a0;
            f.a2 = (1 - K / Q + K * K) / a0;
        }
    }
    for (int b = 0; b < kMixBands - 1; ++b)
        for (auto& f : split[b])
        {
            const double K = std::tan (kPi * std::min (kEdges[b], rate * 0.45) / rate), q = 0.7071, a0 = 1 + K / q + K * K;
            f = {};
            f.b0 = K * K / a0;
            f.b1 = 2 * f.b0;
            f.b2 = f.b0;
            f.a1 = 2 * (K * K - 1) / a0;
            f.a2 = (1 - K / q + K * K) / a0;
        }
    for (int b = 0; b < kMixBands - 1; ++b)
        for (auto& f : upper[b])
        {
            const double K = std::tan (kPi * std::min (kEdges[b], rate * 0.45) / rate), q = 0.7071, a0 = 1 + K / q + K * K;
            f = {};
            f.b0 = 1 / a0;
            f.b1 = -2 * f.b0;
            f.b2 = f.b0;
            f.a1 = 2 * (K * K - 1) / a0;
            f.a2 = (1 - K / q + K * K) / a0;
        }
    reset();
}

void LoudnessMeter::reset()
{
    for (int c = 0; c < 2; ++c) shelf[c].z1 = shelf[c].z2 = high[c].z1 = high[c].z2 = low[c] = 0;
    for (auto* all : { &split, &upper })
        for (auto& s : *all)
            for (auto& f : s) f.z1 = f.z2 = 0;
    sum = 0;
    inStep = 0;
    count = 0;
    steps.clear();
    blocks.assign (1001, 0);
    energy.assign (1001, 0.0);
    peak = 0;
    ll = rr = lr = bl = br = blr = 0;
    for (auto& b : band) b = 0;
}

void LoudnessMeter::add (const float* l, const float* r, int n)
{
    const double k = 1 - std::exp (-2 * kPi * 120 / rate);
    for (int i = 0; i < n; ++i)
    {
        const double x[2] = { std::isfinite (l[i]) ? l[i] : 0.0, std::isfinite (r[i]) ? r[i] : 0.0 };
        peak = std::max ({ peak, (float) std::abs (x[0]), (float) std::abs (x[1]) });
        for (int c = 0; c < 2; ++c)
        {
            const double y = high[c].run (shelf[c].run (x[c]));
            sum += y * y;
            low[c] += k * (x[c] - low[c]);
        }
        ll += x[0] * x[0];
        rr += x[1] * x[1];
        lr += x[0] * x[1];
        bl += low[0] * low[0];
        br += low[1] * low[1];
        blr += low[0] * low[1];
        // one band after the other is taken off at the bottom
        double rest = 0.5 * (x[0] + x[1]);
        for (int b = 0; b < kMixBands - 1; ++b)
        {
            const double y = split[b][1].run (split[b][0].run (rest));
            band[b] += y * y;
            rest = upper[b][1].run (upper[b][0].run (rest));
        }
        band[kMixBands - 1] += rest * rest;
        ++count;
        if (++inStep == step)
        {
            steps.push_back (sum / step);
            sum = 0;
            inStep = 0;
            if (steps.size() > 30) steps.pop_front();
            if (steps.size() >= 4)
            {
                // every tenth of a second, the last four
                double e = 0;
                for (size_t j = steps.size() - 4; j < steps.size(); ++j) e += steps[j] / 4;
                if (const double lufs = lufsOf (e); lufs > -70)
                {
                    const auto at = (size_t) juce::jlimit (0, 1000, (int) ((lufs + 70) * 10));
                    ++blocks[at];
                    energy[at] += e;
                }
            }
        }
    }
}

double LoudnessMeter::over (int n) const
{
    if (steps.empty()) return -100;
    const size_t m = std::min (steps.size(), (size_t) n);
    double e = 0;
    for (size_t j = steps.size() - m; j < steps.size(); ++j) e += steps[j];
    return lufsOf (e / (double) m);
}

double LoudnessMeter::integrated() const
{
    double e = 0, n = 0;
    for (size_t i = 0; i < blocks.size(); ++i)
    {
        e += energy[i];
        n += blocks[i];
    }
    if (n == 0) return -100;
    const double gate = lufsOf (e / n) - 10;
    e = n = 0;
    for (size_t i = 0; i < blocks.size(); ++i)
        if (blocks[i] > 0 && lufsOf (energy[i] / blocks[i]) > gate)
        {
            e += energy[i];
            n += blocks[i];
        }
    return n > 0 ? lufsOf (e / n) : -100;
}

float LoudnessMeter::peakDb() const
{
    return peak > 1e-5f ? 20 * std::log10 (peak) : -100.0f;
}
float LoudnessMeter::correlation() const
{
    return ll * rr > 1e-12 ? (float) (lr / std::sqrt (ll * rr)) : 1.0f;
}
float LoudnessMeter::lowCorrelation() const
{
    return bl * br > 1e-12 ? (float) (blr / std::sqrt (bl * br)) : 1.0f;
}

MixBands LoudnessMeter::bands() const
{
    MixBands out {};
    double all = 0;
    for (double b : band) all += b;
    if (all <= 0) return out;
    for (int i = 0; i < kMixBands; ++i) out[(size_t) i] = (float) (10 * std::log10 (band[i] / all + 1e-7));
    return out;
}

MixFactsHeard hearMix (const AudioAsset& a)
{
    MixFactsHeard f;
    if (a.stream || a.audio.getNumSamples() < a.rate) return f;
    LoudnessMeter m;
    m.prepare (a.rate);
    const auto *l = a.audio.getReadPointer (0), *r = a.audio.getReadPointer (1);
    const int n = a.audio.getNumSamples(), piece = (int) a.rate;
    std::vector<double> loud;
    for (int at = 0; at < n; at += piece)
    {
        m.add (l + at, r + at, std::min (piece, n - at));
        loud.push_back (std::pow (10.0, m.shortTerm() / 10));
    }
    f.lufs = m.integrated();
    f.peak = m.peakDb();
    f.width = m.correlation();
    f.lowWidth = m.lowCorrelation();
    f.bands = m.bands();
    const size_t span = std::min<size_t> (30, loud.size());
    double best = -1, now = 0;
    for (size_t i = 0; i < loud.size(); ++i)
    {
        now += loud[i];
        if (i >= span) now -= loud[i - span];
        if (i + 1 >= span && now > best * 1.0001)
        {
            best = now;
            f.loudest = (double) (i + 1 - span);
        }
    }
    return f;
}

juce::StringArray mixAdvice (const MixFactsHeard& m, const MixFactsHeard* ref)
{
    juce::StringArray out;
    if (m.lufs < -60)
    {
        out.add ("Nothing was heard yet. Play the loudest part of your song for ten seconds or more.");
        return out;
    }
    const auto db = [] (double v) { return juce::String (std::abs (v), 1) + " dB"; };
    if (m.peak > -0.05f)
        out.add ("It reaches the very top (" + juce::String (m.peak, 1) + " dB). Turn the master down, or put a limiter on it.");
    else if (m.peak > -0.8f)
        out.add ("Peaks are at " + juce::String (m.peak, 1) + " dB. MP3 and streaming may push them over: leave about 1 dB.");
    if (m.lowWidth < 0.5f) out.add ("The bass is wide. Below 120 Hz it is safer in the middle: a club system may lose it.");
    if (m.width < 0)
        out.add ("Left and right work against each other. In mono, on a phone for instance, parts will vanish.");
    else if (m.width > 0.985f)
        out.add ("It is nearly mono. Some width on chords, effects or hats would open it up.");
    if (ref != nullptr && ref->lufs > -60)
    {
        if (const double d = m.lufs - ref->lufs; std::abs (d) > 1.5)
            out.add ("It is " + db (d) + (d < 0 ? " quieter" : " louder") + " than the reference. That matters only at the end: compare at the same loudness, as the buttons do.");
        // where the sound is, whatever the loudness
        int worst = -1;
        float most = 2.5f;
        for (int pass = 0; pass < 3; ++pass)
        {
            worst = -1;
            most = 2.5f;
            for (int i = 0; i < kMixBands; ++i)
            {
                const float d = m.bands[(size_t) i] - ref->bands[(size_t) i];
                if (std::abs (d) > most && ! out.joinIntoString (" ").contains (juce::String (mixBandName (i)) + " is")) most = std::abs (d), worst = i;
            }
            if (worst < 0) break;
            const float d = m.bands[(size_t) worst] - ref->bands[(size_t) worst];
            out.add (juce::String (mixBandName (worst)) + " is " + db (d) + (d < 0 ? " less" : " more") + " than in the reference.");
        }
    }
    else if (m.lufs < -20)
        out.add ("It is quiet (" + juce::String (m.lufs, 1) + " LUFS). Fine while mixing; a limiter on the master makes it louder at the end.");
    if (out.isEmpty()) out.add ("Nothing stands out. Trust your ears from here.");
    return out;
}
}
