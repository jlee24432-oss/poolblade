// The ten that come with the program: one instrument and nine effects, all designs of its own.
#include "Engine/Biquad.h"
#include "Engine/Device.h"
#include <algorithm>
#include <juce_dsp/juce_dsp.h>

namespace lb
{
namespace
{
constexpr float kTau = juce::MathConstants<float>::twoPi;
float coef (float ms, double rate)
{
    return 1 - std::exp (-1 / (float) (std::max (0.02f, ms) * 0.001 * rate));
}
float fromDb (float db)
{
    return std::pow (10.0f, db / 20);
}
float toDb (float g)
{
    return 20 * std::log10 (std::max (1e-6f, g));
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
// A filter that may be moved at any sample.
struct Svf
{
    float s1 = 0, s2 = 0, band = 0, low = 0;
    void clear() { s1 = s2 = band = low = 0; }
    void run (float x, float g, float k)
    {
        const float h = 1 / (1 + g * (g + k)), v3 = x - s2, v1 = h * (s1 + g * v3), v2 = s2 + g * v1;
        s1 = 2 * v1 - s1;
        s2 = 2 * v2 - s2;
        band = v1;
        low = v2;
    }
};
float warp (float hz, double rate)
{
    return std::tan (juce::MathConstants<float>::pi * juce::jlimit (10.0f, (float) rate * 0.45f, hz) / (float) rate);
}
// Three bands that add up to the sound again (turned in phase, at the same loudness everywhere).
struct Three
{
    ToneFilter l1[2], h1[2], l2[2], h2[2], a1, a2[2];
    float at1 = 0, at2 = 0;
    void set (float f1, float f2, double rate)
    {
        f2 = std::max (f2, f1 * 1.5f);
        if (f1 == at1 && f2 == at2) return;
        at1 = f1;
        at2 = f2;
        for (int i = 0; i < 2; ++i)
        {
            l1[i].low (f1, 0.70710678, rate);
            h1[i].high (f1, 0.70710678, rate);
            l2[i].low (f2, 0.70710678, rate);
            h2[i].high (f2, 0.70710678, rate);
        }
        // the low band is turned as the other two are: the two halves of the second split together are an all-pass
        const double c = std::cos (ToneFilter::w (f2, rate)), al = std::sin (ToneFilter::w (f2, rate)) / (2 * 0.70710678);
        a1.put (1 - al, -2 * c, 1 + al, 1 + al, -2 * c, 1 - al);
    }
    void clear()
    {
        for (auto* f : { &l1[0], &l1[1], &h1[0], &h1[1], &l2[0], &l2[1], &h2[0], &h2[1], &a1 }) f->clear();
        at1 = at2 = 0;
    }
    void run (float x, float (&b)[3])
    {
        b[0] = a1.run (l1[1].run (l1[0].run (x)));
        const float rest = h1[1].run (h1[0].run (x));
        b[1] = l2[1].run (l2[0].run (rest));
        b[2] = h2[1].run (h2[0].run (rest));
    }
};

// ================================================================ Loom: two threads of sound that change shape
struct Weaves
{
    static constexpr int kShapes = 6, kSize = 2048, kLevels = 10;
    std::vector<float> data;
    Weaves() : data ((size_t) (kShapes * kLevels * (kSize + 1)))
    {
        std::vector<float> sine ((size_t) kSize);
        for (int i = 0; i < kSize; ++i) sine[(size_t) i] = std::sin (kTau * (float) i / (float) kSize);
        for (int s = 0; s < kShapes; ++s)
        {
            float gain = 1;
            for (int v = 0; v < kLevels; ++v)
            {
                float* t = at (s, v);
                const int top = std::max (1, 512 >> v);
                for (int h = 1; h <= top; ++h)
                {
                    const float a = partial (s, h);
                    if (std::abs (a) < 1e-5f) continue;
                    const int turn = s == 4 ? (h * h * 37) & (kSize - 1) : 0;
                    for (int i = 0; i < kSize; ++i) t[i] += a * sine[(size_t) ((h * i + turn) & (kSize - 1))];
                }
                if (v == 0)
                {
                    float rms = 0;
                    for (int i = 0; i < kSize; ++i) rms += t[i] * t[i];
                    gain = 0.4f / std::sqrt (rms / kSize);
                }
                for (int i = 0; i < kSize; ++i) t[i] *= gain;
                t[kSize] = t[0];
            }
        }
    }
    float* at (int shape, int level) { return data.data() + (shape * kLevels + level) * (kSize + 1); }
    const float* at (int shape, int level) const { return data.data() + (shape * kLevels + level) * (kSize + 1); }
    static float partial (int s, int n)
    {
        const float h = (float) n;
        const auto hump = [h] (float centre, float wide) { return std::exp (-(h - centre) * (h - centre) / (wide * wide)); };
        switch (s)
        {
            case 0: return n == 1 ? 1.0f : n == 2 ? 0.12f : n == 3 ? 0.05f : 0.0f;                                             // still water
            case 1: return 1 / (h * std::sqrt (h));                                                                            // silk
            case 2: return (n % 2 != 0 ? 1.0f : 0.15f) / h + 0.3f * hump (9, 3);                                               // reed
            case 3: return 1 / h;                                                                                              // wire
            case 4: return (n % 3 == 1 ? 1.0f : 0.25f) / std::sqrt (h) * (n < 80 ? 1.0f : 0.0f);                               // hive
            default: return (n == 1 ? 0.7f : 0.0f) + hump (7, 1.2f) * 0.6f + hump (17, 2) * 0.45f + hump (31, 3) * 0.25f;      // glass
        }
    }
};
const Weaves& weaves()
{
    static const Weaves w;
    return w;
}

class Loom final : public Device
{
public:
    enum
    {
        shapeA,
        shapeB,
        blend,
        tune,
        spread,
        sub,
        sway,
        swayRate,
        cutoff,
        res,
        bite,
        attack,
        decay,
        sustain,
        release,
        glide,
        level
    };
    Loom()
    {
        setKind (DeviceKind::loom);
        weaves();      // made here, where there is time
    }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override
    {
        for (auto& v : voices) v = {};
        clock = 0;
        bend = 0;
        last = -1;
        pedal = false;
        lfo = 0;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer& midi, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        const int n = a.getNumSamples();
        int at = 0;
        for (const auto e : midi)
        {
            const int to = juce::jlimit (at, n, e.samplePosition);
            render (a, at, to);
            at = to;
            event (e.getMessage());
        }
        render (a, at, n);
    }

private:
    struct Voice
    {
        int key = -1;
        bool held = false, kept = false;
        float velocity = 0, env = 0, pitch = 60, phase[7] {}, g = 0.1f;
        int stage = 0;
        juce::uint32 age = 0;
        Svf f[2][2];
        float open = 0;
    };
    void event (const juce::MidiMessage& e)
    {
        if (e.isNoteOn())
        {
            Voice* best = &voices[0];
            for (auto& v : voices)
            {
                if (v.key == e.getNoteNumber() && v.stage > 0)
                {
                    best = &v;
                    break;
                }
                const auto rank = [] (const Voice& x) { return x.stage == 0 ? 0 : x.held || x.kept ? 2 : 1; };
                if (rank (v) < rank (*best) || (rank (v) == rank (*best) && v.age < best->age)) best = &v;
            }
            auto& v = *best;
            if (v.stage == 0)
            {
                v = {};
                for (int i = 0; i < 7; ++i) v.phase[i] = std::fmod ((float) (i * i) * 0.137f + (float) i * 0.31f, 1.0f);
                v.phase[6] = 0;
            }
            v.key = e.getNoteNumber();
            v.pitch = last >= 0 && p (glide) >= 1 ? (float) last : (float) v.key;
            last = v.key;
            v.velocity = e.getFloatVelocity();
            v.held = true;
            v.kept = false;
            v.stage = 1;
            v.open = 1;
            v.age = ++clock;
        }
        else if (e.isNoteOff())
        {
            for (auto& v : voices)
                if (v.held && v.key == e.getNoteNumber())
                {
                    v.held = false;
                    v.kept = pedal;
                    if (! pedal && v.stage > 0) v.stage = 3;
                }
        }
        else if (e.isSustainPedalOn())
            pedal = true;
        else if (e.isSustainPedalOff())
        {
            pedal = false;
            for (auto& v : voices)
                if (v.kept)
                {
                    v.kept = false;
                    v.stage = 3;
                }
        }
        else if (e.isPitchWheel())
            bend = (float) (e.getPitchWheelValue() - 8192) / 8192 * 2;
        else if (e.isAllNotesOff() || e.isAllSoundOff())
        {
            pedal = false;
            for (auto& v : voices)
            {
                v.held = v.kept = false;
                if (v.stage > 0) v.stage = 3;
            }
        }
    }
    float read (float shape, double hz, float phase) const
    {
        const auto& w = weaves();
        const float s = juce::jlimit (0.0f, 1.0f, shape) * (Weaves::kShapes - 1);
        const int a = std::min (Weaves::kShapes - 2, (int) s);
        const float f = s - (float) a;
        // as many overtones as fit under half the rate
        int v = 0;
        for (double most = rate * 0.46 / std::max (1.0, hz); v < Weaves::kLevels - 1 && (double) (512 >> v) > most;) ++v;
        const float x = phase * Weaves::kSize;
        const int i = std::min (Weaves::kSize - 1, (int) x);
        const float q = x - (float) i;
        const float *t = w.at (a, v), *u = w.at (a + 1, v);
        const float one = t[i] + q * (t[i + 1] - t[i]), two = u[i] + q * (u[i + 1] - u[i]);
        return one + f * (two - one);
    }
    void render (juce::AudioBuffer<float>& out, int from, int to)
    {
        if (to <= from) return;
        auto *l = out.getWritePointer (0), *r = out.getWritePointer (1);
        const float att = coef (p (attack) * 0.35f, rate), dec = coef (p (decay) * 0.35f, rate), rel = coef (p (release) * 0.3f, rate);
        const float slide = p (glide) < 1 ? 1.0f : coef (p (glide) * 0.35f, rate), sus = p (sustain), cLevel = coef (8, rate);
        const float wide = p (spread), off = p (tune), k = 2 - 1.86f * p (res);
        static constexpr float panL[] = { 1, 0.3f, 0.65f }, side[] = { -1, 1, 0 };
        for (int i = from; i < to; ++i)
        {
            lfo += p (swayRate) / (float) rate;
            lfo -= std::floor (lfo);
            const float w = std::sin (kTau * lfo) * p (sway) * 0.5f, out_ = gain.next (p (level), cLevel), mix = blendG.next (p (blend), cLevel);
            const float a = aG.next (p (shapeA), cLevel) + w, b = bG.next (p (shapeB), cLevel) - w;
            for (auto& v : voices)
            {
                if (v.stage == 0) continue;
                if (v.stage == 1)
                {
                    v.env += att * (1.15f - v.env);
                    if (v.env >= 1)
                    {
                        v.env = 1;
                        v.stage = 2;
                    }
                }
                else if (v.stage == 2)
                    v.env += dec * (sus - v.env);
                else
                {
                    v.env -= rel * v.env;
                    if (v.env < 2e-5f)
                    {
                        v.stage = 0;
                        continue;
                    }
                }
                v.open -= dec * v.open;
                v.pitch += slide * ((float) v.key - v.pitch);
                const double hz = 440 * std::exp2 ((v.pitch + bend - 69) / 12.0);
                float x = 0, y = 0;
                for (int o = 0; o < 3; ++o)
                {
                    const double fa = hz * (1 + side[o] * wide * 0.008), fb = fa * std::exp2 (off / 12.0);
                    v.phase[o] += (float) (fa / rate);
                    v.phase[o] -= std::floor (v.phase[o]);
                    v.phase[3 + o] += (float) (fb / rate);
                    v.phase[3 + o] -= std::floor (v.phase[3 + o]);
                    const float s = ((1 - mix) * read (a, fa, v.phase[o]) + mix * read (b, fb, v.phase[3 + o])) * (o == 2 ? 0.7f : 0.45f * std::min (1.0f, wide * 5));
                    x += s * panL[o];
                    y += s * (o == 2 ? panL[o] : 1.3f - panL[o]);
                }
                v.phase[6] += (float) (hz * 0.5 / rate);
                v.phase[6] -= std::floor (v.phase[6]);
                const float low = std::sin (kTau * v.phase[6]) * p (sub) * 0.5f;
                if ((i & 7) == 0 || v.g <= 0) v.g = warp (p (cutoff) * std::exp2 (v.open * p (bite) * 5 + (v.velocity - 0.8f) * 1.2f), rate);
                v.f[0][0].run (x + low, v.g, k);
                v.f[1][0].run (y + low, v.g, k);
                v.f[0][1].run (v.f[0][0].low, v.g, 1.6f);
                v.f[1][1].run (v.f[1][0].low, v.g, 1.6f);
                const float e = v.env * v.velocity * out_ * 0.5f;
                l[i] += v.f[0][1].low * e;
                r[i] += v.f[1][1].low * e;
            }
        }
    }
    Voice voices[12];
    Glide gain, blendG, aG, bG;
    juce::uint32 clock = 0;
    double rate = 48000;
    float bend = 0, lfo = 0;
    int last = -1;
    bool pedal = false;
};

// ================================================================ Ember: slow hands and a little warmth
class Ember final : public Device
{
public:
    Ember() { setKind (DeviceKind::ember); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override
    {
        level = quick = slow = 0;
        for (auto& d : dc) d.clear();
        for (auto& d : dc) d.high1 (12, rate);
        hp = 0;
        for (auto* g : { &squeezeG, &warmG, &mixG, &outG }) g->fresh = true;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>* key, const ProcessContext&) override
    {
        const float c = coef (10, rate), det = coef (6, rate), att = coef (12, rate), rise = coef (900, rate), fastRel = coef (70, rate), slowRel = coef (400 + 2600 * p (1), rate),
                    low = coef (1000 / (kTau * 90), rate);
        float most = 0;
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const float sq = squeezeG.next (p (0), c), warm = warmG.next (p (2), c), mix = mixG.next (p (3), c), out = outG.next (fromDb (p (4)), c);
            const float kl = key != nullptr ? key->getSample (0, i) : a.getSample (0, i), kr = key != nullptr ? key->getSample (1, i) : a.getSample (1, i);
            float m = 0.5f * (kl + kr) + 1e-12f;
            hp += low * (m - hp);
            const float side = 0.5f * (kl - kr);
            m -= hp * 0.6f;      // the lows count for less
            level += det * (m * m + side * side - level);
            const float db = 10 * std::log10 (std::max (1e-9f, level) * 2), thr = -8 - 34 * sq, over = db - thr;
            // a wide knee into about three to one
            const float want = sq < 0.001f ? 0.0f : over <= -9 ? 0.0f : over >= 9 ? over * 0.66f : 0.66f * (over + 9) * (over + 9) / 36;
            // what has been held down for long comes back slowly
            quick += (want > quick ? att : fastRel) * (want - quick);
            slow += (want > slow ? rise : slowRel) * (want - slow);
            const float gr = std::max (quick, slow);
            most = std::max (most, gr);
            const float g = fromDb (-gr + sq * 10);
            for (int k = 0; k < 2; ++k)
            {
                const float x = a.getSample (k, i);
                float y = x * (1 + mix * (g - 1));
                const float t = juce::jlimit (-1.5f, 1.5f, y);
                y += mix * warm * dc[k].run (0.22f * t * t - 0.10f * t * t * t);
                a.setSample (k, i, y * out);
            }
        }
        activity.store (most, std::memory_order_relaxed);
    }

private:
    double rate = 48000;
    float level = 0, quick = 0, slow = 0, hp = 0;
    ToneFilter dc[2];
    Glide squeezeG, warmG, mixG, outG;
};

// ================================================================ Spark: quick, and hard when asked
class Spark final : public Device
{
public:
    Spark() { setKind (DeviceKind::spark); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override
    {
        gr = 0;
        for (auto* g : { &driveG, &gritG, &mixG, &outG }) g->fresh = true;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>* key, const ProcessContext&) override
    {
        static constexpr float slopes[] = { 1 - 1 / 3.0f, 1 - 1 / 6.0f, 1 - 1 / 10.0f, 1 - 1 / 40.0f };
        const float slope = slopes[juce::jlimit (0, 3, (int) p (1))], att = coef (p (2), rate), rel = coef (p (3), rate), c = coef (8, rate);
        float most = 0;
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const float drive = driveG.next (fromDb (p (0)), c), grit = gritG.next (p (4), c), mix = mixG.next (p (5), c), out = outG.next (fromDb (p (6)), c);
            const auto& from = key != nullptr ? *key : a;
            const float pk = std::max (std::abs (from.getSample (0, i)), std::abs (from.getSample (1, i))) * drive;
            const float over = toDb (pk) + 18, want = over <= -2 ? 0.0f : over >= 2 ? slope * over : slope * (over + 2) * (over + 2) / 8;
            gr += (want > gr ? att : rel) * (want - gr);
            most = std::max (most, gr);
            const float g = drive * fromDb (-gr);
            for (int k = 0; k < 2; ++k)
            {
                const float x = a.getSample (k, i);
                float y = x * g;
                // rounds off what still sticks out
                const float soft = y / std::sqrt (1 + y * y * (1 + 3 * grit));
                y += grit * (soft * (1 + 0.6f * grit) - y);
                a.setSample (k, i, (x + mix * (y - x)) * out);
            }
        }
        activity.store (most, std::memory_order_relaxed);
    }

private:
    double rate = 48000;
    float gr = 0;
    Glide driveG, gritG, mixG, outG;
};

// ================================================================ Poise: three bands of EQ that move only when they must
class Poise final : public Device
{
public:
    Poise() { setKind (DeviceKind::poise); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override
    {
        for (auto& b : bands) b = {};
        outG.fresh = true;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        const float speed = p (12), c = coef (10, rate), att = coef (2 + 30 * (1 - speed), rate), rel = coef (40 + 360 * (1 - speed), rate);
        float most = 0;
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            float x[2] = { a.getSample (0, i), a.getSample (1, i) };
            for (int q = 0; q < 3; ++q)
            {
                auto& b = bands[q];
                const float hz = b.hz.next (p (q * 4), c), still = b.still.next (p (q * 4 + 1), c), thr = p (q * 4 + 2), range = p (q * 4 + 3);
                if (b.wait-- <= 0)
                {
                    // eight times as rarely as the sound: what moves, moves far slower
                    b.wait = 7;
                    b.g = warp (hz, rate);
                    const float over = juce::jlimit (0.0f, 12.0f, toDb (b.env) - thr) / 12;
                    const float db = juce::jlimit (-24.0f, 24.0f, still + range * over);
                    b.move = range * over;
                    b.amp = std::pow (10.0f, db / 40);
                    b.k = 1 / (1.1f * b.amp);
                    b.flat = std::abs (db) < 0.001f;
                }
                float heard = 0;
                for (int k = 0; k < 2; ++k)
                {
                    b.ear[k].run (x[k], b.g, 1 / 1.1f);
                    heard = std::max (heard, std::abs (b.ear[k].band / 1.1f));
                    b.f[k].run (x[k], b.g, b.k);
                    if (! b.flat) x[k] += b.k * (b.amp * b.amp - 1) * b.f[k].band;
                }
                b.env += (heard > b.env ? att : rel) * (heard - b.env);
                most = std::max (most, std::abs (b.move));
            }
            const float out = outG.next (fromDb (p (13)), c);
            a.setSample (0, i, x[0] * out);
            a.setSample (1, i, x[1] * out);
        }
        activity.store (most, std::memory_order_relaxed);
    }

private:
    struct Band
    {
        Svf ear[2], f[2];
        Glide hz, still;
        float env = 0, g = 0.1f, k = 1, amp = 1, move = 0;
        int wait = 0;
        bool flat = true;
    };
    Band bands[3];
    Glide outG;
    double rate = 48000;
};

// ================================================================ Cinder: warmth in three bands, each with a colour
class Cinder final : public Device
{
public:
    Cinder() { setKind (DeviceKind::cinder); }
    void prepare (double r, int) override
    {
        rate = r;
        over = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
        over->initProcessing ((size_t) kMaxBlock);
        late = (int) std::lround (over->getLatencyInSamples());
        reset();
    }
    int latency() const override { return late; }
    void reset() override
    {
        if (over) over->reset();
        for (int k = 0; k < 2; ++k)
        {
            split[k].clear();
            dc[k].clear();
            dc[k].high1 (8, rate * 4);
        }
        for (auto& g : heat) g.fresh = true;
        mixG.fresh = outG.fresh = true;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        juce::dsp::AudioBlock<float> b (a);
        auto up = over->processSamplesUp (b);
        const double r4 = rate * 4;
        const int colour = (int) p (5), n = (int) up.getNumSamples();
        const float c = coef (10, r4);
        for (auto& s : split) s.set (p (3), p (4), r4);
        for (int i = 0; i < n; ++i)
        {
            float h[3];
            for (int q = 0; q < 3; ++q) h[q] = heat[q].next (p (q), c);
            const float mix = mixG.next (p (6), c), out = outG.next (fromDb (p (7)), c);
            for (int k = 0; k < 2; ++k)
            {
                auto* d = up.getChannelPointer ((size_t) k);
                float x[3], sum = 0;
                split[k].run (d[i], x);
                for (int q = 0; q < 3; ++q)
                {
                    const float g = 1 + 11 * h[q] * h[q], y = shape (x[q] * g, colour) / (1 + 0.55f * (g - 1));
                    sum += x[q] + mix * std::min (1.0f, h[q] * 8) * (y - x[q]);
                }
                d[i] = dc[k].run (sum) * out;
            }
        }
        over->processSamplesDown (b);
    }

private:
    static float shape (float x, int colour)
    {
        switch (colour)
        {
            case 0: return std::tanh (x);                                                 // glow: even-handed
            case 1: return x > 0 ? x / (1 + 0.6f * x) : x / (1 - 1.4f * x);               // coal: leans to one side
            case 2: return juce::jlimit (-1.0f, 1.0f, x);                                 // flint: hard
            default: return std::sin (juce::jlimit (-8.0f, 8.0f, x) * 1.2f) * 0.85f;      // smoke: folds over
        }
    }
    std::unique_ptr<juce::dsp::Oversampling<float>> over;
    Three split[2];
    ToneFilter dc[2];
    Glide heat[3], mixG, outG;
    double rate = 48000;
    int late = 0;
};

// ================================================================ Vast: a very large room that breathes
class Vast final : public Device
{
public:
    Vast() { setKind (DeviceKind::vast); }
    void prepare (double r, int) override
    {
        rate = r;
        const float most = 0.16f;
        size = juce::nextPowerOfTwo ((int) (most * r) + 64);
        for (auto& l : line) l.assign ((size_t) size, 0.0f);
        preSize = juce::nextPowerOfTwo ((int) (0.26 * r) + 64);
        for (auto& q : pre) q.assign ((size_t) preSize, 0.0f);
        for (auto& q : diff)
            for (auto& d : q) d.assign ((size_t) juce::nextPowerOfTwo ((int) (0.012 * r) + 16), 0.0f);
        grain.assign ((size_t) kGrain * 2, 0.0f);
        reset();
    }
    void reset() override
    {
        for (auto& l : line) std::fill (l.begin(), l.end(), 0.0f);
        for (auto& l : pre) std::fill (l.begin(), l.end(), 0.0f);
        for (auto& q : diff)
            for (auto& d : q) std::fill (d.begin(), d.end(), 0.0f);
        std::fill (grain.begin(), grain.end(), 0.0f);
        for (auto& f : damp) f = 0;
        for (auto& f : thin) f = 0;
        at = 0;
        grainAt = 0;
        grainRead = 0;
        shim = turn = cut[0] = cut[1] = 0;
        mixG.fresh = sizeG.fresh = preG.fresh = true;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        static constexpr float lengths[] = { 0.0313f, 0.0371f, 0.0419f, 0.0487f, 0.0541f, 0.0607f, 0.0683f, 0.0757f };
        static constexpr float dl[2][4] = { { 0.00437f, 0.00613f, 0.00871f, 0.01093f }, { 0.00461f, 0.00589f, 0.00907f, 0.01061f } };
        const float c = coef (20, rate), cs = coef (200, rate), seconds = p (1), dampC = coef (1000 / (kTau * p (3)), rate), lowC = coef (1000 / (kTau * p (4)), rate);
        const float sway = p (5) * 0.0012f * (float) rate, rise = p (6), wide = p (7);
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const float mix = mixG.next (p (8), c), big = sizeG.next (p (0), cs), wait = preG.next (p (2), cs) * 0.001f * (float) rate;
            const float g = std::pow (10.0f, -3 * 0.05f * (0.5f + 1.4f * big) / seconds);      // what a middling line keeps each time round
            float in[2];
            for (int k = 0; k < 2; ++k)
            {
                const float x = a.getSample (k, i);
                cut[k] += lowC * (x - cut[k]);
                pre[k][(size_t) (at & (preSize - 1))] = x - cut[k];
                float s = tap (pre[k], preSize, 1 + wait);
                for (int d = 0; d < 4; ++d)
                {
                    auto& buf = diff[k][d];
                    const int mask = (int) buf.size() - 1, back = (int) (dl[k][d] * rate);
                    const float old = buf[(size_t) ((at - back) & mask)], v = s - 0.6f * old;
                    buf[(size_t) (at & mask)] = v;
                    s = old + 0.6f * v;
                }
                in[k] = s;
            }
            turn += 0.55f / (float) rate;
            turn -= std::floor (turn);
            float v[8], sum = 0;
            for (int q = 0; q < 8; ++q)
            {
                const float len = lengths[q] * (0.5f + 1.4f * big) * (float) rate + sway * std::sin (kTau * (turn + (float) q * 0.137f));
                const float gain = std::pow (g, lengths[q] / 0.05f), x = tap (line[q], size, len);
                damp[q] += dampC * (x - damp[q]);
                thin[q] += 0.0004f * (damp[q] - thin[q]);
                v[q] = (damp[q] - thin[q]) * gain;
                sum += v[q];
            }
            const float outL = (v[0] - v[1] + v[2] - v[3] + v[4] + v[5] - v[6] - v[7]) * 0.5f, outR = (v[0] + v[1] - v[2] - v[3] - v[4] + v[5] - v[6] + v[7]) * 0.5f;
            // an octave up from the tail, put back in; never enough to run away
            float up = 0;
            if (rise > 0.001f)
            {
                grain[(size_t) grainAt] = 0.5f * (outL + outR);
                for (int h = 0; h < 2; ++h)
                {
                    const float ph = std::fmod (grainRead + (float) h * 0.5f, 1.0f);
                    const float place = (float) grainAt - (1 - ph) * kGrain;
                    const float w = 0.5f - 0.5f * std::cos (kTau * ph);
                    int j = (int) std::floor (place);
                    const float f = place - (float) j;
                    const int m = kGrain * 2;
                    j = ((j % m) + m) % m;
                    up += w * (grain[(size_t) j] + f * (grain[(size_t) ((j + 1) % m)] - grain[(size_t) j]));
                }
                grainRead += 1.0f / kGrain;
                grainRead -= std::floor (grainRead);
                grainAt = (grainAt + 1) % (kGrain * 2);
            }
            shim += 0.35f * (std::tanh (up) * rise * 0.8f * (1 - g) - shim);
            for (int q = 0; q < 8; ++q)
                line[q][(size_t) (at & (size - 1))] = v[q] - 0.25f * sum + 0.45f * (q % 2 == 0 ? in[0] : in[1]) * (q < 4 ? 1.0f : -1.0f) + shim * (q % 3 == 0 ? -1.0f : 1.0f);
            ++at;
            const float m = 0.5f * (outL + outR), s = 0.5f * (outL - outR) * wide * 2;
            a.setSample (0, i, a.getSample (0, i) * (1 - 0.5f * mix) + (m + s) * mix);
            a.setSample (1, i, a.getSample (1, i) * (1 - 0.5f * mix) + (m - s) * mix);
        }
        at &= 0x3fffffff;
    }

private:
    static constexpr int kGrain = 3072;
    float tap (const std::vector<float>& b, int n, float back) const
    {
        back = juce::jlimit (1.0f, (float) n - 3, back);
        const int j = (int) back;
        const float f = back - (float) j, x = b[(size_t) ((at - j) & (n - 1))], y = b[(size_t) ((at - j - 1) & (n - 1))];
        return x + f * (y - x);
    }
    std::vector<float> line[8], pre[2], diff[2][4], grain;
    Glide mixG, sizeG, preG;
    double rate = 48000;
    float damp[8] {}, thin[8] {}, cut[2] {}, shim = 0, turn = 0, grainRead = 0;
    int size = 64, preSize = 64, at = 0, grainAt = 0;
};

// ================================================================ Drift: an echo that is never quite the same twice
class Drift final : public Device
{
public:
    Drift() { setKind (DeviceKind::drift); }
    void prepare (double r, int) override
    {
        rate = r;
        size = juce::nextPowerOfTwo ((int) (4.2 * r));
        for (auto& l : line) l.assign ((size_t) size, 0.0f);
        reset();
    }
    void reset() override
    {
        for (auto& l : line) std::fill (l.begin(), l.end(), 0.0f);
        for (int k = 0; k < 2; ++k) dark[k] = thin[k] = 0;
        at = 0;
        env = wow = flutter = 0;
        for (auto* g : { &timeG, &mixG, &backG }) g->fresh = true;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext& ctx) override
    {
        static constexpr double beats[] = { 0, 2, 1, 0.75, 0.5, 1.0 / 3, 0.25 };
        const int sync = juce::jlimit (0, 6, (int) p (1));
        const float ms = sync > 0 ? (float) (beats[sync] * 60000 / std::max (20.0, ctx.bpm)) : p (0);
        const float want = juce::jlimit (5.0f, 4000.0f, ms) * 0.001f * (float) rate;
        const float c = coef (10, rate), ct = coef (180, rate), dk = coef (1000 / (kTau * p (4)), rate), th = coef (1000 / (kTau * 110), rate);
        const float att = coef (5, rate), rel = coef (250, rate), wear = p (3), age = p (5);
        const bool cross = p (6) > 0.5f;
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const float back = backG.next (p (2), c), mix = mixG.next (p (8), c), len = timeG.next (want, ct);
            wow += 0.63f / (float) rate;
            wow -= std::floor (wow);
            flutter += 6.7f / (float) rate;
            flutter -= std::floor (flutter);
            const float wobble = wear * (float) rate * (0.0022f * std::sin (kTau * wow) + 0.00012f * std::sin (kTau * flutter));
            const float l = a.getSample (0, i), r = a.getSample (1, i), pk = std::max (std::abs (l), std::abs (r));
            env += (pk > env ? att : rel) * (pk - env);
            const float duck = 1 - p (7) * std::min (1.0f, env * 4);
            float y[2];
            for (int k = 0; k < 2; ++k)
            {
                float x = tap (line[k], len + wobble * (k == 0 ? 1.0f : -0.8f));
                dark[k] += dk * (x - dark[k]);
                thin[k] += th * (dark[k] - thin[k]);
                x = dark[k] - thin[k];
                const float g = 1 + 5 * age;
                y[k] = x + age * (std::tanh (x * g) / (0.5f + 0.5f * g) - x);
            }
            const float inL = cross ? 0.7f * (l + r) : l, inR = cross ? 0.0f : r;
            // told to repeat for ever, it stays under its ceiling
            line[0][(size_t) (at & (size - 1))] = inL + 1.5f * std::tanh ((cross ? y[1] : y[0]) * back / 1.5f);
            line[1][(size_t) (at & (size - 1))] = inR + 1.5f * std::tanh ((cross ? y[0] : y[1]) * back / 1.5f);
            ++at;
            a.setSample (0, i, l + y[0] * mix * duck);
            a.setSample (1, i, r + y[1] * mix * duck);
        }
        at &= 0x3fffffff;
    }

private:
    float tap (const std::vector<float>& b, float back) const
    {
        back = juce::jlimit (1.0f, (float) size - 3, back);
        const int j = (int) back;
        const float f = back - (float) j, x = b[(size_t) ((at - j) & (size - 1))], y = b[(size_t) ((at - j - 1) & (size - 1))];
        return x + f * (y - x);
    }
    std::vector<float> line[2];
    Glide timeG, mixG, backG;
    double rate = 48000;
    float dark[2] {}, thin[2] {}, env = 0, wow = 0, flutter = 0;
    int size = 64, at = 0;
};

// ================================================================ Snap: the front and the rest of every hit
class Snap final : public Device
{
public:
    Snap() { setKind (DeviceKind::snap); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override
    {
        quick = slow = tail = 0;
        g = 0;
        outG.fresh = mixG.fresh = true;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        const float len = p (2), up = coef (0.6f, rate), down = coef (25, rate), lag = coef (6 + len * 0.6f, rate), lagDown = coef (25, rate), hold = coef (len * 6, rate),
                    c = coef (8, rate), sm = coef (0.7f, rate);
        const bool round = p (3) > 0.5f;
        float most = 0;
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const float x = std::max (std::abs (a.getSample (0, i)), std::abs (a.getSample (1, i)));
            quick += (x > quick ? up : down) * (x - quick);
            slow += (quick > slow ? lag : lagDown) * (quick - slow);      // after the quick one, so that a steady tone has no front
            tail += (x > tail ? up : hold) * (x - tail);
            // how far the sound is ahead of itself, and how far it has fallen
            const float front = quick < 1e-4f ? 0.0f : juce::jlimit (0.0f, 1.0f, (toDb (quick) - toDb (slow) - 1) / 12);
            const float rest = quick < 1e-4f ? 0.0f : juce::jlimit (0.0f, 1.0f, (toDb (tail) - toDb (quick) - 1) / 12);
            g += sm * (p (0) * front + p (1) * rest - g);
            most = std::max (most, std::abs (g));
            const float mix = mixG.next (p (4), c), out = outG.next (fromDb (p (5)), c), m = (1 + mix * (fromDb (g) - 1)) * out;
            for (int k = 0; k < 2; ++k)
            {
                float y = a.getSample (k, i) * m;
                if (round)
                {
                    const float h = std::abs (y);
                    if (h > 0.7f) y = (y > 0 ? 1.0f : -1.0f) * (0.7f + 0.29f * std::tanh ((h - 0.7f) / 0.29f));
                }
                a.setSample (k, i, y);
            }
        }
        activity.store (most, std::memory_order_relaxed);
    }

private:
    double rate = 48000;
    float quick = 0, slow = 0, tail = 0, g = 0;
    Glide outG, mixG;
};

// ================================================================ Strata: three layers, pressed from above and lifted from below
class Strata final : public Device
{
public:
    Strata() { setKind (DeviceKind::strata); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override
    {
        for (auto& s : split) s.clear();
        for (int q = 0; q < 3; ++q) env[q] = gain[q] = 0;
        for (auto& g : lift) g.fresh = true;
        mixG.fresh = outG.fresh = true;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        static constexpr float tops[] = { -22, -25, -28 }, gates[] = { -62, -64, -66 };
        for (auto& s : split) s.set (p (6), p (7), rate);
        const float time = p (2), c = coef (10, rate);
        float att[3], rel[3];
        for (int q = 0; q < 3; ++q)
        {
            const float quicker = q == 0 ? 1.6f : q == 1 ? 1.0f : 0.6f;
            att[q] = coef (time * 0.12f * quicker, rate);
            rel[q] = coef (time * quicker, rate);
        }
        const float press = p (0), raise = p (1);
        float most = 0;
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            float x[2][3], g[3];
            for (int k = 0; k < 2; ++k) split[k].run (a.getSample (k, i), x[k]);
            const float mix = mixG.next (p (8), c), out = outG.next (fromDb (p (9)), c);
            for (int q = 0; q < 3; ++q)
            {
                const float pk = std::max (std::abs (x[0][q]), std::abs (x[1][q]));
                env[q] += (pk > env[q] ? att[q] : rel[q]) * (pk - env[q]);
                const float db = toDb (env[q]);
                float want = 0;
                if (db > tops[q]) want = -(db - tops[q]) * 0.85f * press;
                if (db < tops[q] - 10)
                {
                    // lifted, but hiss and silence are left where they are
                    const float far = tops[q] - 10 - db, fade = juce::jlimit (0.0f, 1.0f, (db - gates[q]) / 12);
                    want = std::min (24.0f, far * 0.7f) * raise * fade;
                }
                gain[q] += c * 4 * (want - gain[q]);
                most = std::max (most, std::abs (gain[q]));
                const float l = lift[q].next (p (3 + q), c);
                g[q] = 1 + mix * (fromDb (gain[q] + l) - 1);
            }
            for (int k = 0; k < 2; ++k) a.setSample (k, i, (x[k][0] * g[0] + x[k][1] * g[1] + x[k][2] * g[2]) * out);
        }
        activity.store (most, std::memory_order_relaxed);
    }

private:
    double rate = 48000;
    Three split[2];
    float env[3] {}, gain[3] {};
    Glide lift[3], mixG, outG;
};

// ================================================================ Pulse: the song's own rhythm, cut into a sound
class Pulse final : public Device
{
public:
    Pulse() { setKind (DeviceKind::pulse); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override
    {
        free = 0;
        for (auto& v : now) v = 1;
        for (auto& f : filt) f.clear();
        mixG.fresh = true;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext& ctx) override
    {
        static constexpr double beats[] = { 4, 2, 1, 0.75, 0.5, 1.0 / 3, 0.25, 0.125 };
        const double len = beats[juce::jlimit (0, 7, (int) p (0))], step = ctx.bpm / (60 * rate);
        double b = ctx.playing ? ctx.beat : free;
        const float smooth = coef (1 + 30 * p (3) * p (3), rate), c = coef (10, rate);
        const int shape = (int) p (1), what = (int) p (4);
        for (int i = 0; i < a.getNumSamples(); ++i, b += step)
        {
            const float depth = mixG.next (p (2), c);
            for (int k = 0; k < 2; ++k)
            {
                double t = b / len + p (5) + (k == 1 ? p (6) * 0.5 : 0.0);
                t -= std::floor (t);
                now[k] += smooth * (curve (shape, (float) t) - now[k]);
                const float v = 1 - depth * (1 - now[k]);
                const float x = a.getSample (k, i);
                float y = x;
                if (what != 1) y *= v;
                if (what != 0)
                {
                    filt[k].run (y, warp (60 * std::exp2 (v * 8.3f), rate), 1.1f);
                    // wide open it is the sound itself
                    const float wet = std::min (1.0f, (1 - v) * 8);
                    y += wet * (filt[k].low - y);
                }
                a.setSample (k, i, y);
            }
        }
        free = std::fmod (b, 64.0);
    }

private:
    static float curve (int shape, float t)
    {
        switch (shape)
        {
            case 0: return t * t * (3 - 2 * t);                                      // duck: down, and back up
            case 1: return (1 - t) * (1 - t);                                        // pluck
            case 2: return t < 0.5f ? 1.0f : 0.0f;                                   // gate
            case 3: return 0.5f + 0.5f * std::cos (kTau * t);                        // swell
            case 4: return (0x6d5bu >> (int) (t * 16) & 1u) != 0 ? 1.0f : 0.0f;      // skip: a pattern of sixteen
            default: return std::floor ((1 - t) * 4 + 0.999f) / 4;                   // stairs
        }
    }
    double rate = 48000, free = 0;
    float now[2] { 1, 1 };
    Svf filt[2];
    Glide mixG;
};
}

DevicePtr makeTen (DeviceKind k)
{
    switch (k)
    {
        case DeviceKind::loom: return std::make_shared<Loom>();
        case DeviceKind::ember: return std::make_shared<Ember>();
        case DeviceKind::spark: return std::make_shared<Spark>();
        case DeviceKind::poise: return std::make_shared<Poise>();
        case DeviceKind::cinder: return std::make_shared<Cinder>();
        case DeviceKind::vast: return std::make_shared<Vast>();
        case DeviceKind::drift: return std::make_shared<Drift>();
        case DeviceKind::snap: return std::make_shared<Snap>();
        case DeviceKind::strata: return std::make_shared<Strata>();
        case DeviceKind::pulse: return std::make_shared<Pulse>();
        default: return {};
    }
}
}
