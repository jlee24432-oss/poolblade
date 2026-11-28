// Serrated Blade: a wavetable synth (three oscillators with unison and warps, a sub, noise, two filters, four envelopes,
// eight LFOs, eight macros, a 32-slot matrix, an arpeggiator, an effects rack) with a sixteen-layer rave generator inside:
// samples played the way old rave samplers did (loop points, reverse, dirt, stretched voices, pitch envelopes, a delay).
// All of it original: the tables are computed here.
#include "Core/Serrated.h"
#include "Engine/Device.h"
#include "Engine/FxRack.h"
#include "Engine/Serrated.h"
#include <juce_dsp/juce_dsp.h>
#include <random>

namespace lb
{
using namespace ser;

// ================================================================ tables
namespace
{
constexpr float kTau = juce::MathConstants<float>::twoPi;
constexpr int kTop = 2048, kLevels = 10;
int levelSize (int l) { return std::max (128, kTop >> l); }
int levelHarmonics (int l) { return std::min (levelSize (l) / 2 - 1, 1024 >> l); }

float saw (float x) { return 2 * (x - std::floor (x)) - 1; }
float tri (float x)
{
    x -= std::floor (x);
    return x < 0.25f ? 4 * x : x < 0.75f ? 2 - 4 * x : 4 * x - 4;
}
float sq (float x, float duty = 0.5f) { return x - std::floor (x) < duty ? 1.0f : -1.0f; }
float sn (float x) { return std::sin (kTau * x); }

// one cycle of a built-in table at position t (0..1), phase x (0..1)
float cycle (int table, float t, float x)
{
    switch (table)
    {
        case 0:
        {
            const float s = t * 3;
            if (s < 1) return sn (x) * (1 - s) + tri (x) * s;
            if (s < 2) return tri (x) * (2 - s) + saw (x + 0.5f) * (s - 1);
            return saw (x + 0.5f) * (3 - s) + sq (x) * (s - 2) * 0.8f;
        }
        case 1: return sq (x, 0.5f - t * 0.47f);
        case 2: return saw (x) + t * 0.6f * saw (2 * x + 0.13f) + t * t * 0.45f * saw (3 * x + 0.31f) + t * 0.3f * saw (4 * x + 0.7f);
        case 3:
        {
            const int n = 1 + (int) (t * 47);
            float s = 0;
            for (int k = 1; k <= n; ++k) s += sn (k * x) / (float) k;
            return s;
        }
        case 4:
        {
            // five vowels, sung at about 110 Hz: harmonics weighted by where the mouth rings
            static const float f[5][3] = { { 800, 1150, 2900 }, { 400, 2000, 2550 }, { 300, 2300, 3000 }, { 450, 800, 2830 }, { 325, 700, 2530 } };
            const float s5 = t * 4;
            const int a = std::min (3, (int) s5);
            const float m = s5 - (float) a;
            float out = 0;
            for (int k = 1; k <= 60; ++k)
            {
                const float hz = 110.0f * (float) k;
                float g = 0;
                for (int q = 0; q < 3; ++q)
                {
                    const float fc = f[a][q] + (f[a + 1][q] - f[a][q]) * m, w = 90.0f + 40.0f * (float) q;
                    g += std::exp (-((hz - fc) * (hz - fc)) / (2 * w * w)) / (1.0f + (float) q * 0.6f);
                }
                out += g * sn (k * x) * (1.0f / std::sqrt ((float) k));
            }
            return out;
        }
        case 5:
        {
            const float d = 0.5f - t * 0.38f;
            return 0.6f * (saw (x) - saw (x + d)) + 0.45f * saw (2 * x) + 0.25f * sq (x, d);
        }
        case 6:
        {
            static const int h[] = { 1, 2, 3, 4, 6, 8, 12, 16 };
            float s = 0;
            for (int i = 0; i < 8; ++i) s += sn ((float) h[i] * x + 0.07f * (float) i) * std::pow (0.35f + 0.6f * t, (float) i) * (i % 2 == 0 ? 1.0f : 0.8f);
            return s + 0.25f * t * sq (x);
        }
        case 7: return saw (x) + saw (x + t * 0.5f) * (1 - 0.3f * t);
        case 8: return std::sin (kTau * x + t * 6.0f * std::sin (kTau * 3 * x) + t * 1.5f * std::sin (kTau * 7 * x));
        case 9:
        {
            const float steps = 64.0f - t * 60.0f, levels = 32.0f - t * 29.0f;
            const float q = std::floor (x * steps) / steps;
            return std::round ((sn (q) * 0.7f + saw (q * 2) * 0.3f * t) * levels) / levels;
        }
        case 10:
        {
            static const float bars[4][9] = { { 8, 8, 8, 0, 0, 0, 0, 0, 0 }, { 8, 8, 8, 8, 0, 0, 0, 0, 8 }, { 6, 8, 8, 6, 4, 0, 3, 0, 4 }, { 8, 6, 8, 8, 8, 6, 8, 6, 8 } };
            static const float ratio[9] = { 0.5f, 1.5f, 1, 2, 3, 4, 5, 6, 8 };
            const float s4 = t * 3;
            const int a = std::min (2, (int) s4);
            const float m = s4 - (float) a;
            float s = 0;
            for (int i = 0; i < 9; ++i)
            {
                // the sub-octave bars become whole harmonics of the doubled cycle
                const float r = ratio[i] * 2;
                s += (bars[a][i] + (bars[a + 1][i] - bars[a][i]) * m) / 8.0f * sn (r * x);
            }
            return s;
        }
        case 11: return std::sin (juce::MathConstants<float>::halfPi * (1 + t * 9) * sn (x));
        case 12:
        {
            const float r = 1 + t * 7;
            return saw (x * r) * (1 - 0.5f * x);
        }
        default:
        {
            const float a = sn (x) + t * 0.8f * sn (2 * x + 0.25f) * sn (x), b = std::tanh ((2 + 6 * t) * a);
            return b * 0.8f + t * 0.3f * saw (3 * x) * sn (x);
        }
    }
}

std::unique_ptr<juce::dsp::FFT>& fftOf (int order)
{
    static std::unique_ptr<juce::dsp::FFT> f[13];
    static std::mutex m;
    const std::lock_guard<std::mutex> l (m);
    if (! f[order]) f[order] = std::make_unique<juce::dsp::FFT> (order);
    return f[order];
}
}

// A table: frames of one cycle each, every frame kept at ten levels of brightness so high notes do not fold back.
struct Wavetable
{
    int frames = 0;
    std::vector<float> data;      // frame by frame, level by level, each level with one more sample for reading
    std::vector<size_t> at;       // where [frame][level] starts
    const float* get (int frame, int level) const { return data.data() + at[(size_t) (frame * kLevels + level)]; }

    // from single cycles of kTop samples
    static std::shared_ptr<Wavetable> build (const std::vector<std::vector<float>>& cycles)
    {
        auto w = std::make_shared<Wavetable>();
        w->frames = (int) cycles.size();
        size_t per = 0;
        for (int l = 0; l < kLevels; ++l) per += (size_t) levelSize (l) + 1;
        w->data.assign (per * (size_t) w->frames, 0.0f);
        w->at.resize ((size_t) (w->frames * kLevels));
        std::vector<float> spec (kTop * 2), buf;
        auto& fwd = *fftOf (11);
        for (int f = 0; f < w->frames; ++f)
        {
            std::fill (spec.begin(), spec.end(), 0.0f);
            std::copy (cycles[(size_t) f].begin(), cycles[(size_t) f].end(), spec.begin());
            fwd.performRealOnlyForwardTransform (spec.data(), true);
            spec[0] = spec[1] = 0;      // no offset
            size_t pos = per * (size_t) f;
            float peak = 0;
            for (int l = 0; l < kLevels; ++l)
            {
                const int n = levelSize (l), h = levelHarmonics (l), order = (int) std::log2 (n);
                buf.assign ((size_t) n * 2, 0.0f);
                const float scale = (float) n / (float) kTop;
                for (int k = 1; k <= h; ++k)
                {
                    buf[(size_t) (2 * k)] = spec[(size_t) (2 * k)] * scale;
                    buf[(size_t) (2 * k + 1)] = spec[(size_t) (2 * k + 1)] * scale;
                }
                fftOf (order)->performRealOnlyInverseTransform (buf.data());
                w->at[(size_t) (f * kLevels + l)] = pos;
                for (int i = 0; i < n; ++i) w->data[pos + (size_t) i] = buf[(size_t) i];
                w->data[pos + (size_t) n] = buf[0];
                if (l == 0)
                    for (int i = 0; i < n; ++i) peak = std::max (peak, std::abs (buf[(size_t) i]));
                pos += (size_t) n + 1;
            }
            // every frame as loud as the others
            if (peak > 1e-6f)
            {
                const float g = 0.9f / peak;
                for (size_t i = per * (size_t) f; i < per * (size_t) (f + 1); ++i) w->data[i] *= g;
            }
        }
        return w;
    }

