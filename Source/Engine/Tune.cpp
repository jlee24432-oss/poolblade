#include "Engine/Tune.h"
#include "Engine/Decks.h"
#include <cmath>

namespace lb
{
namespace
{
constexpr double kLowest = 80, kHighest = 1000;
constexpr float kPi = juce::MathConstants<float>::pi;
}

int tuneMask (int key, int scale)
{
    static constexpr int scales[kTuneScales][12] = {
        { 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1 },      // major
        { 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 0 },      // minor
        { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 },      // chromatic
        { 1, 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 0 },      // major, five notes
        { 1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 1, 0 },      // minor, five notes
        { 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 0, 1 },      // harmonic minor
        { 1, 0, 1, 1, 0, 1, 0, 1, 0, 1, 1, 0 },      // dorian
        { 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 1, 0 }       // mixolydian
    };
    int m = 0;
    scale = juce::jlimit (0, kTuneScales - 1, scale);
    for (int i = 0; i < 12; ++i)
        if (scales[scale][i] != 0) m |= 1 << ((i + key + 12) % 12);
    return m;
}

Tune::Tune()
{
    setKind (DeviceKind::tune);
}

void Tune::prepare (double r, int)
{
    rate = r;
    delay = (int) std::ceil (rate / kLowest * 2) + 8;
    hop = std::max (32, (int) (rate * 0.005));
    small = std::max (1, (int) std::lround (rate / 12000));
    behind = juce::jlimit (0, 12, (int) std::lround ((delay - 0.012 * rate) / hop));
    size = 1;
    while (size < delay * 4 + 4096) size *= 2;
    for (int c = 0; c < 2; ++c)
    {
        ring[c].assign ((size_t) size, 0.0f);
        out[c].assign ((size_t) size, 0.0f);
    }
    low.assign (1024, 0.0f);
    diff.assign (512, 0.0f);
    window.assign (1025, 0.0f);
    for (int i = 0; i <= 1024; ++i) window[(size_t) i] = 0.5f + 0.5f * std::cos (kPi * (float) i / 1024);      // half of a bell, from its middle
    reset();
}

void Tune::reset()
{
    for (int c = 0; c < 2; ++c)
    {
        std::fill (ring[c].begin(), ring[c].end(), 0.0f);
        std::fill (out[c].begin(), out[c].end(), 0.0f);
    }
    std::fill (low.begin(), low.end(), 0.0f);
    now = 0;
    lowAt = lowCount = sinceHop = 0;
    lowSum = 0;
    period = 0;
    outAt = rate / 200;
    mark = 0;
    last3[0] = last3[1] = last3[2] = 0;
    for (auto& l : looks) l = {};
    lookAt = 0;
    voiced = marked = false;
    note = -1;
    corr = bend = held = vibPhase = 0;
    heard = sung = 0;
}

// The pitch of the last moments: roughly from a quarter of the samples, then exactly.
void Tune::detect()
{
    const double lowRate = rate / small;
    const int most = std::min (200, (int) (lowRate / kLowest) + 2), least = std::max (2, (int) (lowRate / kHighest)), n = 220;
    const auto l = [this] (int back) { return low[(size_t) ((lowAt - 1 - back) & 1023)]; };
    float energy = 0;
    for (int i = 0; i < n; ++i) energy += l (i) * l (i);
    double found = 0;
    if (energy / n > 1e-6f)
    {
        double run = 0;
        int best = 0;
        float bestV = 1e9f;
        for (int lag = 1; lag <= most; ++lag)
        {
            float d = 0;
            for (int i = 0; i < n; ++i)
            {
                const float x = l (i) - l (i + lag);
                d += x * x;
            }
            run += d;
            diff[(size_t) lag] = run > 0 ? (float) (d * lag / run) : 1.0f;
        }
        for (int lag = least; lag < most; ++lag)
        {
            const float v = diff[(size_t) lag];
            if (v < 0.14f && v <= diff[(size_t) lag + 1])      // the first that is good enough: not twice the period
            {
                best = lag;
                bestV = v;
                break;
            }
            if (v < bestV)
            {
                bestV = v;
                best = lag;
            }
        }
        if (best > 0 && bestV < (voiced ? 0.32f : 0.22f))
        {
            // at full rate
            const int from = std::max (2, (best - 1) * small - 1), to = (best + 1) * small + 1, w = std::min (delay - to - 2, (int) (rate * 0.018));
            double v0 = 0, v1 = 0, v2 = 0, top = 1e18;
            int at_ = from;
            double prev = 1e18;
            for (int lag = from; lag <= to; ++lag)
            {
                double d = 0;
                for (int i = 0; i < w; i += 1)
                {
                    const float x = at (0, now - 1 - i) + at (1, now - 1 - i) - at (0, now - 1 - i - lag) - at (1, now - 1 - i - lag);
                    d += x * x;
                }
                if (d < top)
                {
                    top = d;
                    at_ = lag;
                    v0 = prev;
                    v1 = d;
                    v2 = 1e18;
                }
                else if (lag == at_ + 1)
                    v2 = d;
                prev = d;
            }
            found = at_;
            if (v0 < 1e17 && v2 < 1e17)
                if (const double den = v0 - 2 * v1 + v2; den > 0) found += juce::jlimit (-0.5, 0.5, 0.5 * (v0 - v2) / den);
        }
    }
    last3[2] = last3[1];
    last3[1] = last3[0];
    last3[0] = found;
    // one look that disagrees with the two round it does not count
    double sorted[3] { last3[0], last3[1], last3[2] };
    std::sort (sorted, sorted + 3);
    const bool sings = last3[0] > 0 && (last3[1] > 0 || voiced);
    const float dt = (float) (hop / rate);
    if (! sings)
    {
        voiced = voiced && last3[1] > 0;      // a single doubtful look is passed over
        if (! voiced)
        {
            period = 0;
            note = -1;
            held = 0;
            corr = 0;
            bend = 0;
            heard = sung = 0;
            return;
        }
    }
    else
        period = sorted[1] > 0 ? (std::abs (last3[0] / sorted[1] - 1) < 0.2 ? last3[0] : sorted[1]) : last3[0];
    const bool fresh = ! voiced;
    voiced = true;
    const float m = 69 + 12 * (float) std::log2 (rate / period / p (kTuneRef));
    int mask = tuneMask ((int) std::lround (p (kTuneKey)), (int) std::lround (p (kTuneScale)));
    for (int i = 0; i < 12; ++i)
        if (p (kTuneNotes + i) < 0.5f) mask &= ~(1 << i);
    float want = -1, nearest = 99;
    for (int k = (int) std::floor (m) - 6; k <= (int) std::floor (m) + 7; ++k)
        if (k > 0 && (mask >> (k % 12) & 1) != 0 && std::abs (m - (float) k) < nearest)
        {
            nearest = std::abs (m - (float) k);
            want = (float) k;
        }
    if (want < 0)
        note = -1;
    else if (note < 0 || (mask >> ((int) note % 12) & 1) == 0 || std::abs (m - note) > nearest + 0.15f)      // not to and fro between two
    {
        if (want != note) held = 0;
        note = want;
    }
    held += dt;
    float aim = 0;
    if (note >= 0)
    {
        aim = (note - m) * p (kTuneAmount);
        // what is far off is left alone, the more so the more it is asked for
        const float away = std::abs (note - m) * 2;
        aim *= 1 - p (kTuneFlex) * juce::jlimit (0.0f, 1.0f, away);
    }
    const float speed = p (kTuneSpeed) * 0.001f + p (kTuneHuman) * 0.25f * juce::jlimit (0.0f, 1.0f, (held - 0.1f) * 5);
    const float k = speed < 0.001f ? 1.0f : 1 - std::exp (-dt / speed);
    corr = fresh && speed < 0.001f ? aim : corr + k * (aim - corr);
    vibPhase += dt * p (kTuneVibratoRate);
    vibPhase -= std::floor (vibPhase);
    bend = p (kTuneShift) + 0.5f * p (kTuneVibrato) * juce::jlimit (0.0f, 1.0f, (held - 0.2f) * 4) * std::sin (2 * kPi * vibPhase);
    heard = m;
    sung = m + corr + bend;
}

// The place near the next period that is most like this one.
double Tune::refine (double m, double per) const
{
    const double next = m + per;
    const int reach = std::max (1, (int) (per / 7)), w = (int) (per * 0.5), step = std::max (1, w / 64);
    double best = -1e18, before = -1e18, left = -1e18, right = -1e18;
    int off = 0;
    const auto a = (juce::int64) std::floor (m), b = (juce::int64) std::floor (next);
    const auto fa = (float) (m - (double) a);
    for (int d = -reach; d <= reach + 1; ++d)
    {
        double s = 0, e = 1e-9;
        for (int i = -w; i <= w; i += step)
        {
            const double x0 = at (0, a + i) + at (1, a + i), x1 = at (0, a + i + 1) + at (1, a + i + 1), x = x0 + fa * (x1 - x0), y = at (0, b + d + i) + at (1, b + d + i);
            s += x * y;
            e += y * y;
        }
        s /= std::sqrt (e);
        if (s > best)
        {
            best = s;
            off = d;
            left = before;
            right = -1e18;
        }
        else if (d == off + 1)
            right = s;
        before = s;
    }
    double fine = 0;
    if (left > -1e17 && right > -1e17)
        if (const double den = left - 2 * best + right; den < 0) fine = juce::jlimit (-0.5, 0.5, 0.5 * (left - right) / den);
    return (double) (b + off) + fine;
}
// One period of sound, at its new place.
void Tune::grain()
{
    const auto look = due();
    const bool sing = look.voiced;
    const double per = sing ? juce::jlimit (rate / kHighest * 0.8, (double) (delay - 8) / 2, look.period) : rate / 200;
    const double wanted = outAt - delay;      // where in the input it would be
    double centre = wanted;
    if (sing)
    {
        if (! marked || mark > wanted + 1 || wanted - mark > per * 6)
        {
            // begins at the loudest place of the last period
            float top = -1;
            for (auto i = (juce::int64) (wanted - per); i <= (juce::int64) wanted; ++i)
                if (const float x = std::abs (at (0, i) + at (1, i)); x > top)
                {
                    top = x;
                    mark = (double) i;
                }
            marked = true;
        }
        while (mark + per <= wanted)
        {
            const double n = refine (mark, per);
            mark = n > mark + 1 ? n : mark + per;
        }
        centre = mark;
    }
    else
        marked = false;
    const double ratio = sing ? juce::jlimit (0.4, 2.5, std::pow (2.0, (double) look.move / 12)) : 1.0;
    double colour = sing ? std::pow (2.0, (double) p (kTuneFormant) / 12) : 1.0;
    colour = std::min (colour, std::max (1.0, delay / per - 1));
    const auto from = (juce::int64) std::ceil (outAt - per), to = (juce::int64) std::floor (outAt + per);
    const auto gain = (float) (1 / ratio);
    for (auto i = std::max (from, now); i <= to; ++i)
    {
        const double d = (double) i - outAt;
        const float w = gain * window[(size_t) std::min (1024.0, std::abs (d) / per * 1024)];
        for (int c = 0; c < 2; ++c) out[c][(size_t) (i & (size - 1))] += w * read (c, centre + d * colour);
    }
    outAt += per / ratio;
}

void Tune::process (juce::AudioBuffer<float>& audio, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&)
{
    const int n = audio.getNumSamples(), channels = std::min (2, audio.getNumChannels());
    if (channels < 1 || ring[0].empty()) return;
    const float want = bypass.load (std::memory_order_relaxed) ? 0.0f : p (kTuneMix), k = 1 - std::exp (-1 / (0.01f * (float) rate));
    for (int i = 0; i < n; ++i)
    {
        for (int c = 0; c < 2; ++c)
        {
            float x = audio.getSample (std::min (c, channels - 1), i);
            if (! std::isfinite (x)) x = 0;
            ring[c][(size_t) (now & (size - 1))] = x;
        }
        lowSum += at (0, now) + at (1, now);
        ++now;
        if (++lowCount >= small)
        {
            low[(size_t) (lowAt & 1023)] = lowSum / (float) (2 * small);
            lowAt = (lowAt + 1) & 1023;
            lowSum = 0;
            lowCount = 0;
        }
        if (++sinceHop >= hop)
        {
            sinceHop = 0;
            detect();
            keep();
        }
        // a grain is laid before its first sample is due
        for (int guard = 0; guard < 8; ++guard)
        {
            const auto& l = due();
            const double per = l.voiced ? std::min (l.period, (double) (delay - 8) / 2) : rate / 200;
            if (outAt - per > (double) now) break;
            grain();
        }
        mixNow += k * (want - mixNow);
        const auto slot = (size_t) ((now - 1) & (size - 1));
        for (int c = 0; c < 2; ++c)
        {
            const float wet = out[c][slot], dry = at (c, now - 1 - delay);
            out[c][slot] = 0;
            if (c < channels) audio.setSample (c, i, dry + mixNow * (wet - dry));
        }
    }
    activity.store (std::abs (corr), std::memory_order_relaxed);
}

DevicePtr makeTune()
{
    return std::make_shared<Tune>();
}

// ================================================================ hearing a key
void SoundTap::start()
{
    for (auto& r : ring)
        if (r == nullptr) r = std::make_unique<std::atomic<float>[]> ((size_t) kSize);
    if (! on) pos = 0;
    on = true;
}

juce::AudioBuffer<float> SoundTap::last (int frames) const
{
    const auto end = pos.load (std::memory_order_acquire);
    frames = (int) std::min<juce::int64> ({ (juce::int64) frames, end, (juce::int64) kSize - (1 << 17) });
    juce::AudioBuffer<float> out (2, std::max (0, frames));
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < frames; ++i) out.setSample (c, i, ring[c][(size_t) ((end - frames + i) & (kSize - 1))].load (std::memory_order_relaxed));
    return out;
}

