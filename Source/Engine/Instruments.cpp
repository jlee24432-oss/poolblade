// The built-in instruments: sampler, drum voice, synth.
#include "Engine/Serrated.h"
#include "Engine/Device.h"
#include <algorithm>

namespace lb
{
namespace
{
constexpr float kTwoPi = juce::MathConstants<float>::twoPi;
float keyHz (float key)
{
    return 440.0f * std::exp2 ((key - 69) / 12);
}
float coefMs (float ms, double rate)
{
    return 1.0f - std::exp (-1.0f / (float) (std::max (0.01f, ms) * 0.001 * rate));
}

struct Noise
{
    juce::uint32 s = 0x1234567;
    float next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return (float) (juce::int32) s * (1.0f / 2147483648.0f);
    }
};

// Splits a block at its MIDI events.
template <typename Render, typename Event>
void eachSegment (const juce::MidiBuffer& midi, int n, Render&& render, Event&& event)
{
    int at = 0;
    for (const auto m : midi)
    {
        const int pos = juce::jlimit (at, n, m.samplePosition);
        if (pos > at) render (at, pos - at);
        at = pos;
        event (m.getMessage());
    }
    if (at < n) render (at, n - at);
}

struct Adsr
{
    enum class Stage
    {
        off,
        attack,
        decay,
        release
    };
    Stage stage = Stage::off;
    float level = 0;
    void on() { stage = Stage::attack; }
    void release()
    {
        if (stage != Stage::off) stage = Stage::release;
    }
    float next (float att, float dec, float sus, float rel)
    {
        switch (stage)
        {
            case Stage::off: return 0;
            case Stage::attack:
                level += att * (1.3f - level);
                if (level >= 1)
                {
                    level = 1;
                    stage = Stage::decay;
                }
                break;
            case Stage::decay: level += dec * (sus - level); break;
            case Stage::release:
                level -= rel * (level + 0.0005f);
                if (level < 0.0002f)
                {
                    level = 0;
                    stage = Stage::off;
                }
                break;
        }
        return level;
    }
};

// ================================================================ sampler
class Sampler final : public Device
{
public:
    enum
    {
        start,
        end,
        attack,
        decay,
        sustain,
        release,
        tune,
        cutoff,
        res,
        mode,
        reverse,
        mono,
        level
    };
    Sampler() { setKind (DeviceKind::sampler); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override
    {
        for (auto& v : voices) v.amp = {};
    }

    void update (const DeviceModel& m, AssetPool& pool) override
    {
        Device::update (m, pool);
        auto a = pool.find (m.sample, true);
        if (a && (held.empty() || held.back() != a)) held.push_back (a);
        if (a || m.sample.isEmpty()) wanted.store (a.get(), std::memory_order_release);
        // the audio thread says which sample it has moved on to; older ones can go
        const auto* using_ = inUse.load (std::memory_order_acquire);
        if (using_ == wanted.load (std::memory_order_relaxed)) std::erase_if (held, [&] (auto& x) { return x.get() != using_; });
    }

    void process (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        const auto* w = wanted.load (std::memory_order_acquire);
        if (w != asset)
        {
            reset();
            asset = w;
            inUse.store (w, std::memory_order_release);
        }
        if (asset == nullptr) return;
        auto* l = audio.getWritePointer (0);
        auto* r = audio.getWritePointer (1);
        const float att = coefMs (p (attack), rate), dec = coefMs (p (decay), rate), rel = coefMs (p (release) * 0.3f, rate), sus = p (sustain), lev = p (level);
        const int total = asset->audio.getNumSamples();
        const float s0 = std::min (p (start), p (end) - 0.0001f), e0 = std::max (p (end), p (start) + 0.0001f);
        const double from = std::max (0.0, (double) s0 * total), to = std::min ((double) total, (double) e0 * total);
        const bool rev = p (reverse) > 0.5f, filtered = p (cutoff) < 19900 || p (res) > 0.01f;
        const int play = (int) p (mode);
        const auto* sl = asset->audio.getReadPointer (0);
        const auto* sr = asset->audio.getReadPointer (1);
        const double bend = std::exp2 (p (tune) / 12);
        eachSegment (
            midi, audio.getNumSamples(),
            [&] (int at, int n)
            {
                for (auto& v : voices)
                {
                    if (v.amp.stage == Adsr::Stage::off) continue;
                    if (filtered)
                    {
                        v.f[0].set (p (cutoff), p (res), rate);
                        v.f[1].set (p (cutoff), p (res), rate);
                    }
                    const double step = v.speed * bend;
                    for (int i = at; i < at + n; ++i)
                    {
                        if (v.pos >= to - from)
                        {
                            if (play == 2 && to - from > 32)
                                v.pos -= to - from;
                            else
                            {
                                v.amp.stage = Adsr::Stage::off;
                                break;
                            }
                        }
                        const double x = rev ? to - 1 - v.pos : from + v.pos;
                        const int k = (int) std::floor (x);
                        const float f = (float) (x - k);
                        auto get = [total, k, f] (const float* d)
                        {
                            auto g = [d, total] (int j) { return j >= 0 && j < total ? d[j] : 0.0f; };
                            if (f == 0) return g (k);
                            const float y0 = g (k - 1), y1 = g (k), y2 = g (k + 1), y3 = g (k + 2);
                            const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2 * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
                            return ((c3 * f + c2) * f + c1) * f + y1;
                        };
                        const float g = v.amp.next (att, dec, sus, rel) * v.gain * lev;
                        float a = get (sl), b = get (sr);
                        if (filtered)
                        {
                            a = v.f[0].run (a)[0];
                            b = v.f[1].run (b)[0];
                        }
                        l[i] += g * a;
                        r[i] += g * b;
                        v.pos += step;
                    }
                }
            },
            [&] (const juce::MidiMessage& m)
            {
                if (m.isNoteOn())
                {
                    if (p (mono) > 0.5f)
                        for (auto& v : voices) v.amp.release();
                    auto* v = std::min_element (std::begin (voices), std::end (voices), [] (auto& a, auto& b) { return a.rank() < b.rank(); });
                    *v = Voice();
                    v->key = m.getNoteNumber();
                    v->gain = m.getFloatVelocity();
                    v->speed = std::exp2 ((v->key - 60) / 12.0);
                    v->age = ++clock;
                    v->amp.on();
                    if (p (attack) <= 0.6f) v->amp.level = 1;      // keep the transient exactly
                }
                else if (m.isNoteOff() && play != 1)
                {
                    for (auto& v : voices)
                        if (v.key == m.getNoteNumber()) v.amp.release();
                }
                else if (m.isAllNotesOff() || m.isAllSoundOff())
                    for (auto& v : voices) v.amp.release();
            });
    }

private:
    struct Voice
    {
        Adsr amp;
        double pos = 0, speed = 1;
        float gain = 0;
        int key = -1;
        juce::uint32 age = 0;
        Svf f[2];
        juce::uint64 rank() const { return amp.stage == Adsr::Stage::off ? 0 : (amp.stage == Adsr::Stage::release ? (juce::uint64) age : (1ull << 32) + age); }
    };
    Voice voices[24];
    juce::uint32 clock = 0;
    double rate = 48000;
    std::vector<AssetPtr> held;
    std::atomic<const AudioAsset*> wanted { nullptr }, inUse { nullptr };
    const AudioAsset* asset = nullptr;
};

// ================================================================ slicer
class Slicer final : public Device
{
public:
    enum
    {
        mode,
        attack,
        release,
        tune,
        cutoff,
        res,
        reverse,
        mono,
        level
    };
    static constexpr int kFirstKey = 36;
    Slicer() { setKind (DeviceKind::slicer); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override
    {
        for (auto& v : voices) v.amp = {};
    }
    void update (const DeviceModel& m, AssetPool& pool) override
    {
        Device::update (m, pool);
        auto a = pool.find (m.sample, true);
        if (a && (held.empty() || held.back()->asset != a || held.back()->cuts != m.cuts))
        {
            auto c = std::make_unique<Chopped>();
            c->asset = a;
            c->cuts = m.cuts;
            held.push_back (std::move (c));
        }
        if (! held.empty()) wanted.store (held.back().get(), std::memory_order_release);
        // the audio thread says which it has moved on to; older ones can go
        const auto* using_ = inUse.load (std::memory_order_acquire);
        if (using_ != nullptr && using_ == wanted.load (std::memory_order_relaxed)) std::erase_if (held, [&] (auto& x) { return x.get() != using_; });
    }
    void process (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        const auto* w = wanted.load (std::memory_order_acquire);
        if (w != now)
        {
            reset();
            now = w;
            inUse.store (w, std::memory_order_release);
        }
        if (now == nullptr) return;
        auto* l = audio.getWritePointer (0);
        auto* r = audio.getWritePointer (1);
        const auto& asset = *now->asset;
        const int total = asset.audio.getNumSamples(), play = (int) p (mode);
        const float att = coefMs (p (attack), rate), rel = coefMs (p (release) * 0.3f, rate), lev = p (level);
        const bool rev = p (reverse) > 0.5f, filtered = p (cutoff) < 19900 || p (res) > 0.01f;
        const double step = std::exp2 (p (tune) / 12);
        const auto* sl = asset.audio.getReadPointer (0);
        const auto* sr = asset.audio.getReadPointer (1);
        eachSegment (
            midi, audio.getNumSamples(),
            [&] (int at, int n)
            {
                for (auto& v : voices)
                {
                    if (v.amp.stage == Adsr::Stage::off) continue;
                    if (filtered)
                        for (auto& f : v.f) f.set (p (cutoff), p (res), rate);
                    const double length = v.to - v.from;
                    for (int i = at; i < at + n; ++i)
                    {
                        if (v.pos >= length)
                        {
                            v.amp.stage = Adsr::Stage::off;
                            break;
                        }
                        const double x = rev ? v.to - 1 - v.pos : v.from + v.pos;
                        const int k = (int) std::floor (x);
                        const float f = (float) (x - k);
                        const auto get = [total, k, f] (const float* d)
                        {
                            const auto g = [d, total] (int j) { return j >= 0 && j < total ? d[j] : 0.0f; };
                            if (f == 0) return g (k);
                            const float y0 = g (k - 1), y1 = g (k), y2 = g (k + 1), y3 = g (k + 2);
                            const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2 * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
                            return ((c3 * f + c2) * f + c1) * f + y1;
                        };
                        // the end of a slice is let down in two milliseconds, or it would click
                        const float edge = (float) std::min (1.0, (length - v.pos) / (0.002 * rate));
                        const float g = v.amp.next (att, att, 1, rel) * v.gain * lev * edge;
                        float a = get (sl), b = get (sr);
                        if (filtered)
                        {
                            a = v.f[0].run (a)[0];
                            b = v.f[1].run (b)[0];
                        }
                        l[i] += g * a;
                        r[i] += g * b;
                        v.pos += step;
                    }
                }
            },
            [&] (const juce::MidiMessage& m)
            {
                if (m.isNoteOn())
                {
                    const int i = m.getNoteNumber() - kFirstKey, count = (int) now->cuts.size();
                    if (i < 0 || i >= std::max (1, count)) return;
                    if (p (mono) > 0.5f)
                        for (auto& v : voices) v.amp.release();
                    auto* v = std::min_element (std::begin (voices), std::end (voices), [] (auto& a, auto& b) { return a.rank() < b.rank(); });
                    *v = Voice();
                    v->key = m.getNoteNumber();
                    v->gain = m.getFloatVelocity();
                    v->from = count == 0 ? 0 : now->cuts[(size_t) i] * asset.rate;
                    v->to = play == 2 || i + 1 >= count ? (double) total : now->cuts[(size_t) i + 1] * asset.rate;
                    v->from = std::min (v->from, (double) total);
                    v->to = std::min (v->to, (double) total);
                    v->age = ++clock;
                    v->amp.on();
                    if (p (attack) <= 0.6f) v->amp.level = 1;
                }
                else if (m.isNoteOff() && play != 1)
                {
                    for (auto& v : voices)
                        if (v.key == m.getNoteNumber()) v.amp.release();
                }
                else if (m.isAllNotesOff() || m.isAllSoundOff())
                    for (auto& v : voices) v.amp.release();
            });
    }

private:
    struct Chopped
    {
        AssetPtr asset;
        std::vector<double> cuts;
    };
    struct Voice
    {
        Adsr amp;
        double pos = 0, from = 0, to = 0;
        float gain = 0;
        int key = -1;
        juce::uint32 age = 0;
        Svf f[2];
        juce::uint64 rank() const { return amp.stage == Adsr::Stage::off ? 0 : (amp.stage == Adsr::Stage::release ? (juce::uint64) age : (1ull << 32) + age); }
    };
    Voice voices[16];
    juce::uint32 clock = 0;
    double rate = 48000;
    std::vector<std::unique_ptr<Chopped>> held;
    std::atomic<const Chopped*> wanted { nullptr }, inUse { nullptr };
    const Chopped* now = nullptr;
};

// ================================================================ drums
class Drums final : public Device
{
public:
    enum
    {
        type,
        tune,
        decay,
        tone,
        snap,
        drive,
        level
    };
    Drums() { setKind (DeviceKind::drums); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override
    {
        for (auto& v : voices) v.on = false;
        hits = 0;
    }
    void process (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        auto* l = audio.getWritePointer (0);
        auto* r = audio.getWritePointer (1);
        eachSegment (
            midi, audio.getNumSamples(),
            [&] (int at, int n)
            {
                const float dr = 1 + p (drive) * 8, trim = 1 / std::tanh (dr) * p (level);
                for (auto& v : voices)
                    if (v.on)
                        for (int i = at; i < at + n && v.on; ++i)
                        {
                            const float x = std::tanh (dr * v.gain * sample (v)) * trim * v.fade (rate);
                            l[i] += x;
                            r[i] += x;
                        }
            },
            [&] (const juce::MidiMessage& m)
            {
                if (! m.isNoteOn()) return;
                for (auto& v : voices)      // one drum at a time, with a short fade for the old one
                    if (v.on && v.dying == 0) v.dying = 1;
                auto* v = std::min_element (std::begin (voices), std::end (voices), [] (auto& a, auto& b) { return a.on == b.on ? a.t > b.t : ! a.on; });
                *v = Voice();
                v->on = true;
                v->noise.s = 0x1234567 + ++hits * 2654435761u;
                if (v->noise.s == 0) v->noise.s = 1;
                v->gain = m.getFloatVelocity();
                v->kind = (int) p (type);
                v->pitch = std::exp2 ((p (tune) + (float) (m.getNoteNumber() - 60)) / 12);
                v->dec = p (decay);
            });
    }

private:
    struct Voice
    {
        bool on = false;
        int kind = 0;
        float gain = 0, pitch = 1, dec = 1, t = 0, dying = 0;
        float phase[6] {};
        Svf a, b;
        Noise noise;      // its own, so that overlapping hits do not depend on the block size
        float fade (double rate)
        {
            if (dying == 0) return 1;
            dying -= 1 / (float) (rate * 0.003);
            if (dying <= 0)
            {
                on = false;
                return 0;
            }
            return dying;
        }
    };

    float osc (Voice& v, int i, float hz)
    {
        v.phase[i] += hz / (float) rate;
        v.phase[i] -= std::floor (v.phase[i]);
        return std::sin (kTwoPi * v.phase[i]);
    }

    float metal (Voice& v)
    {
        static constexpr float hz[] = { 205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f };
        float s = 0;
        for (int i = 0; i < 6; ++i)
        {
            v.phase[i] += hz[i] * 1.6f * v.pitch / (float) rate;
            v.phase[i] -= std::floor (v.phase[i]);
            s += v.phase[i] < 0.5f ? 1.0f : -1.0f;
        }
        return s / 6;
    }

    float sample (Voice& v)
    {
        const float t = v.t, d = v.dec, to = p (tone), sn = p (snap);
        v.t += 1 / (float) rate;
        auto env = [t] (float seconds) { return std::exp (-t / seconds); };
        float x = 0;
        bool done = false;
        switch (v.kind)
        {
            case 0:      // kick
            {
                const float hz = v.pitch * (48 + (120 + 250 * sn) * env (0.022f) + 40 * env (0.09f));
                x = osc (v, 0, hz) * env (0.24f * d) * 1.1f + v.noise.next() * env (0.003f) * (0.1f + 0.4f * to) * sn;
                done = t > 2 * d + 0.3f;
                break;
            }
            case 1:      // snare
            {
                v.a.set (900 + 2500 * to, 0.1f, rate);
                const float body = osc (v, 0, 185 * v.pitch * (1 + 0.5f * env (0.01f))) * env (0.09f * d) + 0.5f * osc (v, 1, 330 * v.pitch) * env (0.06f * d);
                x = 0.6f * body + 0.7f * v.a.run (v.noise.next())[2] * (env (0.11f * d) + sn * env (0.02f));
                done = t > d + 0.3f;
                break;
            }
            case 2:      // clap
            {
                v.a.set ((900 + 1200 * to) * v.pitch, 0.45f, rate);
                const float e = t < 0.033f ? std::exp (-std::fmod (t, 0.011f) / 0.005f) : std::exp (-(t - 0.033f) / (0.1f * d));
                x = v.a.run (v.noise.next())[1] * e * (1.2f + sn);
                done = t > d + 0.3f;
                break;
            }
            case 3:
            case 4:      // hats
            {
                v.a.set ((6000 + 4000 * to) * std::min (1.5f, v.pitch), 0.2f, rate);
                const float len = v.kind == 3 ? 0.045f : 0.28f;
                x = v.a.run (0.8f * metal (v) + (0.3f + 0.4f * sn) * v.noise.next())[2] * env (len * d) * 0.9f;
                done = t > 8 * len * d + 0.05f;
                break;
            }
            case 5:      // rim
                x = (osc (v, 0, 1700 * v.pitch) * (0.4f + to) + osc (v, 1, 480 * v.pitch)) * env (0.018f * d) + v.noise.next() * env (0.002f) * sn;
                done = t > 0.3f * d + 0.05f;
                break;
            case 6:      // tom
                x = osc (v, 0, v.pitch * (110 + 60 * to + 90 * env (0.03f))) * env (0.25f * d) + v.noise.next() * env (0.004f) * 0.4f * sn;
                done = t > 2 * d + 0.2f;
                break;
            default:      // shaker
            {
                v.a.set ((4500 + 4000 * to) * std::min (1.5f, v.pitch), 0.3f, rate);
                const float rise = std::min (1.0f, t / (0.002f + 0.02f * (1 - sn)));
                x = v.a.run (v.noise.next())[1] * rise * env (0.055f * d) * 1.5f;
                done = t > 0.6f * d + 0.1f;
            }
        }
        if (done) v.on = false;
        return x;
    }

    Voice voices[3];
    juce::uint32 hits = 0;
    double rate = 48000;
};

// ================================================================ synth
class Synth final : public Device
{
public:
    enum
    {
        wave1,
        wave2,
        mix,
        tune2,
        detune,
        unison,
        sub,
        noiseLevel,
        cutoff,
        res,
        envAmount,
        filterDecay,
        attack,
        decay,
        sustain,
        release,
        glide,
        mono,
        level
    };
    Synth() { setKind (DeviceKind::synth); }
    void prepare (double r, int) override
    {
        rate = r;
        reset();
    }
    void reset() override
    {
        for (auto& v : voices) v = Voice();
        heldCount = 0;
        clock = 0;
        lastPitch = 60;
        bend = 0;
    }
    void process (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        auto* l = audio.getWritePointer (0);
        auto* r = audio.getWritePointer (1);
        eachSegment (
            midi, audio.getNumSamples(),
            [&] (int at, int n)
            {
                for (auto& v : voices)
                    if (v.amp.stage != Adsr::Stage::off) render (v, l + at, r + at, n);
            },
            [&] (const juce::MidiMessage& m) { handle (m); });
    }

private:
    static constexpr int kUni = 5;
    struct Voice
    {
        Adsr amp;
        float fenv = 0, gain = 0, pitch = 60, target = 60;
        float ph[2][kUni] {};
        float subPh = 0;
        Noise noise;
        int key = -1;
        juce::uint32 age = 0;
        Svf f[2], g[2];
        juce::uint64 rank() const { return amp.stage == Adsr::Stage::off ? 0 : (amp.stage == Adsr::Stage::release ? (juce::uint64) age : (1ull << 32) + age); }
    };

