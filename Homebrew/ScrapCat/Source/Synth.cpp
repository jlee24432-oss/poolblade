#include "Synth.h"
#include <algorithm>
#include <cmath>

const char* const kSoundNames[kSounds] = { "SAW STACK", "GLASS EP", "RUST ORGAN", "STRINGS", "PLUCK",   "8-BIT",     "SUB PAD", "GROWLER",
                                           "WOBBLE",    "REESE",    "SUPERSAW",   "HOOVER",  "TALKBOX", "RAVE STAB", "BELL",    "CHOIR" };
const char* const kColorNames[kSounds] = { "DETUNE", "BITE",   "TONE",   "DETUNE", "DETUNE", "PULSE", "DETUNE", "DRIVE",
                                           "RATE",   "DETUNE", "DETUNE", "SWIRL",  "VOWEL",  "BITE",  "METAL",  "VOWEL" };
const char* const kWobbleNames[6] = { "1/2", "1/4", "1/8", "1/8T", "1/16", "1/16T" };

namespace
{
enum Sound
{
    sawStack,
    glass,
    organ,
    strings,
    pluck,
    chip,
    subPad,
    growler,
    wobble,
    reese,
    supersaw,
    hoover,
    talkbox,
    stab,
    bell,
    choir
};

constexpr float kTwoPi = 6.28318530718f, kPi = 3.14159265359f;
// seconds to die away while held (0 = sustains), and levels that make every sound about as loud as the others
constexpr float kDecay[kSounds] = { 0, 0.9f, 0, 0, 0.22f, 0, 0, 0, 0, 0, 0, 0, 0, 0.28f, 1.1f, 0 };
constexpr float kLevel[kSounds] = { 1, 1, 1, 1, 1, 1, 1, 1, 1.38f, 1.36f, 0.76f, 0.89f, 2.24f, 1.75f, 1.34f, 2.5f };

float blep (double t, double dt)
{
    if (t < dt)
    {
        const auto x = (float) (t / dt);
        return x + x - x * x - 1.0f;
    }
    if (t > 1.0 - dt)
    {
        const auto x = (float) ((t - 1.0) / dt);
        return x * x + x + x + 1.0f;
    }
    return 0;
}

void advance (double& phase, double dt)
{
    phase += dt;
    if (phase >= 1) phase -= 1;
}

float saw (double& phase, double dt)
{
    advance (phase, dt);
    return (float) (2 * phase - 1) - blep (phase, dt);
}

float square (double& phase, double dt, double width)
{
    advance (phase, dt);
    double second = phase + 1 - width;
    if (second >= 1) second -= 1;
    return (phase < width ? 1.0f : -1.0f) + blep (phase, dt) - blep (second, dt);
}

float sine (double& phase, double dt)
{
    advance (phase, dt);
    return std::sin ((float) phase * kTwoPi);
}

float cycle (double beat, double perBeat, double offset = 0)
{
    const double x = beat * perBeat + offset;
    return (float) (x - std::floor (x));
}
}

struct Synth::Shared
{
    int sound;
    float color, bass, damp, attack, release, decay, level, rate;
    float wobbleAmount, formantK[2], formantDamp[2];
    float cutoff;
    double beat;
    bool decays;
};

void Synth::prepare (double sampleRate)
{
    rate = sampleRate;
    delayL.assign ((size_t) (rate * 5), 0.0f);
    delayR = delayL;
    delayWrite = 0;
    voices.fill ({});
    std::fill (dcIn, dcIn + 2, 0.0f);
    std::fill (dcOut, dcOut + 2, 0.0f);
    level = 0;
}