    // phase 0..1, position 0..1, level by the frequency it plays at
    float read (float phase, float pos, int level) const
    {
        const float fp = juce::jlimit (0.0f, 1.0f, pos) * (float) (frames - 1);
        const int a = std::min (frames - 1, (int) fp), b = std::min (frames - 1, a + 1);
        const float m = fp - (float) a;
        const int n = levelSize (level);
        const float x = (phase - std::floor (phase)) * (float) n;
        const int i = std::min (n - 1, (int) x);
        const float q = x - (float) i;
        const float* ta = get (a, level);
        const float one = ta[i] + q * (ta[i + 1] - ta[i]);
        if (b == a || m < 1e-4f) return one;
        const float* tb = get (b, level);
        return one + m * (tb[i] + q * (tb[i + 1] - tb[i]) - one);
    }
    static int levelFor (double hz, double rate)
    {
        const double most = rate * 0.45 / std::max (1.0, hz);
        int l = 0;
        while (l < kLevels - 1 && (double) levelHarmonics (l) > most) ++l;
        return l;
    }
};

const Wavetable& builtInTable (int i)
{
    static const std::vector<std::shared_ptr<Wavetable>> all = []
    {
        std::vector<std::shared_ptr<Wavetable>> v;
        for (int t = 0; t < kNumTables; ++t)
        {
            const int frames = t == 0 ? 64 : 32;
            std::vector<std::vector<float>> cycles ((size_t) frames, std::vector<float> (kTop));
            for (int f = 0; f < frames; ++f)
                for (int s = 0; s < kTop; ++s) cycles[(size_t) f][(size_t) s] = cycle (t, (float) f / (float) (frames - 1), (float) s / kTop);
            v.push_back (Wavetable::build (cycles));
        }
        return v;
    }();
    return *all[(size_t) juce::jlimit (0, kNumTables - 1, i)];
}

std::shared_ptr<Wavetable> tableFromAudio (const juce::AudioBuffer<float>& a)
{
    const int n = a.getNumSamples();
    if (n < 16) return {};
    auto mono = [&] (int i) { return 0.5f * (a.getSample (0, i) + a.getSample (std::min (1, a.getNumChannels() - 1), i)); };
    std::vector<std::vector<float>> cycles;
    if (n < kTop * 2 || (n <= 4096 && n % kTop != 0))
    {
        // one cycle, however long: stretched to fit
        std::vector<float> c (kTop);
        for (int s = 0; s < kTop; ++s)
        {
            const float x = (float) s * (float) n / kTop;
            const int i = (int) x;
            c[(size_t) s] = mono (i) + (x - (float) i) * (mono ((i + 1) % n) - mono (i));
        }
        cycles.push_back (std::move (c));
    }
    else
        for (int f = 0; f < std::min (256, n / kTop); ++f)
        {
            std::vector<float> c (kTop);
            for (int s = 0; s < kTop; ++s) c[(size_t) s] = mono (f * kTop + s);
            cycles.push_back (std::move (c));
        }
    return Wavetable::build (cycles);
}

float tableSample (int table, float pos, float phase, int level)
{
    return builtInTable (table).read (phase, pos, juce::jlimit (0, kLevels - 1, level));
}

// ================================================================ the instrument
namespace
{
struct Env
{
    int stage = 0;      // 0 off, 1 attack, 2 hold, 3 decay, 4 sustain, 5 release
    float level = 0, t = 0, from = 0, ms = 0;
    bool begun = false;
    static float shape (float t, float c) { return c >= 0 ? 1 - std::pow (1 - t, 1 + 3 * c) : std::pow (t, 1 - 3 * c); }
    void start (bool fromZero)
    {
        stage = 1;
        t = 0;
        ms = 0;
        from = fromZero ? 0.0f : level;
    }
    void release()
    {
        if (stage != 0 && stage != 5)
        {
            stage = 5;
            t = 0;
            from = level;
            begun = false;
        }
    }
    // A shape drawn by hand: run through its points, wait at the sustain point while the key is down,
    // and after it go on from wherever the level is.
    float nextDrawn (const DrawnShape& d, float msStep)
    {
        const auto& p = d.points;
        const float end = p.back().x;
        const float sus = d.sustain >= 0 ? p[(size_t) d.sustain].x : -1.0f;
        switch (stage)
        {
            case 1:
            case 2:
            case 3:
                ms += msStep;
                if (sus >= 0 && ms >= sus)
                {
                    stage = 4;
                    level = p[(size_t) d.sustain].y;
                    break;
                }
                level = ms < p[1].x && from > 0 ? from + (shapeAt (d, ms) - from) * ms / std::max (0.001f, p[1].x) : shapeAt (d, ms);
                if (ms >= end) stage = 0, level = 0;
                break;
            case 4: level = p[(size_t) d.sustain].y; break;
            case 5:
            {
                if (! begun)
                {
                    begun = true;
                    ms = sus >= 0 ? sus : ms;
                    t = ms;      // where the release began
                }
                ms += msStep;
                // no shape left after the sustain point: a short fade
                if (ms >= end)
                {
                    level = std::max (0.0f, level - std::max (from, 0.05f) * msStep / 40.0f);
                    if (level <= 0) stage = 0;
                    break;
                }
                // from the level it had when let go, into the drawn shape over the first stretch
                const size_t nextPoint = (size_t) std::max (0, d.sustain) + 1;
                const float firstEnd = nextPoint < p.size() ? p[nextPoint].x : end;
                const float shapeNow = shapeAt (d, ms);
                if (ms < firstEnd && sus >= 0)
                {
                    const float into = (ms - t) / std::max (0.001f, firstEnd - t);
                    const float startLevel = from, aim = p[nextPoint].y;
                    const float c = p[(size_t) d.sustain].curve, bent = c >= 0 ? 1 - std::pow (1 - into, 1 + 4 * c) : std::pow (into, 1 - 4 * c);
                    level = startLevel + (aim - startLevel) * bent;
                }
                else
                    level = shapeNow;
                break;
            }
            default: level = 0;
        }
        return level;
    }
    // a, h, d, r in samples
    float next (float a, float h, float d, float s, float r, float c)
    {
        switch (stage)
        {
            case 1:
                t += 1 / std::max (1.0f, a);
                level = from + (1 - from) * shape (std::min (1.0f, t), c);
                if (t >= 1) stage = h > 0.5f ? 2 : 3, t = 0, level = 1;
                break;
            case 2:
                t += 1 / std::max (1.0f, h);
                if (t >= 1) stage = 3, t = 0;
                break;
            case 3:
                t += 1 / std::max (1.0f, d);
                level = s + (1 - s) * (1 - shape (std::min (1.0f, t), c));
                if (t >= 1) stage = 4, level = s;
                break;
            case 4: level = s; break;
            case 5:
                t += 1 / std::max (1.0f, r);
                level = from * (1 - shape (std::min (1.0f, t), c));
                if (t >= 1) stage = 0, level = 0;
                break;
            default: level = 0;
        }
        return level;
    }
};

struct Ladder
{
    float s[4] {};
    float run (float x, float g, float k)
    {
        const float fb = std::tanh (x - k * s[3]);
        s[0] += g * (fb - std::tanh (s[0]));
        s[1] += g * (std::tanh (s[0]) - std::tanh (s[1]));
        s[2] += g * (std::tanh (s[1]) - std::tanh (s[2]));
        s[3] += g * (std::tanh (s[2]) - std::tanh (s[3]));
        return s[3];
    }
};

struct FilterState
{
    Svf a[2], b[2], v1[2], v2[2];
    Ladder lad[2];
    float ap[2][4] {}, apLast[2] {};
    float* comb[2] = { nullptr, nullptr };
    int combAt = 0;
    void reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            a[c].reset(), b[c].reset(), v1[c].reset(), v2[c].reset();
            lad[c] = {};
            for (auto& x : ap[c]) x = 0;
            apLast[c] = 0;
        }
    }
};
constexpr int kCombSize = 4096;

struct LayerState
{
    bool on = false;
    double pos = 0, start = 0, grain[2] { 0, 0 };
    float gphase = 0, held[2] {}, holdLeft = 0;
    Env amp, pitch;
};

// one grain of the granular oscillator
struct Grain
{
    double pos = 0;
    float phase = 0, step = 0, age = 0, len = 1, pl = 0, pr = 0, tpos = 0;
    int level = 0;
    bool on = false;
};
constexpr int kGrains = 12, kHarm = 1024;

// What the device's text holds besides the files of layers and tables, made ready away from the audio thread.
struct SpectrumFrames
{
    int frames = 0;
    std::vector<float> mag, ph;      // frame by frame, kHarm each (harmonic 0 unused)
};
struct Zone
{
    int root = 60;
    AssetPtr a;
};
struct Extras
{
    std::array<AssetPtr, kOscs> sample;      // granular and spectral sources
    std::array<std::shared_ptr<SpectrumFrames>, kOscs> spectra;
    std::array<std::vector<Zone>, kOscs> zones;      // multisample, by root
    std::array<std::array<float, 257>, kLfos> lfo {};
    std::array<bool, kLfos> lfoDrawn {};
    std::array<DrawnShape, kEnvs> env;
    std::array<SeqClip, kClips> clips;
};

// A sample heard as harmonics: at 64 places along it, how strong it is at each multiple of middle C (261.6 Hz).
// Played back at any key, those harmonics follow the key: the sound's colour, made into a tone.
std::shared_ptr<SpectrumFrames> spectraOf (const AudioAsset& a)
{
    const int len = a.audio.getNumSamples();
    if (len < 256) return {};
    constexpr int order = 12, N = 1 << order, frames = 64;
    auto s = std::make_shared<SpectrumFrames>();
    s->frames = frames;
    s->mag.assign ((size_t) (frames * kHarm), 0.0f);
    s->ph.assign ((size_t) (frames * kHarm), 0.0f);
    std::vector<float> buf ((size_t) N * 2);
    auto& fwd = *fftOf (order);
    const int chans = a.audio.getNumChannels();
    for (int f = 0; f < frames; ++f)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        const int start = (int) ((double) f / (frames - 1) * std::max (0, len - N));
        for (int i = 0; i < N && start + i < len; ++i)
        {
            float m = 0;
            for (int c = 0; c < chans; ++c) m += a.audio.getSample (c, start + i);
            buf[(size_t) i] = m / (float) chans * (0.5f - 0.5f * std::cos (kTau * (float) i / N));
        }
        fwd.performRealOnlyForwardTransform (buf.data(), true);
        for (int h = 1; h < kHarm; ++h)
        {
            const double hz = h * 261.6256, bin = hz * N / a.rate;
            if (bin >= N / 2 - 1) break;
            const int b0 = (int) bin;
            const float fr = (float) (bin - b0);
            const auto magAt = [&] (int b) { return std::hypot (buf[(size_t) (2 * b)], buf[(size_t) (2 * b + 1)]); };
            const int nb = fr < 0.5f ? b0 : b0 + 1;
            s->mag[(size_t) (f * kHarm + h)] = magAt (b0) + fr * (magAt (b0 + 1) - magAt (b0));
            s->ph[(size_t) (f * kHarm + h)] = std::atan2 (buf[(size_t) (2 * nb + 1)], buf[(size_t) (2 * nb)]);
        }
    }
    return s;
}


struct Voice
{
    int key = -1, channel = 1;
    Grain grains[kOscs][kGrains];
    float grainWait[kOscs] {};
    double scan[kOscs] {}, spos[kOscs][16] {};
    const AudioAsset* zone[kOscs] {};
    float zoneRoot[kOscs] {};
    bool held = false, kept = false, active = false;
    float velocity = 0, pitch = 60, target = 60, random = 0, keyPressure = 0;
    juce::uint32 age = 0;
    float phase[kOscs][16] {}, sub = 0, last[kOscs] {};
    Env env[kEnvs];
    float lfoPhase[kLfos] {}, lfoValue[kLfos] {}, lfoHeld[kLfos] {}, lfoTarget[kLfos] {}, lfoAge = 0;
    float noise[7] {}, noiseHold = 0, noiseCount = 0;
    LayerState layer[kLayers];
    FilterState filt[kFilters];
    std::array<float, kNumParams> mod {};
    std::array<float, kSlots> slotOut {};
};

float lfoShape (int shape, float ph, float& held, float& target, bool wrapped, juce::Random& rng)
{
    switch (shape)
    {
        case 0: return 0.5f + 0.5f * std::sin (kTau * ph);
        case 1: return ph < 0.5f ? ph * 2 : 2 - ph * 2;
        case 2: return ph;
        case 3: return 1 - ph;
        case 4: return ph < 0.5f ? 1.0f : 0.0f;
        case 5:
            if (wrapped) held = rng.nextFloat();
            return held;
        case 6:
            if (wrapped) held = target, target = rng.nextFloat();
            return held + (target - held) * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * ph));
        case 7: return std::abs (std::sin (juce::MathConstants<float>::pi * ph));
        default: return std::floor (ph * 8) / 7.0f;
    }
}
}

// what one oscillator has, for one voice, for a stretch of samples
struct OscNow
{
    bool on = false, multiLoop = false;
    const Wavetable *t = nullptr, *old = nullptr;
    const AudioAsset* src = nullptr;
    float level = 0, pan = 0, pos = 0, warpAmt = 0, detune = 0, blend = 0, width = 0, semis = 0, fade0 = 1;
    float gSize = 80, gDensity = 4, gSpray = 0, gPitch = 0, gShape = 0, gSpeed = 0, gSpread = 0;
    int warp = 0, unison = 1, route = 0, mode = 0;
};

