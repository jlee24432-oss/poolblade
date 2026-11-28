#include "Engine/Loopers.h"
#include <algorithm>
#include <cmath>

namespace lb
{
namespace
{
enum
{
    kState,
    kQuantise,
    kLength,
    kAfter,
    kFeedback,
    kSpeed,
    kReverse,
    kMonitor,
    kLevel,
    kUndo,
    kClear
};

float fromDb (float db)
{
    return db <= -59.9f ? 0.0f : std::pow (10.0f, db / 20);
}
}

Looper::Looper()
{
    setKind (DeviceKind::looper);
    undone.assign (65536, 0);
}

void Looper::prepare (double r, int)
{
    const bool same = r == rate && capacity > 0;
    rate = r;
    stepIn = (float) (1 / (0.003 * r));
    if (same) return;
    capacity = (int) (r * kMost);
    buf.setSize (2, capacity);
    before.setSize (2, capacity);
    pass.assign ((size_t) capacity, 0);
    buf.clear();
    before.clear();
    length = 0;
    state = stopped;
    shown = stopped;
    lastParam = (int) p (kState);
    reset();
}

void Looper::reset()
{
    if (state == recording)
    {
        // unfinished: there is no telling where it would have ended
        length = 0;
        state = stopped;
    }
    if (state == overdubbing) state = playing;
    wanted = -1;
    in = 0;
    out = 0;
    pos = 0;
    shown = state;
    waiting = false;
}

void Looper::enter (int s)
{
    const int was = state, len = length.load (std::memory_order_relaxed);
    if (was == recording && s != recording)
    {
        // the length is what was recorded
        length = std::max (written, 0);
        pos = 0;
        if (written < (int) (rate * 0.02))
        {
            length = 0;
            s = stopped;
        }
    }
    else if (s == recording)
    {
        written = 0;
        pos = 0;
        length = 0;
        current = 0;
        undone[0] = 0;
        target = 0;
        if (const int bars = (int) p (kLength); bars > 0) target = (int) std::min ((double) capacity, (double) (1 << (bars - 1)) * recordBeats);
        in = 0;
    }
    else if ((s == playing || s == overdubbing) && len == 0)
        s = stopped;
    else if (was == stopped)
        pos = 0;
    if (s == overdubbing && was != overdubbing)
    {
        // every overdub can be taken back on its own
        if (++current == 0) current = 1;
        undone[current] = 0;
    }
    state = s;
    shown = s;
}

void Looper::request (int s)
{
    wanted = s;
}

float Looper::readAt (int c, double at) const
{
    const int len = length.load (std::memory_order_relaxed);
    if (len <= 0) return 0;
    const int i = (int) std::floor (at) % len;
    const float f = (float) (at - std::floor (at)), a = read (c, i);
    float v = f == 0 ? a : a + f * (read (c, (i + 1) % len) - a);
    // the two ends meet without a click
    const int edge = std::min ((int) (rate * 0.003), len / 4), near_ = std::min (i, len - 1 - i);
    if (near_ < edge) v *= (float) near_ / (float) edge;
    return v;
}

void Looper::process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext& ctx)
{
    const int n = a.getNumSamples();
    recordBeats = ctx.beatsPerBar * 60 * rate / ctx.bpm;      // samples to a bar
    // ---- what is asked for
    if (const int want = juce::jlimit (0, 3, (int) p (kState)); want != lastParam)
    {
        lastParam = want;
        request (want);
    }
    const int press = pressed.exchange (0, std::memory_order_relaxed);
    if (press & pressMain)
    {
        const int from = wanted >= 0 ? wanted : state;
        request (from == recording ? ((int) p (kAfter) == 0 ? overdubbing : playing)
                 : from == stopped ? (length.load (std::memory_order_relaxed) > 0 ? playing : recording)
                 : from == playing ? overdubbing
                                   : playing);
    }
    if (press & pressStop)
    {
        enter (stopped);
        wanted = -1;
    }
    const bool undo = p (kUndo) > 0.5f, clear = p (kClear) > 0.5f;
    if ((press & pressUndo) || (undo && ! undoWas)) undone[current] = current != 0 ? (juce::uint8) ! undone[current] : 0;
    if ((press & pressClear) || (clear && ! clearWas))
    {
        wanted = -1;
        state = stopped;
        shown = stopped;
        length = 0;
        current = 0;
        undone[0] = 0;
    }
    undoWas = undo;
    clearWas = clear;

    // ---- where in this stretch it may happen
    static constexpr double grid[] = { 0, 1, 2, 4, 8, 16 };
    int at = wanted >= 0 ? 0 : -1;
    const int quantise = juce::jlimit (0, 5, (int) p (kQuantise));
    if (wanted >= 0 && quantise > 0 && ctx.playing)
    {
        double beats = grid[quantise];
        if (quantise >= 3) beats = ctx.beatsPerBar * (double) (1 << (quantise - 3));
        const double perSample = ctx.bpm / (60 * rate), due = std::ceil (ctx.beat / beats - 1e-7) * beats;
        const double left = std::ceil ((due - ctx.beat) / perSample - 1e-3);
        at = left < n ? (int) std::max (0.0, left) : -1;
    }
    waiting.store (wanted >= 0 && at < 0, std::memory_order_relaxed);

    const float feedback = p (kFeedback), level = fromDb (p (kLevel));
    const double speed = std::exp2 (p (kSpeed) / 12) * (p (kReverse) > 0.5f ? -1 : 1);
    const int monitor = (int) p (kMonitor);
    float* ch[2] = { a.getWritePointer (0), a.getWritePointer (1) };
    for (int i = 0; i < n; ++i)
    {
        if (i == at)
        {
            enter (wanted);
            wanted = -1;
        }
        const float x[2] = { ch[0][i], ch[1][i] };
        const bool rec = state == recording, dub = state == overdubbing && speed == 1;
        const bool sounding = state == playing || state == overdubbing;
        in = juce::jlimit (0.0f, 1.0f, in + (rec || dub ? stepIn : -stepIn));
        out = juce::jlimit (0.0f, 1.0f, out + (sounding ? stepIn : -stepIn));
        gain += 0.002f * (level - gain);
        const bool through = monitor == 0 || (monitor == 1 && (rec || state == overdubbing));
        dry = juce::jlimit (0.0f, 1.0f, dry + (through ? stepIn : -stepIn));
        float y[2] = { 0, 0 };
        if (rec)
        {
            for (int c = 0; c < 2; ++c) buf.getWritePointer (c)[written] = x[c] * in;
            pass[(size_t) written] = 0;
            ++written;
            length.store (0, std::memory_order_relaxed);
            place.store (target > 0 ? (float) written / (float) target : 0.0f, std::memory_order_relaxed);
            if (written >= capacity || (target > 0 && written >= target)) enter ((int) p (kAfter) == 0 ? overdubbing : playing);
        }
        else if (const int len = length.load (std::memory_order_relaxed); len > 0 && out > 0)
        {
            for (int c = 0; c < 2; ++c) y[c] = readAt (c, pos);
            // the tail of an overdub is still written while it fades
            if (dub || (in > 0 && speed == 1 && state == playing))
            {
                const auto k = (size_t) pos;
                for (int c = 0; c < 2; ++c)
                {
                    const float old = read (c, (int) k);
                    if (pass[k] != current) before.getWritePointer (c)[k] = old;
                }
                for (int c = 0; c < 2; ++c)
                {
                    const float old = pass[k] != current ? before.getReadPointer (c)[k] : read (c, (int) k);
                    buf.getWritePointer (c)[k] = juce::jlimit (-8.0f, 8.0f, old * (1 + in * (feedback - 1)) + x[c] * in);
                }
                pass[k] = current;
            }
            pos += speed;
            while (pos >= len) pos -= len;
            while (pos < 0) pos += len;
            if (speed == 1) pos = std::floor (pos);
        }
        for (int c = 0; c < 2; ++c) ch[c][i] = x[c] * dry + y[c] * out * gain;
    }
    if (const int len = length.load (std::memory_order_relaxed); len > 0) place.store ((float) (pos / len), std::memory_order_relaxed);
}