void Synth::noteOn (int note, float velocity, bool bass)
{
    Voice* best = voices.data();
    float lowest = 1.0e9f;
    for (auto& v : voices)
    {
        if (v.note == note && v.bass == bass)
        {
            best = &v;
            break;
        }
        // prefer free voices, then released ones, then the oldest
        const float score = v.note < 0 ? -1.0f : (v.held ? 10.0f : 0.0f) + v.env - (float) (ageCounter - v.age) * 0.001f;
        if (score < lowest)
        {
            lowest = score;
            best = &v;
        }
    }
    if (best->note != note)
    {
        *best = {};
        std::uniform_real_distribution<double> dist (0, 1);
        for (auto& p : best->phase) p = dist (random);
    }
    best->note = note;
    best->bass = bass;
    best->held = best->attacking = true;
    best->decay = 1;
    best->time = 0;
    best->velocity = velocity;
    best->age = ++ageCounter;
    best->pan = bass ? 0.0f : ((float) (note * 7 % 12) / 11.0f - 0.5f) * 0.7f;
}

void Synth::noteOff (int note, bool bass)
{
    for (auto& v : voices)
        if (v.note == note && v.bass == bass) v.held = false;
}

void Synth::render (float* left, float* right, int n, const SynthSettings& s, double beat, double bpm)
{
    std::fill (left, left + n, 0.0f);
    std::fill (right, right + n, 0.0f);

    Shared k {};
    k.sound = s.sound;
    k.color = s.color;
    k.bass = s.bass * 0.9f;
    k.rate = (float) rate;
    k.attack = 1.0f / (float) (rate * (0.002 + 2.0 * s.attack * s.attack));
    k.release = std::exp (-1.0f / (float) (rate * (0.02 + 1.6 * s.release * s.release)));
    k.decays = kDecay[s.sound] > 0;
    k.decay = k.decays ? std::exp (-1.0f / (float) (rate * kDecay[s.sound])) : 1.0f;
    k.level = kLevel[s.sound];
    k.beat = beat;
    const float target = 60.0f * std::pow (300.0f, s.cutoff);
    cutoffSmooth += (target - cutoffSmooth) * (1.0f - std::exp (-(float) n / (float) (rate * 0.015)));
    k.cutoff = cutoffSmooth;
    const float res = s.sound == wobble ? s.resonance + 0.3f * (1 - s.resonance) : s.resonance;      // WOBBLE always has some bite
    k.damp = 2.0f - 1.85f * std::min (1.0f, res);

    static const double wobbleRates[6] = { 0.5, 1, 2, 3, 4, 6 };
    k.wobbleAmount = 0.5f - 0.5f * std::cos (kTwoPi * cycle (beat, wobbleRates[std::clamp ((int) (s.color * 6), 0, 5)]));
    // vowels u o a e i, two resonances each
    static const float vowels[5][2] = { { 330, 700 }, { 430, 850 }, { 700, 1150 }, { 430, 1750 }, { 300, 2150 } };
    const float vowel = std::clamp (s.sound == talkbox ? 4 * std::abs (2 * cycle (beat, 0.5, s.color * 0.5) - 1) : s.color * 4, 0.0f, 3.999f);
    const int v0 = (int) vowel;
    for (int f = 0; f < 2; ++f)
    {
        const float hz = vowels[v0][f] + (vowel - (float) v0) * (vowels[v0 + 1][f] - vowels[v0][f]);
        k.formantK[f] = std::tan (kPi * std::min (hz, (float) rate * 0.4f) / (float) rate);
        k.formantDamp[f] = f == 0 ? 0.14f : 0.10f;
    }

    if (s.synthOn)
        for (auto& v : voices)
            if (v.note >= 0) renderVoice (v, left, right, n, k);
    renderBus (left, right, n, s, beat, bpm);
}

