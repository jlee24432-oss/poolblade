// Ten pedals for guitars and basses.
#include "Engine/Biquad.h"
#include "Engine/Device.h"
#include <algorithm>
#include <juce_dsp/juce_dsp.h>

namespace lb
{
namespace
{
constexpr float kTwoPi = juce::MathConstants<float>::twoPi;
float coef (float ms, double rate)
{
    return 1 - std::exp (-1 / (float) (std::max (0.05f, ms) * 0.001 * rate));
}
float fromDb (float db)
{
    return std::pow (10.0f, db / 20);
}
// Knobs that are turned must not be heard as steps.
struct Glide
{
    float now = 0;
    bool fresh = true;
    float next (float want, float c)
    {
        if (fresh) now = want;
        fresh = false;
        return now += c * (want - now);
    }
};

// ================================================================ overdrive, distortion, fuzz
class Dirt final : public Device
{
public:
    enum
    {
        drive,
        tone,
        blend,
        level
    };
    explicit Dirt (DeviceKind k) : kind (k) { setKind (k); }
    void prepare (double r, int) override
    {
        rate = r;
        over = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
        over->initProcessing ((size_t) kMaxBlock);
        late = (int) std::lround (over->getLatencyInSamples());
        wet.setSize (2, kMaxBlock);
        for (auto& d : dry) d.assign ((size_t) std::max (1, late), 0.0f);
        reset();
    }
    int latency() const override { return late; }
    void reset() override
    {
        if (over) over->reset();
        for (int c = 0; c < 2; ++c)
        {
            for (auto* f : { &pre[c], &mid[c], &top[c], &dc[c], &scoop[c] }) f->clear();
            std::fill (dry[c].begin(), dry[c].end(), 0.0f);
        }
        at = 0;
        lastTone = -1;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        const int n = a.getNumSamples();
        if (const float t = p (tone); std::abs (t - lastTone) > 0.003f)
        {
            lastTone = t;
            for (int c = 0; c < 2; ++c)
            {
                pre[c].high1 (kind == DeviceKind::overdrive ? 420 : kind == DeviceKind::distortion ? 120 : 60, rate);
                mid[c].peak (kind == DeviceKind::fuzz ? 900 : 750, 0.6, kind == DeviceKind::overdrive ? 6 : kind == DeviceKind::distortion ? 3 : -2, rate);
                top[c].low (500 * std::pow (16.0, t), 0.7, rate);
                scoop[c].peak (700, 0.6, kind == DeviceKind::fuzz ? -5 : 0, rate);
                dc[c].high1 (20, rate);
            }
        }
        const float d = p (drive), smooth = coef (8, rate);
        const float gain = kind == DeviceKind::overdrive ? 1.5f + d * d * 55 : kind == DeviceKind::distortion ? 4 + d * d * 220 : 12 + d * d * 700;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) wet.setSample (c, i, mid[c].run (pre[c].run (a.getSample (c, i))));
        juce::dsp::AudioBlock<float> b (wet.getArrayOfWritePointers(), 2, (size_t) n);
        auto up = over->processSamplesUp (b);
        const float was = lastGain;
        for (int c = 0; c < 2; ++c)
        {
            auto* u = up.getChannelPointer ((size_t) c);
            const auto m = up.getNumSamples();
            for (size_t i = 0; i < m; ++i)
            {
                const float g = was + (gain - was) * (float) i / (float) m, x = u[i] * g;
                if (kind == DeviceKind::overdrive)
                    u[i] = x >= 0 ? std::tanh (x) : std::tanh (x * 0.85f) / 0.92f;      // soft, and a little uneven
                else if (kind == DeviceKind::distortion)
                    u[i] = juce::jlimit (-0.7f, 0.7f, x * 0.8f) * 0.85f + std::tanh (x) * 0.25f;
                else
                {
                    // one side is shut off far sooner, and what is quiet is choked
                    const float q = std::abs (u[i]) < 0.0015f ? u[i] / 0.0015f * 0.3f : 1.0f;
                    u[i] = (x >= 0 ? std::min (0.85f, x) : std::max (-0.45f, x * 0.6f)) * q;
                }
            }
        }
        lastGain = gain;
        over->processSamplesDown (b);
        // each is about as loud as what went in
        const float even = kind == DeviceKind::overdrive ? 0.7f : kind == DeviceKind::distortion ? 0.5f : 0.6f, out = fromDb (p (level)) * even, mix = p (blend);
        for (int i = 0; i < n; ++i)
        {
            const float o = gl.next (out, smooth), m = gm.next (mix, smooth);
            for (int c = 0; c < 2; ++c)
            {
                float x = a.getSample (c, i);
                if (late > 0)
                {
                    std::swap (x, dry[c][(size_t) at]);
                }
                const float w = dc[c].run (scoop[c].run (top[c].run (wet.getSample (c, i)))) * o;
                a.setSample (c, i, x * std::sqrt (std::max (0.0f, 1 - m)) + w * m);      // the low end of what is blended in is kept
            }
            if (late > 0) at = (at + 1) % late;
        }
    }

private:
    const DeviceKind kind;
    std::unique_ptr<juce::dsp::Oversampling<float>> over;
    juce::AudioBuffer<float> wet;
    std::vector<float> dry[2];
    ToneFilter pre[2], mid[2], top[2], dc[2], scoop[2];
    Glide gl, gm;
    double rate = 48000;
    float lastTone = -1, lastGain = 1;
    int late = 0, at = 0;
};

// ================================================================ squeezer
class Squeezer final : public Device
{
public:
    Squeezer() { setKind (DeviceKind::squeezer); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override { env = 0; }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        const float threshold = fromDb (-10 - p (0) * 34), make = fromDb (p (0) * 17), att = coef (p (1), rate), rel = coef (160, rate), mix = p (2), out = fromDb (p (3));
        const float smooth = coef (8, rate);
        float most = 0;
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const float x = std::max (std::abs (a.getSample (0, i)), std::abs (a.getSample (1, i)));
            env += (x > env ? att : rel) * (x - env);
            // five to one
            const float g = env > threshold ? std::pow (env / threshold, -0.8f) : 1.0f;
            most = std::max (most, -20 * std::log10 (g));
            const float w = gg.next (make * out, smooth) * g, m = gm.next (mix, smooth);
            for (int c = 0; c < 2; ++c)
            {
                const float v = a.getSample (c, i);
                a.setSample (c, i, v * (1 - m) + v * w * m);
            }
        }
        activity.store (most, std::memory_order_relaxed);
    }

private:
    double rate = 48000;
    float env = 0;
    Glide gg, gm;
};