KeyHeard hearSong (const AudioAsset& a, bool parts)
{
    KeyHeard h;
    h.seconds = a.seconds();
    if (a.stream || h.seconds < 3) return h;
    float tune = 0;
    h.key = keyFrom (keyFeel (a, 0, 0, &tune));
    h.ref = 440 * std::pow (2.0, tune / 12);
    h.bpm = findGrid (a).bpm;
    if (h.key.key < 0) return h;
    if (parts && h.seconds > 40)
    {
        // sixteen seconds at a time; a key has to stay for a while to count
        constexpr double step = 8, span = 20;
        std::vector<HeardKey> list;
        for (double t = 0; t + span * 0.6 <= h.seconds; t += step) list.push_back (keyFrom (keyFeel (a, t, std::min (h.seconds, t + span))));
        int key = h.key.key;
        bool minor = h.key.minor;
        h.parts.push_back ({ 0, h.seconds, key, minor, h.key.sure });
        for (size_t i = 0; i + 2 < list.size(); ++i)
        {
            const auto& x = list[i];
            // relative keys have the same notes: nothing changes for a singer
            const auto same = [] (int k, bool m, int k2, bool m2) { return (m ? k + 3 : k) % 12 == (m2 ? k2 + 3 : k2) % 12; };
            if (x.key < 0 || same (x.key, x.minor, key, minor)) continue;
            if (list[i + 1].key < 0 || list[i + 2].key < 0 || ! same (x.key, x.minor, list[i + 1].key, list[i + 1].minor) ||
                ! same (x.key, x.minor, list[i + 2].key, list[i + 2].minor))
                continue;
            if (std::min ({ x.sure, list[i + 1].sure, list[i + 2].sure }) < 0.4f) continue;
            const double at = i == 0 ? 0.0 : (double) i * step + span / 2 - step / 2;
            if (at < 1)
                h.parts.front() = { 0, h.seconds, x.key, x.minor, x.sure };
            else
            {
                h.parts.back().to = at;
                h.parts.push_back ({ at, h.seconds, x.key, x.minor, x.sure });
            }
            key = x.key;
            minor = x.minor;
        }
    }
    else
        h.parts.push_back ({ 0, h.seconds, h.key.key, h.key.minor, h.key.sure });
    return h;
}