class Serrated final : public Device
{
public:
    Serrated()
    {
        setKind (DeviceKind::serrated);
        builtInTable (0);      // made here, where there is time
        for (int i = 0; i < kNumParams; ++i) normBase[(size_t) i] = 0;
        for (int o = 7; o <= 12; ++o) ffts[o] = fftOf (o).get();
        for (auto& s : spec)
            for (auto& t : s.t) makeSingle (t);
        work.assign ((size_t) kTop * 4, 0.0f);
        for (auto* v : { &srcMag, &srcPh, &outMag, &outPh }) v->assign ((size_t) kHarm, 0.0f);
        seqPlaying.reserve (256);
        seqHeld.reserve (128);
    }
    static void makeSingle (Wavetable& w)
    {
        w.frames = 1;
        size_t per = 0;
        w.at.resize ((size_t) kLevels);
        for (int l = 0; l < kLevels; ++l)
        {
            w.at[(size_t) l] = per;
            per += (size_t) levelSize (l) + 1;
        }
        w.data.assign (per, 0.0f);
    }
    void prepare (double r, int maxBlock) override
    {
        rate = r;
        dry.setSize (2, std::max (maxBlock, kMaxBlock) + 64);
        combs.assign ((size_t) (kMaxVoices * kFilters * 2 * kCombSize), 0.0f);
        for (int v = 0; v < kMaxVoices; ++v)
            for (int f = 0; f < kFilters; ++f)
                for (int c = 0; c < 2; ++c) voices[(size_t) v].filt[f].comb[c] = combs.data() + ((size_t) ((v * kFilters + f) * 2 + c)) * kCombSize;
        delayBuf.setSize (2, (int) (rate * 4.5) + 8);
        rack.prepare (r);
        reset();
    }
    void reset() override
    {
        for (auto& v : voices)
        {
            auto* keep0 = v.filt[0].comb[0];
            auto* keep1 = v.filt[0].comb[1];
            auto* keep2 = v.filt[1].comb[0];
            auto* keep3 = v.filt[1].comb[1];
            v = {};
            v.filt[0].comb[0] = keep0, v.filt[0].comb[1] = keep1, v.filt[1].comb[0] = keep2, v.filt[1].comb[1] = keep3;
        }
        std::fill (combs.begin(), combs.end(), 0.0f);
        delayBuf.clear();
        delayAt = 0;
        rack.reset();
        bend = wheel = pressure = slide = 0;
        chanBend.fill (0);
        chanPressure.fill (0);
        chanSlide.fill (0);
        pedal = false;
        heldNotes.clear();
        latched.clear();
        arpChord.clear();
        arpFree = 0;
        arpOff = -1;
        untilControl = 0;
        rng.setSeed (0x5e77a7ed);      // random, but the same random every time it starts
        arpNote = -1;
        arpStep = -1;
        freePhase.fill (0);
        lastKey = -1;
        for (auto& s : spec) s.ready = false, s.fade = 1, s.key = 0, s.cur = 0;
        seqPlaying.clear();
        seqHeld.clear();
        seqClock = -1;
        seqLast = -1e9;
        seqMode = -1;
        for (auto& b : eqF) b.reset();
        for (auto* b : { &xl1a, &xl1b, &xh1a, &xh1b, &xl2a, &xl2b, &xh2a, &xh2b, &xap }) b->reset();
        for (auto& e : mbEnv) e = 0;
        eqAt.fill (-12345);
        mbAt[0] = mbAt[1] = -1;
    }
    void update (const DeviceModel& m, AssetPool& pool) override
    {
        Device::update (m, pool);
        // the files: one sample a layer, one table an oscillator
        juce::StringPairArray files;
        if (m.state)
            for (auto& line : juce::StringArray::fromLines (m.state->toString()))
                if (line.contains ("=")) files.set (line.upToFirstOccurrenceOf ("=", false, false), line.fromFirstOccurrenceOf ("=", false, false));
        bool changed = false;
        for (int i = 0; i < kLayers; ++i)
        {
            const auto path = files["layer" + juce::String (i + 1)];
            AssetPtr a = path.isNotEmpty() ? pool.find (path, true) : AssetPtr();
            if (a.get() != layerWant[(size_t) i].load (std::memory_order_relaxed) && (a || path.isEmpty()))
            {
                if (a) keepAssets.push_back (a);
                layerWant[(size_t) i].store (a.get(), std::memory_order_release);
                changed = true;
            }
        }
        for (int i = 0; i < kOscs; ++i)
        {
            const auto path = files["table" + juce::String::charToString ((juce::juce_wchar) ('A' + i))];
            if (path == tablePath[(size_t) i]) continue;
            auto a = path.isNotEmpty() ? pool.find (path, true) : AssetPtr();
            if (path.isNotEmpty() && ! a) continue;      // still loading: next time
            tablePath[(size_t) i] = path;
            std::shared_ptr<Wavetable> t = a ? tableFromAudio (a->audio) : nullptr;
            if (t) keepTables.push_back (t);
            tableWant[(size_t) i].store (t.get(), std::memory_order_release);
            changed = true;
        }
        // the rest of the text: sources for the other oscillator modes, drawn shapes, clips
        {
            juce::String key;
            for (int o = 0; o < kOscs; ++o)
            {
                const auto L = juce::String::charToString ((juce::juce_wchar) ('A' + o));
                const auto sp = files["sample" + L], mp = files["multi" + L];
                key << "s" << L << sp << (sp.isNotEmpty() && pool.find (sp, true) ? "+" : "-") << "\n";
                if (mp.isNotEmpty())
                {
                    if (mp != multiFolder[(size_t) o])
                    {
                        multiFolder[(size_t) o] = mp;
                        multiList[(size_t) o].clear();
                        for (auto& f : juce::File (mp).findChildFiles (juce::File::findFiles, false, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3"))
                            if (multiList[(size_t) o].size() < 128) multiList[(size_t) o].add (f);
                        multiList[(size_t) o].sort();
                    }
                    int ready = 0;
                    for (auto& f : multiList[(size_t) o]) ready += pool.find (f.getFullPathName(), true) != nullptr;
                    key << "m" << L << mp << ":" << ready << "\n";
                }
                else
                    multiFolder[(size_t) o].clear(), multiList[(size_t) o].clear();
            }
            for (int l = 0; l < kLfos; ++l) key << files["lfoDraw" + juce::String (l + 1)] << "\n";
            for (int e = 0; e < kEnvs; ++e) key << files["envDraw" + juce::String (e + 1)] << "\n";
            for (int c = 0; c < kClips; ++c) key << files["clip" + juce::String (c + 1)] << "\n";
            if (key != extrasKey)
            {
                extrasKey = key;
                auto x = std::make_shared<Extras>();
                for (int o = 0; o < kOscs; ++o)
                {
                    const auto L = juce::String::charToString ((juce::juce_wchar) ('A' + o));
                    if (const auto sp = files["sample" + L]; sp.isNotEmpty())
                        if (auto a = pool.find (sp, true))
                        {
                            x->sample[(size_t) o] = a;
                            x->spectra[(size_t) o] = spectraOf (*a);
                        }
                    int unnamed = 0;
                    for (auto& f : multiList[(size_t) o])
                        if (auto a = pool.find (f.getFullPathName(), true))
                        {
                            int root = noteInName (f.getFileNameWithoutExtension());
                            if (root < 0) root = 60 + unnamed++;      // no note in the name: one key each, up from middle C
                            x->zones[(size_t) o].push_back ({ root, a });
                        }
                    std::stable_sort (x->zones[(size_t) o].begin(), x->zones[(size_t) o].end(), [] (const Zone& a, const Zone& b) { return a.root < b.root; });
                }
                for (int l = 0; l < kLfos; ++l)
                {
                    const auto shape = parseShape (files["lfoDraw" + juce::String (l + 1)]);
                    x->lfoDrawn[(size_t) l] = shape.points.size() >= 2;
                    const auto use = x->lfoDrawn[(size_t) l] ? shape : defaultLfoShape();
                    for (int i = 0; i <= 256; ++i) x->lfo[(size_t) l][(size_t) i] = shapeAt (use, (float) i / 256.0f);
                }
                for (int e = 0; e < kEnvs; ++e) x->env[(size_t) e] = parseShape (files["envDraw" + juce::String (e + 1)]);
                for (int c = 0; c < kClips; ++c)
                {
                    const auto t = files["clip" + juce::String (c + 1)];
                    x->clips[(size_t) c] = t.isNotEmpty() ? parseClip (t) : SeqClip {};
                }
                keepExtras.push_back (x);
                extrasWant.store (x.get(), std::memory_order_release);
                changed = true;
            }
        }
        if (changed) published.fetch_add (1);
        // what the audio thread has moved past can go
        if (seen.load (std::memory_order_acquire) == published.load())
        {
            std::erase_if (keepExtras, [&] (const std::shared_ptr<Extras>& x) { return x.get() != extrasWant.load(); });
            std::erase_if (keepAssets, [&] (const AssetPtr& x) { return std::none_of (layerWant.begin(), layerWant.end(), [&] (auto& w) { return w.load() == x.get(); }); });
            std::erase_if (keepTables, [&] (const std::shared_ptr<Wavetable>& x) { return std::none_of (tableWant.begin(), tableWant.end(), [&] (auto& w) { return w.load() == x.get(); }); });
        }
    }

    void process (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, const juce::AudioBuffer<float>*, const ProcessContext& ctx) override
    {
        seen.store (published.load (std::memory_order_acquire), std::memory_order_release);
        for (int i = 0; i < kLayers; ++i) layerAsset[(size_t) i] = layerWant[(size_t) i].load (std::memory_order_acquire);
        for (int i = 0; i < kOscs; ++i) userTable[(size_t) i] = tableWant[(size_t) i].load (std::memory_order_acquire);
        extras = extrasWant.load (std::memory_order_acquire);
        context = ctx;
        readBase();
        // notes at their exact sample, the matrix every 32 samples counted from the start, whatever the block size:
        // the same song sounds the same every time
        const int n = audio.getNumSamples();
        int at = 0;
        auto it = midi.begin();
        while (at < n)
        {
            for (; it != midi.end() && (*it).samplePosition <= at; ++it) event ((*it).getMessage());
            if (untilControl <= 0)
            {
                sequence (at);
                control();
                untilControl = kControl;
            }
            int to = std::min (n, at + untilControl);
            if (it != midi.end()) to = std::min (to, std::max (at + 1, (*it).samplePosition));
            arp (at, to - at);
            render (audio, at, to);
            untilControl -= to - at;
            at = to;
        }
        post (audio);
        if (ctx.playing) context.beat += n * ctx.bpm / (60 * rate);
    }

private:
    static constexpr int kMaxVoices = 32, kControl = 32;
    double rate = 48000;
    ProcessContext context;
    std::array<Voice, kMaxVoices> voices;
    std::vector<float> combs;
    std::array<float, kNumParams> base {}, normBase {};
    std::vector<int> routed;      // parameters some slot moves
    std::array<bool, kNumParams> isRouted {};
    juce::Random rng { 0x5e77a7ed };
    juce::uint32 clock = 0;
    int untilControl = 0;
    float bend = 0, wheel = 0, pressure = 0, slide = 0;
    std::array<float, 17> chanBend {}, chanPressure {}, chanSlide {};      // MPE, by channel
    bool pedal = false;
    int lastKey = -1;
    std::array<float, kLfos> freePhase {};
    // files
    std::array<std::atomic<const AudioAsset*>, kLayers> layerWant {};
    std::array<const AudioAsset*, kLayers> layerAsset {};
    std::array<std::atomic<const Wavetable*>, kOscs> tableWant {};
    std::array<const Wavetable*, kOscs> userTable {};
    std::array<juce::String, kOscs> tablePath;
    std::vector<AssetPtr> keepAssets;
    std::vector<std::shared_ptr<Wavetable>> keepTables;
    // the other oscillator modes, drawn shapes and clips
    const Extras* extras = nullptr;
    std::atomic<const Extras*> extrasWant { nullptr };
    std::vector<std::shared_ptr<Extras>> keepExtras;
    juce::String extrasKey;
    std::array<juce::String, kOscs> multiFolder;
    std::array<juce::Array<juce::File>, kOscs> multiList;
    struct SpecSlot
    {
        Wavetable t[2];
        int cur = 0;
        float fade = 1;      // into t[cur] from the other, over 128 samples
        juce::uint64 key = 0;
        bool ready = false;
    };
    std::array<SpecSlot, kOscs> spec;
    std::vector<float> work, srcMag, srcPh, outMag, outPh;
    juce::dsp::FFT* ffts[13] {};
    // the clip sequencer
    struct SeqNote
    {
        int key;
        double off;
    };
    std::vector<SeqNote> seqPlaying;
    std::vector<int> seqHeld;
    double seqClock = -1, seqLast = -1e9;
    int seqMode = -1;
    // the equaliser and the multiband
    Biquad eqF[8];
    std::array<float, kEqFields> eqAt {};
    Biquad xl1a, xl1b, xh1a, xh1b, xl2a, xl2b, xh2a, xh2b, xap;
    float mbAt[2] { -1, -1 }, mbEnv[3] {};
    std::atomic<int> published { 0 }, seen { 0 };
    // arp
    std::vector<int> heldNotes;      // as played
    std::vector<int> latched;
    int arpNote = -1, arpStep = -1, arpVel = 100;
    double arpFree = 0, arpOff = -1;
    std::vector<int> arpChord;
    // after the voices
    juce::AudioBuffer<float> delayBuf;
    int delayAt = 0;
    float delayLp[2] {};
    rackfx::Rack rack;
    rackfx::RackState rackState;
    juce::AudioBuffer<float> dry;

    float v (int i) const { return base[(size_t) i]; }
    // a control as one voice has it, moved by the matrix
    float vv (const Voice& x, int i) const
    {
        if (! isRouted[(size_t) i]) return base[(size_t) i];
        return info->params[(size_t) i].fromNorm (juce::jlimit (0.0f, 1.0f, normBase[(size_t) i] + x.mod[(size_t) i]));
    }
    void readBase()
    {
        for (int i = 0; i < kNumParams; ++i) base[(size_t) i] = p (i);
        routed.clear();
        isRouted.fill (false);
        const auto& d = destinations();
        for (int s = 0; s < kSlots; ++s)
        {
            const int src = (int) base[(size_t) slot (s, mSource)], dst = (int) base[(size_t) slot (s, mDest)];
            if (src == srcOff || dst <= 0 || dst > (int) d.size() || base[(size_t) slot (s, mAmount)] == 0) continue;
            const int param = d[(size_t) dst - 1];
            if (! isRouted[(size_t) param])
            {
                isRouted[(size_t) param] = true;
                routed.push_back (param);
                normBase[(size_t) param] = info->params[(size_t) param].toNorm (base[(size_t) param]);
            }
        }
    }

    // ---------------------------------------------------------------- notes
    void event (const juce::MidiMessage& e)
    {
        if (e.isNoteOn())
        {
            if (clipKeys())
            {
                // a key held starts the clip, the last one pressed moves it
                if (seqHeld.empty()) seqClock = 0;
                std::erase (seqHeld, e.getNoteNumber());
                if (seqHeld.size() < 128) seqHeld.push_back (e.getNoteNumber());
                return;
            }
            noteIn (e.getNoteNumber(), e.getFloatVelocity(), e.getChannel(), true);
        }
        else if (e.isNoteOff())
        {
            if (clipKeys())
            {
                std::erase (seqHeld, e.getNoteNumber());
                if (seqHeld.empty()) stopClip(), seqClock = -1;
                return;
            }
            noteIn (e.getNoteNumber(), 0, e.getChannel(), false);
        }
        else if (e.isSustainPedalOn())
            pedal = true;
        else if (e.isSustainPedalOff())
        {
            pedal = false;
            for (auto& x : voices)
                if (x.kept) x.kept = false, releaseVoice (x);
        }
        // MPE: every note on a channel of its own (2 to 16), which carries that note's bend, pressure and slide;
        // channel 1 is for the whole keyboard
        else if (e.isPitchWheel())
        {
            const float v = (float) (e.getPitchWheelValue() - 8192) / 8192;
            if (mpe() && e.getChannel() > 1)
                chanBend[(size_t) e.getChannel()] = v;
            else
                bend = v;
        }
        else if (e.isController() && e.getControllerNumber() == 1)
            wheel = (float) e.getControllerValue() / 127;
        else if (e.isController() && e.getControllerNumber() == 74)
        {
            const float v = (float) e.getControllerValue() / 127;
            if (mpe() && e.getChannel() > 1)
                chanSlide[(size_t) e.getChannel()] = v;
            else
                slide = v;
        }
        else if (e.isChannelPressure())
        {
            const float v = (float) e.getChannelPressureValue() / 127;
            if (mpe() && e.getChannel() > 1)
                chanPressure[(size_t) e.getChannel()] = v;
            else
                pressure = v;
        }
        else if (e.isAftertouch())
        {
            // pressure on one key: that key's voices feel it, and it counts as pressure too
            pressure = (float) e.getAfterTouchValue() / 127;
            for (auto& x : voices)
                if (x.active && x.key == e.getNoteNumber()) x.keyPressure = pressure;
        }
        else if (e.isAllNotesOff() || e.isAllSoundOff())
        {
            pedal = false;
            heldNotes.clear();
            latched.clear();
            seqHeld.clear();
            stopClip();
            for (auto& x : voices) x.held = x.kept = false, releaseVoice (x);
        }
    }
    // a note, from a key or from a clip: to the arp when it is on, else straight to a voice
    void noteIn (int key, float vel, int channel, bool on)
    {
        if (base[kArp0 + aOn] > 0.5f)
        {
            if (on)
            {
                if (base[kArp0 + aLatch] > 0.5f && heldNotes.empty()) latched.clear();
                heldNotes.push_back (key);
                if (base[kArp0 + aLatch] > 0.5f) latched.push_back (key);
                arpVel = juce::jlimit (1, 127, (int) std::round (vel * 127));
            }
            else
                std::erase (heldNotes, key);
            return;
        }
        if (on)
            noteOn (key, vel, channel);
        else
            noteOff (key);
    }

    // ---------------------------------------------------------------- the clip sequencer, at the start of every 32 samples
    bool clipKeys() const { return base[kSeq0 + qOn] > 0.5f && (int) base[kSeq0 + qMode] == 1; }
    void stopClip()
    {
        for (auto& s : seqPlaying) noteIn (s.key, 0, 1, false);
        seqPlaying.clear();
    }
    void sequence (int offset)
    {
        const bool on = base[kSeq0 + qOn] > 0.5f && extras != nullptr;
        const int mode = (int) base[kSeq0 + qMode];
        if (! on || mode != seqMode)
        {
            stopClip();
            seqMode = on ? mode : -1;
            seqLast = -1e9;
            if (! on) return;
        }
        const double bpm = context.bpm > 0 ? context.bpm : 120, span = kControl * bpm / (60 * rate);
        double b0;
        if (mode == 0)
        {
            if (! context.playing)
            {
                stopClip();
                seqLast = -1e9;
                return;
            }
            b0 = context.beat + offset * bpm / (60 * rate);
            // the song jumped: what was playing stops
            if (b0 < seqLast - 1e-9 || b0 > seqLast + span * 8) stopClip();
            seqLast = b0;
        }
        else
        {
            if (seqHeld.empty() || seqClock < 0)
            {
                stopClip();
                return;
            }
            b0 = seqClock;
            seqClock += span;
        }
        const double b1 = b0 + span;
        for (size_t i = 0; i < seqPlaying.size();)
            if (seqPlaying[i].off <= b1)
            {
                noteIn (seqPlaying[i].key, 0, 1, false);
                seqPlaying.erase (seqPlaying.begin() + (std::ptrdiff_t) i);
            }
            else
                ++i;
        const auto& clip = extras->clips[(size_t) juce::jlimit (0, kClips - 1, (int) base[kSeq0 + qClip])];
        if (clip.notes.empty() || clip.beats <= 0) return;
        const int shift = mode == 1 && base[kSeq0 + qTranspose] > 0.5f && ! seqHeld.empty() ? seqHeld.back() - 60 : 0;
        const double from = b0 - std::fmod (std::max (0.0, b0), clip.beats);
        for (double loop = from; loop < b1; loop += clip.beats)
            for (auto& n : clip.notes)
            {
                const double t = loop + n.start;
                if (t < b0 || t >= b1 || seqPlaying.size() >= 256) continue;
                const int key = juce::jlimit (0, 127, n.key + shift);
                noteIn (key, n.velocity, 1, true);
                seqPlaying.push_back ({ key, t + std::max (1.0 / 64, n.length) });
            }
    }
    void releaseVoice (Voice& x)
    {
        for (auto& en : x.env) en.release();
        for (auto& l : x.layer) l.amp.release(), l.pitch.release();
    }
    int heldCount() const
    {
        int n = 0;
        for (auto& x : voices) n += x.active && x.held;
        return n;
    }
    void noteOn (int key, float vel, int channel)
    {
        const bool mono = base[kVoice0 + vMono] > 0.5f, legato = base[kVoice0 + vLegato] > 0.5f;
        const int most = mono ? 1 : juce::jlimit (1, kMaxVoices, (int) base[kVoice0 + vPoly]);
        Voice* use = nullptr;
        if (mono)
        {
            for (auto& x : voices)
                if (x.active) use = &x;
            const bool glideOn = use != nullptr && legato && use->held;
            if (use != nullptr)
            {
                use->key = key;
                use->target = (float) key;
                use->held = true;
                use->velocity = glideOn ? use->velocity : vel;
                if (! glideOn) startVoice (*use, key, vel, channel, true);
                lastKey = key;
                return;
            }
        }
        // a free one, else the oldest let go, else the oldest
        int count = 0;
        for (auto& x : voices) count += x.active;
        for (auto& x : voices)
            if (! x.active)
            {
                use = &x;
                break;
            }
        if (use == nullptr || count >= most)
        {
            Voice* oldest = nullptr;
            for (auto& x : voices)
                if (x.active && (oldest == nullptr || (! x.held && oldest->held) || (x.held == oldest->held && x.age < oldest->age))) oldest = &x;
            if (oldest != nullptr && count >= most) use = oldest;
        }
        if (use == nullptr) use = &voices[0];
        startVoice (*use, key, vel, channel, ! use->active);
        lastKey = key;
    }
    void startVoice (Voice& x, int key, float vel, int channel, bool fresh)
    {
        const bool glide = base[kVoice0 + vGlide] > 1 && lastKey >= 0;
        if (fresh)
        {
            auto* c0 = x.filt[0].comb[0];
            auto* c1 = x.filt[0].comb[1];
            auto* c2 = x.filt[1].comb[0];
            auto* c3 = x.filt[1].comb[1];
            x = {};
            x.filt[0].comb[0] = c0, x.filt[0].comb[1] = c1, x.filt[1].comb[0] = c2, x.filt[1].comb[1] = c3;
            for (auto& f : x.filt)
                for (auto* c : f.comb)
                    if (c != nullptr) std::fill (c, c + kCombSize, 0.0f);
        }
        x.active = true;
        x.key = key;
        x.channel = channel;
        x.held = true;
        x.kept = false;
        x.velocity = vel;
        x.target = (float) key;
        x.pitch = glide ? (fresh ? (float) lastKey : x.pitch) : (float) key;
        x.random = rng.nextFloat();
        x.age = ++clock;
        x.lfoAge = 0;
        for (int o = 0; o < kOscs; ++o)
            for (int u = 0; u < 16; ++u)
                x.phase[o][u] = std::fmod (base[(size_t) osc (o, oPhase)] + base[(size_t) osc (o, oRand)] * rng.nextFloat() + (float) u * 0.618f * base[(size_t) osc (o, oRand)], 1.0f);
        for (int o = 0; o < kOscs; ++o)
        {
            // multisample: the sample nearest the key, from the start position
            x.zone[o] = nullptr;
            if ((int) base[(size_t) oscX (o, xMode)] == modeMulti && extras != nullptr && ! extras->zones[(size_t) o].empty())
            {
                const Zone* best = nullptr;
                for (auto& z : extras->zones[(size_t) o])
                    if (best == nullptr || std::abs (z.root - key) < std::abs (best->root - key)) best = &z;
                x.zone[o] = best->a.get();
                x.zoneRoot[o] = (float) best->root;
                const double st = juce::jlimit (0.0, std::max (0.0, best->a->audio.getNumSamples() - 2.0), (double) base[(size_t) osc (o, oPos)] * best->a->audio.getNumSamples());
                for (auto& p : x.spos[o]) p = st;
            }
            x.grainWait[o] = 0;
            x.scan[o] = 0;
            if (fresh)
                for (auto& g : x.grains[o]) g.on = false;
        }
        for (auto& en : x.env) en.start (fresh);
        for (int l = 0; l < kLfos; ++l)
        {
            x.lfoPhase[l] = base[(size_t) lfo (l, lPhase)];
            x.lfoHeld[l] = rng.nextFloat();
            x.lfoTarget[l] = rng.nextFloat();
        }
        for (int i = 0; i < kLayers; ++i)
        {
            auto& L = x.layer[i];
            L = {};
            const auto* a = layerAsset[(size_t) i];
            const int ch = (int) base[(size_t) layer (i, yChannel)];
            if (a == nullptr || base[(size_t) layer (i, yOn)] < 0.5f || a->audio.getNumSamples() < 2) continue;
            if (ch != 0 && ch != channel) continue;
            if (key < (int) base[(size_t) layer (i, yLow)] || key > (int) base[(size_t) layer (i, yHigh)]) continue;
            const double len = a->audio.getNumSamples();
            const bool rev = base[(size_t) layer (i, yReverse)] > 0.5f;
            const double st = base[(size_t) layer (i, yStart)] * len;
            L.on = true;
            L.pos = rev ? (st > 0 ? st : len - 1) : st;
            L.start = L.pos;
            L.grain[0] = L.grain[1] = L.pos;
            L.amp.start (true);
            L.pitch.start (true);
        }
    }
    void noteOff (int key)
    {
        for (auto& x : voices)
            if (x.active && x.held && x.key == key)
            {
                x.held = false;
                x.kept = pedal;
                if (! pedal) releaseVoice (x);
            }
    }

    // ---------------------------------------------------------------- arpeggiator
    void arp (int offset, int count)
    {
        if (base[kArp0 + aOn] < 0.5f)
        {
            if (arpNote >= 0) noteOff (arpNote), arpNote = -1;
            for (int k : arpChord) noteOff (k);
            arpChord.clear();
            return;
        }
        const auto& pool = base[kArp0 + aLatch] > 0.5f ? latched : heldNotes;
        static constexpr double rateBeats[] = { 0, 32, 16, 8, 4, 2, 1, 0.5, 0.25, 0.125, 1.5, 0.75, 2.0 / 3, 1.0 / 3, 1.0 / 6 };
        const double len = rateBeats[juce::jlimit (1, 14, (int) base[kArp0 + aRate])];
        const double bpm = context.bpm > 0 ? context.bpm : 120;
        double beat;
        if (context.playing)
            beat = context.beat + offset * bpm / (60 * rate);
        else
        {
            arpFree += count * bpm / (60 * rate);
            beat = arpFree;
        }
        const double swing = base[kArp0 + aSwing];
        const long step = (long) std::floor (beat / len);
        const double into = beat / len - (double) step - (step % 2 == 1 ? swing : 0.0);
        if (arpOff >= 0 && beat >= arpOff)
        {
            if (arpNote >= 0) noteOff (arpNote), arpNote = -1;
            for (int k : arpChord) noteOff (k);
            arpChord.clear();
            arpOff = -1;
        }
        if (pool.empty())
        {
            arpStep = -1;
            arpFree = 0;
            return;
        }
        if (step == arpStep || into < 0) return;
        arpStep = (int) step;
        if (arpNote >= 0) noteOff (arpNote), arpNote = -1;
        for (int k : arpChord) noteOff (k);
        arpChord.clear();
        std::vector<int> notes = pool;
        const int mode = (int) base[kArp0 + aMode];
        if (mode != 3) std::sort (notes.begin(), notes.end());
        const int octs = juce::jlimit (1, 4, (int) base[kArp0 + aOct]);
        std::vector<int> run;
        for (int o = 0; o < octs; ++o)
            for (int k : notes) run.push_back (k + 12 * o);
        const float vel = (float) arpVel / 127;
        if (mode == 5)
        {
            for (int k : notes) noteOn (k, vel, 1), arpChord.push_back (k);
        }
        else
        {
            const int n = (int) run.size();
            int idx = 0;
            const int s = (int) (step % 100000);
            if (mode == 0 || mode == 3) idx = s % n;
            else if (mode == 1) idx = n - 1 - s % n;
            else if (mode == 2)
            {
                const int period = std::max (1, 2 * n - 2);
                const int q = s % period;
                idx = q < n ? q : period - q;
            }
            else
                idx = rng.nextInt (n);
            arpNote = juce::jlimit (0, 127, run[(size_t) juce::jlimit (0, n - 1, idx)]);
            noteOn (arpNote, vel, 1);
        }
        arpOff = ((double) step + 1.0 * base[kArp0 + aGate] + (step % 2 == 1 ? swing : 0.0)) * len;
    }

    // ---------------------------------------------------------------- the matrix, every 32 samples
    float source (const Voice& x, int s) const
    {
        if (s >= srcEnv1 && s < srcLfo1) return x.env[s - srcEnv1].level;
        if (s >= srcLfo1 && s < srcMacro1) return x.lfoValue[s - srcLfo1];
        if (s >= srcMacro1 && s < srcVelocity) return base[(size_t) (kMacro0 + s - srcMacro1)];
        switch (s)
        {
            case srcVelocity: return x.velocity;
            case srcNote: return (x.pitch - 60) / 60;
            case srcModWheel: return wheel;
            case srcAftertouch: return pressure;
            case srcBend: return bend;
            case srcRandom: return x.random;
            case srcSlide: return mpe() ? chanSlide[(size_t) juce::jlimit (0, 16, x.channel)] : slide;
            case srcNotePressure: return std::max (x.keyPressure, mpe() ? chanPressure[(size_t) juce::jlimit (0, 16, x.channel)] : 0.0f);
            default: return 0;
        }
    }
    bool mpe() const { return base[kMpeOn] > 0.5f; }
    void control()
    {
        const double bpm = context.bpm > 0 ? context.bpm : 120;
        const float step = (float) kControl / (float) rate;
        // free-running LFOs share one phase, in time with the song when it plays
        for (int l = 0; l < kLfos; ++l)
        {
            const int sync = (int) base[(size_t) lfo (l, lSync)];
            if (sync > 0 && context.playing)
                freePhase[(size_t) l] = (float) std::fmod (context.beat / kSyncBeats[sync], 1.0);
            else
                freePhase[(size_t) l] = std::fmod (freePhase[(size_t) l] + step * lfoRate (l, nullptr, bpm), 1.0f);
        }
        const auto& d = destinations();
        for (auto& x : voices)
        {
            if (! x.active) continue;
            x.lfoAge += step;
            for (int l = 0; l < kLfos; ++l)
            {
                const int mode = (int) base[(size_t) lfo (l, lMode)];
                float ph;
                bool wrapped = false;
                if (mode == 0)
                {
                    const float before = x.lfoPhase[l];
                    ph = std::fmod (freePhase[(size_t) l] + base[(size_t) lfo (l, lPhase)], 1.0f);
                    wrapped = ph < before;
                    x.lfoPhase[l] = ph;
                }
                else
                {
                    ph = x.lfoPhase[l] + step * lfoRate (l, &x, bpm);
                    if (mode == 2)
                        ph = std::min (ph, 0.9999f);
                    else if (ph >= 1)
                        ph -= std::floor (ph), wrapped = true;
                    x.lfoPhase[l] = ph;
                }
                const int shape = (int) base[(size_t) lfo (l, lShape)];
                float val;
                if (shape == kLfoDrawn && extras != nullptr)
                {
                    const float at = juce::jlimit (0.0f, 256.0f, ph * 256.0f);
                    const int i = std::min (255, (int) at);
                    const auto& t = extras->lfo[(size_t) l];
                    val = t[(size_t) i] + (at - (float) i) * (t[(size_t) i + 1] - t[(size_t) i]);
                }
                else
                    val = lfoShape (shape == kLfoDrawn ? 0 : shape, ph, x.lfoHeld[l], x.lfoTarget[l], wrapped, rng);
                const float rise = vv (x, lfo (l, lRise)) * 0.001f;
                if (rise > 0) val *= std::min (1.0f, x.lfoAge / rise);
                const float sm = vv (x, lfo (l, lSmooth));
                const float k = sm <= 0 ? 1.0f : 1 - std::exp (-step / (sm * 0.25f));
                x.lfoValue[l] += k * (val - x.lfoValue[l]);
            }
            for (int i : routed) x.mod[(size_t) i] = 0;
            for (int s = 0; s < kSlots; ++s)
            {
                const int src = (int) base[(size_t) slot (s, mSource)], dst = (int) base[(size_t) slot (s, mDest)];
                const float amt = base[(size_t) slot (s, mAmount)];
                if (src == srcOff || dst <= 0 || dst > (int) d.size() || amt == 0) continue;
                float m = source (x, src) * amt;
                const int aux = (int) base[(size_t) slot (s, mAux)];
                if (aux != srcOff) m *= source (x, aux);
                x.mod[(size_t) d[(size_t) dst - 1]] += m;
            }
        }
        // spectral oscillators: their one table made again when what shapes it has moved, as the newest voice has it
        for (int k = 0; k < kOscs; ++k)
        {
            if ((int) base[(size_t) oscX (k, xMode)] != modeSpectral || base[(size_t) osc (k, oOn)] < 0.5f) continue;
            const Voice* newest = nullptr;
            for (auto& x : voices)
                if (x.active && (newest == nullptr || x.age > newest->age)) newest = &x;
            respectral (k, newest);
        }
    }

    // ---------------------------------------------------------------- the spectral oscillator
    void respectral (int k, const Voice* x)
    {
        auto& slotNow = spec[(size_t) k];
        if (slotNow.ready && slotNow.fade < 1) return;      // still fading into the last one
        const auto get = [&] (int param) { return x != nullptr ? vv (*x, param) : base[(size_t) param]; };
        const float pos = juce::jlimit (0.0f, 1.0f, get (osc (k, oPos)));
        const float shift = get (oscX (k, xSpecShift)), stretch = std::max (0.05f, get (oscX (k, xSpecStretch))), low = get (oscX (k, xSpecLow)), high = get (oscX (k, xSpecHigh));
        const float oddEven = get (oscX (k, xSpecOddEven)), smear = get (oscX (k, xSpecSmear)), tilt = get (oscX (k, xSpecTilt)), scatter = get (oscX (k, xSpecPhase));
        const int ti = (int) base[(size_t) osc (k, oTable)];
        const Wavetable* table = ti >= kTableFile ? userTable[(size_t) k] : &builtInTable (ti);
        if (table == nullptr) table = &builtInTable (0);
        const SpectrumFrames* frames = extras != nullptr ? extras->spectra[(size_t) k].get() : nullptr;
        // what it is made from, and how, in whole steps: when none of it has changed, nothing to do
        juce::uint64 key = 1469598103934665603ull;
        const auto mix = [&] (juce::int64 v) { key = (key ^ (juce::uint64) v) * 1099511628211ull; };
        mix ((juce::int64) (pos * 256));
        mix ((juce::int64) std::round (shift));
        mix ((juce::int64) std::round (std::log2 (stretch) * 96));
        mix ((juce::int64) std::round (std::log2 (std::max (1.0f, low)) * 24));
        mix ((juce::int64) std::round (std::log2 (std::max (1.0f, high)) * 24));
        mix ((juce::int64) std::round (oddEven * 64));
        mix ((juce::int64) std::round (smear * 64));
        mix ((juce::int64) std::round (tilt * 4));
        mix ((juce::int64) std::round (scatter * 64));
        mix ((juce::int64) (frames != nullptr ? (juce::pointer_sized_int) frames : (juce::pointer_sized_int) table));
        if (slotNow.ready && key == slotNow.key) return;
        // the source's harmonics
        if (frames != nullptr && frames->frames > 0)
        {
            const float fp = pos * (float) (frames->frames - 1);
            const int a = std::min (frames->frames - 1, (int) fp), b = std::min (frames->frames - 1, a + 1);
            const float m = fp - (float) a;
            for (int h = 0; h < kHarm; ++h)
            {
                srcMag[(size_t) h] = frames->mag[(size_t) (a * kHarm + h)] * (1 - m) + frames->mag[(size_t) (b * kHarm + h)] * m;
                srcPh[(size_t) h] = frames->ph[(size_t) ((m < 0.5f ? a : b) * kHarm + h)];
            }
        }
        else
        {
            const float fp = pos * (float) (table->frames - 1);
            const int a = std::min (table->frames - 1, (int) fp), b = std::min (table->frames - 1, a + 1);
            const float m = fp - (float) a;
            const float *ta = table->get (a, 0), *tb = table->get (b, 0);
            std::fill (work.begin(), work.end(), 0.0f);
            for (int i = 0; i < kTop; ++i) work[(size_t) i] = ta[i] + m * (tb[i] - ta[i]);
            ffts[11]->performRealOnlyForwardTransform (work.data(), true);
            for (int h = 0; h < kHarm; ++h)
            {
                srcMag[(size_t) h] = std::hypot (work[(size_t) (2 * h)], work[(size_t) (2 * h + 1)]);
                srcPh[(size_t) h] = std::atan2 (work[(size_t) (2 * h + 1)], work[(size_t) (2 * h)]);
            }
        }
        // moved, stretched, cut, thinned, smeared, tilted, scattered
        std::fill (outMag.begin(), outMag.end(), 0.0f);
        std::fill (outPh.begin(), outPh.end(), 0.0f);
        for (int h = 1; h < kHarm; ++h)
        {
            if (srcMag[(size_t) h] <= 0) continue;
            const int to = (int) std::round ((float) h * stretch + shift);
            if (to < 1 || to >= kHarm) continue;
            if (outMag[(size_t) to] < srcMag[(size_t) h]) outPh[(size_t) to] = srcPh[(size_t) h];
            outMag[(size_t) to] += srcMag[(size_t) h];
        }
        if (smear > 0)
        {
            const float a = smear * 0.85f;
            for (int h = 2; h < kHarm; ++h) outMag[(size_t) h] = (1 - a) * outMag[(size_t) h] + a * outMag[(size_t) h - 1];
            for (int h = kHarm - 2; h >= 1; --h) outMag[(size_t) h] = (1 - a) * outMag[(size_t) h] + a * outMag[(size_t) h + 1];
        }
        for (int h = 1; h < kHarm; ++h)
        {
            float g = (float) h < low || (float) h > high ? 0.0f : 1.0f;
            if (h % 2 == 0)
                g *= 1 - std::max (0.0f, oddEven);
            else if (h > 1)
                g *= 1 - std::max (0.0f, -oddEven);
            if (tilt != 0) g *= std::pow ((float) h, tilt / 6.0206f);
            outMag[(size_t) h] *= g;
            if (scatter > 0)
            {
                // the same scatter every time: a number made from the harmonic
                const juce::uint32 r = (juce::uint32) h * 2654435761u;
                outPh[(size_t) h] += scatter * kTau * (float) (r >> 8) / 16777216.0f;
            }
        }
        // into the other table, level by level, then fade over to it
        auto& t = slotNow.t[slotNow.ready ? 1 - slotNow.cur : slotNow.cur];
        float peak = 0;
        for (int l = 0; l < kLevels; ++l)
        {
            const int n = levelSize (l), most = levelHarmonics (l), order = (int) std::log2 (n);
            const float scale = (float) n / (float) kTop;
            std::fill (work.begin(), work.begin() + n * 2, 0.0f);
            for (int h = 1; h <= most && h < kHarm; ++h)
            {
                work[(size_t) (2 * h)] = outMag[(size_t) h] * std::cos (outPh[(size_t) h]) * scale;
                work[(size_t) (2 * h + 1)] = outMag[(size_t) h] * std::sin (outPh[(size_t) h]) * scale;
            }
            ffts[order]->performRealOnlyInverseTransform (work.data());
            float* d = t.data.data() + t.at[(size_t) l];
            for (int i = 0; i < n; ++i) d[i] = work[(size_t) i];
            d[n] = work[0];
            if (l == 0)
                for (int i = 0; i < n; ++i) peak = std::max (peak, std::abs (d[i]));
        }
        const float gain = peak > 1e-9f ? 0.9f / peak : 0.0f;
        for (auto& s : t.data) s *= gain;
        if (slotNow.ready)
        {
            slotNow.cur = 1 - slotNow.cur;
            slotNow.fade = 0;
        }
        slotNow.ready = true;
        slotNow.key = key;
    }
    float lfoRate (int l, const Voice* x, double bpm) const
    {
        const int sync = (int) base[(size_t) lfo (l, lSync)];
        const float hz = x != nullptr ? vv (*x, lfo (l, lRate)) : base[(size_t) lfo (l, lRate)];
        return sync == 0 ? hz : (float) (bpm / 60.0 / kSyncBeats[sync]) * (x != nullptr && isRouted[(size_t) lfo (l, lRate)] ? hz / base[(size_t) lfo (l, lRate)] : 1.0f);
    }

    // ---------------------------------------------------------------- sound
    float noiseNext (Voice& x, int type, float hz)
    {
        const float w = rng.nextFloat() * 2 - 1;
        switch (type)
        {
            case 1:
            {
                auto* b = x.noise;
                b[0] = 0.99886f * b[0] + w * 0.0555179f;
                b[1] = 0.99332f * b[1] + w * 0.0750759f;
                b[2] = 0.96900f * b[2] + w * 0.1538520f;
                b[3] = 0.86650f * b[3] + w * 0.3104856f;
                b[4] = 0.55000f * b[4] + w * 0.5329522f;
                b[5] = -0.7616f * b[5] - w * 0.0168980f;
                const float o = (b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362f) * 0.11f;
                b[6] = w * 0.115926f;
                return o;
            }
            case 2: return rng.nextFloat() < 0.0015f ? (rng.nextFloat() * 2 - 1) : 0.0f;
            case 3:
                x.noiseCount -= hz / (float) rate * 4;
                if (x.noiseCount <= 0) x.noiseCount += 1, x.noiseHold = std::round (w * 4) / 4;
                return x.noiseHold;
            case 4:
            {
                x.noise[0] += 0.08f * (w - x.noise[0]);
                return x.noise[0] * 0.6f + (rng.nextFloat() < 0.0007f ? (rng.nextFloat() - 0.5f) * 1.6f : 0.0f);
            }
            default: return w * 0.7f;
        }
    }

    // one layer's sample at a fractional place, rough when it is dirty
    static float at (const AudioAsset& a, int ch, double pos, bool smooth)
    {
        const int n = a.audio.getNumSamples();
        const auto* d = a.audio.getReadPointer (std::min (ch, a.audio.getNumChannels() - 1));
        if (pos < 0 || pos >= n - 1) return pos >= 0 && pos < n ? d[(int) pos] : 0.0f;
        const int i = (int) pos;
        if (! smooth) return d[i];
        const float f = (float) (pos - i);
        return d[i] + f * (d[i + 1] - d[i]);
    }

    void render (juce::AudioBuffer<float>& out, int from, int to)
    {
        auto* L = out.getWritePointer (0);
        auto* R = out.getWritePointer (1);
        const float sr = (float) rate;
        const float bendSt = bend * base[kVoice0 + vBend], tune = base[kVoice0 + vTune];
        const float glideK = base[kVoice0 + vGlide] < 1 ? 1.0f : 1 - std::exp (-1.0f / (base[kVoice0 + vGlide] * 0.001f * sr * 0.3f));
        const bool parallel = base[kFilterMode] > 0.5f;
        for (auto& x : voices)
        {
            if (! x.active) continue;
            // what this voice has, now
            const float velGain = 1 - base[kVoice0 + vVel] + base[kVoice0 + vVel] * x.velocity;
            // MPE: this note's own bend, from its own channel
            const float mpeSt = mpe() && x.channel > 1 ? chanBend[(size_t) juce::jlimit (0, 16, x.channel)] * base[kMpeBend] : 0.0f;
            OscNow o[kOscs];
            for (int i = 0; i < kOscs; ++i)
            {
                auto& q = o[i];
                q.on = base[(size_t) osc (i, oOn)] > 0.5f;
                const int ti = (int) base[(size_t) osc (i, oTable)];
                q.t = ti >= kTableFile ? userTable[(size_t) i] : &builtInTable (ti);
                if (q.t == nullptr) q.t = &builtInTable (0);
                q.mode = (int) base[(size_t) oscX (i, xMode)];
                q.old = nullptr;
                q.fade0 = 1;
                if (q.mode == modeSpectral && spec[(size_t) i].ready)
                {
                    auto& s = spec[(size_t) i];
                    q.t = &s.t[s.cur];
                    q.old = &s.t[1 - s.cur];
                    q.fade0 = s.fade;
                }
                q.src = q.mode == modeGranular && extras != nullptr ? extras->sample[(size_t) i].get() : nullptr;
                if (q.mode == modeGranular)
                {
                    q.gSize = vv (x, oscX (i, xGrainSize));
                    q.gDensity = vv (x, oscX (i, xGrainDensity));
                    q.gSpray = vv (x, oscX (i, xGrainSpray));
                    q.gPitch = vv (x, oscX (i, xGrainPitch));
                    q.gShape = vv (x, oscX (i, xGrainShape));
                    q.gSpeed = vv (x, oscX (i, xGrainSpeed));
                    q.gSpread = vv (x, oscX (i, xGrainSpread));
                }
                q.multiLoop = base[(size_t) oscX (i, xMultiLoop)] > 0.5f;
                q.level = vv (x, osc (i, oLevel));
                q.pan = vv (x, osc (i, oPan));
                q.pos = vv (x, osc (i, oPos));
                q.warpAmt = vv (x, osc (i, oWarpAmt));
                q.detune = vv (x, osc (i, oDetune));
                q.blend = vv (x, osc (i, oBlend));
                q.width = vv (x, osc (i, oWidth));
                q.semis = vv (x, osc (i, oOct)) * 12 + vv (x, osc (i, oSemi)) + vv (x, osc (i, oFine)) * 0.01f;
                q.warp = (int) base[(size_t) osc (i, oWarp)];
                q.unison = juce::jlimit (1, 16, (int) std::round (vv (x, osc (i, oUnison))));
                q.route = (int) base[(size_t) osc (i, oRoute)];
            }
            const bool subOn = base[kSub + sOn] > 0.5f, noiseOn = base[kNoise + nOn] > 0.5f;
            const bool synth = o[0].on || o[1].on || o[2].on || subOn || noiseOn;
            const float subLevel = vv (x, kSub + sLevel), subPan = vv (x, kSub + sPan), noiseLevel = vv (x, kNoise + nLevel), noisePan = vv (x, kNoise + nPan);
            const int subShape = (int) base[kSub + sShape], subOct = (int) base[kSub + sOct] + 1, noiseType = (int) base[kNoise + nType];
            const int subRoute = (int) base[kSub + sRoute], noiseRoute = (int) base[kNoise + nRoute];
            const float colour = vv (x, kNoise + nColour);
            // filters for this stretch
            struct FiltNow
            {
                bool on;
                int type;
                float cutoff, res, drive, mix, g, k;
                int combLen;
            } f[kFilters];
            for (int i = 0; i < kFilters; ++i)
            {
                auto& q = f[i];
                q.on = base[(size_t) filter (i, fOn)] > 0.5f;
                q.type = (int) base[(size_t) filter (i, fType)];
                q.cutoff = juce::jlimit (20.0f, 20000.0f, vv (x, filter (i, fCutoff)) * std::exp2 ((x.pitch - 60) / 12 * vv (x, filter (i, fKey))));
                q.res = juce::jlimit (0.0f, 1.0f, vv (x, filter (i, fRes)));
                q.drive = vv (x, filter (i, fDrive));
                q.mix = vv (x, filter (i, fMix));
                q.g = 1 - std::exp (-kTau * std::min (q.cutoff, sr * 0.45f) / sr);
                q.k = q.res * 4.2f;
                q.combLen = juce::jlimit (2, kCombSize - 2, (int) (sr / q.cutoff));
                auto& st = x.filt[i];
                if (q.type == ftLow24 || q.type == ftHigh24)
                    for (int c = 0; c < 2; ++c) st.a[c].set (q.cutoff, q.res * 0.85f, rate), st.b[c].set (q.cutoff, q.res * 0.3f, rate);
                else if (q.type == ftVowel)
                {
                    static const float fv[5][2] = { { 800, 1150 }, { 400, 2000 }, { 300, 2300 }, { 450, 800 }, { 325, 700 } };
                    const float pos = juce::jlimit (0.0f, 0.999f, (std::log2 (q.cutoff / 20.0f)) / std::log2 (1000.0f)) * 4;
                    const int a = (int) pos;
                    const float m = pos - (float) a;
                    const int b = std::min (4, a + 1);
                    for (int c = 0; c < 2; ++c)
                    {
                        st.v1[c].set (fv[a][0] + (fv[b][0] - fv[a][0]) * m, 0.6f + q.res * 0.38f, rate);
                        st.v2[c].set (fv[a][1] + (fv[b][1] - fv[a][1]) * m, 0.6f + q.res * 0.38f, rate);
                    }
                }
                else
                    for (int c = 0; c < 2; ++c) st.a[c].set (q.cutoff, q.res, rate);
            }
            // envelopes in samples
            float ea[kEnvs], eh[kEnvs], ed[kEnvs], es[kEnvs], er[kEnvs], ec[kEnvs];
            for (int e = 0; e < kEnvs; ++e)
            {
                ea[e] = vv (x, env (e, eAttack)) * 0.001f * sr;
                eh[e] = vv (x, env (e, eHold)) * 0.001f * sr;
                ed[e] = vv (x, env (e, eDecay)) * 0.001f * sr;
                es[e] = juce::jlimit (0.0f, 1.0f, vv (x, env (e, eSustain)));
                er[e] = vv (x, env (e, eRelease)) * 0.001f * sr;
                ec[e] = vv (x, env (e, eCurve));
            }
            const DrawnShape* drawn[kEnvs] {};
            for (int e = 0; e < kEnvs; ++e)
                if (base[(size_t) (kEnvMode0 + e)] > 0.5f && extras != nullptr && extras->env[(size_t) e].points.size() >= 2) drawn[e] = &extras->env[(size_t) e];
            const float msStep = 1000.0f / sr;
            for (int i = from; i < to; ++i)
            {
                x.pitch += glideK * (x.target - x.pitch);
                for (int e = 0; e < kEnvs; ++e)
                    if (drawn[e] != nullptr)
                        x.env[e].nextDrawn (*drawn[e], msStep);
                    else
                        x.env[e].next (ea[e], eh[e], ed[e], es[e], er[e], ec[e]);
                const float amp = x.env[0].level * velGain;
                float bus[4][2] {};      // filter 1, filter 2, both, straight out
                const float notePitch = x.pitch + bendSt + mpeSt + tune;
                if (synth && amp > 0)
                {
                    float self[kOscs] {};
                    for (int k = 0; k < kOscs; ++k)
                    {
                        const auto& q = o[k];
                        if (! q.on || q.level <= 0) continue;
                        if (q.mode == modeGranular || q.mode == modeMulti)
                        {
                            float gl = 0, gr = 0;
                            if (q.mode == modeGranular)
                                granular (x, k, q, notePitch, gl, gr);
                            else
                                multisample (x, k, q, notePitch, gl, gr);
                            self[k] = 0.5f * (gl + gr);
                            bus[q.route][0] += gl * q.level * amp * 1.41f;
                            bus[q.route][1] += gr * q.level * amp * 1.41f;
                            continue;
                        }
                        const float fadeNow = q.old != nullptr ? std::min (1.0f, q.fade0 + (float) (i - from) / 128.0f) : 1.0f;
                        const float hz = 440.0f * std::exp2 ((notePitch + q.semis - 69) / 12);
                        const float other = x.last[(k + 1) % kOscs];
                        float sl = 0, srr = 0;
                        for (int u = 0; u < q.unison; ++u)
                        {
                            const float d = q.unison == 1 ? 0.0f : (float) u / (float) (q.unison - 1) * 2 - 1;
                            const float uhz = hz * std::exp2 (d * q.detune * 0.8f / 12);
                            const float mult = q.warp == wSync ? 1 + q.warpAmt * 7 : 1.0f;
                            const int level = Wavetable::levelFor (uhz * mult, rate);
                            float& ph = x.phase[k][u];
                            ph += uhz / sr;
                            ph -= std::floor (ph);
                            float rp = ph, s;
                            switch (q.warp)
                            {
                                case wSync: rp = ph * mult; break;
                                case wBend: rp = std::pow (ph, std::exp2 ((q.warpAmt * 2 - 1) * -2.5f)); break;
                                case wPulse:
                                {
                                    const float w = 0.5f - q.warpAmt * 0.48f;
                                    rp = ph < w ? ph * 0.5f / w : 0.5f + (ph - w) * 0.5f / (1 - w);
                                    break;
                                }
                                case wMirror: rp = ph + q.warpAmt * ((ph < 0.5f ? ph * 2 : 2 - ph * 2) - ph); break;
                                case wQuantize:
                                {
                                    const float steps = 2 + (1 - q.warpAmt) * 254;
                                    rp = std::floor (ph * steps) / steps;
                                    break;
                                }
                                case wFm: rp = ph + q.warpAmt * 1.5f * other; break;
                                case wPhaseDistort: rp = ph + q.warpAmt * 0.35f * std::sin (kTau * ph); break;
                                default: break;
                            }
                            s = q.t->read (rp - std::floor (rp), q.pos, level);
                            if (fadeNow < 1) s = s * fadeNow + q.old->read (rp - std::floor (rp), q.pos, level) * (1 - fadeNow);
                            if (q.warp == wFlip && ph > 1 - q.warpAmt * 0.5f) s = -s;
                            if (q.warp == wAm) s *= 1 - q.warpAmt + q.warpAmt * other;
                            if (q.warp == wFold) s = std::sin (juce::MathConstants<float>::halfPi * (1 + q.warpAmt * 6) * s);
                            const bool centre = std::abs (d) < 0.01f || q.unison == 1;
                            const float g = (centre ? 1 - 0.5f * q.blend : q.blend) / std::sqrt ((float) q.unison) * (q.unison > 1 ? 1.4f : 1.0f);
                            const float pan = juce::jlimit (-1.0f, 1.0f, q.pan + (u % 2 == 0 ? d : -d) * q.width);
                            sl += s * g * std::sqrt (0.5f * (1 - pan));
                            srr += s * g * std::sqrt (0.5f * (1 + pan));
                            if (u == 0) self[k] = s;
                        }
                        bus[q.route][0] += sl * q.level * amp * 1.41f;
                        bus[q.route][1] += srr * q.level * amp * 1.41f;
                    }
                    for (int k = 0; k < kOscs; ++k) x.last[k] = self[k];
                    if (subOn && subLevel > 0)
                    {
                        const float hz = 440.0f * std::exp2 ((notePitch - 12.0f * (float) subOct - 69) / 12);
                        x.sub += hz / sr;
                        x.sub -= std::floor (x.sub);
                        static const float posOf[4] = { 0, 1.0f / 3, 2.0f / 3, 1 };
                        const float s = builtInTable (0).read (x.sub, posOf[subShape], Wavetable::levelFor (hz, rate)) * subLevel * amp;
                        bus[subRoute][0] += s * std::sqrt (0.5f * (1 - subPan)) * 1.41f;
                        bus[subRoute][1] += s * std::sqrt (0.5f * (1 + subPan)) * 1.41f;
                    }
                    if (noiseOn && noiseLevel > 0)
                    {
                        float s = noiseNext (x, noiseType, 440.0f * std::exp2 ((notePitch - 69) / 12));
                        x.noise[6] += (0.02f + colour * 0.95f) * (s - x.noise[6]);
                        s = colour < 0.5f ? x.noise[6] : x.noise[6] + (s - x.noise[6]) * (colour - 0.5f) * 2;
                        s *= noiseLevel * amp;
                        bus[noiseRoute][0] += s * std::sqrt (0.5f * (1 - noisePan)) * 1.41f;
                        bus[noiseRoute][1] += s * std::sqrt (0.5f * (1 + noisePan)) * 1.41f;
                    }
                }
                // the rave layers
                bool layersLive = false;
                for (int k = 0; k < kLayers; ++k)
                {
                    auto& Ls = x.layer[k];
                    const auto* a = layerAsset[(size_t) k];
                    if (! Ls.on || a == nullptr) continue;
                    const int P = layer (k, 0);
                    const float la = vv (x, P + yA) * 0.001f * sr, ld = vv (x, P + yD) * 0.001f * sr, ls = vv (x, P + yS), lr = vv (x, P + yR) * 0.001f * sr;
                    const float g = Ls.amp.next (la, 0, ld, ls, lr, 0.4f);
                    const float pe = Ls.pitch.next (vv (x, P + yPA) * 0.001f * sr, 0, vv (x, P + yPD) * 0.001f * sr, vv (x, P + yPS), vv (x, P + yPR) * 0.001f * sr, 0.3f);
                    if (Ls.amp.stage == 0)
                    {
                        Ls.on = false;
                        continue;
                    }
                    layersLive = true;
                    const double len = a->audio.getNumSamples();
                    const float semis = (float) x.key - 60 + vv (x, P + ySemi) + vv (x, P + yFine) * 0.01f + vv (x, P + yPitchEnv) * pe + bendSt + mpeSt + tune;
                    const double ratio = std::exp2 (semis / 12.0) * a->rate / rate;
                    const bool rev = base[(size_t) (P + yReverse)] > 0.5f, loop = base[(size_t) (P + yLoop)] > 0.5f;
                    const float dirt = vv (x, P + yDirty);
                    const bool smooth = dirt < 0.05f;
                    const double ls0 = juce::jlimit (0.0, len - 2, (double) vv (x, P + yLoopStart) * len), le0 = juce::jlimit (ls0 + 1, len - 1, (double) vv (x, P + yLoopEnd) * len);
                    float sL, sR;
                    if (base[(size_t) (P + yExpand)] > 0.5f)
                    {
                        // the stretched voice: two grains at pitch, the place moving on slower
                        const double speed = 1.0 / (1.0 + vv (x, P + yExpandAmt));
                        const float glen = 0.045f * sr;
                        Ls.gphase += 1.0f / glen;
                        for (int gi = 0; gi < 2; ++gi)
                        {
                            const float gp = std::fmod (Ls.gphase + 0.5f * (float) gi, 1.0f);
                            if (gp < 1.0f / glen) Ls.grain[gi] = Ls.pos;
                        }
                        sL = sR = 0;
                        for (int gi = 0; gi < 2; ++gi)
                        {
                            const float gp = std::fmod (Ls.gphase + 0.5f * (float) gi, 1.0f);
                            const float w = 1 - std::abs (gp * 2 - 1);
                            const double rp = Ls.grain[gi] + (rev ? -1.0 : 1.0) * gp * glen * ratio;
                            sL += w * at (*a, 0, rp, smooth);
                            sR += w * at (*a, 1, rp, smooth);
                        }
                        Ls.pos += (rev ? -1.0 : 1.0) * ratio * speed;
                    }
                    else
                    {
                        sL = at (*a, 0, Ls.pos, smooth);
                        sR = at (*a, 1, Ls.pos, smooth);
                        Ls.pos += rev ? -ratio : ratio;
                    }
                    if (loop)
                    {
                        if (! rev && Ls.pos >= le0) Ls.pos -= le0 - ls0;
                        if (rev && Ls.pos < ls0) Ls.pos += le0 - ls0;
                    }
                    else if (Ls.pos >= len || Ls.pos < 0)
                    {
                        Ls.on = false;
                        continue;
                    }
                    if (! smooth)
                    {
                        // old sampler grit: held samples and fewer bits
                        Ls.holdLeft -= 1;
                        if (Ls.holdLeft <= 0)
                        {
                            Ls.holdLeft += 1 + dirt * dirt * 11;      // at the top, about 4 kHz: an old sampler at its lowest rate
                            const float steps = std::exp2 (vv (x, P + yBits) - 1);
                            Ls.held[0] = std::round (sL * steps) / steps;
                            Ls.held[1] = std::round (sR * steps) / steps;
                        }
                        sL = Ls.held[0];
                        sR = Ls.held[1];
                    }
                    const float lev = vv (x, P + yLevel) * g * velGain, pan = vv (x, P + yPan);
                    const int route = (int) base[(size_t) (P + yRoute)];
                    bus[route][0] += sL * lev * std::sqrt (1 - std::max (0.0f, pan));
                    bus[route][1] += sR * lev * std::sqrt (1 + std::min (0.0f, pan));
                }
                // filters
                float outL = bus[3][0], outR = bus[3][1];
                if (parallel)
                {
                    float a0 = bus[0][0] + bus[2][0], a1 = bus[0][1] + bus[2][1], b0 = bus[1][0] + bus[2][0], b1 = bus[1][1] + bus[2][1];
                    runFilter (x, 0, f[0], a0, a1);
                    runFilter (x, 1, f[1], b0, b1);
                    outL += a0 + b0, outR += a1 + b1;
                }
                else
                {
                    float a0 = bus[0][0] + bus[2][0], a1 = bus[0][1] + bus[2][1];
                    runFilter (x, 0, f[0], a0, a1);
                    a0 += bus[1][0], a1 += bus[1][1];
                    runFilter (x, 1, f[1], a0, a1);
                    outL += a0, outR += a1;
                }
                L[i] += outL * 0.5f;
                R[i] += outR * 0.5f;
                if (x.env[0].stage == 0 && ! layersLive && (synth || ! anyLayer (x)))
                {
                    x.active = false;
                    break;
                }
            }
        }
        for (auto& s : spec)
            if (s.fade < 1) s.fade = std::min (1.0f, s.fade + (float) (to - from) / 128.0f);
    }

    // a cloud of short grains: from the oscillator's sample when it has one, else from its table
    void granular (Voice& x, int k, const OscNow& q, float notePitch, float& outL, float& outR)
    {
        const float sr = (float) rate;
        const auto* a = q.src != nullptr && q.src->audio.getNumSamples() > 64 ? q.src : nullptr;
        const float len = std::max (16.0f, q.gSize * 0.001f * sr), density = std::max (1.0f, q.gDensity);
        // where it reads wanders on at the scan speed (1 = as fast as the sample plays)
        x.scan[k] += a != nullptr ? q.gSpeed * a->rate / rate / a->audio.getNumSamples() : q.gSpeed * 0.25 / rate;
        if (x.scan[k] > 1 || x.scan[k] < -1) x.scan[k] = std::fmod (x.scan[k], 1.0);
        x.grainWait[k] -= 1;
        if (x.grainWait[k] <= 0)
        {
            x.grainWait[k] += len / density * (1 + (rng.nextFloat() - 0.5f) * q.gSpray * 0.6f);
            Grain* g = nullptr;
            for (auto& c : x.grains[k])
                if (! c.on)
                {
                    g = &c;
                    break;
                }
            if (g == nullptr)
            {
                g = &x.grains[k][0];
                for (auto& c : x.grains[k])
                    if (c.age / c.len > g->age / g->len) g = &c;
            }
            const float spread = q.gPitch * (rng.nextFloat() * 2 - 1);
            float place = (float) (q.pos + x.scan[k]);
            place -= std::floor (place);
            place = juce::jlimit (0.0f, 1.0f, place + q.gSpray * (rng.nextFloat() - 0.5f) * 0.5f);
            const float pan = q.gSpread * (rng.nextFloat() * 2 - 1);
            g->on = true;
            g->age = 0;
            g->len = len;
            g->pl = std::sqrt (0.5f * (1 - pan));
            g->pr = std::sqrt (0.5f * (1 + pan));
            if (a != nullptr)
            {
                g->pos = place * (a->audio.getNumSamples() - 2);
                g->step = (float) (std::exp2 ((notePitch + q.semis - 60 + spread) / 12) * a->rate / rate);
            }
            else
            {
                const float hz = 440.0f * std::exp2 ((notePitch + q.semis + spread - 69) / 12);
                g->phase = rng.nextFloat();
                g->step = hz / sr;
                g->tpos = place;
                g->level = Wavetable::levelFor (hz, rate);
            }
        }
        const float edge = (1 - q.gShape * 0.9f) * 0.5f, norm = 1.3f / std::sqrt (density);
        const int n = a != nullptr ? a->audio.getNumSamples() : 0;
        for (auto& g : x.grains[k])
        {
            if (! g.on) continue;
            const float t = g.age / g.len;
            float w = 1;
            if (t < edge)
                w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * t / edge);
            else if (t > 1 - edge)
                w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (1 - t) / edge);
            float l, r;
            if (a != nullptr)
            {
                l = at (*a, 0, g.pos, true);
                r = at (*a, 1, g.pos, true);
                g.pos += g.step;
                if (g.pos >= n - 1) g.on = false;
            }
            else
            {
                l = r = q.t->read (g.phase, g.tpos, g.level);
                g.phase += g.step;
                g.phase -= std::floor (g.phase);
            }
            outL += l * w * g.pl * norm * 1.41f;
            outR += r * w * g.pr * norm * 1.41f;
            g.age += 1;
            if (g.age >= g.len) g.on = false;
        }
    }