// ================================================================ wah
class Wah final : public Device
{
public:
    Wah() { setKind (DeviceKind::wah); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override
    {
        env = 0;
        place = -1;
        for (auto& s : st) s[0] = s[1] = 0;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext& ctx) override
    {
        const int how = (int) p (0);
        const float pos = p (1), sense = p (2), q = 1.2f + p (3) * 9, hz = p (4), mix = p (5);
        const float att = coef (6, rate), rel = coef (120, rate), smooth = coef (12, rate);
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const float x = std::max (std::abs (a.getSample (0, i)), std::abs (a.getSample (1, i)));
            env += (x > env ? att : rel) * (x - env);
            float want = pos;
            if (how == 1) want = std::min (1.0f, pos * 0.4f + env * (1 + sense * 9));
            if (how == 2)
            {
                want = juce::jlimit (0.0f, 1.0f, pos + sense * 0.5f * std::sin (phase * kTwoPi));
                phase += hz / (float) rate;
                phase -= std::floor (phase);
            }
            place = place < 0 ? want : place + smooth * (want - place);
            const float f = 280 * std::pow (9.0f, place), g = std::tan (juce::MathConstants<float>::pi * std::min (f, (float) rate * 0.4f) / (float) rate), k = 1 / q,
                        h = 1 / (1 + g * (g + k));
            for (int c = 0; c < 2; ++c)
            {
                const float v = a.getSample (c, i), v3 = v - st[c][1], v1 = h * (st[c][0] + g * v3), v2 = st[c][1] + g * v1;
                st[c][0] = 2 * v1 - st[c][0];
                st[c][1] = 2 * v2 - st[c][1];
                a.setSample (c, i, v * (1 - mix) + (v1 * k * 2.2f + v2 * 0.12f) * mix);
            }
        }
        juce::ignoreUnused (ctx);
    }

private:
    double rate = 48000;
    float env = 0, place = -1, phase = 0, st[2][2] {};
};