juce::String noteName (int key)
{
    static const char* const n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return n[((key % 12) + 12) % 12];
}

int sayKey (const juce::StringArray& choices, int key)
{
    for (int i = 0; i < choices.size(); ++i)
    {
        // "F#", "F# / Gb", "Gb", "F sharp"
        auto t = choices[i]
                     .replace ("sharp", "#", true)
                     .replace ("flat", "b", true)
                     .removeCharacters (" ")
                     .replaceCharacters (juce::String::fromUTF8 ("\xe2\x99\xaf\xe2\x99\xad"), "#b");
        for (auto& w : juce::StringArray::fromTokens (t, "/|,()", ""))
        {
            if (w.isEmpty() || w.length() > 2) continue;
            static constexpr int of[] = { 9, 11, 0, 2, 4, 5, 7 };
            const auto c = juce::CharacterFunctions::toUpperCase (w[0]);
            if (c < 'A' || c > 'G' || (w.length() == 2 && w[1] != '#' && w[1] != 'b')) continue;
            const int k = (of[c - 'A'] + (w.length() == 2 ? (w[1] == '#' ? 1 : 11) : 0)) % 12;
            if (k == ((key % 12) + 12) % 12) return i;
        }
    }
    return -1;
}

int sayScale (const juce::StringArray& choices, bool minor)
{
    const juce::StringArray words = minor ? juce::StringArray { "minor", "min", "natural minor", "aeolian", "natural min" } : juce::StringArray { "major", "maj", "ionian" };
    for (auto& w : words)
        for (int i = 0; i < choices.size(); ++i)
            if (choices[i].trim().equalsIgnoreCase (w)) return i;
    return -1;
}
}