    // samples across the keys: the one nearest the note, at its pitch, with unison
    void multisample (Voice& x, int k, const OscNow& q, float notePitch, float& outL, float& outR)
    {
        const auto* a = x.zone[k];
        if (a == nullptr) return;
        const int n = a->audio.getNumSamples();
        if (n < 2) return;
        const double start = juce::jlimit (0.0, n - 2.0, (double) q.pos * n);
        for (int u = 0; u < q.unison; ++u)
        {
            double& p = x.spos[k][u];
            if (p < 0) continue;      // played to its end
            const float d = q.unison == 1 ? 0.0f : (float) u / (float) (q.unison - 1) * 2 - 1;
            const double ratio = std::exp2 ((notePitch + q.semis - x.zoneRoot[k] + d * q.detune * 0.8f) / 12.0) * a->rate / rate;
            const float l = at (*a, 0, p, true), r = at (*a, 1, p, true);
            p += ratio;
            if (p >= n - 1) p = q.multiLoop ? start + std::fmod (p - start, std::max (1.0, n - 1 - start)) : -1.0;
            if (q.unison == 1)
            {
                outL += l * std::sqrt (1 - std::max (0.0f, q.pan));
                outR += r * std::sqrt (1 + std::min (0.0f, q.pan));
                continue;
            }
            const bool centre = std::abs (d) < 0.01f;
            const float g = (centre ? 1 - 0.5f * q.blend : q.blend) / std::sqrt ((float) q.unison) * 1.4f;
            const float pan = juce::jlimit (-1.0f, 1.0f, q.pan + (u % 2 == 0 ? d : -d) * q.width), m = 0.5f * (l + r) * g;
            outL += m * std::sqrt (0.5f * (1 - pan)) * 1.41f;
            outR += m * std::sqrt (0.5f * (1 + pan)) * 1.41f;
        }
    }
    static bool anyLayer (const Voice& x)
    {
        for (auto& l : x.layer)
            if (l.on) return true;
        return false;
    }
    void runFilter (Voice& x, int which, const auto& q, float& l, float& r)
    {
        if (! q.on) return;
        auto& st = x.filt[which];
        float io[2] = { l, r };
        for (int c = 0; c < 2; ++c)
        {
            const float orig = io[c];
            float in = q.drive > 0 ? std::tanh (orig * (1 + q.drive * 8)) / (1 + q.drive * 2) : orig;
            float y;
            switch (q.type)
            {
                case ftLow12: y = st.a[c].run (in)[0]; break;
                case ftHigh12: y = st.a[c].run (in)[2]; break;
                case ftBand: y = st.a[c].run (in)[1]; break;
                case ftNotch:
                {
                    const auto o = st.a[c].run (in);
                    y = o[0] + o[2];
                    break;
                }
                case ftPeak:
                {
                    const auto o = st.a[c].run (in);
                    y = in + o[1] * q.res * 3;
                    break;
                }
                case ftLow24: y = st.b[c].run (st.a[c].run (in)[0])[0]; break;
                case ftHigh24: y = st.b[c].run (st.a[c].run (in)[2])[2]; break;
                case ftLadder: y = st.lad[c].run (in, q.g * 1.6f > 0.99f ? 0.99f : q.g * 1.6f, q.k) * (1 + q.res); break;
                case ftCombPlus:
                case ftCombMinus:
                {
                    float* buf = st.comb[c];
                    const int idx = (st.combAt + (c == 1 ? 0 : 0)) & (kCombSize - 1);
                    const float back = buf[(idx - q.combLen) & (kCombSize - 1)];
                    y = in + (q.type == ftCombPlus ? 1.0f : -1.0f) * q.res * 0.97f * back;
                    buf[idx] = y;
                    if (c == 1) st.combAt = (st.combAt + 1) & (kCombSize - 1);
                    y *= 0.6f;
                    break;
                }
                case ftVowel: y = (st.v1[c].run (in)[1] + st.v2[c].run (in)[1] * 0.7f) * 1.5f; break;
                default:
                {
                    // four turning stages and back again
                    const float a = (1 - q.g * 2.5f) / (1 + q.g * 2.5f);
                    float s = in + st.apLast[c] * q.res * 0.8f;
                    for (auto& z : st.ap[c])
                    {
                        const float o = a * s + z;
                        z = s - a * o;
                        s = o;
                    }
                    st.apLast[c] = s;
                    y = 0.5f * (in + s);
                }
            }
            if (! std::isfinite (y)) y = 0, st.reset();
            io[c] = orig + q.mix * (y - orig);
        }
        l = io[0], r = io[1];
    }

