#pragma once
// AC3D: sampler voice, phaser, hyper/dimension, synthesised impulse responses.
#include "../Engine.h"

namespace a3
{
struct SamplerVoice
{
    p12::SamplePtr current;     // latest sample handed over by the processor
    p12::SamplePtr s;           // sample this voice is playing
    bool active = false, rev = false;
    double pos = 0, a = 0, b = 0;
    float semis = 0, semisTarget = 0, env = 1, atk = 0, rel = 1, gain = 1;
    bool releasing = false;
    float lastL = 0, lastR = 0, resL = 0, resR = 0;   // residue: fades out whatever was cut off, so no clicks

    void kill() { active = false; lastL = lastR = resL = resR = 0; }
    void release() { releasing = true; }
    void glideTo (float st) { semisTarget = st; }
    float position() const { return s != nullptr ? (float) (pos / juce::jmax (1, s->buf.getNumSamples())) : -1.0f; }

    void trigger (p12::SamplePtr smp, float s0, float s1, int slice, float st, bool reverse, bool accent)
    {
        resL += lastL; resR += lastR; lastL = lastR = 0;
        s = std::move (smp);
        const double N = s->buf.getNumSamples();
        const double lo = juce::jmin (s0, s1) * N;
        const double hi = juce::jmax (lo + 64.0, (double) juce::jmax (s0, s1) * N);
        a = lo; b = juce::jmin (hi, N - 1);
        if (slice >= 0) { const double w = (b - a) / 16.0; a += w * slice; b = a + w; }
        rev = reverse; pos = rev ? b - 1.001 : a;
        semis = semisTarget = st; env = 1; atk = 0; rel = 1; releasing = false; gain = accent ? 1.25f : 1.0f;
        active = b - a > 4;
    }