// ================================================================ chorus and flanger
class Sweep final : public Device
{
public:
    explicit Sweep (DeviceKind k) : kind (k) { setKind (k); }
    void prepare (double r, int) override
    {
        rate = r;
        size = juce::nextPowerOfTwo ((int) (r * 0.06));
        buf.setSize (2, size);
        reset();
    }
    void reset() override
    {
        buf.clear();
        at = 0;
        back[0] = back[1] = 0;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        const bool flange = kind == DeviceKind::flanger;
        const float hz = p (0), depth = p (1), fb = flange ? p (2) * 0.95f : 0.0f, mix = p (3), smooth = coef (20, rate);
        const float base = (flange ? 0.0012f : 0.012f) * (float) rate, width = (flange ? 0.0045f : 0.008f) * (float) rate, tone = flange ? 0 : p (2);
        const int mask = size - 1;
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const float d = gd.next (depth, smooth), m = gm.next (mix, smooth);
            for (int c = 0; c < 2; ++c)
            {
                // the two sides a quarter of a round apart: wide, and no hole in the middle
                const float s = 0.5f - 0.5f * std::cos (kTwoPi * (phase + (float) c * 0.25f));
                const float del = base + width * d * s;
                const float pos = (float) at - del + (float) size;
                const int k = (int) pos;
                const float f = pos - (float) k;
                const auto* b = buf.getReadPointer (c);
                const float w = b[k & mask] + f * (b[(k + 1) & mask] - b[k & mask]), x = a.getSample (c, i);
                buf.setSample (c, at, x + back[c] * fb);
                back[c] = w;
                lp[c] += (1 - tone * 0.85f) * (w - lp[c]);
                a.setSample (c, i, (x + (flange ? w : lp[c]) * m) / (1 + m * (flange ? 0.6f : 0.35f)));
            }
            at = (at + 1) & mask;
            phase += hz / (float) rate;
            phase -= std::floor (phase);
        }
    }

private:
    const DeviceKind kind;
    juce::AudioBuffer<float> buf;
    double rate = 48000;
    int size = 2, at = 0;
    float phase = 0, back[2] {}, lp[2] {};
    Glide gd, gm;
};

// ================================================================ phaser
class Phaser final : public Device
{
public:
    Phaser() { setKind (DeviceKind::phaser); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override
    {
        for (auto& c : st)
            for (auto& v : c) v = 0;
        back[0] = back[1] = 0;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        const float hz = p (0), depth = p (1), fb = p (2) * 0.9f, mix = p (3);
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            for (int c = 0; c < 2; ++c)
            {
                const float s = 0.5f - 0.5f * std::cos (kTwoPi * (phase + (float) c * 0.12f));
                const float f = 250 * std::pow (12.0f, 0.15f + depth * 0.85f * s), t = std::tan (juce::MathConstants<float>::pi * std::min (f, (float) rate * 0.4f) / (float) rate),
                            k = (t - 1) / (t + 1);
                const float x = a.getSample (c, i);
                float y = x + back[c] * fb;
                for (auto& z : st[c])
                {
                    const float o = k * y + z;
                    z = y - k * o;
                    y = o;
                }
                back[c] = y;
                a.setSample (c, i, x + (y - x) * mix * 0.5f);
            }
            phase += hz / (float) rate;
            phase -= std::floor (phase);
        }
    }

private:
    double rate = 48000;
    float st[2][6] {}, back[2] {}, phase = 0;
};

