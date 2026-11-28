#include "Engine/Loopers.h"
// The built-in mixer effects.
#include "Engine/Device.h"
#include <algorithm>

namespace lb
{
namespace
{
float coefMs (float ms, double rate)
{
    return 1.0f - std::exp (-1.0f / (float) (std::max (0.01f, ms) * 0.001 * rate));
}

// ================================================================ EQ
class Eq final : public Device
{
public:
    Eq() { setKind (DeviceKind::eq); }
    void prepare (double r, int) override
    {
        rate = r;
        std::fill (std::begin (last), std::end (last), -1e9f);
        reset();
    }
    void reset() override
    {
        for (auto& b : bands) b.reset();
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        bool changed = false;
        for (int i = 0; i < 12; ++i)
        {
            const float v = p (i);
            if (v != last[i])
            {
                // glide towards the target so a dragged knob does not zip
                const float next = last[i] < -1e8f || std::abs (v - last[i]) < std::abs (v) * 0.001f + 0.001f ? v : last[i] + 0.35f * (v - last[i]);
                last[i] = next;
                changed = true;
            }
        }
        if (changed) design();
        const int mode = juce::jlimit (0, 2, (int) std::lround (p (12)));
        if (mode != lastMode)
        {
            reset();      // the filters' memory belongs to what they were filtering
            lastMode = mode;
        }
        auto* l = a.getWritePointer (0);
        auto* r = a.getWritePointer (1);
        const int n = a.getNumSamples();
        if (mode == 0)
        {
            for (int k = 0; k < 6; ++k)
                if (active[k]) bands[k].runStereo (l, r, n);
            return;
        }
        // mid/side: the middle (what both sides share) or the sides (what differs) alone, the other untouched
        for (int i = 0; i < n; ++i)
        {
            const float m = 0.5f * (l[i] + r[i]), s = 0.5f * (l[i] - r[i]);
            l[i] = m;
            r[i] = s;
        }
        float* which = mode == 1 ? l : r;
        const int ch = mode == 1 ? 0 : 1;
        for (int k = 0; k < 6; ++k)
            if (active[k])
                for (int i = 0; i < n; ++i) which[i] = bands[k].run (which[i], ch);
        for (int i = 0; i < n; ++i)
        {
            const float m = l[i], s = r[i];
            l[i] = m + s;
            r[i] = m - s;
        }
    }

private:
    void design()
    {
        auto on = [this] (int k, bool is)
        {
            if (is && ! active[k]) bands[k].reset();
            active[k] = is;
        };
        on (0, last[0] > 10.5f);
        on (1, std::abs (last[2]) > 0.01f);
        on (2, std::abs (last[4]) > 0.01f);
        on (3, std::abs (last[7]) > 0.01f);
        on (4, std::abs (last[10]) > 0.01f);
        on (5, last[11] < 21900);
        bands[0].highPass (last[0], 0.7071, rate);
        bands[1].shelf (false, last[1], last[2], rate);
        bands[2].bell (last[3], last[5], last[4], rate);
        bands[3].bell (last[6], last[8], last[7], rate);
        bands[4].shelf (true, last[9], last[10], rate);
        bands[5].lowPass (last[11], 0.7071, rate);
    }
    Biquad bands[6];
    bool active[6] {};
    float last[12] {};
    int lastMode = 0;
    double rate = 48000;
};

// ================================================================ compressor
class Compressor final : public Device
{
public:
    Compressor() { setKind (DeviceKind::compressor); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override { env = 0; }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>* side, const ProcessContext&) override
    {
        const float th = p (0), slope = 1 - 1 / p (1), att = coefMs (p (2), rate), rel = coefMs (p (3), rate), knee = p (4), make = p (5), mix = p (6);
        const auto& key = side != nullptr ? *side : a;
        auto* l = a.getWritePointer (0);
        auto* r = a.getWritePointer (1);
        const auto* kl = key.getReadPointer (0);
        const auto* kr = key.getReadPointer (1);
        float most = 0;
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const float over = gainToDb (std::max (std::abs (kl[i]), std::abs (kr[i]))) - th;
            float want = 0;
            if (knee > 0 && std::abs (over) * 2 < knee)
                want = slope * (over + knee / 2) * (over + knee / 2) / (2 * knee);
            else if (over > 0)
                want = slope * over;
            env += (want > env ? att : rel) * (want - env);
            most = std::max (most, env);
            const float g = mix * dbToGain (make - env) + 1 - mix;
            l[i] *= g;
            r[i] *= g;
        }
        activity.store (most, std::memory_order_relaxed);
    }

private:
    float env = 0;
    double rate = 48000;
};

// ================================================================ reverb
class Reverb final : public Device
{
public:
    Reverb() { setKind (DeviceKind::reverb); }
    void prepare (double r, int) override
    {
        rate = r;
        for (int i = 0; i < kLines; ++i) lines[i].assign ((size_t) (kMs[i] * 2.1 * 0.001 * rate) + 8, 0);
        for (int i = 0; i < kDiff; ++i) diff[i].assign ((size_t) (kDiffMs[i] * 0.001 * rate) + 1, 0);
        pre.assign ((size_t) (rate * 0.21) * 2 + 2, 0);
        size.prepare (rate, 80);
        size.snap (p (0));
        mix.prepare (rate);
        mix.snap (p (6));
        reset();
    }
    void reset() override
    {
        for (auto& l : lines) std::fill (l.begin(), l.end(), 0.0f);
        for (auto& d : diff) std::fill (d.begin(), d.end(), 0.0f);
        std::fill (pre.begin(), pre.end(), 0.0f);
        std::fill (std::begin (damp), std::end (damp), 0.0f);
        std::fill (std::begin (at), std::end (at), 0);
        std::fill (std::begin (dat), std::end (dat), 0);
        preAt = 0;
        hp = 0;
        lfo = 0;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        size.target = p (0);
        mix.target = p (6);
        const float decay = p (1), dampC = 1 - std::exp (-juce::MathConstants<float>::twoPi * p (3) / (float) rate),
                    hpC = 1 - std::exp (-juce::MathConstants<float>::twoPi * p (4) / (float) rate), width = p (5);
        const int preLen = juce::jlimit (0, (int) pre.size() / 2 - 1, (int) (p (2) * 0.001 * rate));
        float fb[kLines];
        for (int i = 0; i < kLines; ++i) fb[i] = std::pow (10.0f, -3.0f * kMs[i] * 0.001f * size.now / decay);
        auto* l = a.getWritePointer (0);
        auto* r = a.getWritePointer (1);
        const int pn = (int) pre.size() / 2;
        // the slow movement is turned by a fixed angle each sample, which is far cheaper than a sine
        double sn = std::sin (2 * juce::MathConstants<double>::pi * lfo), cs = std::cos (2 * juce::MathConstants<double>::pi * lfo);
        const double turn = 2 * juce::MathConstants<double>::pi * 0.7 / rate, tc = std::cos (turn), ts = std::sin (turn);
        const __m128 signLow = _mm_set_ps (1, -1, 1, -1), ms0 = _mm_loadu_ps (kMs), ms1 = _mm_loadu_ps (kMs + 4), perMs = _mm_set1_ps (0.001f * (float) rate);
        const __m128 fb0 = _mm_loadu_ps (fb), fb1 = _mm_loadu_ps (fb + 4), vDamp = _mm_set1_ps (dampC);
        float lens[kLines];
        for (int i = 0; i < kLines; ++i) lens[i] = (float) lines[i].size();
        const __m128 len0 = _mm_loadu_ps (lens), len1 = _mm_loadu_ps (lens + 4), two = _mm_set1_ps (2), three = _mm_set1_ps (3);
        for (int n = 0; n < a.getNumSamples(); ++n)
        {
            pre[(size_t) preAt * 2] = l[n];
            pre[(size_t) preAt * 2 + 1] = r[n];
            const int rp = preAt >= preLen ? preAt - preLen : preAt - preLen + pn;
            if (++preAt >= pn) preAt = 0;
            float x[2] = { pre[(size_t) rp * 2], pre[(size_t) rp * 2 + 1] };
            float in = 0.5f * (x[0] + x[1]);
            hp += hpC * (in - hp);
            in -= hp;
            for (int i = 0; i < kDiff; ++i)
            {
                auto& d = diff[i];
                const float y = d[(size_t) dat[i]], w = in - 0.6f * y;
                d[(size_t) dat[i]] = w;
                in = y + 0.6f * w;
                if (++dat[i] >= (int) d.size()) dat[i] = 0;
            }
            const double s2 = sn * tc + cs * ts;
            cs = cs * tc - sn * ts;
            sn = s2;
            const __m128 mod = _mm_mul_ps (_mm_set1_ps ((float) sn * 6), signLow), scale = _mm_mul_ps (perMs, _mm_set1_ps (size.next()));
            float out[kLines], place[kLines], lo[kLines], hi[kLines];
            int whole[kLines];
            const auto find = [&] (int i, __m128 ms, __m128 len)
            {
                const __m128 back = _mm_min_ps (_mm_max_ps (_mm_add_ps (_mm_mul_ps (ms, scale), mod), two), _mm_sub_ps (len, three));
                __m128 pos = _mm_sub_ps (_mm_cvtepi32_ps (_mm_loadu_si128 (reinterpret_cast<const __m128i*> (at + i))), back);
                pos = _mm_add_ps (pos, _mm_and_ps (_mm_cmplt_ps (pos, _mm_setzero_ps()), len));
                const __m128i k = _mm_cvttps_epi32 (pos);
                _mm_storeu_si128 (reinterpret_cast<__m128i*> (whole + i), k);
                _mm_storeu_ps (place + i, _mm_sub_ps (pos, _mm_cvtepi32_ps (k)));
            };
            find (0, ms0, len0);
            find (4, ms1, len1);
            for (int i = 0; i < kLines; ++i)
            {
                const auto& b = lines[i];
                const int len = (int) b.size(), k = std::min (whole[i], len - 1);
                lo[i] = b[(size_t) k];
                hi[i] = b[(size_t) (k + 1 < len ? k + 1 : 0)];
            }
            const auto pass = [&] (int i, __m128 gain)
            {
                const __m128 a0 = _mm_loadu_ps (lo + i);
                const __m128 v = _mm_add_ps (a0, _mm_mul_ps (_mm_loadu_ps (place + i), _mm_sub_ps (_mm_loadu_ps (hi + i), a0)));
                __m128 d = _mm_loadu_ps (damp + i);
                d = _mm_add_ps (d, _mm_mul_ps (vDamp, _mm_sub_ps (v, d)));
                _mm_storeu_ps (damp + i, d);
                const __m128 o = _mm_mul_ps (d, gain);
                _mm_storeu_ps (out + i, o);
                return o;
            };
            const __m128 o0 = pass (0, fb0), o1 = pass (4, fb1);
            float part[4];
            _mm_storeu_ps (part, _mm_add_ps (o0, o1));
            const float sum = (part[0] + part[1] + part[2] + part[3]) * (2.0f / kLines);      // a Householder matrix: lossless mixing
            const __m128 feed = _mm_set1_ps (in * 0.5f - sum + 1e-20f);
            float back2[kLines];
            _mm_storeu_ps (back2, _mm_add_ps (o0, feed));
            _mm_storeu_ps (back2 + 4, _mm_add_ps (o1, feed));
            for (int i = 0; i < kLines; ++i)
            {
                lines[i][(size_t) at[i]] = back2[i];
                if (++at[i] >= (int) lines[i].size()) at[i] = 0;
            }
            float wl = out[0] - out[2] + out[4] - out[6], wr = out[1] - out[3] + out[5] - out[7];
            const float mid = 0.5f * (wl + wr), sd = 0.5f * (wl - wr) * width;
            wl = mid + sd;
            wr = mid - sd;
            const float m = mix.next();
            l[n] = l[n] * (1 - m) + wl * m * 0.9f;
            r[n] = r[n] * (1 - m) + wr * m * 0.9f;
        }
        lfo += 0.7 * a.getNumSamples() / rate;
        lfo -= std::floor (lfo);
    }

private:
    static constexpr int kLines = 8, kDiff = 4;
    static constexpr float kMs[kLines] = { 29.7f, 37.1f, 41.1f, 43.7f, 53.3f, 59.9f, 67.7f, 73.1f };
    static constexpr float kDiffMs[kDiff] = { 4.77f, 3.59f, 12.73f, 9.31f };
    std::vector<float> lines[kLines], diff[kDiff], pre;
    float damp[kLines] {};
    int at[kLines] {}, dat[kDiff] {}, preAt = 0;
    float hp = 0;
    double lfo = 0;
    Smooth size, mix;
    double rate = 48000;
};

// ================================================================ delay
class Delay final : public Device
{
public:
    Delay() { setKind (DeviceKind::delay); }
    void prepare (double r, int) override
    {
        rate = r;
        len = juce::nextPowerOfTwo ((int) (rate * 12.1));      // a whole note at 20 bpm
        buf.setSize (2, len);
        mix.prepare (rate);
        mix.snap (p (5));
        reset();
    }
    void reset() override
    {
        buf.clear();
        for (auto& x : lp) x = 0;
        for (auto& x : hp) x = 0;
        now = -1;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext& ctx) override
    {
        static constexpr double beats[] = { 0.125, 0.25, 0.375, 0.5, 0.75, 1, 1.5, 2, 4 };
        const double want = juce::jlimit (1.0, (double) len - 4, beats[juce::jlimit (0, 8, (int) p (0))] * 60 / ctx.bpm * rate);
        if (now < 0) now = want;
        const float fb = p (1), lpC = 1 - std::exp (-juce::MathConstants<float>::twoPi * p (4) / (float) rate),
                    hpC = 1 - std::exp (-juce::MathConstants<float>::twoPi * p (3) / (float) rate);
        const bool ping = p (2) > 0.5f;
        mix.target = p (5);
        float* ch[2] = { a.getWritePointer (0), a.getWritePointer (1) };
        float* b[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
        const int mask = len - 1;
        for (int n = 0; n < a.getNumSamples(); ++n)
        {
            if (std::abs (want - now) > 0.5)
                now += 0.0004 * (want - now);
            else
                now = want;
            const double pos = write - now + len;
            const int k = (int) std::floor (pos);
            const float f = (float) (pos - k), m = mix.next();
            float y[2];
            for (int c = 0; c < 2; ++c)
            {
                const float v = b[c][k & mask] + f * (b[c][(k + 1) & mask] - b[c][k & mask]);
                lp[c] += lpC * (v - lp[c]);
                hp[c] += hpC * (lp[c] - hp[c]);
                y[c] = p (4) > 19900 && p (3) < 21 ? v : lp[c] - hp[c];
            }
            if (ping)
            {
                b[0][write] = 0.5f * (ch[0][n] + ch[1][n]) + fb * y[1];
                b[1][write] = fb * y[0];
                if (fb < 0.001f) b[1][write] = y[0];
            }
            else
                for (int c = 0; c < 2; ++c) b[c][write] = ch[c][n] + fb * y[c];
            for (int c = 0; c < 2; ++c) ch[c][n] = ch[c][n] * (1 - m) + y[c] * m;
            write = (write + 1) & mask;
        }
    }

private:
    juce::AudioBuffer<float> buf;
    int len = 2, write = 0;
    double now = -1, rate = 48000;
    float lp[2] {}, hp[2] {};
    Smooth mix;
};

// ================================================================ limiter
// Look-ahead: the gain is the smallest one wanted in the window, then averaged over it, so peaks never pass the ceiling.
class LookAheadLimiter final : public Device
{
public:
    LookAheadLimiter() { setKind (DeviceKind::limiter); }
    void prepare (double r, int) override
    {
        rate = r;
        look = std::max (8, (int) (rate * 0.0015));
        delay.setSize (2, look);
        wanted.assign ((size_t) look + 1, 1);
        average.assign ((size_t) look, 1);
        deque.assign ((size_t) look + 2, 0);
        reset();
    }
    int latency() const override { return look; }
    void reset() override
    {
        delay.clear();
        std::fill (wanted.begin(), wanted.end(), 1.0f);
        std::fill (average.begin(), average.end(), 1.0f);
        sum = look;
        at = head = count = 0;
        time = 0;
        env = 1;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        const float in = dbToGain (p (0)), ceil = dbToGain (p (1)), rel = coefMs (p (2), rate);
        auto* l = a.getWritePointer (0);
        auto* r = a.getWritePointer (1);
        float least = 1;
        const int w = look + 1;
        for (int n = 0; n < a.getNumSamples(); ++n)
        {
            const float x = l[n] * in, y = r[n] * in, peak = std::max (std::abs (x), std::abs (y));
            const float want = peak > ceil ? ceil / peak : 1.0f;
            // sliding minimum over the look-ahead window
            const juce::uint32 oldest = time >= (juce::uint32) look ? time - (juce::uint32) look : 0;
            while (count > 0 && deque[(size_t) head] < oldest) pop();
            while (count > 0 && wanted[deque[(size_t) ((head + count - 1) % w)] % (juce::uint32) w] >= want) --count;
            wanted[time % (juce::uint32) w] = want;
            deque[(size_t) ((head + count) % w)] = time;
            ++count;
            ++time;
            const float low = wanted[deque[(size_t) head] % (juce::uint32) w];
            env = low < env ? low : env + rel * (low - env);
            sum += (double) env - average[(size_t) at];
            average[(size_t) at] = env;
            const float g = std::min (1.0f, (float) (sum / look));
            const float ol = delay.getSample (0, at), orr = delay.getSample (1, at);
            delay.setSample (0, at, x);
            delay.setSample (1, at, y);
            if (++at >= look)
            {
                at = 0;
                sum = 0;      // no drift
                for (auto v : average) sum += v;
            }
            l[n] = juce::jlimit (-ceil, ceil, ol * g);
            r[n] = juce::jlimit (-ceil, ceil, orr * g);
            least = std::min (least, g);
        }
        activity.store (-gainToDb (least), std::memory_order_relaxed);
    }

private:
    void pop()
    {
        head = (head + 1) % (look + 1);
        --count;
    }
    juce::AudioBuffer<float> delay;
    std::vector<float> wanted, average;
    std::vector<juce::uint32> deque;
    int look = 64, at = 0, head = 0, count = 0;
    juce::uint32 time = 0;
    double sum = 0, rate = 48000;
    float env = 1;
};

// ================================================================ filter
class Filter final : public Device
{
public:
    Filter() { setKind (DeviceKind::filter); }
    void prepare (double r, int) override
    {
        rate = r;
        cut.prepare (rate, 8);
        cut.snap (std::log (p (1)));
        reset();
    }
    void reset() override
    {
        for (auto& f : svf) f.reset();
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        cut.target = std::log (p (1));
        const int mode = juce::jlimit (0, 2, (int) p (0));
        const float drive = dbToGain (p (3)), undo = 1 / std::sqrt (drive), mix = p (4);
        const bool driven = p (3) > 0.01f;
        float* ch[2] = { a.getWritePointer (0), a.getWritePointer (1) };
        for (int n = 0; n < a.getNumSamples(); ++n)
        {
            const float c = cut.next();
            if ((n & 15) == 0)
                for (auto& f : svf) f.set (std::exp (c), p (2), rate);
            for (int k = 0; k < 2; ++k)
            {
                const float x = ch[k][n], d = driven ? std::tanh (x * drive) * undo : x;
                const float y = svf[k].run (d)[(size_t) mode] * (mode == 1 ? svf[k].k : 1.0f);
                ch[k][n] = x * (1 - mix) + y * mix;
            }
        }
    }

private:
    Svf svf[2];
    Smooth cut;
    double rate = 48000;
};

// ================================================================ utility
class Utility final : public Device
{
public:
    Utility() { setKind (DeviceKind::utility); }
    void prepare (double r, int) override
    {
        gain.prepare (r);
        gain.snap (dbToGain (p (0)));
        width.prepare (r);
        width.snap (p (1));
        low = 1 - std::exp (-juce::MathConstants<float>::twoPi * 120 / (float) r);
        lp = 0;
    }
    void reset() override { lp = 0; }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        gain.target = p (0) <= -59.9f ? 0.0f : dbToGain (p (0));
        width.target = p (1);
        const bool bass = p (2) > 0.5f;
        const float sign = p (3) > 0.5f ? -1.0f : 1.0f;
        auto* l = a.getWritePointer (0);
        auto* r = a.getWritePointer (1);
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const float g = gain.next() * sign, w = width.next();
            const float m = 0.5f * (l[i] + r[i]);
            float s = 0.5f * (l[i] - r[i]);
            lp += low * (s - lp);
            if (bass) s -= lp;
            s *= w;
            l[i] = (m + s) * g;
            r[i] = (m - s) * g;
        }
    }

private:
    Smooth gain, width;
    float low = 0.01f, lp = 0;
};
}