    void render (float& l, float& r, float pitch, float decay, double sr) noexcept
    {
        l = resL; r = resR; resL *= 0.99f; resR *= 0.99f;
        if (! active) return;
        if (pos < a || pos >= b - 1 || env < 0.0005f || rel < 0.001f)
        {
            active = false; resL += lastL; resR += lastR; l += lastL; r += lastR; lastL = lastR = 0; return;
        }
        semis += (semisTarget - semis) * 0.0005f;
        const double inc = s->rate / sr * std::exp2 ((semis + pitch) / 12.0f);
        const int i = (int) pos; const float f = (float) (pos - i);
        const int j = juce::jmin (i + 1, s->buf.getNumSamples() - 1);
        const float* L = s->buf.getReadPointer (0);
        const float* R = s->buf.getReadPointer (s->buf.getNumChannels() > 1 ? 1 : 0);
        atk += (1.0f - atk) * 0.02f;
        if (decay < 0.99f) env *= std::exp (-1.0f / ((0.03f + decay * decay * 1.5f) * (float) sr));
        if (releasing) rel *= 0.997f;
        const float g = atk * env * rel * gain;
        lastL = (L[i] + f * (L[j] - L[i])) * g;
        lastR = (R[i] + f * (R[j] - R[i])) * g;
        l += lastL; r += lastR;
        pos += rev ? -inc : inc;
    }
};

struct Phaser
{
    static constexpr int kStages = 6;
    double sr = 44100; float ph = 0, mix = 0, fbL = 0, fbR = 0; float zl[kStages] {}, zr[kStages] {};
    void prepare (double r) { sr = r; ph = mix = fbL = fbR = 0; for (int i = 0; i < kStages; ++i) zl[i] = zr[i] = 0; }
    void process (float* L, float* R, int n, float rate, float depth, float fb, float mixT) noexcept
    {
        if (mixT <= 0 && mix < 0.0005f) return;
        const float inc = 0.05f * std::pow (120.0f, rate) / (float) sr, sm = 1.0f - std::exp (-1.0f / (0.015f * (float) sr));
        const float k = fb * 0.85f;
        auto coef = [this, depth] (float p)
        {
            const float lfo = 0.5f + 0.5f * std::sin (6.2831853f * p);
            const float fc = 220.0f * std::exp2 (lfo * depth * 4.2f);
            const float t = std::tan (3.14159265f * juce::jmin (fc / (float) sr, 0.45f));
            return (t - 1.0f) / (t + 1.0f);
        };
        auto run = [] (float x, float c, float* z) { for (int s = 0; s < kStages; ++s) { const float y = c * x + z[s]; z[s] = x - c * y; x = y; } return x; };
        for (int i = 0; i < n; ++i)
        {
            ph += inc; if (ph >= 1) ph -= 1;
            mix += (mixT - mix) * sm;
            const float wl = run (L[i] + fbL * k, coef (ph), zl), wr = run (R[i] + fbR * k, coef (ph + 0.22f), zr);
            fbL = std::tanh (wl); fbR = std::tanh (wr);
            L[i] += (wl - L[i]) * mix; R[i] += (wr - R[i]) * mix;
        }
    }
};

// HYPER: 6 slowly drifting detuned copies (micro-delay voices). DIMENSION: four short taps of opposite polarity for width.
struct HyperDim
{
    static constexpr int kV = 6, kSize = 1 << 14;
    double sr = 44100; std::vector<float> bl, br; int w = 0; float ph[kV] {}, hm = 0, dm = 0, sz = 0;
    void prepare (double r) { sr = r; bl.assign (kSize, 0); br.assign (kSize, 0); w = 0; hm = dm = 0; for (int v = 0; v < kV; ++v) ph[v] = v / (float) kV; }
    float tap (const std::vector<float>& b, float d) const noexcept
    {
        float p = (float) w - d; if (p < 0) p += kSize;
        const int i = (int) p; const float f = p - i;
        const float x = b[(size_t) (i & (kSize - 1))];
        return x + f * (b[(size_t) ((i + 1) & (kSize - 1))] - x);
    }
    void process (float* L, float* R, int n, float rate, float det, float hmT, float size, float dmT) noexcept
    {
        if (bl.empty()) return;
        const float sm = 1.0f - std::exp (-1.0f / (0.015f * (float) sr)), ms = (float) sr * 0.001f;
        const float base = 0.08f * std::pow (40.0f, rate) / (float) sr;
        const float depth = (0.15f + det * det * 5.0f) * ms;
        for (int i = 0; i < n; ++i)
        {
            hm += (hmT - hm) * sm; dm += (dmT - dm) * sm; sz += (size - sz) * 0.0005f;
            bl[(size_t) w] = L[i]; br[(size_t) w] = R[i];
            float hl = 0, hr = 0;
            if (hm > 0.0005f)
                for (int v = 0; v < kV; ++v)
                {
                    ph[v] += base * (1.0f + 0.13f * v); if (ph[v] >= 1) ph[v] -= 1;
                    const float d = (6.0f + v * 1.7f) * ms + depth * (1.0f + std::sin (6.2831853f * ph[v]));
                    const float pan = v / (kV - 1.0f);
                    hl += tap (bl, d) * (1.0f - pan); hr += tap (br, d) * pan;
                }
            float dl = 0, dr = 0;
            if (dm > 0.0005f)
            {
                const float u = (2.0f + sz * 20.0f) * ms;
                const float a = tap (bl, u), b = tap (br, u * 1.37f), c = tap (bl, u * 1.91f), d = tap (br, u * 2.43f);
                dl = 0.5f * (a - b + c - d); dr = 0.5f * (b - a + d - c);
            }
            L[i] = L[i] * (1.0f - 0.45f * hm) + hl * 0.5f * hm + dl * dm;
            R[i] = R[i] * (1.0f - 0.45f * hm) + hr * 0.5f * hm + dr * dm;
            w = (w + 1) & (kSize - 1);
        }
    }
};

// Room, Plate, Hall, Spring, Metal, Reverse (type 6 with no file loaded falls back to Plate)
inline juce::AudioBuffer<float> makeIR (int type, float size, double sr)
{
    static const float lens[] = { 0.45f, 1.6f, 3.2f, 1.4f, 1.0f, 1.1f, 1.6f };
    type = juce::jlimit (0, 6, type);
    const float sec = lens[type] * (0.3f + 1.4f * size);
    const int n = juce::jmax (256, (int) (sec * sr));
    juce::AudioBuffer<float> b (2, n); b.clear();
    for (int c = 0; c < 2; ++c)
    {
        juce::Random r (101 + c * 977 + type);
        float lp = 0; float* d = b.getWritePointer (c);
        for (int i = 0; i < n; ++i)
        {
            const float t = (float) (i / sr), u = i / (float) n, noise = r.nextFloat() * 2 - 1;
            float e = std::exp (-6.0f * u);
            const float bright = type == 0 ? 0.35f : type == 2 ? 0.45f * (1 - u * 0.8f) : 0.8f * (1 - u * 0.6f);
            lp += (noise - lp) * bright;
            float x = lp * e;
            if (type == 2) x *= juce::jmin (1.0f, t / 0.03f);
            if (type == 3)
            {
                // spring: repeated downward chirps plus a little wash
                const float period = 0.045f + 0.006f * c, tt = std::fmod (t, period) / period;
                x = e * (0.8f * std::sin (6.2831853f * (1500.0f * tt - 1100.0f * tt * tt) * period) * (1 - tt) + 0.15f * lp);
            }
            if (type == 4)
            {
                static const float f[] = { 187, 313, 466, 701, 1042, 1567, 2389 };
                x = 0.15f * lp * e;
                for (int k = 0; k < 7; ++k) x += 0.2f * std::sin (6.2831853f * f[k] * (1 + 0.004f * c) * t + k * c) * std::exp (-(4.0f + k) * u * 1.4f);
            }
            if (type == 5) x = lp * u * u * juce::jmin (1.0f, (1 - u) * 60.0f);
            d[i] = x;
        }
        b.applyGainRamp (c, n - juce::jmin (n, 200), juce::jmin (n, 200), 1.0f, 0.0f);
    }
    return b;
}
} // namespace a3