    // ---------------------------------------------------------------- after the voices
    void post (juce::AudioBuffer<float>& a)
    {
        const int n = a.getNumSamples();
        auto* l = a.getWritePointer (0);
        auto* r = a.getWritePointer (1);
        // the rave delay
        if (base[kDelay0 + dOn] > 0.5f)
        {
            const double bpm = context.bpm > 0 ? context.bpm : 120;
            const float ms = base[kDelay0 + dSync] > 0.5f ? (float) (kDelayBeats[juce::jlimit (0, 8, (int) base[kDelay0 + dBeats])] * 60000.0 / bpm) : base[kDelay0 + dTime];
            const int size = delayBuf.getNumSamples();
            const int dl = juce::jlimit (1, size - 2, (int) (ms * 0.001 * rate));
            const int dr = juce::jlimit (1, size - 2, (int) (dl * (base[kDelay0 + dPong] > 0.5f ? 1.0f : 1 + base[kDelay0 + dSpread] * 0.25f)));
            const float fb = base[kDelay0 + dFeedback], vol = base[kDelay0 + dVolume];
            const bool pong = base[kDelay0 + dPong] > 0.5f;
            auto* bl = delayBuf.getWritePointer (0);
            auto* br = delayBuf.getWritePointer (1);
            for (int i = 0; i < n; ++i)
            {
                const float yl = bl[(delayAt - dl + size) % size], yr = br[(delayAt - dr + size) % size];
                delayLp[0] += 0.35f * (yl - delayLp[0]);
                delayLp[1] += 0.35f * (yr - delayLp[1]);
                const float inL = l[i], inR = r[i];
                if (pong)
                {
                    bl[delayAt] = 0.5f * (inL + inR) + fb * delayLp[1];
                    br[delayAt] = fb * delayLp[0];
                }
                else
                {
                    bl[delayAt] = inL + fb * delayLp[0];
                    br[delayAt] = inR + fb * delayLp[1];
                }
                delayAt = (delayAt + 1) % size;
                l[i] += yl * vol;
                r[i] += yr * vol;
            }
        }
        // the effects, in the order chosen
        static constexpr int order[4][3] = { { 0, 1, 2 }, { 1, 0, 2 }, { 1, 2, 0 }, { 2, 1, 0 } };
        for (int stage : order[juce::jlimit (0, 3, (int) base[kFxOrder])])
        {
            if (stage == 0) rackStage (a);
            if (stage == 1 && base[kEq0 + eqOn] > 0.5f) eqStage (l, r, n);
            if (stage == 2 && base[kMb0 + mbOn] > 0.5f) mbStage (l, r, n);
        }
        const float lev = base[kVoice0 + vLevel];
        for (int i = 0; i < n; ++i)
        {
            l[i] *= lev;
            r[i] *= lev;
            if (! std::isfinite (l[i]) || ! std::isfinite (r[i])) l[i] = r[i] = 0;
        }
    }
    void rackStage (juce::AudioBuffer<float>& a)
    {
        if (base[kFxOn] < 0.5f) return;
        const int n = a.getNumSamples();
        auto* l = a.getWritePointer (0);
        auto* r = a.getWritePointer (1);
        for (int f = 0; f < kRackFieldCount; ++f) rackState.set (f, base[(size_t) (kRack0 + f)]);
        const float mix = base[kFxMix];
        const bool blend = mix < 0.999f && dry.getNumSamples() >= n;
        if (blend)
            for (int c = 0; c < 2; ++c) dry.copyFrom (c, 0, a, c, 0, n);
        rackfx::Clock clk;
        clk.ppq = context.beat;
        clk.bpm = context.bpm;
        clk.running = context.playing;
        clk.step = context.playing ? (int) std::fmod (context.beat * 4, 16.0) : -1;
        rack.process (l, r, n, rackState, 0.5f, true, 0, clk);
        if (blend)
            for (int c = 0; c < 2; ++c)
            {
                auto* w = a.getWritePointer (c);
                const auto* d = dry.getReadPointer (c);
                for (int i = 0; i < n; ++i) w[i] = d[i] + mix * (w[i] - d[i]);
            }
    }
    // low cut, low shelf, two bells, high shelf, high cut
    void eqStage (float* l, float* r, int n)
    {
        bool changed = false;
        for (int f = 0; f < kEqFields; ++f) changed |= eqAt[(size_t) f] != base[(size_t) (kEq0 + f)];
        const auto v = [&] (int f) { return (double) base[(size_t) (kEq0 + f)]; };
        if (changed)
        {
            for (int f = 0; f < kEqFields; ++f) eqAt[(size_t) f] = base[(size_t) (kEq0 + f)];
            eqF[0].highPass (v (eqLowCut), 0.5412, rate);      // two make a steep, flat cut
            eqF[1].highPass (v (eqLowCut), 1.3066, rate);
            eqF[2].shelf (false, v (eqLowFreq), v (eqLowGain), rate);
            eqF[3].bell (v (eqMid1Freq), v (eqMid1Q), v (eqMid1Gain), rate);
            eqF[4].bell (v (eqMid2Freq), v (eqMid2Q), v (eqMid2Gain), rate);
            eqF[5].shelf (true, v (eqHighFreq), v (eqHighGain), rate);
            eqF[6].lowPass (v (eqHighCut), 0.5412, rate);
            eqF[7].lowPass (v (eqHighCut), 1.3066, rate);
        }
        if (v (eqLowCut) > 20.5) eqF[0].runStereo (l, r, n), eqF[1].runStereo (l, r, n);
        if (v (eqLowGain) != 0) eqF[2].runStereo (l, r, n);
        if (v (eqMid1Gain) != 0) eqF[3].runStereo (l, r, n);
        if (v (eqMid2Gain) != 0) eqF[4].runStereo (l, r, n);
        if (v (eqHighGain) != 0) eqF[5].runStereo (l, r, n);
        if (v (eqHighCut) < 19990) eqF[6].runStereo (l, r, n), eqF[7].runStereo (l, r, n);
    }
    // three bands, each pushed down when loud and lifted when quiet, then added back together
    void mbStage (float* l, float* r, int n)
    {
        const auto v = [&] (int f) { return base[(size_t) (kMb0 + f)]; };
        const float f1 = v (mbLowX), f2 = std::max (v (mbHighX), f1 * 1.5f);
        if (f1 != mbAt[0] || f2 != mbAt[1])
        {
            mbAt[0] = f1;
            mbAt[1] = f2;
            for (auto* b : { &xl1a, &xl1b }) b->lowPass (f1, 0.70710678, rate);
            for (auto* b : { &xh1a, &xh1b }) b->highPass (f1, 0.70710678, rate);
            for (auto* b : { &xl2a, &xl2b }) b->lowPass (f2, 0.70710678, rate);
            for (auto* b : { &xh2a, &xh2b }) b->highPass (f2, 0.70710678, rate);
            // the low band turned as the upper two are, so the three add up flat
            const double w = Biquad::omega (f2, rate), c = std::cos (w), al = std::sin (w) / (2 * 0.70710678);
            xap.set (1 - al, -2 * c, 1 + al, 1 + al, -2 * c, 1 - al);
        }
        const float time = std::max (1.0f, v (mbTime));
        const float rel = 1 - std::exp (-1.0f / (time * 0.001f * (float) rate)), att = 1 - std::exp (-1.0f / (time * 0.000125f * (float) rate));
        const float depth = v (mbDepth), out = dbToGain (v (mbOut));
        float down[3], up[3], gain[3];
        for (int b = 0; b < 3; ++b)
        {
            down[b] = 1 - 1 / (1 + 9 * v (mbLowDown + b * 3));
            up[b] = 1 - 1 / (1 + 3 * v (mbLowUp + b * 3));
            gain[b] = v (mbLowGain + b * 3);
        }
        for (int i = 0; i < n; ++i)
        {
            float band[3][2];
            float io[2] = { l[i], r[i] };
            for (int c = 0; c < 2; ++c)
            {
                const float x = io[c];
                const float lo = xl1b.run (xl1a.run (x, c), c), rest = xh1b.run (xh1a.run (x, c), c);
                band[1][c] = xl2b.run (xl2a.run (rest, c), c);
                band[2][c] = xh2b.run (xh2a.run (rest, c), c);
                band[0][c] = xap.run (lo, c);
            }
            float sumL = 0, sumR = 0;
            for (int b = 0; b < 3; ++b)
            {
                const float peak = std::max (std::abs (band[b][0]), std::abs (band[b][1]));
                mbEnv[b] += (peak > mbEnv[b] ? att : rel) * (peak - mbEnv[b]);
                const float db = gainToDb (mbEnv[b] + 1e-9f);
                float g = 0;
                if (db > -20) g -= (db + 20) * down[b];
                if (db < -36 && db > -80) g += std::min (24.0f, (-36 - db) * up[b]);
                const float k = dbToGain (g * depth + gain[b]);
                sumL += band[b][0] * k;
                sumR += band[b][1] * k;
            }
            l[i] = sumL * out;
            r[i] = sumR * out;
        }
    }
};

DevicePtr makeSerrated()
{
    return std::make_shared<Serrated>();
}
}