// ================================================================ de-esser
namespace
{
class DeEsser final : public Device
{
public:
    DeEsser() { setKind (DeviceKind::deesser); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override
    {
        for (auto& s : lp) s[0] = s[1] = 0;
        sharp = whole = 0;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        const float c = 1 - std::exp (-juce::MathConstants<float>::twoPi * p (0) / (float) rate), least = std::pow (10.0f, -p (2) / 20), amount = p (1);
        const float att = 1 - std::exp (-1 / (float) (0.001 * rate)), rel = 1 - std::exp (-1 / (float) (0.06 * rate));
        float most = 0;
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            float high[2];
            float h = 0, w = 0;
            for (int k = 0; k < 2; ++k)
            {
                // what is left over the crossover; the two parts add up to the sound again
                const float x = a.getSample (k, i);
                lp[k][0] += c * (x - lp[k][0]);
                lp[k][1] += c * (lp[k][0] - lp[k][1]);
                high[k] = x - lp[k][1];
                h = std::max (h, std::abs (high[k]));
                w = std::max (w, std::abs (x));
            }
            sharp += (h > sharp ? att : rel) * (h - sharp);
            whole += (w > whole ? att : rel) * (w - whole);
            // only where the top is most of what there is
            const float share = whole > 1e-4f ? sharp / whole : 0.0f, over = juce::jlimit (0.0f, 1.0f, (share - (0.75f - 0.45f * amount)) * 3);
            const float g = 1 - (1 - least) * over * std::min (1.0f, amount * 2);
            most = std::max (most, -20 * std::log10 (std::max (0.01f, g)));
            for (int k = 0; k < 2; ++k) a.setSample (k, i, a.getSample (k, i) - high[k] * (1 - g));
        }
        activity.store (most, std::memory_order_relaxed);
    }

private:
    double rate = 48000;
    float lp[2][2] {}, sharp = 0, whole = 0;
};

// The rack itself only holds its macros and chain levels; the engine runs its chains (Engine::renderRack).
class Rack final : public Device
{
public:
    Rack() { setKind (DeviceKind::rack); }
    void prepare (double, int) override {}
    void reset() override {}
    void process (juce::AudioBuffer<float>&, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override {}
};
}

DevicePtr makeEffect (DeviceKind k)
{
    switch (k)
    {
        case DeviceKind::eq: return std::make_shared<Eq>();
        case DeviceKind::compressor: return std::make_shared<Compressor>();
        case DeviceKind::reverb: return std::make_shared<Reverb>();
        case DeviceKind::delay: return std::make_shared<Delay>();
        case DeviceKind::limiter: return std::make_shared<LookAheadLimiter>();
        case DeviceKind::filter: return std::make_shared<Filter>();
        case DeviceKind::utility: return std::make_shared<Utility>();
        case DeviceKind::looper: return std::make_shared<Looper>();
        case DeviceKind::beatRepeat: return makeBeatRepeat();
        case DeviceKind::amp: return makeAmp();
        case DeviceKind::core: return makeFxCore();
        case DeviceKind::tune: return makeTune();
        case DeviceKind::deesser: return std::make_shared<DeEsser>();
        case DeviceKind::rack: return std::make_shared<Rack>();
        default: return isTen (k) ? makeTen (k) : makePedal (k);
    }
}
}