    void handle (const juce::MidiMessage& m)
    {
        const bool isMono = p (mono) > 0.5f;
        if (m.isNoteOn())
        {
            const int key = m.getNoteNumber();
            if (heldCount < 128) heldKeys[heldCount++] = (juce::uint8) key;
            Voice* v = voices;
            if (! isMono) v = std::min_element (std::begin (voices), std::end (voices), [] (auto& a, auto& b) { return a.rank() < b.rank(); });
            const bool legato = isMono && v->amp.stage != Adsr::Stage::off && v->amp.stage != Adsr::Stage::release;
            if (! isMono || v->amp.stage == Adsr::Stage::off)
            {
                const float from = lastPitch;
                *v = Voice();
                for (int u = 0; u < kUni; ++u) v->ph[0][u] = v->ph[1][u] = (float) u * 0.37f - std::floor ((float) u * 0.37f);
                v->pitch = p (glide) > 0.001f ? from : (float) key;
            }
            v->key = key;
            v->target = lastPitch = (float) key;
            v->gain = m.getFloatVelocity();
            v->age = ++clock;
            v->noise.s = 0x1234567 + clock * 2654435761u;
            if (v->noise.s == 0) v->noise.s = 1;
            if (! legato)
            {
                v->amp.on();
                v->fenv = 1;
            }
        }
        else if (m.isNoteOff())
        {
            const int key = m.getNoteNumber();
            for (int i = heldCount; --i >= 0;)
                if (heldKeys[i] == key)
                {
                    for (int j = i; j + 1 < heldCount; ++j) heldKeys[j] = heldKeys[j + 1];
                    --heldCount;
                    break;
                }
            if (isMono && heldCount > 0 && voices[0].key == key)
            {
                voices[0].key = heldKeys[heldCount - 1];
                voices[0].target = lastPitch = (float) voices[0].key;
                return;
            }
            for (auto& v : voices)
                if (v.key == key) v.amp.release();
        }
        else if (m.isAllNotesOff() || m.isAllSoundOff())
        {
            heldCount = 0;
            for (auto& v : voices) v.amp.release();
        }
        else if (m.isPitchWheel())
            bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2;
    }