// ================================================================ tremolo
class Tremolo final : public Device
{
public:
    Tremolo() { setKind (DeviceKind::tremolo); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override { gain[0] = gain[1] = 1; }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext& ctx) override
    {
        static constexpr double beats[] = { 0, 2, 1, 0.75, 0.5, 1.0 / 3, 0.25 };
        const int sync = juce::jlimit (0, 6, (int) p (1));
        const float depth = p (2), shape = p (3), wide = p (4) * 0.5f, smooth = coef (1.5f, rate);
        const double step = sync > 0 ? ctx.bpm / (60 * rate * beats[sync]) : p (0) / rate;
        if (sync > 0 && ctx.playing) phase = ctx.beat / beats[sync];
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            for (int c = 0; c < 2; ++c)
            {
                const float s = std::sin (kTwoPi * (float) (phase - std::floor (phase) + c * wide));
                // from a sine to a square
                const float w = shape > 0.01f ? std::tanh (s * (1 + shape * 12)) / std::tanh (1 + shape * 12) : s;
                gain[c] += smooth * (1 - depth * (0.5f - 0.5f * w) - gain[c]);
                a.setSample (c, i, a.getSample (c, i) * gain[c]);
            }
            phase += step;
        }
        if (phase > 1e6) phase -= std::floor (phase);
    }

private:
    double rate = 48000, phase = 0;
    float gain[2] { 1, 1 };
};

// ================================================================ octaver
class Octaver final : public Device
{
public:
    Octaver() { setKind (DeviceKind::octaver); }
    void prepare (double r, int) override
    {
        rate = r;
        track[0].low (220, 0.7, r);
        track[1].low (220, 0.7, r);
        hp.high (28, 0.7, r);
        up.high (140, 0.7, r);
        smoothOne.low (300, 0.7, r);
        smoothTwo.low (170, 0.7, r);
        reset();
    }
    void reset() override
    {
        for (auto* f : { &track[0], &track[1], &hp, &up, &smoothOne, &smoothTwo }) f->clear();
        env = last = 0;
        high = false;
        one = two = 1;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        const float down = p (0), down2 = p (1), top = p (2), dry = p (3), rel = coef (25, rate), smooth = coef (8, rate), flip = coef (0.4f, rate);
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const float x = 0.5f * (a.getSample (0, i) + a.getSample (1, i));
            // the fundamental, as well as it can be had; every second time it rises, the divider turns over
            const float f = track[1].run (track[0].run (hp.run (x)));
            env = std::max (std::abs (f), env + rel * (std::abs (f) - env));
            const float edge = env * 0.25f;
            if (! high && f > edge && env > 0.001f)
            {
                high = true;
                one = -one;
                if (one > 0) two = -two;
            }
            else if (high && f < -edge)
                high = false;
            softOne += flip * (one - softOne);
            softTwo += flip * (two - softTwo);
            // the sound itself turned over, rather than a bare square: it keeps the player's touch
            const float d1 = smoothOne.run (f * softOne * 1.6f + softOne * env * 0.35f), d2 = smoothTwo.run (softTwo * env * 0.9f);
            const float u = up.run (std::abs (x)) * 1.6f;
            const float add = d1 * g[0].next (down, smooth) * 1.4f + d2 * g[1].next (down2, smooth) * 1.4f + u * g[2].next (top, smooth), k = g[3].next (dry, smooth);
            for (int c = 0; c < 2; ++c) a.setSample (c, i, a.getSample (c, i) * k + add);
        }
    }

private:
    double rate = 48000;
    ToneFilter track[2], hp, up, smoothOne, smoothTwo;
    float env = 0, last = 0, one = 1, two = 1, softOne = 1, softTwo = 1;
    bool high = false;
    Glide g[4];
};
}

DevicePtr makePedal (DeviceKind k)
{
    switch (k)
    {
        case DeviceKind::overdrive:
        case DeviceKind::distortion:
        case DeviceKind::fuzz: return std::make_shared<Dirt> (k);
        case DeviceKind::squeezer: return std::make_shared<Squeezer>();
        case DeviceKind::wah: return std::make_shared<Wah>();
        case DeviceKind::chorus:
        case DeviceKind::flanger: return std::make_shared<Sweep> (k);
        case DeviceKind::phaser: return std::make_shared<Phaser>();
        case DeviceKind::tremolo: return std::make_shared<Tremolo>();
        case DeviceKind::octaver: return std::make_shared<Octaver>();
        default: return {};
    }
}
}
