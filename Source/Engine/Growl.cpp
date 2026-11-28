// A bass synthesiser for dubstep: frequency modulation, a filter that talks, and a wobble in time with the song.
#include "Engine/Biquad.h"
#include "Engine/Device.h"
#include <algorithm>
#include <juce_dsp/juce_dsp.h>

namespace lb
{
namespace
{
constexpr float kTau = juce::MathConstants<float>::twoPi;

class Growl final : public Device
{
public:
    enum
    {
        shape,
        fm,
        ratio,
        rateP,
        depth,
        lfo,
        vowel,
        place,
        dive,
        cutoff,
        res,
        drive,
        crush,
        detune,
        sub,
        body,
        attack,
        release,
        glide,
        level
    };
    Growl() { setKind (DeviceKind::growl); }
    void prepare (double r, int) override
    {
        rate = r;
        over = std::make_unique<juce::dsp::Oversampling<float>> (1, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
        over->initProcessing ((size_t) kMaxBlock);
        late = (int) std::lround (over->getLatencyInSamples());
        mono.setSize (1, kMaxBlock);
        dc.high1 (30, r);
        low.setSize (1, kMaxBlock + 64);
        subLine.assign ((size_t) std::max (1, late), 0.0f);
        reset();
    }
    int latency() const override { return late; }
    void reset() override
    {
        if (over) over->reset();
        heldCount = 0;
        env = 0;
        gate = false;
        for (auto& s : st) s[0] = s[1] = 0;
        for (auto& f : form)
            for (auto& v : f) v = 0;
        for (auto& p : phase) p = 0;
        dc.clear();
        std::fill (subLine.begin(), subLine.end(), 0.0f);
        subAt = 0;
        key = -1;
        held = 0;
        hold = 0;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer& midi, const juce::AudioBuffer<float>*, const ProcessContext& ctx) override
    {
        const int n = a.getNumSamples();
        auto* m = mono.getWritePointer (0);
        auto* l = low.getWritePointer (0);
        int at = 0;
        for (const auto e : midi)
        {
            const int to = juce::jlimit (at, n, e.samplePosition);
            render (m, l, at, to, ctx);
            at = to;
            event (e.getMessage());
        }
        render (m, l, at, n, ctx);
        // ---- driven, at twice the rate
        juce::dsp::AudioBlock<float> b (mono.getArrayOfWritePointers(), 1, (size_t) n);
        auto up = over->processSamplesUp (b);
        auto* u = up.getChannelPointer (0);
        const float g = 1 + p (drive) * p (drive) * 22, back = 1 / (0.6f + 0.4f * std::tanh (g * 0.5f));
        for (size_t i = 0; i < up.getNumSamples(); ++i) u[i] = std::tanh (u[i] * g) * back * 0.75f;
        over->processSamplesDown (b);
        const float bits = p (crush), out = p (level), stepSize = std::pow (2.0f, -10 + bits * 6);
        const int hold_ = 1 + (int) (bits * bits * 14);
        for (int i = 0; i < n; ++i)
        {
            float x = m[i];
            if (bits > 0.01f)
            {
                if (--hold <= 0)
                {
                    hold = hold_;
                    held = std::round (x / stepSize) * stepSize;
                }
                x = held;
            }
            // the sub goes round all of that, and stays in step with it
            float s = l[i];
            if (late > 0)
            {
                std::swap (s, subLine[(size_t) subAt]);
                subAt = (subAt + 1) % late;
            }
            x = dc.run (x) * p (body) + s * p (sub) * 0.7f;
            a.addSample (0, i, x * out);
            a.addSample (1, i, x * out);
        }
    }

private:
    void event (const juce::MidiMessage& e)
    {
        if (e.isNoteOn())
        {
            if (heldCount < 16) keys[heldCount++] = e.getNoteNumber();
            velocity = e.getFloatVelocity();
            start (e.getNoteNumber());
        }
        else if (e.isNoteOff())
        {
            for (int i = 0; i < heldCount; ++i)
                if (keys[i] == e.getNoteNumber())
                {
                    std::copy (keys + i + 1, keys + heldCount, keys + i);
                    --heldCount;
                    --i;
                }
            if (heldCount == 0)
                gate = false;
            else if (e.getNoteNumber() == key)
                key = keys[heldCount - 1];
        }
        else if (e.isAllNotesOff() || e.isAllSoundOff())
        {
            heldCount = 0;
            gate = false;
        }
    }
    void start (int k)
    {
        const bool fresh = ! gate || env < 0.001f;
        key = k;
        if (fresh || p (glide) < 1) pitch = (float) k;
        gate = true;
        since = 0;      // the wobble begins again with every note
        if (fresh)
            for (auto& q : phase) q = 0;
    }
    void render (float* m, float* l, int from, int to, const ProcessContext& ctx)
    {
        if (to <= from) return;
        if (key < 0 || (! gate && env < 1e-5f))
        {
            env = 0;
            std::fill (m + from, m + to, 0.0f);
            std::fill (l + from, l + to, 0.0f);
            return;
        }
        static constexpr double beats[] = { 0, 4, 2, 1, 2.0 / 3, 0.5, 1.0 / 3, 0.25, 1.0 / 6, 0.125 };
        const int r = juce::jlimit (0, 9, (int) p (rateP));
        const double step = r > 0 ? ctx.bpm / (60 * rate * beats[r]) : 0;
        static constexpr float ratios[] = { 0.5f, 1, 2, 3, 1.5f, 2.5f, 5 };
        const float q = ratios[juce::jlimit (0, 6, (int) p (ratio))];
        const float att = 1 - std::exp (-1 / (float) (std::max (0.3f, p (attack)) * 0.0004 * rate)),
                    rel = 1 - std::exp (-1 / (float) (std::max (1.0f, p (release)) * 0.0003 * rate));
        const float slide = p (glide) < 1 ? 1.0f : 1 - std::exp (-1 / (float) (p (glide) * 0.0004 * rate));
        const float wide = p (detune), mix = p (shape), deep = p (depth), talk = p (vowel), fall = p (dive);
        const int kind = (int) p (lfo);
        for (int i = from; i < to; ++i)
        {
            pitch += slide * ((float) key - pitch);
            env += (gate ? att : rel) * ((gate ? 1.0f : 0.0f) - env);
            // ---- the wobble
            float w = 1;
            if (r > 0)
            {
                const double t = since * step;
                const float x = (float) (t - std::floor (t));
                w = kind == 0 ? 0.5f - 0.5f * std::cos (kTau * x) : kind == 1 ? 1 - x : (x < 0.5f ? 1.0f : 0.0f);
            }
            ++since;
            wob += 0.012f * (w - wob);      // no clicks from its corners
            const float open = 1 - deep * (1 - wob);
            const float down = fall > 0.01f ? fall * 24 * (std::exp (-(float) since / (float) (0.09 * rate)) - 0.15f) : 0.0f;
            const double hz = 440 * std::exp2 ((pitch + down - 69) / 12.0);
            // ---- three oscillators, the outer two a little off
            const float mod = std::sin (kTau * phase[3]) * p (fm) * (1.2f + 5 * open);
            phase[3] += (float) (hz * q / rate);
            phase[3] -= std::floor (phase[3]);
            float x = 0;
            for (int o = 0; o < 3; ++o)
            {
                const double f = hz * (1 + (o - 1) * wide * 0.012);
                phase[o] += (float) (f / rate);
                phase[o] -= std::floor (phase[o]);
                float ph = phase[o] + mod * 0.16f;
                ph -= std::floor (ph);
                const float dt = (float) (f / rate);
                // a saw without its worst corners, towards a sine
                float saw = 2 * ph - 1;
                if (ph < dt)
                {
                    const float c = ph / dt;
                    saw -= c + c - c * c - 1;
                }
                else if (ph > 1 - dt)
                {
                    const float c = (ph - 1) / dt;
                    saw -= c * c + c + c + 1;
                }
                x += (saw * mix + std::sin (kTau * ph) * (1 - mix)) * (o == 1 ? 0.5f : 0.3f * std::min (1.0f, wide * 4));
            }
            l[i] = std::sin (kTau * (phase[4] += (float) (440 * std::exp2 ((pitch - 69) / 12.0) / rate))) * env * velocity;
            phase[4] -= std::floor (phase[4]);
            // ---- the filter that talks: two resonances that move between vowels
            if (talk > 0.01f)
            {
                static constexpr float one[] = { 300, 500, 750, 560, 350 }, two[] = { 800, 1000, 1250, 1900, 2400 };
                const float v = juce::jlimit (0.0f, 3.999f, (p (place) * 0.6f + wob * 0.4f * (0.3f + deep)) * 4);
                const int k = (int) v;
                const float f = v - (float) k;
                const float y = resonate (form[0], x, one[k] + f * (one[k + 1] - one[k]), 7) + 0.8f * resonate (form[1], x, two[k] + f * (two[k + 1] - two[k]), 9);
                x = x * (1 - talk * 0.75f) + y * talk * 1.9f;
            }
            // ---- the low pass
            const float fc = juce::jlimit (30.0f, (float) rate * 0.42f, p (cutoff) * std::pow (2.0f, (open - 1) * 5.5f));
            if ((i & 7) == 0 || i == from)
            {
                g1 = std::tan (juce::MathConstants<float>::pi * fc / (float) rate);
                k1 = 2 - 1.85f * p (res);
                h1 = 1 / (1 + g1 * (g1 + k1));
            }
            const float v3 = x - st[0][1], v1 = h1 * (st[0][0] + g1 * v3), v2 = st[0][1] + g1 * v1;
            st[0][0] = 2 * v1 - st[0][0];
            st[0][1] = 2 * v2 - st[0][1];
            m[i] = v2 * env * velocity;
        }
    }
    float resonate (float (&s)[2], float x, float f, float q) const
    {
        const float g = std::tan (juce::MathConstants<float>::pi * std::min (f, (float) rate * 0.4f) / (float) rate), k = 1 / q, h = 1 / (1 + g * (g + k));
        const float v3 = x - s[1], v1 = h * (s[0] + g * v3), v2 = s[1] + g * v1;
        s[0] = 2 * v1 - s[0];
        s[1] = 2 * v2 - s[1];
        return v1 * k;
    }
    std::unique_ptr<juce::dsp::Oversampling<float>> over;
    juce::AudioBuffer<float> mono, low;
    std::vector<float> subLine;
    ToneFilter dc;
    double rate = 48000;
    int late = 0, subAt = 0, keys[16] {}, heldCount = 0, key = -1, hold = 0;
    juce::int64 since = 0;
    float phase[5] {}, st[1][2] {}, form[2][2] {}, env = 0, pitch = 60, velocity = 1, wob = 1, held = 0, g1 = 0.1f, k1 = 1, h1 = 1;
    bool gate = false;
};
}

DevicePtr makeGrowl()
{
    return std::make_shared<Growl>();
}
}