juce::AudioBuffer<float> Looper::copy() const
{
    const int s = getState(), len = length.load (std::memory_order_relaxed);
    if (s == recording || s == overdubbing || len <= 0) return {};
    juce::AudioBuffer<float> b (2, len);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < len; ++i) b.setSample (c, i, read (c, i));
    return b;
}

// ================================================================ beat repeat
namespace
{
class BeatRepeat final : public Device
{
public:
    enum
    {
        interval,
        offset,
        gate,
        grid,
        variation,
        chance,
        pitch,
        decay,
        cutoff,
        mode,
        level,
        hold
    };
    BeatRepeat() { setKind (DeviceKind::beatRepeat); }
    void prepare (double r, int) override
    {
        rate = r;
        size = (int) (r * 3.1);
        buf.setSize (2, size);
        fade = std::max (8, (int) (r * 0.0015));
        reset();
    }
    void reset() override
    {
        buf.clear();
        left = 0;
        wet = 0;
        lp[0] = lp[1] = 0;
        lastSlot = -1;
        held = false;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext& ctx) override
    {
        static constexpr double grids[] = { 1, 0.5, 1.0 / 3, 0.25, 1.0 / 6, 0.125, 0.0625 };
        const double perSample = ctx.bpm / (60 * rate), bar = ctx.beatsPerBar;
        const double every[] = { 1, 2, bar, bar * 2, bar * 4 };
        const double step = every[juce::jlimit (0, 4, (int) p (interval))], shift = std::floor (p (offset)) * 0.25;
        const float g = p (level) <= -59.9f ? 0.0f : std::pow (10.0f, p (level) / 20), keep = 1 - p (decay);
        const float low = p (cutoff) > 19900 ? 1.0f : 1 - std::exp (-juce::MathConstants<float>::twoPi * p (cutoff) / (float) rate);
        const int how = (int) p (mode);
        const bool hand = p (hold) > 0.5f;
        float* ch[2] = { a.getWritePointer (0), a.getWritePointer (1) };
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const double beat = ctx.beat + i * perSample;
            if (ctx.playing)
            {
                const auto slot = (juce::int64) std::floor ((beat - shift) / step + 1e-9);
                const bool crossed = slot != lastSlot && (beat - shift) - (double) slot * step < 2 * perSample;
                if (crossed && beat >= shift - 1e-9 && left <= 0 && ! held && dice ((juce::uint32) slot, 1) < p (chance))
                    begin ((int) (std::max (1.0f, std::floor (p (gate))) * 0.25 / perSample), (juce::uint32) slot, perSample, grids);
                lastSlot = slot;
            }
            else
                lastSlot = -1;
            if (hand && ! held && left <= 0)
            {
                begin (size, (juce::uint32) (++presses), perSample, grids);
                held = true;
            }
            if (held) left = hand ? size : 0;
            held = held && hand;

            const bool on = left > 0;
            float y[2] = { 0, 0 };
            if (on)
            {
                const int slice = length;
                if (turn == 0)
                {
                    // the first time round it is only being caught
                    for (int c = 0; c < 2; ++c)
                    {
                        buf.getWritePointer (c)[at] = ch[c][i];
                        y[c] = ch[c][i];
                    }
                }
                else
                {
                    const double rd = at * speed;
                    const int k = (int) rd;
                    const float f = (float) (rd - k);
                    const int edge = std::min (fade, slice / 4), near_ = std::min (at, slice - 1 - at);
                    const float e = near_ < edge ? (float) near_ / (float) edge : 1.0f;
                    for (int c = 0; c < 2; ++c)
                    {
                        const auto* b = buf.getReadPointer (c);
                        y[c] = (b[k] + f * (b[std::min (k + 1, slice - 1)] - b[k])) * e * loud;
                    }
                }
                if (++at >= slice)
                {
                    at = 0;
                    ++turn;
                    loud *= turn > 1 ? keep : 1.0f;
                    speed = std::exp2 (-p (pitch) * (float) std::min (turn - 1, 48) / 12);
                }
                --left;
            }
            for (int c = 0; c < 2; ++c)
            {
                lp[c] += low * (y[c] - lp[c]);
                if (low < 1 && turn > 0) y[c] = lp[c];
            }
            wet = juce::jlimit (0.0f, 1.0f, wet + (on && turn > 0 ? 1.0f : -1.0f) / (float) fade);
            for (int c = 0; c < 2; ++c)
            {
                last[c] = on && turn > 0 ? y[c] : last[c] * 0.995f;
                const float x = ch[c][i], r = last[c] * wet * g;
                if (how == 0) ch[c][i] = x + r;                                             // mix
                if (how == 1) ch[c][i] = x * (1 - wet) + r;                                 // insert
                if (how == 2) ch[c][i] = (on && turn == 0 ? x * (1 - wet) : 0.0f) + r;      // only the repeats
            }
        }
    }

private:
    static float dice (juce::uint32 a, juce::uint32 salt)
    {
        auto h = a * 2654435761u ^ salt * 668265263u;
        h ^= h >> 15;
        h *= 2246822519u;
        h ^= h >> 13;
        return (float) (h & 0xffffff) / (float) 0x1000000;
    }
    void begin (int samples, juce::uint32 seed, double perSample, const double* grids)
    {
        int which = juce::jlimit (0, 6, (int) p (grid));
        // a step or two either way, always the same at the same place in the song
        if (p (variation) > 0) which = juce::jlimit (0, 6, which + (int) std::lround ((dice (seed, 2) * 2 - 1) * 3 * p (variation)));
        length = juce::jlimit (32, size - 2, (int) std::lround (grids[which] / perSample));
        left = samples;
        at = 0;
        turn = 0;
        loud = 1;
        speed = 1;
    }
    juce::AudioBuffer<float> buf;
    double rate = 48000;
    int size = 0, length = 100, left = 0, at = 0, turn = 0, fade = 64;
    juce::uint32 presses = 0;
    juce::int64 lastSlot = -1;
    float speed = 1, loud = 1, wet = 0, lp[2] {}, last[2] {};
    bool held = false;
};
}

DevicePtr makeBeatRepeat()
{
    return std::make_shared<BeatRepeat>();
}
}