    static float blep (float t, float dt)
    {
        if (t < dt)
        {
            t /= dt;
            return t + t - t * t - 1;
        }
        if (t > 1 - dt)
        {
            t = (t - 1) / dt;
            return t * t + t + t + 1;
        }
        return 0;
    }

    static float wave (int kind, float ph, float dt)
    {
        switch (kind)
        {
            case 0: return 2 * ph - 1 - blep (ph, dt);
            case 1:
            {
                float half = ph + 0.5f;
                half -= std::floor (half);
                return (ph < 0.5f ? 1.0f : -1.0f) + blep (ph, dt) - blep (half, dt);
            }
            case 2: return 4 * std::abs (ph - 0.5f) - 1;
            default: return std::sin (kTwoPi * ph);
        }
    }

    void render (Voice& v, float* l, float* r, int n)
    {
        const int w1 = (int) p (wave1), w2 = (int) p (wave2), uni = juce::jlimit (1, kUni, (int) p (unison));
        const float m2 = p (mix), det = p (detune) / 100, sb = p (sub), ns = p (noiseLevel), t2 = p (tune2);
        const float att = coefMs (p (attack), rate), dec = coefMs (p (decay), rate), rel = coefMs (p (release) * 0.3f, rate), sus = p (sustain);
        const float fdec = coefMs (p (filterDecay), rate), gl = p (glide) > 0.001f ? coefMs (p (glide) * 300, rate) : 1.0f;
        const float norm = p (level) * 0.35f / std::sqrt ((float) uni), amount = p (envAmount) * 6;
        for (int i = 0; i < n;)
        {
            // pitch and filter move in small steps
            const int m = std::min (16, n - i);
            float inc[2][kUni], pan[kUni];
            for (int k = 0; k < m; ++k) v.pitch += gl * (v.target - v.pitch);
            for (int u = 0; u < uni; ++u)
            {
                const float spread = uni > 1 ? 2.0f * (float) u / (float) (uni - 1) - 1 : 0.0f;
                pan[u] = 0.7f * spread;
                inc[0][u] = std::min (0.45f, keyHz (v.pitch + bend + spread * det * (uni > 1 ? 1.0f : 0.0f)) / (float) rate);
                inc[1][u] = std::min (0.45f, keyHz (v.pitch + bend + t2 + spread * det + (uni == 1 ? det : 0.0f)) / (float) rate);
            }
            const float fc = juce::jlimit (20.0f, 19000.0f, p (cutoff) * std::exp2 (amount * v.fenv + (v.pitch - 60) / 36));
            for (int c = 0; c < 2; ++c)
            {
                v.f[c].set (fc, p (res), rate);
                v.g[c].set (fc, 0.3f, rate);
            }
            const float subInc = std::min (0.45f, keyHz (v.pitch + bend - 12) / (float) rate);
            for (int k = 0; k < m; ++k, ++i)
            {
                float a = 0, b = 0;
                for (int u = 0; u < uni; ++u)
                {
                    const float x = (1 - m2) * wave (w1, v.ph[0][u], inc[0][u]) + m2 * wave (w2, v.ph[1][u], inc[1][u]);
                    a += x * (1 - pan[u]);
                    b += x * (1 + pan[u]);
                    for (int o = 0; o < 2; ++o)
                    {
                        v.ph[o][u] += inc[o][u];
                        if (v.ph[o][u] >= 1) v.ph[o][u] -= 1;
                    }
                }
                v.subPh += subInc;
                if (v.subPh >= 1) v.subPh -= 1;
                const float low = sb * 1.2f * std::sin (kTwoPi * v.subPh) * std::sqrt ((float) uni) + ns * v.noise.next();
                v.fenv -= fdec * v.fenv;
                const float g = v.amp.next (att, dec, sus, rel) * (0.3f + 0.7f * v.gain) * norm;
                l[i] += g * v.g[0].run (v.f[0].run (a + low)[0])[0];
                r[i] += g * v.g[1].run (v.f[1].run (b + low)[0])[0];
            }
        }
    }

    Voice voices[16];
    juce::uint8 heldKeys[128] {};
    int heldCount = 0;
    float bend = 0, lastPitch = 60;
    juce::uint32 clock = 0;
    double rate = 48000;
};
}

DevicePtr makeInstrument (DeviceKind k)
{
    switch (k)
    {
        case DeviceKind::sampler: return std::make_shared<Sampler>();
        case DeviceKind::slicer: return std::make_shared<Slicer>();
        case DeviceKind::growl: return makeGrowl();
        case DeviceKind::loom: return makeTen (k);
        case DeviceKind::serrated: return makeSerrated();
        case DeviceKind::drums: return std::make_shared<Drums>();
        case DeviceKind::synth: return std::make_shared<Synth>();
        default: return {};
    }
}
}