void Synth::renderVoice (Voice& v, float* left, float* right, int n, const Shared& k)
{
    const double dt = 440.0 * std::pow (2.0, (v.note - 69) / 12.0) / rate, spread = 1.0 + 0.012 * k.color;
    const float col = k.color;
    auto& ph = v.phase;

    // ---- filter for this chunk
    float hz = k.cutoff;
    if (v.bass)
        hz = std::min (hz, 900.0f);
    else
    {
        if (k.decays && k.sound != bell) hz *= k.sound == stab ? 0.18f + 0.82f * v.decay : 0.35f + 0.65f * v.decay;
        if (k.sound == growler) hz *= 0.35f + 0.65f * (0.5f + 0.5f * std::sin ((float) k.beat * kTwoPi * 2.0f));
        if (k.sound == wobble) hz = std::max (110.0f, hz * (0.035f + 0.965f * k.wobbleAmount * k.wobbleAmount));
        if (k.sound == reese) hz *= 0.55f + 0.25f * std::sin (kTwoPi * cycle (k.beat, 0.125, v.note * 0.07));
    }
    hz = std::clamp (hz, 30.0f, k.rate * 0.42f);
    const float g = std::tan (kPi * hz / k.rate), a1 = 1.0f / (1.0f + g * (g + k.damp)), a2 = g * a1, a3 = g * a2;
    const auto filter = [&] (float in, float& s1, float& s2)
    {
        const float v3 = in - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2 * v1 - s1;
        s2 = 2 * v2 - s2;
        return v2;
    };

    // ---- slow movement
    double bend = 1;
    if (! v.bass && k.sound == hoover) bend = std::pow (2.0, -0.3 * std::exp (-v.time / 0.045));
    if (! v.bass && k.sound == choir) bend = 1.0 + 0.0028 * std::sin (kTwoPi * 5.2f * v.time + (float) v.note) * std::min (1.0f, v.time * 2);
    const double db = dt * bend;
    const float swirl1 = 0.5f + (0.12f + 0.3f * col) * std::sin (kTwoPi * (0.55f * v.time + (float) (v.note % 7) * 0.13f));
    const float swirl2 = 0.5f + (0.12f + 0.3f * col) * std::sin (kTwoPi * (0.71f * v.time + 0.35f + (float) (v.note % 5) * 0.17f));

    const float gl = std::sqrt (0.5f - 0.5f * v.pan), gr = std::sqrt (0.5f + 0.5f * v.pan);
    const float amp = v.velocity * (v.bass ? k.bass * 0.42f : 0.17f * k.level);
    for (int i = 0; i < n; ++i)
    {
        if (v.attacking)
        {
            v.env += k.attack;
            if (v.env >= 1)
            {
                v.env = 1;
                v.attacking = false;
            }
            if (! v.held) v.attacking = false;
        }
        else if (! v.held)
            v.env *= k.release;
        v.decay *= k.decay;

        float a, b;
        if (v.bass)
            a = b = sine (ph[0], dt) + 0.35f * saw (ph[1], dt);
        else
            switch (k.sound)
            {
                case glass:
                {
                    const float mod = sine (ph[1], dt * 2) * (0.6f + 3.0f * col) * v.decay;
                    advance (ph[0], dt);
                    a = b = 1.5f * std::sin ((float) ph[0] * kTwoPi + mod);
                    break;
                }
                case organ: a = b = sine (ph[0], dt) + 0.7f * sine (ph[1], dt * 2) + col * sine (ph[2], dt * 3) + 0.4f * sine (ph[3], dt * 4); break;
                case strings:
                    a = 0.8f * (saw (ph[0], dt * spread) + 0.7f * saw (ph[2], dt * 2));
                    b = 0.8f * (saw (ph[1], dt / spread) + 0.7f * saw (ph[3], dt * 2 * spread));
                    break;
                case pluck: a = b = saw (ph[0], dt) + square (ph[1], dt * spread, 0.5); break;
                case chip: a = b = std::round (1.1f * square (ph[0], dt, 0.5 - 0.38 * col) * 8.0f) / 8.0f; break;
                case subPad:
                    a = sine (ph[0], dt) + 0.5f * square (ph[1], dt * 0.5 * spread, 0.5);
                    b = sine (ph[2], dt * spread) + 0.5f * square (ph[3], dt * 0.5, 0.5);
                    break;
                case growler: a = b = std::tanh ((saw (ph[0], dt) + square (ph[1], dt * spread, 0.3)) * (1.0f + 4.0f * col)); break;
                case wobble: a = b = std::tanh (1.4f * (saw (ph[0], dt) + 0.8f * square (ph[1], dt * 0.5, 0.5) + 0.5f * saw (ph[2], dt * 1.006))); break;
                case reese:
                {
                    const double d = 0.0025 + 0.014 * col;
                    a = saw (ph[0], dt * (1 + d)) + saw (ph[1], dt * (1 - d)) + 0.5f * saw (ph[4], dt * 0.5);
                    b = saw (ph[2], dt * (1 + d * 0.83)) + saw (ph[3], dt * (1 - d * 1.17)) + 0.5f * (float) (2 * ph[4] - 1);
                    a = 1.1f * std::tanh (0.9f * a);
                    b = 1.1f * std::tanh (0.9f * b);
                    break;
                }
                case supersaw:
                {
                    const double d = 0.002 + 0.011 * col;
                    const float centre = saw (ph[0], dt);
                    const float o1 = saw (ph[1], dt * (1 + d)), o2 = saw (ph[2], dt * (1 - d)), o3 = saw (ph[3], dt * (1 + d * 1.9));
                    const float o4 = saw (ph[4], dt * (1 - d * 1.83)), o5 = saw (ph[5], dt * (1 + d * 2.9)), o6 = saw (ph[6], dt * (1 - d * 2.97));
                    a = centre + o1 + 0.35f * o2 + 0.4f * o3 + o4 + o5 + 0.3f * o6;
                    b = centre + 0.35f * o1 + o2 + o3 + 0.4f * o4 + 0.3f * o5 + o6;
                    break;
                }
                case hoover:
                {
                    const float sub = 0.55f * square (ph[2], db * 0.5, 0.5);
                    a = 0.8f * square (ph[0], db, swirl1) + 0.7f * saw (ph[1], db * 1.004) + sub;
                    b = 0.8f * square (ph[4], db * 0.9985, swirl2) + 0.7f * saw (ph[5], db * 0.9965) + sub;
                    break;
                }
                case talkbox:
                case choir:
                {
                    const float source = k.sound == talkbox ? std::tanh (1.6f * (saw (ph[0], dt) + 0.5f * square (ph[1], dt * 0.5, 0.4)))
                                                            : 0.6f * (saw (ph[0], db * 1.003) + saw (ph[1], db * 0.997));
                    float y = 0.16f * source;
                    for (int f = 0; f < 2; ++f)
                    {
                        float& z1 = v.formant[f * 2];
                        float& z2 = v.formant[f * 2 + 1];
                        const float gg = k.formantK[f], q = 1.0f / (1.0f + gg * (gg + k.formantDamp[f])), x3 = source - z2;
                        const float x1 = q * z1 + gg * q * x3, x2 = z2 + gg * x1;
                        z1 = 2 * x1 - z1;
                        z2 = 2 * x2 - z2;
                        y += (f ? 0.75f : 1.0f) * k.formantDamp[f] * x1 * 2.2f;
                    }
                    a = b = y;
                    if (k.sound == choir)
                    {
                        const float air = 0.096f * saw (ph[2], db * 1.0062);
                        a = y + air;
                        b = y - air + 0.096f * saw (ph[3], db * 0.9941);
                    }
                    break;
                }
                case stab:
                {
                    const float core = saw (ph[0], dt) + 0.7f * square (ph[1], dt * 1.004, 0.5), drive = (1 + 3 * col) * 0.6f;
                    a = std::tanh ((core + 0.6f * saw (ph[2], dt * 2.003)) * drive);
                    b = std::tanh ((core + 0.6f * saw (ph[3], dt * 1.997)) * drive);
                    break;
                }
                case bell:
                {
                    const float m1 = sine (ph[1], dt * 3.5) * (0.5f + 2.6f * col) * v.decay;
                    const float m2 = sine (ph[3], dt * 7.07) * (0.2f + 0.9f * col) * v.decay * v.decay;
                    advance (ph[0], dt);
                    advance (ph[2], dt * 2.004);
                    const float x = std::sin ((float) ph[0] * kTwoPi + m1), y = 0.45f * std::sin ((float) ph[2] * kTwoPi + m2);
                    a = x + y;
                    b = x - 0.6f * y + 0.4f * std::sin ((float) ph[2] * kTwoPi);
                    break;
                }
                default:
                {
                    const float c = saw (ph[0], dt);
                    a = c + saw (ph[1], dt * spread) + 0.5f * saw (ph[3], dt * 0.5);
                    b = c + saw (ph[2], dt / spread) + 0.5f * (float) (2 * ph[3] - 1);
                    break;
                }
            }
        const float e = v.env * (k.decays && ! v.bass ? v.decay : 1.0f) * amp;
        left[i] += filter (a, v.l1, v.l2) * e * gl;
        right[i] += filter (b, v.r1, v.r2) * e * gr;
    }
    v.time += (float) n / k.rate;
    const bool silent = ! v.held && (v.env < 1.0e-4f || (k.decays && ! v.bass && v.decay < 1.0e-4f));
    if (silent) v = {};
}

