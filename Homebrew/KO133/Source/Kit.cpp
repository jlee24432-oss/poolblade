// Procedurally synthesized factory kit (4 groups x 12 sounds). No external samples.
#include "Engine.h"
#include <mutex>

namespace p12
{
namespace kit
{
static constexpr double SR = 44100.0;
static constexpr double TWO_PI = 6.283185307179586;

struct Gen
{
    juce::AudioBuffer<float> b;
    float* d;
    int n;
    juce::Random rnd;
    explicit Gen (double secs, juce::int64 seed) : b (1, (int) (secs * SR)), rnd (seed)
    {
        b.clear();
        d = b.getWritePointer (0);
        n = b.getNumSamples();
    }
    float noise() { return rnd.nextFloat() * 2.0f - 1.0f; }
};

static inline double frac (double x) { return x - std::floor (x); }
static inline float saw (double ph) { return (float) (2.0 * frac (ph) - 1.0); }
static inline float sqr (double ph, double pw = 0.5) { return frac (ph) < pw ? 1.0f : -1.0f; }
static inline float tri (double ph) { double f = frac (ph); return (float) (f < 0.5 ? 4 * f - 1 : 3 - 4 * f); }
static inline double mtof (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }
static inline float expEnv (double t, double tau) { return (float) std::exp (-t / tau); }

struct OnePole
{
    float z = 0;
    float lp (float x, float a) { z += a * (x - z); return z; }
    float hp (float x, float a) { z += a * (x - z); return x - z; }
};

static float coef (double fc) { return (float) (1.0 - std::exp (-TWO_PI * fc / SR)); }

static void normalize (Gen& g, float peak = 0.9f)
{
    float m = g.b.getMagnitude (0, g.n);
    if (m > 1.0e-6f) g.b.applyGain (peak / m);
    // tiny fade out to avoid end clicks
    const int f = juce::jmin (256, g.n);
    for (int i = 0; i < f; ++i) g.d[g.n - 1 - i] *= (float) i / (float) f;
}

// --- group A: drums ---------------------------------------------------------
static void kick (Gen& g)
{
    double ph = 0;
    for (int i = 0; i < g.n; ++i)
    {
        const double t = i / SR;
        const double f = 45.0 + 120.0 * std::exp (-t / 0.035);
        ph += f / SR;
        float s = (float) std::sin (TWO_PI * ph) * expEnv (t, 0.28);
        s += g.noise() * expEnv (t, 0.002) * 0.4f;
        g.d[i] = std::tanh (s * 1.8f);
    }
}

static void snare (Gen& g)
{
    OnePole hp, lp;
    double ph = 0;
    for (int i = 0; i < g.n; ++i)
    {
        const double t = i / SR;
        ph += (185.0 + 60.0 * std::exp (-t / 0.01)) / SR;
        const float tone = (float) std::sin (TWO_PI * ph) * expEnv (t, 0.05);
        const float nz = lp.lp (hp.hp (g.noise(), coef (900)), coef (9000)) * expEnv (t, 0.13);
        g.d[i] = tone * 0.6f + nz * 1.1f;
    }
}

static float metal (double t, const double* fr, int count)
{
    float s = 0;
    for (int k = 0; k < count; ++k) s += sqr (t * fr[k]);
    return s / (float) count;
}

static void hat (Gen& g, double decay)
{
    static const double fr[] = { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
    OnePole hp1, hp2;
    for (int i = 0; i < g.n; ++i)
    {
        const double t = i / SR;
        float s = metal (t, fr, 6) * 0.6f + g.noise() * 0.5f;
        s = hp2.hp (hp1.hp (s, coef (7000)), coef (7000));
        g.d[i] = s * expEnv (t, decay);
    }
}

static void clap (Gen& g)
{
    OnePole hp, lp;
    for (int i = 0; i < g.n; ++i)
    {
        const double t = i / SR;
        float env = 0;
        for (int k = 0; k < 3; ++k)
        {
            const double tk = t - k * 0.011;
            if (tk >= 0) env = juce::jmax (env, expEnv (tk, 0.006));
        }
        if (t > 0.022) env = juce::jmax (env, expEnv (t - 0.022, 0.12) * 0.8f);
        const float nz = lp.lp (hp.hp (g.noise(), coef (1000)), coef (5000));
        g.d[i] = nz * env;
    }
}

static void rim (Gen& g)
{
    for (int i = 0; i < g.n; ++i)
    {
        const double t = i / SR;
        g.d[i] = (float) (std::sin (TWO_PI * 1700 * t) * 0.6 + std::sin (TWO_PI * 480 * t)) * expEnv (t, 0.012)
               + g.noise() * expEnv (t, 0.002) * 0.5f;
    }
}

static void tom (Gen& g, double f0)
{
    double ph = 0;
    for (int i = 0; i < g.n; ++i)
    {
        const double t = i / SR;
        ph += f0 * (1.0 + 0.6 * std::exp (-t / 0.04)) / SR;
        g.d[i] = (float) std::sin (TWO_PI * ph) * expEnv (t, 0.22) + g.noise() * expEnv (t, 0.004) * 0.2f;
    }
}

static void shaker (Gen& g)
{
    OnePole hp;
    for (int i = 0; i < g.n; ++i)
    {
        const double t = i / SR;
        const float env = (float) (juce::jmin (1.0, t / 0.02) * std::exp (-juce::jmax (0.0, t - 0.02) / 0.05));
        g.d[i] = hp.hp (g.noise(), coef (5000)) * env;
    }
}

static void crash (Gen& g)
{
    static const double fr[] = { 245.0, 343.3, 431.8, 591.2, 678.9, 913.7 };
    OnePole hp;
    for (int i = 0; i < g.n; ++i)
    {
        const double t = i / SR;
        float s = metal (t, fr, 6) * 0.5f + g.noise() * 0.6f;
        g.d[i] = hp.hp (s, coef (4000)) * expEnv (t, 0.9);
    }
}

static void cowbell (Gen& g)
{
    OnePole bp1, bp2;
    for (int i = 0; i < g.n; ++i)
    {
        const double t = i / SR;
        float s = sqr (t * 540.0) + sqr (t * 800.0);
        s = bp2.lp (bp1.hp (s, coef (500)), coef (2500));
        g.d[i] = s * (float) (0.6 * std::exp (-t / 0.02) + 0.4 * std::exp (-t / 0.18));
    }
}

static void perc (Gen& g)
{
    double ph = 0, mph = 0;
    for (int i = 0; i < g.n; ++i)
    {
        const double t = i / SR;
        mph += 1310.0 / SR;
        ph += (520.0 + 900.0 * std::sin (TWO_PI * mph) * std::exp (-t / 0.03)) / SR;
        g.d[i] = (float) std::sin (TWO_PI * ph) * expEnv (t, 0.09);
    }
}

// --- group B: melodic one-shots -------------------------------------------------
static void synthNote (Gen& g, int type, double midi, double decay)
{
    const double f = mtof (midi);
    double ph[4] = { 0, 0.25, 0.5, 0.75 };
    OnePole lp, lp2;
    float ks[2048] = {}; int ksLen = 0, ksPos = 0;
    if (type == 4)
    {
        ksLen = juce::jlimit (2, 2047, (int) (SR / f));
        for (int k = 0; k < ksLen; ++k) ks[k] = g.noise();
    }

    for (int i = 0; i < g.n; ++i)
    {
        const double t = i / SR;
        float s = 0;
        switch (type)
        {
            case 0: // 808
            {
                ph[0] += f * (1.0 + 1.5 * std::exp (-t / 0.012)) / SR;
                s = std::tanh ((float) std::sin (TWO_PI * ph[0]) * 2.2f) * expEnv (t, decay);
                break;
            }
            case 1: ph[0] += f / SR; s = (float) std::sin (TWO_PI * ph[0]) * expEnv (t, decay); break;
            case 2: // saw bass
            {
                ph[0] += f / SR; ph[1] += f * 1.006 / SR;
                const float raw = (saw (ph[0]) + saw (ph[1])) * 0.5f;
                s = lp.lp (raw, coef (200 + 2500 * std::exp (-t / 0.08))) * expEnv (t, decay);
                break;
            }
            case 3: ph[0] += f / SR; s = lp.lp (sqr (ph[0]), coef (900 + 3000 * std::exp (-t / 0.05))) * expEnv (t, decay); break;
            case 4: // karplus pluck
            {
                const int nx = (ksPos + 1) % ksLen;
                const float y = 0.5f * (ks[ksPos] + ks[nx]) * 0.996f;
                s = ks[ksPos];
                ks[ksPos] = y;
                ksPos = nx;
                break;
            }
            case 5: // bell FM
            {
                ph[0] += f / SR; ph[1] += f * 3.5 / SR;
                s = (float) std::sin (TWO_PI * ph[0] + 2.5 * std::exp (-t / 0.4) * std::sin (TWO_PI * ph[1])) * expEnv (t, decay);
                break;
            }
            case 6: // organ
            {
                ph[0] += f / SR;
                s = (float) (std::sin (TWO_PI * ph[0]) + 0.5 * std::sin (TWO_PI * ph[0] * 2) + 0.3 * std::sin (TWO_PI * ph[0] * 3) + 0.2 * std::sin (TWO_PI * ph[0] * 4));
                s *= (float) juce::jmin (1.0, t / 0.01) * expEnv (t, decay);
                break;
            }
            case 7: // brass stab
            {
                ph[0] += f / SR; ph[1] += f * 1.004 / SR; ph[2] += f * 0.996 / SR;
                const float raw = (saw (ph[0]) + saw (ph[1]) + saw (ph[2])) / 3.0f;
                const double cut = 300 + 3500 * juce::jmin (1.0, t / 0.04) * std::exp (-t / 0.25);
                s = lp2.lp (lp.lp (raw, coef (cut)), coef (cut)) * expEnv (t, decay);
                break;
            }
            case 8: // pad
            {
                for (int k = 0; k < 4; ++k) ph[k] += f * (1.0 + (k - 1.5) * 0.004) / SR;
                const float raw = (saw (ph[0]) + saw (ph[1]) + saw (ph[2]) + saw (ph[3])) * 0.25f;
                const float env = (float) (juce::jmin (1.0, t / 0.4) * std::exp (-juce::jmax (0.0, t - 0.4) / decay));
                s = lp.lp (raw, coef (1400)) * env;
                break;
            }
            case 9: // lead
            {
                ph[0] += f / SR; ph[1] += f * 1.01 / SR;
                s = lp.lp ((sqr (ph[0], 0.3) + saw (ph[1])) * 0.5f, coef (4000)) * expEnv (t, decay);
                break;
            }
            case 10: // glass
            {
                ph[0] += f / SR; ph[1] += f * 7.0 / SR;
                s = (float) std::sin (TWO_PI * ph[0] + 1.2 * std::exp (-t / 0.15) * std::sin (TWO_PI * ph[1])) * expEnv (t, decay);
                break;
            }
            case 11: // kalimba
            {
                ph[0] += f / SR; ph[1] += f * 5.4 / SR;
                s = (float) (std::sin (TWO_PI * ph[0]) * std::exp (-t / decay) + 0.4 * std::sin (TWO_PI * ph[1]) * std::exp (-t / 0.03));
                break;
            }
            default: break;
        }
        g.d[i] = s;
    }
}

// --- group C: chords -----------------------------------------------------------
static void chord (Gen& g, std::initializer_list<int> notes, int style, double decay)
{
    std::vector<double> fs;
    for (int nn : notes) fs.push_back (mtof (48 + nn));
    std::vector<double> ph (fs.size() * 2, 0.0);
    for (size_t k = 0; k < ph.size(); ++k) ph[k] = g.rnd.nextDouble();
    OnePole lp, lp2;
    for (int i = 0; i < g.n; ++i)
    {
        const double t = i / SR;
        float s = 0;
        for (size_t k = 0; k < fs.size(); ++k)
        {
            ph[2 * k] += fs[k] / SR;
            ph[2 * k + 1] += fs[k] * 1.005 / SR;
            if (style == 0) s += (saw (ph[2 * k]) + saw (ph[2 * k + 1])) * 0.5f;
            else if (style == 1) s += (float) (std::sin (TWO_PI * ph[2 * k]) + 0.35 * std::sin (TWO_PI * ph[2 * k] * 2) * std::exp (-t / 0.3) + 0.15 * std::sin (TWO_PI * ph[2 * k] * 3) * std::exp (-t / 0.15));
            else s += (sqr (ph[2 * k], 0.4) + tri (ph[2 * k + 1])) * 0.5f;
        }
        s /= (float) fs.size();
        if (style != 1)
        {
            const double cut = 400 + 5000 * std::exp (-t / (style == 0 ? 0.15 : 0.3));
            s = lp2.lp (lp.lp (s, coef (cut)), coef (cut));
        }
        g.d[i] = s * (float) juce::jmin (1.0, t / 0.004) * expEnv (t, decay);
    }
}

// --- group D: fx ---------------------------------------------------------------
static void fx (Gen& g, int type)
{
    OnePole a, b;
    double ph = 0, ph2 = 0;
    SVF svf;
    for (int i = 0; i < g.n; ++i)
    {
        const double t = i / SR, u = (double) i / g.n;
        float s = 0;
        switch (type)
        {
            case 0: // riser
            {
                float lp, bp, hp;
                svf.process (g.noise(), svfG ((float) (200 * std::pow (60.0, u)), SR), 0.4f, lp, bp, hp);
                ph += (200 + 1800 * u * u) / SR;
                s = (bp * 0.7f + (float) std::sin (TWO_PI * ph) * 0.3f) * (float) (u * u);
                break;
            }
            case 1: // downlifter
            {
                float lp, bp, hp;
                svf.process (g.noise(), svfG ((float) (9000 * std::pow (0.02, u)), SR), 0.5f, lp, bp, hp);
                s = bp * (float) (1.0 - u);
                break;
            }
            case 2: ph += (3000 * std::exp (-t / 0.03) + 60) / SR; s = sqr (ph) * expEnv (t, 0.15); break; // zap
            case 3: ph += (1800 - 1500 * juce::jmin (1.0, t / 0.25)) / SR; s = saw (ph) * expEnv (t, 0.2) * (sqr (t * 30) * 0.5f + 0.5f); break; // laser
            case 4: // vinyl
            {
                s = a.lp (g.noise(), coef (3000)) * 0.15f;
                if (g.rnd.nextFloat() < 0.0008f) s += g.noise() * 2.0f;
                break;
            }
            case 5: // boom
            {
                ph += (35 + 80 * std::exp (-t / 0.1)) / SR;
                s = (float) std::sin (TWO_PI * ph) * expEnv (t, 0.9) + a.lp (g.noise(), coef (300)) * expEnv (t, 0.4) * 2.0f;
                s = std::tanh (s * 1.5f);
                break;
            }
            case 6: // reverse cymbal
            {
                static const double fr[] = { 245.0, 343.3, 431.8, 591.2, 678.9, 913.7 };
                s = a.hp (metal (t, fr, 6) * 0.5f + g.noise() * 0.6f, coef (5000)) * (float) std::pow (u, 3.0);
                break;
            }
            case 7: ph += 1760 / SR; s = (float) std::sin (TWO_PI * ph) * expEnv (t, 0.04); break; // blip
            case 8: // glitch
            {
                const int seg = (int) (t * 40);
                juce::Random r (seg * 7919 + 13);
                const double f = 100 + r.nextFloat() * 3000;
                ph += f / SR;
                s = (seg % 3 == 0 ? g.noise() : sqr (ph)) * (r.nextFloat() > 0.3f ? 1.0f : 0.0f);
                break;
            }
            case 9: ph2 += 4.0 / SR; ph += (900 + 400 * std::sin (TWO_PI * ph2)) / SR; s = tri (ph); break; // siren
            case 10: s = b.hp (g.noise(), coef (300)) * expEnv (t, 0.25); break; // noise hit
            case 11: // vox "ah": pulse through formants
            {
                ph += mtof (57) * (1.0 + 0.006 * std::sin (TWO_PI * 5.0 * t)) / SR;
                const float src = saw (ph);
                static SVF f1, f2, f3;
                if (i == 0) { f1.reset(); f2.reset(); f3.reset(); }
                float lp, bp1, bp2, bp3, hp;
                f1.process (src, svfG (800, SR), 0.15f, lp, bp1, hp);
                f2.process (src, svfG (1150, SR), 0.15f, lp, bp2, hp);
                f3.process (src, svfG (2900, SR), 0.2f, lp, bp3, hp);
                s = (bp1 + bp2 * 0.6f + bp3 * 0.25f) * (float) (juce::jmin (1.0, t / 0.05) * juce::jmin (1.0, (1.0 - u) / 0.2));
                break;
            }
            default: break;
        }
        g.d[i] = s;
    }
}

static const char* names[kGroups][kPads] = {
    { "KICK", "SNARE", "HAT", "OPEN HAT", "CLAP", "RIM", "TOM LO", "TOM HI", "SHAKER", "CRASH", "COWBELL", "PERC" },
    { "808", "SUB", "SAW BASS", "SQR BASS", "PLUCK", "BELL", "ORGAN", "BRASS", "PAD", "LEAD", "GLASS", "KALIMBA" },
    { "MIN7", "MAJ7", "MIN9", "SUS4", "DOM7", "MAJ", "MIN", "ADD9", "DIM", "STAB", "KEYS", "CHIME" },
    { "RISER", "DOWNER", "ZAP", "LASER", "VINYL", "BOOM", "REV CYM", "BLIP", "GLITCH", "SIREN", "NOISE", "VOX AH" }
};

SamplePtr makeBuiltin (int group, int pad)
{
    const juce::int64 seed = 1000 + group * 100 + pad;
    std::unique_ptr<Gen> g;
    auto mk = [&] (double secs) { g = std::make_unique<Gen> (secs, seed); return std::ref (*g); };

    switch (group)
    {
        case 0:
            switch (pad)
            {
                case 0: kick (mk (0.9)); break;
                case 1: snare (mk (0.45)); break;
                case 2: hat (mk (0.15), 0.025); break;
                case 3: hat (mk (0.7), 0.22); break;
                case 4: clap (mk (0.5)); break;
                case 5: rim (mk (0.12)); break;
                case 6: tom (mk (0.7), 95); break;
                case 7: tom (mk (0.6), 160); break;
                case 8: shaker (mk (0.2)); break;
                case 9: crash (mk (2.2)); break;
                case 10: cowbell (mk (0.5)); break;
                default: perc (mk (0.35)); break;
            }
            break;
        case 1:
        {
            static const double midi[kPads] = { 36, 36, 36, 36, 48, 72, 60, 60, 60, 72, 84, 72 };
            static const double dec[kPads] = { 0.9, 0.8, 0.35, 0.3, 1.0, 1.2, 0.6, 0.35, 1.2, 0.35, 0.8, 0.5 };
            static const double len[kPads] = { 1.8, 1.4, 0.8, 0.7, 1.5, 2.5, 1.2, 0.9, 3.0, 0.9, 2.0, 1.2 };
            synthNote (mk (len[pad]), pad, midi[pad], dec[pad]);
            break;
        }
        case 2:
            switch (pad)
            {
                case 0: chord (mk (1.2), { 0, 3, 7, 10 }, 0, 0.4); break;
                case 1: chord (mk (1.5), { 0, 4, 7, 11 }, 1, 0.6); break;
                case 2: chord (mk (1.5), { 0, 3, 7, 10, 14 }, 1, 0.6); break;
                case 3: chord (mk (1.2), { 0, 5, 7, 12 }, 0, 0.4); break;
                case 4: chord (mk (1.2), { 0, 4, 7, 10 }, 2, 0.4); break;
                case 5: chord (mk (1.2), { 0, 4, 7, 12 }, 0, 0.35); break;
                case 6: chord (mk (1.2), { 0, 3, 7, 12 }, 0, 0.35); break;
                case 7: chord (mk (1.5), { 0, 4, 7, 14 }, 1, 0.6); break;
                case 8: chord (mk (1.0), { 0, 3, 6, 9 }, 2, 0.3); break;
                case 9: chord (mk (0.6), { 0, 7, 12, 15 }, 0, 0.12); break;
                case 10: chord (mk (2.0), { 0, 7, 10, 15, 19 }, 1, 0.9); break;
                default: chord (mk (2.0), { 12, 19, 24, 28 }, 1, 0.8); break;
            }
            break;
        default:
        {
            static const double len[kPads] = { 2.5, 1.5, 0.5, 0.6, 2.0, 2.0, 1.5, 0.2, 0.8, 1.5, 0.6, 1.2 };
            fx (mk (len[pad]), pad);
            break;
        }
    }

    normalize (*g, group == 0 ? 0.95f : 0.8f);
    auto s = std::make_shared<Sample>();
    s->buf = std::move (g->b);
    s->rate = SR;
    s->name = names[group][pad];
    s->computePeaks();
    return s;
}

SamplePtr get (int group, int pad)
{
    static std::mutex m;
    static SamplePtr cache[kGroups][kPads];
    std::lock_guard<std::mutex> lk (m);
    group = juce::jlimit (0, kGroups - 1, group);
    pad = juce::jlimit (0, kPads - 1, pad);
    if (cache[group][pad] == nullptr) cache[group][pad] = makeBuiltin (group, pad);
    return cache[group][pad];
}
} // namespace kit
} // namespace p12
