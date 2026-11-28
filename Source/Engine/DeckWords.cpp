#include "Engine/DeckWords.h"
#include "Core/Generate.h"

namespace lb
{
namespace
{
// place on the circle of fifths, the relative minor beside its major
int circle (int key, bool minor)
{
    return (((minor ? key + 3 : key) * 7) % 12 + 12) % 12;
}
}

juce::String openKey (int key, bool minor)
{
    if (key < 0 || key > 11) return {};
    return juce::String (circle (key, minor) + 1) + (minor ? "m" : "d");
}

juce::String keyWords (int key, bool minor)
{
    static const char* const names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return key < 0 || key > 11 ? juce::String() : juce::String (names[key]) + (minor ? " minor" : " major");
}

int keyMatch (int key, bool minor, int other, bool otherMinor)
{
    if (key < 0 || other < 0) return 50;
    int d = std::abs (circle (key, minor) - circle (other, otherMinor));
    d = std::min (d, 12 - d);
    if (d == 0) return minor == otherMinor ? 100 : 92;
    if (d == 1) return minor == otherMinor ? 90 : 60;
    if (d == 2) return minor == otherMinor ? 55 : 40;
    return std::max (0, 40 - 8 * (d - 2));
}

int shiftToMatch (int key, bool minor, int other, bool otherMinor)
{
    if (key < 0 || other < 0) return 0;
    for (int by = 0; by <= 6; ++by)
        for (int s : { by, -by })
            if (keyMatch (key, minor, ((other + s) % 12 + 12) % 12, otherMinor) >= 85) return s;
    return 0;
}

int energyOf (const AudioAsset& a)
{
    const int n = a.audio.getNumSamples();
    if (n < 4800) return 1;
    // how loud the louder half is, how much of it is bright, and how busy
    constexpr int hop = 4096;
    std::vector<std::pair<float, float>> all;
    const auto *l = a.audio.getReadPointer (0), *r = a.audio.getReadPointer (1);
    for (int at = 0; at + hop <= n; at += hop * 2)
    {
        float sum = 0, bright = 0, last = 0;
        for (int i = 0; i < hop; ++i)
        {
            const float x = 0.5f * (l[at + i] + r[at + i]);
            sum += x * x;
            bright += (x - last) * (x - last);
            last = x;
        }
        all.push_back ({ std::sqrt (sum / hop), std::sqrt (bright / hop) });
    }
    if (all.empty()) return 1;
    std::sort (all.begin(), all.end());
    float loud = 0, bright = 0;
    const size_t half = all.size() / 2;
    for (size_t i = half; i < all.size(); ++i)
    {
        loud += all[i].first;
        bright += all[i].second;
    }
    loud /= (float) (all.size() - half);
    bright /= (float) (all.size() - half);
    const auto db = [] (float v) { return 20 * std::log10 (std::max (1e-5f, v)); };
    const double busy = std::min (1.0, (double) a.onsets.size() / std::max (1.0, a.seconds()) / 8);
    const double score = 0.55 * juce::jlimit (0.0, 1.0, (db (loud) + 32) / 24.0) + 0.25 * juce::jlimit (0.0, 1.0, (db (bright) + 46) / 32.0) + 0.2 * busy;
    return juce::jlimit (1, 10, (int) std::lround (1 + 9 * score));
}

std::vector<double> findParts (const AudioAsset& a, const BeatGrid& g)
{
    std::vector<double> out;
    if (g.bpm <= 0 || a.audio.getNumSamples() == 0) return out;
    // every bar's loudness and brightness; a part begins where four bars differ most from the four before
    const double bar = 4 * g.beat(), length = a.seconds();
    const int bars = (int) ((length - g.first) / bar);
    if (bars < 8) return { g.first };
    const auto *l = a.audio.getReadPointer (0), *r = a.audio.getReadPointer (1);
    std::vector<std::array<float, 2>> facts ((size_t) bars);
    for (int b = 0; b < bars; ++b)
    {
        const int from = (int) ((g.first + b * bar) * a.rate), to = std::min (a.audio.getNumSamples(), (int) ((g.first + (b + 1) * bar) * a.rate));
        double sum = 0, bright = 0;
        float last = 0;
        for (int i = from; i < to; ++i)
        {
            const float x = 0.5f * (l[i] + r[i]);
            sum += x * x;
            bright += (x - last) * (x - last);
            last = x;
        }
        const double n = std::max (1, to - from);
        facts[(size_t) b] = { (float) std::log1p (200 * std::sqrt (sum / n)), (float) std::log1p (400 * std::sqrt (bright / n)) };
    }
    struct Change
    {
        int bar;
        float size;
    };
    std::vector<Change> found;
    for (int b = 2; b + 2 <= bars; ++b)
    {
        float before[2] {}, after[2] {};
        int nb = 0, na = 0;
        for (int k = 1; k <= 4; ++k)
        {
            if (b - k >= 0)
            {
                before[0] += facts[(size_t) (b - k)][0];
                before[1] += facts[(size_t) (b - k)][1];
                ++nb;
            }
            if (b + k - 1 < bars)
            {
                after[0] += facts[(size_t) (b + k - 1)][0];
                after[1] += facts[(size_t) (b + k - 1)][1];
                ++na;
            }
        }
        const float d = std::abs (before[0] / (float) nb - after[0] / (float) na) + std::abs (before[1] / (float) nb - after[1] / (float) na);
        found.push_back ({ b, d * (b % 4 == 0 ? 1.25f : 1.0f) });
    }
    std::sort (found.begin(), found.end(), [] (auto& x, auto& y) { return x.size > y.size; });
    std::vector<int> chosen { 0 };
    for (auto& f : found)
    {
        if ((int) chosen.size() >= kHotCues || f.size < 0.25f) break;
        if (std::all_of (chosen.begin(), chosen.end(), [&f] (int c) { return std::abs (c - f.bar) >= 4; })) chosen.push_back (f.bar);
    }
    std::sort (chosen.begin(), chosen.end());
    for (int b : chosen) out.push_back (g.first + b * bar);
    return out;
}

int mixMatch (const MixFacts& a, const MixFacts& b)
{
    double tempo = 50;
    if (a.bpm > 0 && b.bpm > 0)
    {
        double ratio = b.bpm / a.bpm;
        while (ratio > 1.42) ratio /= 2;
        while (ratio < 0.71) ratio *= 2;
        tempo = juce::jlimit (0.0, 100.0, 100 - std::abs (ratio - 1) * 100 * 8);
    }
    const double energy = a.energy > 0 && b.energy > 0 ? std::max (0.0, 100 - 18.0 * std::abs (b.energy - a.energy)) : 60;
    return (int) std::lround (0.5 * keyMatch (a.key, a.minor, b.key, b.minor) + 0.35 * tempo + 0.15 * energy);
}
}