void Synth::renderBus (float* left, float* right, int n, const SynthSettings& s, double beat, double bpm)
{
    static const double times[7] = { 0.25, 1.0 / 3, 0.5, 0.75, 1, 1.5, 2 };
    const int size = (int) delayL.size();
    const float duckLength = 0.25f + 0.74f * s.duckLength;
    const auto target = (float) std::min ((double) size - 4, times[std::min (6, (int) (s.delayTime * 7))] * 60.0 / bpm * rate);
    const float feedback = s.delayAmount * 0.78f, mix = s.delayOn ? s.delayAmount * 0.65f : 0.0f;
    const float volume = s.volume * s.volume * 1.7f, dc = 1.0f - kTwoPi * 5.0f / (float) rate;
    const double beatStep = bpm / 60.0 / rate;
    float peak = 0;
    for (int i = 0; i < n; ++i, beat += beatStep)
    {
        float duck = 1;
        if (s.duckOn)
        {
            const auto x = std::max (0.0f, 1.0f - (float) (beat - std::floor (beat)) / duckLength);
            duck = 1.0f - s.duckDepth * x * x;
        }
        float out[2] = { left[i], right[i] };
        for (int c = 0; c < 2; ++c)      // removes the constant offset of narrow pulses
        {
            const float y = out[c] - dcIn[c] + dc * dcOut[c];
            dcIn[c] = out[c];
            dcOut[c] = y;
            out[c] = y;
        }
        duckSmooth += (duck - duckSmooth) * 0.01f;
        volumeSmooth += (volume - volumeSmooth) * 0.002f;
        out[0] *= duckSmooth;
        out[1] *= duckSmooth;

        delaySamples += (target - delaySamples) * 0.0004f;
        float read = (float) delayWrite - delaySamples;
        if (read < 0) read += (float) size;
        const int i0 = std::clamp ((int) read, 0, size - 1), i1 = (i0 + 1) % size;
        const float f = read - (float) i0;
        const float el = delayL[(size_t) i0] + f * (delayL[(size_t) i1] - delayL[(size_t) i0]);
        const float er = delayR[(size_t) i0] + f * (delayR[(size_t) i1] - delayR[(size_t) i0]);
        delayL[(size_t) delayWrite] = (s.delayOn ? out[0] : 0) + er * feedback * 0.95f;
        delayR[(size_t) delayWrite] = (s.delayOn ? out[1] : 0) * 0.6f + el * feedback;
        if (++delayWrite >= size) delayWrite = 0;

        left[i] = std::tanh ((out[0] + el * mix) * volumeSmooth * 1.6f);
        right[i] = std::tanh ((out[1] + er * mix) * volumeSmooth * 1.6f);
        peak = std::max ({ peak, std::abs (left[i]), std::abs (right[i]) });
    }
    level = std::max (peak, level.load() * 0.995f);
}
