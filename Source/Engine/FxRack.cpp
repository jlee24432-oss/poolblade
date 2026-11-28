#include "Engine/FxRack.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace rackfx
{
const char* const kCategories[kNumCategories] = { "NONE", "GRIT", "FILTER", "MOVE", "DYNAMICS", "SPACE", "TIME" };

const TypeInfo kInfo[kNumEffects] = { { "EMPTY", "A", "B", 0, false },
                                      { "CRUSHER", "RATE", "TONE", 1, false },
                                      { "LOW RES", "RATE", "DRIVE", 1, false },
                                      { "VACUUM", "TONE", "BIAS", 1, false },
                                      { "SHRED", "TONE", "GATE", 1, false },
                                      { "WAVEFOLD", "SHAPE", "TONE", 1, false },
                                      { "SEWER PIPE", "RES", "FOLLOW", 2, false },
                                      { "AIRLOCK", "RES", "DRIVE", 2, false },
                                      { "MOUTHPIECE", "VOWEL", "RES", 2, false },
                                      { "PHASE", "SPEED", "FEEDBACK", 3, false },
                                      { "JET WASH", "SPEED", "FEEDBACK", 3, false },
                                      { "SWARM", "SPEED", "WIDTH", 3, false },
                                      { "RINGER", "PITCH", "SHAPE", 3, false },
                                      { "CHOPPER", "RATE", "SHAPE", 4, false },
                                      { "PISTON", "RATE", "CURVE", 4, false },
                                      { "CRUSH COMP", "ATTACK", "RELEASE", 4, false },
                                      { "SPREAD", "FOCUS", "BASS", 4, false },
                                      { "ECHO", "TIME", "FEEDBACK", 5, false },
                                      { "RICOCHET", "TIME", "FEEDBACK", 5, false },
                                      { "BUNKER", "SIZE", "DAMP", 5, false },
                                      { "CATHEDRAL", "SIZE", "DAMP", 5, false },
                                      { "AURORA", "SIZE", "SHINE", 5, false },
                                      { "STUTTER", "LENGTH", "DECAY", 6, true },
                                      { "POWER CUT", "SPEED", "DARKEN", 6, true },
                                      { "HALF SPEED", "CYCLE", "SMOOTH", 6, true },
                                      { "REWIND", "CYCLE", "SMOOTH", 6, true },
                                      { "OLD WAX", "WOW", "DUST", 6, false } };

// ------------------------------------------------------------------ rack state
float RackState::get (int f) const
{
    if (f >= kSlots * kFieldsPerSlot)
    {
        const float strip[kStripFields] = { in, filter, width, tone, mix, out };
        return strip[f - kSlots * kFieldsPerSlot];
    }
    const auto& s = slot[(size_t) (f / kFieldsPerSlot)];
    switch (f % kFieldsPerSlot)
    {
        case 0: return (float) s.type;
        case 1: return s.amount;
        case 2: return s.a;
        case 3: return s.b;
        case 4: return s.on ? 1.0f : 0.0f;
        case 5: return s.linked ? 1.0f : 0.0f;
        default: return (float) s.steps;
    }
}

void RackState::set (int f, float v)
{
    if (! std::isfinite (v)) return;
    const float unit = std::clamp (v, 0.0f, 1.0f);
    if (f >= kSlots * kFieldsPerSlot)
    {
        float* strip[kStripFields] = { &in, &filter, &width, &tone, &mix, &out };
        *strip[f - kSlots * kFieldsPerSlot] = unit;
        return;
    }
    auto& s = slot[(size_t) (f / kFieldsPerSlot)];
    switch (f % kFieldsPerSlot)
    {
        case 0: s.type = std::clamp ((int) v, 0, kNumEffects - 1); break;
        case 1: s.amount = unit; break;
        case 2: s.a = unit; break;
        case 3: s.b = unit; break;
        case 4: s.on = v > 0.5f; break;
        case 5: s.linked = v > 0.5f; break;
        default: s.steps = (int) std::clamp (v, 0.0f, 65535.0f); break;
    }
}

bool RackState::neutral() const
{
    for (auto& s : slot)
        if (s.type != none) return false;
    return in == 0.5f && filter == 0.5f && width == 0.5f && tone == 0.5f && out == 0.5f;
}

// ------------------------------------------------------------------ factory rigs
const char* const kRigNames[kNumRigs] = { "CLEAN SLATE", "RUST BELT",    "NEON RAIN",      "BLACK MARKET", "HALF DEAD", "CHROME LUNG", "BOOT SECTOR",
                                          "SMOG",        "SKYLINE",      "DEBT COLLECTOR", "STATIC SAINT", "OVERPASS",  "GUTTER FUNK", "GHOST SIGNAL",
                                          "HARD RESET",  "NIGHT MARKET", "IRON CHOIR",     "FLATLINE",     "TURBINE",   "LAST TRAIN" };

RackState factoryRig (int index)
{
    struct Preset
    {
        int type;
        float amount, a, b;
    };
    static const Preset rigs[kNumRigs][kSlots] = {
        {},
        { { tube, .45f, .5f, .4f }, { lowRes, .3f, .4f, .3f }, { squash, .5f, .3f, .4f }, { room, .18f, .3f, .6f } },
        { { chorus, .4f, .25f, .7f }, { echo, .35f, .55f, .45f }, { hall, .4f, .7f, .4f }, { widen, .5f, .5f, .5f } },
        { { vinyl, .5f, .4f, .4f }, { tube, .35f, .35f, .5f }, { ladder, .25f, .2f, .4f }, { squash, .6f, .4f, .5f } },
        { { halfTime, .9f, .6f, .4f }, { lowRes, .3f, .5f, .3f }, { hall, .3f, .6f, .6f }, { pump, .5f, .4f, .5f } },
        { { phaser, .5f, .2f, .5f }, { vowel, .4f, .4f, .5f }, { shimmer, .35f, .7f, .5f } },
        { { stutter, 1.f, .7f, .3f }, { crush, .4f, .4f, .6f }, { chopper, .6f, .6f, .7f }, { pingPong, .25f, .3f, .4f } },
        { { vinyl, .4f, .5f, .3f }, { ladder, .35f, .15f, .2f }, { room, .35f, .6f, .7f }, { chorus, .3f, .15f, .5f } },
        { { widen, .6f, .5f, .5f }, { pingPong, .35f, .7f, .5f }, { shimmer, .3f, .8f, .4f }, { pump, .55f, .35f, .5f } },
        { { fuzz, .5f, .5f, .3f }, { fold, .35f, .4f, .5f }, { squash, .8f, .2f, .3f }, { highpass, .12f, .3f, .4f } },
        { { ring, .3f, .5f, .2f }, { crush, .3f, .3f, .7f }, { echo, .4f, .3f, .6f }, { hall, .35f, .5f, .5f } },
        { { flanger, .5f, .1f, .6f }, { tube, .4f, .6f, .4f }, { hall, .25f, .6f, .5f } },
        { { vowel, .5f, .6f, .6f }, { tube, .4f, .5f, .5f }, { chopper, .4f, .4f, .4f }, { room, .2f, .3f, .5f } },
        { { reverse, .8f, .5f, .5f }, { shimmer, .4f, .7f, .5f }, { highpass, .2f, .2f, .2f }, { echo, .4f, .6f, .5f } },
        { { tapeStop, 1.f, .5f, .3f }, { stutter, 1.f, .5f, .4f }, { fuzz, .3f, .5f, .4f }, { squash, .6f, .3f, .4f } },
        { { chorus, .35f, .3f, .6f }, { phaser, .35f, .25f, .4f }, { echo, .3f, .5f, .4f }, { vinyl, .25f, .3f, .2f } },
        { { vowel, .45f, .2f, .5f }, { shimmer, .45f, .8f, .6f }, { tube, .3f, .5f, .4f }, { hall, .4f, .8f, .4f } },
        { { halfTime, .8f, .4f, .3f }, { ladder, .4f, .3f, .3f }, { crush, .25f, .5f, .5f }, { pump, .6f, .4f, .6f } },
        { { flanger, .6f, .3f, .7f }, { fold, .3f, .5f, .6f }, { chopper, .5f, .7f, .5f }, { widen, .4f, .5f, .5f } },
        { { vinyl, .3f, .5f, .2f }, { chorus, .4f, .2f, .6f }, { pingPong, .3f, .6f, .5f }, { hall, .35f, .8f, .5f }, { ladder, .2f, .1f, .2f } },
    };
    RackState r;
    const auto& rig = rigs[std::clamp (index, 0, kNumRigs - 1)];
    for (int i = 0; i < kSlots; ++i)
    {
        auto& s = r.slot[(size_t) i];
        s.type = rig[i].type;
        if (s.type == none) continue;
        s.amount = rig[i].amount;
        s.a = rig[i].a;
        s.b = rig[i].b;
        s.on = ! kInfo[s.type].performance || s.type == halfTime || s.type == reverse;
    }
    return r;
}

int findRig (const RackState& r, int preferred)
{
    const auto sameEffects = [&r] (int index)
    {
        const auto f = factoryRig (index);
        for (size_t i = 0; i < kSlots; ++i)
            if (f.slot[i].type != r.slot[i].type) return false;
        return true;
    };
    if (preferred >= 0 && preferred < kNumRigs && sameEffects (preferred)) return preferred;
    for (int i = 0; i < kNumRigs; ++i)
        if (sameEffects (i)) return i;
    return -1;
}

// ------------------------------------------------------------------ building blocks
namespace
{
constexpr float kPi = 3.14159265358979f, kTwoPi = 2 * kPi;
constexpr int kChunk = 32;

float lerp (float a, float b, float x)
{
    return a + (b - a) * x;
}
float expMap (float lo, float hi, float x)
{
    return lo * std::pow (hi / lo, x);
}
float softClip (float x)
{
    return std::tanh (x);
}

// Topology-preserving state variable filter, one channel.
struct Svf
{
    float s1 = 0, s2 = 0, g = 0, k = 1, a1 = 1, a2 = 0, a3 = 0;
    void set (float hz, float q, float sr)
    {
        g = std::tan (kPi * std::clamp (hz, 15.0f, sr * 0.45f) / sr);
        k = 1.0f / q;
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    void tick (float in, float& low, float& band)
    {
        const float v3 = in - s2;
        band = a1 * s1 + a2 * v3;
        low = s2 + a2 * s1 + a3 * v3;
        s1 = 2 * band - s1;
        s2 = 2 * low - s2;
    }
    float low (float x)
    {
        float l, b;
        tick (x, l, b);
        return l;
    }
    float high (float x)
    {
        float l, b;
        tick (x, l, b);
        return x - k * b - l;
    }
    float band (float x)
    {
        float l, b;
        tick (x, l, b);
        return b * k;
    }
};

struct OnePole
{
    float z = 0, c = 1;
    void set (float hz, float sr) { c = 1.0f - std::exp (-kTwoPi * std::min (hz, sr * 0.49f) / sr); }
    float low (float x) { return z += c * (x - z); }
    float high (float x) { return x - low (x); }
};

// Circular stereo recording, power-of-two long. Anything older than the last reset reads as silence,
// so resetting costs nothing and is safe on the audio thread.
struct Tape
{
    std::vector<float> l, r;
    uint32_t mask = 0, w = 0, valid = 0;
    void prepare (double seconds, double sr)
    {
        uint32_t n = 1024;
        while (n < (uint32_t) (seconds * sr)) n <<= 1;
        l.assign (n, 0.0f);
        r.assign (n, 0.0f);
        mask = n - 1;
        reset();
    }
    void reset() { w = valid = 0; }
    void write (float x, float y)
    {
        l[w & mask] = x;
        r[w & mask] = y;
        ++w;
        if (valid <= mask) ++valid;
    }
    // delay in samples behind the newest sample
    void read (double delay, float& x, float& y) const
    {
        delay = std::clamp (delay, 0.0, (double) (mask - 4));
        const auto whole = (uint32_t) delay;
        if (whole + 1 >= valid)
        {
            x = y = 0;
            return;
        }
        const float f = (float) (delay - whole);
        const uint32_t a = (w - 1 - whole) & mask, b = (w - 2 - whole) & mask;
        x = l[a] + f * (l[b] - l[a]);
        y = r[a] + f * (r[b] - r[a]);
    }
};

// Eight-line feedback delay network with optional octave-up in the loop.
struct Reverb
{
    static constexpr int kLines = 8, kLen = 1 << 15;
    std::vector<float> buf;
    uint32_t w = 0, valid = 0;
    int len[kLines] {};
    OnePole damp[kLines];
    float shiftPhase = 0;
    void prepare() { buf.assign ((size_t) kLines * kLen, 0.0f); }
    void reset()      // old contents are ignored rather than cleared
    {
        w = valid = 0;
        for (auto& d : damp) d.z = 0;
    }
    void set (float size, float dampAmount, float sr)
    {
        static const float ms[kLines] = { 23.3f, 29.7f, 34.1f, 39.5f, 43.7f, 50.9f, 57.1f, 63.7f };
        for (int i = 0; i < kLines; ++i)
        {
            len[i] = std::min (kLen - 8, (int) (ms[i] * (0.35f + 1.9f * size) * 0.001f * sr));
            damp[i].set (expMap (14000.0f, 1200.0f, dampAmount), sr);
        }
    }
    float tap (int line, float delay) const
    {
        if (delay + 2 >= (float) valid) return 0;
        const float p = (float) ((w - 1) & (kLen - 1)) - delay + (float) (2 * kLen);
        const int i = (int) p;
        const float f = p - (float) i;
        const float* b = buf.data() + (size_t) line * kLen;
        return b[i & (kLen - 1)] * (1 - f) + b[(i + 1) & (kLen - 1)] * f;
    }
    void tick (float inL, float inR, float decay, float shine, float& outL, float& outR)
    {
        float x[kLines], sum = 0;
        for (int i = 0; i < kLines; ++i)
        {
            const float stored = (uint32_t) len[i] <= valid ? buf[(size_t) i * kLen + ((w - (uint32_t) len[i]) & (kLen - 1))] : 0.0f;
            x[i] = damp[i].low (stored) * decay;
            sum += x[i];
        }
        if (shine > 0)
        {
            // two crossfaded read heads moving at double speed give an octave up
            shiftPhase += 1.0f / 4096.0f;
            if (shiftPhase >= 1) shiftPhase -= 1;
            const float p2 = shiftPhase < 0.5f ? shiftPhase + 0.5f : shiftPhase - 0.5f;
            const float g1 = std::sin (kPi * shiftPhase), g2 = std::sin (kPi * p2);
            x[1] += shine * 0.5f * (tap (0, 4096.0f * (1 - shiftPhase) + 8) * g1 * g1 + tap (0, 4096.0f * (1 - p2) + 8) * g2 * g2);
            x[4] += shine * 0.5f * (tap (3, 4096.0f * (1 - shiftPhase) + 8) * g1 * g1 + tap (3, 4096.0f * (1 - p2) + 8) * g2 * g2);
        }
        sum *= 2.0f / kLines;
        for (int i = 0; i < kLines; ++i) buf[(size_t) i * kLen + (w & (kLen - 1))] = softClip ((i & 1 ? inR : inL) * 0.35f + x[i] - sum);
        ++w;
        if (valid < kLen) ++valid;
        outL = 0.6f * (x[0] + x[2] - x[5] + x[7]);
        outR = 0.6f * (x[1] - x[3] + x[4] + x[6]);
    }
};

// Tempo divisions in quarter notes, chosen by a 0..1 control.
double division (float x, const double* table, int n)
{
    return table[std::clamp ((int) (x * (float) n), 0, n - 1)];
}
const double kEchoTimes[7] = { 0.25, 1.0 / 3, 0.5, 0.75, 1.0, 1.5, 2.0 };
const double kGateTimes[6] = { 1.0, 0.5, 1.0 / 3, 0.25, 1.0 / 6, 0.125 };
const double kStutterTimes[6] = { 1.0, 0.5, 1.0 / 3, 0.25, 0.125, 0.0625 };
const double kCycleTimes[4] = { 0.5, 1.0, 2.0, 4.0 };
}

// ------------------------------------------------------------------ one slot
struct Rack::Unit
{
    float sr = 44100;
    int type = none;
    float fade = 0, gate = 0, amount = 0.5f, a = 0.5f, b = 0.5f;
    bool wasActive = false;

    Tape tape;
    Reverb reverb;
    Svf f1[2], f2[2], f3[2];
    OnePole p1[2], p2[2];
    float hold[2] {}, env[2] {}, ap[2][6] {}, fb[2] {};
    float phase = 0, phase2 = 0, holdCount = 0, delaySm = 0, rate = 1, crackle = 0;
    double readLag = 0, since = 0, loopLen = 0;
    uint32_t noise = 22222;

    void prepare (float newRate)
    {
        sr = newRate;
        tape.prepare (5.2, sr);
        reverb.prepare();
        clearState();
        type = none;
        fade = gate = 0;
    }
    void clearState()
    {
        tape.reset();
        reverb.reset();
        for (auto* f : { f1, f2, f3 })
            for (int c = 0; c < 2; ++c) f[c].s1 = f[c].s2 = 0;
        for (int c = 0; c < 2; ++c)
        {
            p1[c].z = p2[c].z = hold[c] = env[c] = fb[c] = 0;
            std::fill (ap[c], ap[c] + 6, 0.0f);
        }
        phase = phase2 = holdCount = delaySm = crackle = 0;
        rate = 1;
        readLag = since = loopLen = 0;
        wasActive = false;
    }
    float rnd()
    {
        noise = noise * 196314165u + 907633515u;
        return (float) (int32_t) noise * (1.0f / 2147483648.0f);
    }
    static bool needsHistory (int t) { return t == flanger || t == chorus || t == tapeStop || t == halfTime || t == reverse || t == vinyl; }
    static bool hasTail (int t) { return t == echo || t == pingPong || t == room || t == hall || t == shimmer; }

    void process (float* l, float* r, int n, const SlotState& s, float macro, bool held, const Clock& clk, std::atomic<float>& meter)
    {
        // a different effect fades out before the new one starts
        if (s.type != type)
        {
            fade -= (float) n / (0.008f * sr);
            if (fade <= 0 || type == none)
            {
                type = s.type;
                clearState();
                amount = s.amount;
                a = s.a;
                b = s.b;
                fade = 0;
            }
        }
        else
            fade = std::min (1.0f, fade + (float) n / (0.008f * sr));
        if (type == none)
        {
            meter = 0;
            return;
        }

        const bool stepped = s.steps != 0 && clk.running && clk.step >= 0;
        const bool active = held || (s.on && (! stepped || (s.steps >> clk.step & 1)));
        const float dialled = ! s.linked ? s.amount : macro < 0.5f ? s.amount * macro * 2 : s.amount + (1 - s.amount) * (macro - 0.5f) * 2;
        const float k = 1.0f - std::exp (-(float) n / (0.012f * sr));
        amount += k * (dialled - amount);
        a += k * (s.a - a);
        b += k * (s.b - b);
        if (active && ! wasActive) begin();
        wasActive = active;

        float dl[kChunk], dr[kChunk];
        std::memcpy (dl, l, sizeof (float) * (size_t) n);
        std::memcpy (dr, r, sizeof (float) * (size_t) n);
        const float g0 = gate, target = active ? 1.0f : 0.0f;
        gate += (1.0f - std::exp (-(float) n / (0.004f * sr))) * (target - gate);
        if (std::abs (target - gate) < 1.0e-4f) gate = target;
        const bool tail = hasTail (type);
        if (g0 <= 0 && gate <= 0 && ! tail && ! needsHistory (type))      // switched off and nothing to remember
        {
            meter = meter.load() * 0.97f;
            return;
        }
        if (tail)
            for (int i = 0; i < n; ++i)
            {
                const float g = lerp (g0, gate, (float) i / (float) n);
                l[i] *= g;
                r[i] *= g;
            }
        render (l, r, n, clk);
        float diff = 0;
        for (int i = 0; i < n; ++i)
        {
            const float g = lerp (g0, gate, (float) i / (float) n);
            const float wl = tail ? dl[i] + fade * l[i] : dl[i] + fade * g * (l[i] - dl[i]);
            const float wr = tail ? dr[i] + fade * r[i] : dr[i] + fade * g * (r[i] - dr[i]);
            diff += std::abs (wl - dl[i]) + std::abs (wr - dr[i]);
            l[i] = wl;
            r[i] = wr;
        }
        meter = std::max (meter.load() * 0.97f, std::min (1.0f, diff / (float) n * 2.0f));
    }

    void begin()
    {
        since = 0;
        readLag = 0;
        rate = 1;
        loopLen = 0;
    }

    void render (float* l, float* r, int n, const Clock& clk)
    {
        float* ch[2] = { l, r };
        const double samplesPerBeat = 60.0 / clk.bpm * sr, beatsPerSample = 1.0 / samplesPerBeat;
        switch (type)
        {
            case crush:
            case lowRes: renderCrush (ch, n); break;
            case tube:
            case fuzz:
            case fold: renderDrive (ch, n); break;
            case ladder:
            case highpass:
            case vowel: renderFilter (ch, n); break;
            case phaser: renderPhaser (ch, n); break;
            case flanger:
            case chorus: renderModDelay (l, r, n); break;
            case ring: renderRing (l, r, n); break;
            case chopper:
            case pump: renderGate (l, r, n, clk, beatsPerSample); break;
            case squash: renderComp (l, r, n); break;
            case widen: renderWiden (l, r, n); break;
            case echo:
            case pingPong: renderEcho (l, r, n, samplesPerBeat); break;
            case room:
            case hall:
            case shimmer: renderReverb (l, r, n); break;
            case stutter: renderStutter (l, r, n, samplesPerBeat); break;
            case tapeStop: renderTapeStop (l, r, n); break;
            case halfTime:
            case reverse: renderCycle (l, r, n, clk, samplesPerBeat); break;
            case vinyl: renderVinyl (l, r, n); break;
            default: break;
        }
    }

    void renderCrush (float** ch, int n)
    {
        const bool twelve = type == lowRes;
        const float bits = twelve ? 12.0f - 4.0f * amount : 16.0f - 13.5f * amount, q = std::pow (2.0f, bits - 1);
        const float step = twelve ? sr / expMap (30000.0f, 5000.0f, a * (0.3f + 0.7f * amount)) : 1.0f + a * amount * 38.0f;
        const float drive = twelve ? 1.0f + 5.0f * b : 1.0f;
        for (int c = 0; c < 2; ++c) p1[c].set (twelve ? 12000.0f : expMap (1500.0f, 18000.0f, b), sr);
        for (int i = 0; i < n; ++i)
        {
            holdCount += 1;
            const bool take = holdCount >= step;
            if (take) holdCount -= step;
            for (int c = 0; c < 2; ++c)
            {
                if (take)
                {
                    const float x = twelve ? softClip (ch[c][i] * drive) / (0.5f + 0.5f * drive) * 1.0f : ch[c][i];
                    hold[c] = std::round (x * q) / q;
                }
                ch[c][i] = p1[c].low (hold[c]);
            }
        }
    }

    void renderDrive (float** ch, int n)
    {
        for (int c = 0; c < 2; ++c) p1[c].set (expMap (900.0f, 18000.0f, type == fold ? b : a), sr);
        const float bias = type == tube ? (b - 0.5f) * 1.4f : 0.0f, offset = std::tanh (bias);
        for (int c = 0; c < 2; ++c)
        {
            p2[c].set (12.0f, sr);      // keeps the asymmetric shapes free of DC
            for (int i = 0; i < n; ++i)
            {
                const float x = ch[c][i];
                float y;
                if (type == tube)
                {
                    const float d = 1.0f + 11.0f * amount * amount;
                    y = (std::tanh (x * d + bias) - offset) / (0.55f + 0.45f * std::sqrt (d));
                }
                else if (type == fuzz)
                {
                    const float d = 1.0f + 70.0f * amount * amount;
                    env[c] = std::max (std::abs (x), env[c] * 0.9995f);
                    const float open = std::clamp ((env[c] - 0.06f * b) / (0.02f + 0.06f * b), 0.0f, 1.0f);
                    y = 0.6f * std::atan (x * d) * (0.55f + 0.25f * (1 - amount)) * open;
                }
                else
                {
                    const float d = 1.0f + 5.0f * amount;
                    y = 0.75f * std::sin (kPi * 0.5f * (x * d + 0.5f * a * x * std::abs (x) * d)) * (1.0f - 0.25f * amount);
                }
                y = p2[c].high (y);
                ch[c][i] = p1[c].low (y);
            }
        }
    }

    void renderFilter (float** ch, int n)
    {
        static const float vowels[5][3] = { { 730, 1090, 2440 }, { 530, 1840, 2480 }, { 300, 2250, 2900 }, { 500, 880, 2500 }, { 320, 800, 2240 } };
        const float v = std::clamp (a * 4, 0.0f, 3.999f);
        const int v0 = (int) v;
        for (int c = 0; c < 2; ++c)
        {
            if (type == ladder)
            {
                const float follow = 1.0f + b * 10.0f * env[c];
                const float hz = std::min (19000.0f, expMap (19000.0f, 70.0f, amount) * follow);
                f1[c].set (hz, 0.55f, sr);
                f2[c].set (hz, 0.75f + 9.0f * a * a, sr);
            }
            else if (type == highpass)
            {
                const float hz = expMap (18.0f, 5000.0f, amount);
                f1[c].set (hz, 0.55f, sr);
                f2[c].set (hz, 0.75f + 7.0f * a * a, sr);
            }
            else
            {
                Svf* bank[3] = { f1, f2, f3 };
                for (int f = 0; f < 3; ++f) bank[f][c].set (lerp (vowels[v0][f], vowels[v0 + 1][f], v - (float) v0), 4.0f + 12.0f * b, sr);
            }
            for (int i = 0; i < n; ++i)
            {
                const float x = ch[c][i];
                if (type == ladder)
                {
                    env[c] += (std::abs (x) > env[c] ? 0.01f : 0.0006f) * (std::abs (x) - env[c]);
                    ch[c][i] = softClip (f2[c].low (f1[c].low (x)) * 0.9f) * 1.1f;
                }
                else if (type == highpass)
                {
                    const float d = 1.0f + 5.0f * b, y = f2[c].high (f1[c].high (x));
                    ch[c][i] = b > 0.01f ? softClip (y * d) / (0.4f + 0.6f * std::sqrt (d)) : y;
                }
                else
                {
                    const float y = 2.6f * f1[c].band (x) + 2.0f * f2[c].band (x) + 0.9f * f3[c].band (x);
                    ch[c][i] = lerp (x, softClip (y * 1.4f), std::min (1.0f, amount * 1.6f));
                }
            }
        }
    }

    void renderPhaser (float** ch, int n)
    {
        const float inc = expMap (0.04f, 5.0f, a) / sr, feed = 0.85f * b;
        for (int i = 0; i < n; ++i)
        {
            phase += inc;
            if (phase >= 1) phase -= 1;
            for (int c = 0; c < 2; ++c)
            {
                const float lfo = 0.5f + 0.5f * std::sin (kTwoPi * (phase + (c ? 0.22f : 0.0f)));
                const float hz = expMap (220.0f, 4200.0f, lfo), t = std::tan (kPi * hz / sr), coef = (t - 1) / (t + 1);
                float y = ch[c][i] + feed * fb[c];
                for (float& z : ap[c])
                {
                    const float out = coef * y + z;
                    z = y - coef * out;
                    y = out;
                }
                fb[c] = softClip (y);
                ch[c][i] = ch[c][i] * (1 - 0.5f * amount) + y * 0.5f * amount;
            }
        }
    }

    void renderModDelay (float* l, float* r, int n)
    {
        const bool flange = type == flanger;
        const float inc = expMap (0.05f, flange ? 4.0f : 2.5f, a) / sr, feed = flange ? 0.9f * b : 0.0f, ms = 0.001f * sr;
        for (int i = 0; i < n; ++i)
        {
            phase += inc;
            if (phase >= 1) phase -= 1;
            tape.write (l[i] + feed * fb[0], r[i] + feed * fb[1]);
            float xl, xr, yl = 0, yr = 0, t;
            if (flange)
            {
                const float d1 = (0.4f + 4.8f * (0.5f + 0.5f * std::sin (kTwoPi * phase))) * ms, d2 = (0.4f + 4.8f * (0.5f + 0.5f * std::sin (kTwoPi * (phase + 0.18f)))) * ms;
                tape.read (d1, xl, t);
                tape.read (d2, t, xr);
                yl = xl;
                yr = xr;
                fb[0] = softClip (xl);
                fb[1] = softClip (xr);
                l[i] = l[i] * (1 - 0.35f * amount) + 0.65f * amount * yl;
                r[i] = r[i] * (1 - 0.35f * amount) + 0.65f * amount * yr;
            }
            else
            {
                for (int v = 0; v < 3; ++v)
                {
                    const float p = phase + (float) v / 3.0f, d = (9.0f + 5.0f * (float) v + 2.8f * std::sin (kTwoPi * p)) * ms;
                    tape.read (d, xl, xr);
                    const float pan = 0.5f + 0.5f * b * ((float) v - 1.0f);
                    yl += xl * (1 - pan);
                    yr += xr * pan;
                }
                l[i] = l[i] * (1 - 0.3f * amount) + 0.8f * amount * yl;
                r[i] = r[i] * (1 - 0.3f * amount) + 0.8f * amount * yr;
            }
        }
    }

    void renderRing (float* l, float* r, int n)
    {
        const float inc = expMap (18.0f, 2400.0f, a) / sr;
        for (int i = 0; i < n; ++i)
        {
            phase += inc;
            if (phase >= 1) phase -= 1;
            const float s = std::sin (kTwoPi * phase), m = lerp (s, softClip (s * 5.0f), b);
            l[i] = lerp (l[i], l[i] * m * 1.3f, amount);
            r[i] = lerp (r[i], r[i] * m * 1.3f, amount);
        }
    }

    void renderGate (float* l, float* r, int n, const Clock& clk, double beatsPerSample)
    {
        const double len = division (a, kGateTimes, 6);
        for (int i = 0; i < n; ++i)
        {
            since += beatsPerSample;
            const double beat = clk.running ? clk.ppq + i * beatsPerSample : since;
            const auto x = (float) (beat / len - std::floor (beat / len));
            float g;
            if (type == chopper)
            {
                const float edge = lerp (0.45f, 0.02f, b);
                g = x < 0.5f ? std::min (1.0f, std::min (x / edge, (0.5f - x) / edge + 0.02f)) : 0.0f;
            }
            else
                g = std::pow (x, lerp (0.35f, 1.8f, b));
            hold[0] += 0.03f * (g - hold[0]);
            const float gain = 1.0f - amount * (1.0f - hold[0]);
            l[i] *= gain;
            r[i] *= gain;
        }
    }

    void renderComp (float* l, float* r, int n)
    {
        const float threshold = lerp (-4.0f, -36.0f, amount), ratio = lerp (2.0f, 10.0f, amount);
        const float atk = 1.0f - std::exp (-1.0f / (0.001f * expMap (0.3f, 60.0f, a) * sr)), rel = 1.0f - std::exp (-1.0f / (0.001f * expMap (25.0f, 600.0f, b) * sr));
        const float makeup = -threshold * (1 - 1 / ratio) * 0.55f;
        for (int i = 0; i < n; ++i)
        {
            const float lev = 20.0f * std::log10 (std::max (std::abs (l[i]), std::abs (r[i])) + 1.0e-6f);
            const float over = std::max (0.0f, lev - threshold) * (1 - 1 / ratio);
            env[0] += (over > env[0] ? atk : rel) * (over - env[0]);
            const float g = std::pow (10.0f, (makeup - env[0]) * 0.05f);
            l[i] = softClip (l[i] * g * 0.9f) * 1.11f;
            r[i] = softClip (r[i] * g * 0.9f) * 1.11f;
        }
    }

    void renderWiden (float* l, float* r, int n)
    {
        const float cross = expMap (120.0f, 1200.0f, a), bass = expMap (40.0f, 350.0f, b), t = std::tan (kPi * cross / sr), coef = (t - 1) / (t + 1);
        p1[0].set (bass, sr);
        for (int i = 0; i < n; ++i)
        {
            const float mid = 0.5f * (l[i] + r[i]);
            float side = 0.5f * (l[i] - r[i]), y = mid;
            for (int k = 0; k < 4; ++k)      // a phase-turned copy of the middle becomes extra side signal
            {
                const float out = coef * y + ap[0][k];
                ap[0][k] = y - coef * out;
                y = out;
            }
            side = side * (1 + 1.2f * amount) + 0.45f * amount * (y - mid) * 0.5f;
            side = p1[0].high (side);
            l[i] = mid + side;
            r[i] = mid - side;
        }
    }

    void renderEcho (float* l, float* r, int n, double samplesPerBeat)
    {
        const auto target = (float) std::min (division (a, kEchoTimes, 7) * samplesPerBeat, (double) tape.mask - 8);
        if (delaySm < 1) delaySm = target;
        const float feed = 0.92f * b;
        for (int c = 0; c < 2; ++c)
        {
            p1[c].set (6500.0f, sr);
            p2[c].set (160.0f, sr);
        }
        for (int i = 0; i < n; ++i)
        {
            delaySm += 0.0006f * (target - delaySm);
            float xl, xr;
            tape.read (delaySm, xl, xr);
            const float wl = p2[0].high (p1[0].low (xl)), wr = p2[1].high (p1[1].low (xr));
            if (type == pingPong)
                tape.write (softClip (0.5f * (l[i] + r[i]) + feed * wr), softClip (feed * wl));
            else
                tape.write (softClip (l[i] + feed * wl), softClip (r[i] + feed * wr));
            l[i] = xl * amount * 1.1f;
            r[i] = xr * amount * 1.1f;
        }
    }

    void renderReverb (float* l, float* r, int n)
    {
        const bool big = type != room;
        reverb.set (big ? 0.35f + 0.65f * a : 0.45f * a, type == shimmer ? 0.35f : b, sr);
        const float decay = type == room ? lerp (0.55f, 0.86f, a) : lerp (0.82f, 0.965f, a), shine = type == shimmer ? 0.25f + 0.55f * b : 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float wl, wr;
            reverb.tick (l[i], r[i], decay, shine, wl, wr);
            l[i] = wl * amount * 1.3f;
            r[i] = wr * amount * 1.3f;
        }
    }

    void renderStutter (float* l, float* r, int n, double samplesPerBeat)
    {
        if (loopLen < 1) loopLen = std::min (division (a, kStutterTimes, 6) * samplesPerBeat, (double) tape.mask * 0.4);
        for (int i = 0; i < n; ++i)
        {
            if (since < loopLen)
                tape.write (l[i], r[i]);      // record one slice, then freeze the tape and loop it
            else
            {
                const auto pass = std::floor (since / loopLen);
                const double pos = since - pass * loopLen;
                float xl, xr;
                tape.read (std::max (0.0, loopLen - 1 - pos), xl, xr);
                const double edge = std::min (pos, loopLen - pos);
                const float g = (float) std::min (1.0, edge / (0.002 * sr)) * std::pow (1.0f - 0.75f * b, (float) pass);
                l[i] = lerp (l[i], xl * g, amount);
                r[i] = lerp (r[i], xr * g, amount);
            }
            since += 1;
        }
    }

    void renderTapeStop (float* l, float* r, int n)
    {
        const float slow = 1.0f / (expMap (2.2f, 0.12f, a) * sr);
        for (auto& p : p1) p.set (expMap (19000.0f, 350.0f, b * (1 - rate)), sr);
        for (int i = 0; i < n; ++i)
        {
            tape.write (l[i], r[i]);
            if (! wasActive)
            {
                readLag = 0;
                continue;
            }
            rate = std::max (0.0f, rate - slow);
            readLag = std::min (readLag + (1.0 - rate), (double) tape.mask - 16);
            float xl, xr;
            tape.read (readLag, xl, xr);
            const float g = std::min (1.0f, rate * 8.0f);
            l[i] = lerp (l[i], p1[0].low (xl) * g, amount);
            r[i] = lerp (r[i], p1[1].low (xr) * g, amount);
        }
    }

    void renderCycle (float* l, float* r, int n, const Clock& clk, double samplesPerBeat)
    {
        double len = division (a, kCycleTimes, 4) * samplesPerBeat;
        while (len > (double) tape.mask * 0.45) len *= 0.5;
        const double soft = lerp (0.003f, 0.06f, b) * sr;
        for (int i = 0; i < n; ++i)
        {
            tape.write (l[i], r[i]);
            since += 1;
            const double t = clk.running ? clk.ppq * samplesPerBeat + i : since;
            const double pos = t - std::floor (t / len) * len;
            // half speed plays the first half of the cycle slowly; rewind plays the previous cycle backwards
            const double lag = type == halfTime ? pos * 0.5 : 2 * pos;
            float xl, xr;
            tape.read (lag, xl, xr);
            const auto g = (float) std::min (1.0, std::min (pos, len - pos) / soft);
            l[i] = lerp (l[i], xl * g, amount);
            r[i] = lerp (r[i], xr * g, amount);
        }
    }

    void renderVinyl (float* l, float* r, int n)
    {
        for (int c = 0; c < 2; ++c)
        {
            p1[c].set (expMap (17000.0f, 3200.0f, amount), sr);
            p2[c].set (expMap (20.0f, 130.0f, amount), sr);
        }
        for (int i = 0; i < n; ++i)
        {
            tape.write (l[i], r[i]);
            phase += 0.55f / sr;
            phase2 += 7.3f / sr;
            if (phase >= 1) phase -= 1;
            if (phase2 >= 1) phase2 -= 1;
            const float wow = a * amount, d = 0.006f * sr * (1 + wow * (std::sin (kTwoPi * phase) + 0.12f * std::sin (kTwoPi * phase2)));
            float xl, xr;
            tape.read (d, xl, xr);
            // dust only while there is music, so silence stays silent
            env[0] += 0.0004f * (std::abs (l[i]) + std::abs (r[i]) - env[0]);
            const float x = rnd();
            if (x > 0.9996f) crackle = rnd() * 0.35f;
            crackle *= 0.86f;
            const float dust = b * std::min (1.0f, env[0] * 6.0f) * (crackle + 0.006f * x);
            l[i] = p2[0].high (p1[0].low (xl)) + dust;
            r[i] = p2[1].high (p1[1].low (xr)) + dust * 0.8f;
        }
    }
};

// ------------------------------------------------------------------ output strip
struct Rack::Strip
{
    Svf lp[2], hp[2];
    OnePole tilt[2];
    float in = 1, out = 1, width = 1, tone = 0.5f, filter = 0.5f, mix = 1;
};

Rack::Rack()
{
    for (auto& u : units) u = std::make_unique<Unit>();
    strip = std::make_unique<Strip>();
    for (auto& m : activity) m = 0;
}
Rack::~Rack() = default;

void Rack::prepare (double newRate)
{
    sampleRate = newRate;
    for (auto& u : units) u->prepare ((float) newRate);
    reset();
}

void Rack::reset()
{
    for (auto& u : units)
    {
        u->clearState();
        u->type = none;
        u->fade = u->gate = 0;
    }
    *strip = {};
    enableGain = 0;
    idle = true;
}

void Rack::process (float* left, float* right, int numSamples, const RackState& s, float macro, bool enabled, int held, const Clock& clock)
{
    const bool wanted = enabled && ! s.neutral();
    if (! wanted && enableGain <= 0)      // nothing to do: leave the audio untouched, bit for bit
    {
        if (! idle)
        {
            reset();
            for (auto& m : activity) m = 0;
            idle = true;
        }
        return;
    }
    idle = false;
    const auto sr = (float) sampleRate;
    Clock c = clock;
    for (int done = 0; done < numSamples;)
    {
        const int n = std::min (kChunk, numSamples - done);
        float* l = left + done;
        float* r = right + done;
        float dl[kChunk], dr[kChunk];
        std::memcpy (dl, l, sizeof (float) * (size_t) n);
        std::memcpy (dr, r, sizeof (float) * (size_t) n);

        auto& st = *strip;
        const float k = 1.0f - std::exp (-(float) n / (0.012f * sr));
        const auto gain = [] (float v) { return v <= 0.001f ? 0.0f : std::pow (10.0f, (v - 0.5f) * 36.0f / 20.0f); };
        const float in0 = st.in, out0 = st.out, mix0 = st.mix, e0 = enableGain;
        st.in += k * (gain (s.in) - st.in);
        st.out += k * (gain (s.out) - st.out);
        st.mix += k * (s.mix - st.mix);
        st.width += k * (s.width * 2 - st.width);
        st.tone += k * (s.tone - st.tone);
        st.filter += k * (s.filter - st.filter);
        enableGain = std::clamp (enableGain + (wanted ? 1.0f : -1.0f) * (float) n / (0.012f * sr), 0.0f, 1.0f);

        for (int i = 0; i < n; ++i)
        {
            const float g = lerp (in0, st.in, (float) i / (float) n);
            l[i] *= g;
            r[i] *= g;
        }
        for (int u = 0; u < kSlots; ++u) units[(size_t) u]->process (l, r, n, s.slot[(size_t) u], macro, held >> u & 1, c, activity[(size_t) u]);

        const bool useLp = st.filter < 0.49f, useHp = st.filter > 0.51f, useTone = std::abs (st.tone - 0.5f) > 0.005f;
        const float lpHz = expMap (60.0f, 19000.0f, std::min (1.0f, st.filter * 2)), hpHz = expMap (20.0f, 9000.0f, std::max (0.0f, st.filter * 2 - 1));
        const float high = std::pow (10.0f, (st.tone - 0.5f) * 0.6f), low = 1.0f / high;
        for (int ch = 0; ch < 2; ++ch)
        {
            st.lp[ch].set (lpHz, 1.1f, sr);
            st.hp[ch].set (hpHz, 1.1f, sr);
            st.tilt[ch].set (850.0f, sr);
        }
        for (int i = 0; i < n; ++i)
        {
            float x[2] = { l[i], r[i] };
            for (int ch = 0; ch < 2; ++ch)
            {
                const float a = st.lp[ch].low (x[ch]), b = st.hp[ch].high (x[ch]);      // both run so engaging one never clicks
                if (useLp)
                    x[ch] = a;
                else if (useHp)
                    x[ch] = b;
                const float bassPart = st.tilt[ch].low (x[ch]);
                if (useTone) x[ch] = bassPart * low + (x[ch] - bassPart) * high;
            }
            const float mid = 0.5f * (x[0] + x[1]), side = 0.5f * (x[0] - x[1]) * st.width;
            const float f = (float) i / (float) n, o = lerp (out0, st.out, f), m = lerp (mix0, st.mix, f), e = lerp (e0, enableGain, f);
            l[i] = lerp (dl[i], lerp (dl[i], mid + side, m) * o, e);
            r[i] = lerp (dr[i], lerp (dr[i], mid - side, m) * o, e);
        }
        c.ppq += n * c.bpm / 60.0 / sampleRate;
        done += n;
    }
}
}
