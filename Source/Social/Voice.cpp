#include "Social/Voice.h"

namespace lb::social
{
namespace
{
constexpr int kSteps[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };
constexpr int kMoves[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

int decodeStep (int code, AdpcmState& s)
{
    const int step = kSteps[s.index];
    int d = step >> 3;
    if ((code & 1) != 0) d += step >> 2;
    if ((code & 2) != 0) d += step >> 1;
    if ((code & 4) != 0) d += step;
    s.predictor = juce::jlimit (-32768, 32767, s.predictor + ((code & 8) != 0 ? -d : d));
    s.index = juce::jlimit (0, 88, s.index + kMoves[code & 7]);
    return s.predictor;
}

int encodeStep (int sample, AdpcmState& s)
{
    int diff = sample - s.predictor, code = 0;
    if (diff < 0)
    {
        code = 8;
        diff = -diff;
    }
    int step = kSteps[s.index];
    if (diff >= step)
    {
        code |= 4;
        diff -= step;
    }
    step >>= 1;
    if (diff >= step)
    {
        code |= 2;
        diff -= step;
    }
    step >>= 1;
    if (diff >= step) code |= 1;
    decodeStep (code, s);
    return code;
}

constexpr float kDuckFree = 0.98f;      // how fast level meters fall
}

Bytes encodeVoice (const float* x, AdpcmState& s)
{
    Bytes b (kVoiceBytes);
    auto* d = static_cast<juce::uint8*> (b.getData());
    d[0] = (juce::uint8) (s.predictor & 0xff);
    d[1] = (juce::uint8) (s.predictor >> 8 & 0xff);
    d[2] = (juce::uint8) s.index;
    d[3] = 0;
    for (int i = 0; i < kVoiceFrame; i += 2)
    {
        const auto to16 = [] (float v) { return (int) std::lround (juce::jlimit (-1.0f, 1.0f, v) * 32767); };
        const int lo = encodeStep (to16 (x[i]), s), hi = encodeStep (to16 (x[i + 1]), s);
        d[4 + i / 2] = (juce::uint8) (lo | hi << 4);
    }
    return b;
}

bool decodeVoice (const void* data, size_t size, float* x)
{
    if (size != kVoiceBytes) return false;
    const auto* d = static_cast<const juce::uint8*> (data);
    AdpcmState s;
    s.predictor = (juce::int16) (d[0] | d[1] << 8);
    s.index = juce::jlimit (0, 88, (int) d[2]);
    for (int i = 0; i < kVoiceFrame; i += 2)
    {
        x[i] = (float) decodeStep (d[4 + i / 2] & 15, s) / 32768.0f;
        x[i + 1] = (float) decodeStep (d[4 + i / 2] >> 4, s) / 32768.0f;
    }
    return true;
}

VoiceChat::VoiceChat() : thread ([this] { run(); }) {}

VoiceChat::~VoiceChat()
{
    quit = true;
    thread.join();
}

void VoiceChat::run()
{
    AdpcmState state;
    int hang = 0;
    float frame[kVoiceFrame];
    while (! quit)
    {
        while (capWrite.load (std::memory_order_acquire) - capRead.load (std::memory_order_relaxed) >= (unsigned) kVoiceFrame)
        {
            const auto r = capRead.load (std::memory_order_relaxed);
            float sum = 0;
            for (int i = 0; i < kVoiceFrame; ++i)
            {
                frame[i] = captured[(r + (unsigned) i) & (captured.size() - 1)];
                sum += frame[i] * frame[i];
            }
            capRead.store (r + (unsigned) kVoiceFrame, std::memory_order_release);
            const float rms = std::sqrt (sum / kVoiceFrame);
            micLevel = std::max (rms, micLevel.load() * 0.85f);
            // nothing is sent while nobody speaks; a little is kept after the last word
            hang = rms > 0.006f ? 15 : std::max (0, hang - 1);
            talking = hang > 0 && mic;
            if (talking && onPacket) onPacket (encodeVoice (frame, state));
        }
        juce::Thread::sleep (5);
    }
}

void VoiceChat::receive (const juce::String& who, const Bytes& packet)
{
    float x[kVoiceFrame];
    if (! decodeVoice (packet.getData(), packet.getSize(), x)) return;
    const juce::ScopedLock sl (lock);
    const auto now = juce::Time::getMillisecondCounter();
    Speaker* s = nullptr;
    for (auto& k : speakers)
        if (k.used && k.who == who) s = &k;
    for (auto& k : speakers)
        if (s == nullptr && (! k.used || now - k.lastMs > 5000))
        {
            s = &k;
            s->who = who;
            s->flush = true;
            s->used = true;
        }
    if (s == nullptr) return;      // eight people are already speaking
    s->lastMs = now;
    const auto w = s->write.load (std::memory_order_relaxed);
    // more than half a second behind: they are sending faster than time passes
    if (w - s->read.load (std::memory_order_acquire) > (unsigned) kVoiceRate / 2) return;
    float peak = 0;
    for (int i = 0; i < kVoiceFrame; ++i)
    {
        s->ring[(w + (unsigned) i) & (s->ring.size() - 1)] = x[i];
        peak = std::max (peak, std::abs (x[i]));
    }
    s->write.store (w + (unsigned) kVoiceFrame, std::memory_order_release);
    s->level = std::max (peak, s->level * 0.8f);
}

float VoiceChat::speakerLevel (const juce::String& who) const
{
    const juce::ScopedLock sl (lock);
    for (auto& k : speakers)
        if (k.used && k.who == who && juce::Time::getMillisecondCounter() - k.lastMs < 400) return k.level;
    return 0;
}

void VoiceChat::forget (const juce::String& who)
{
    const juce::ScopedLock sl (lock);
    for (auto& k : speakers)
        if (k.used && k.who == who)
        {
            k.flush = true;
            k.used = false;
        }
}

void VoiceChat::extra (const float* const* in, int ins, float* const* out, int outs, int n, double rate)
{
    if (mic.load (std::memory_order_relaxed) && ins > 0)
    {
        // two one-pole low-passes against aliasing, then linear steps down to 24 kHz
        const float c = 1 - (float) std::exp (-juce::MathConstants<double>::twoPi * 9500 / rate);
        const double step = kVoiceRate / rate;
        auto w = capWrite.load (std::memory_order_relaxed);
        const auto r = capRead.load (std::memory_order_acquire);
        for (int i = 0; i < n; ++i)
        {
            float x = in[0][i];
            if (ins > 1) x = 0.5f * (x + in[1][i]);
            if (! std::isfinite (x)) x = 0;
            lp1 += c * (x - lp1);
            lp2 += c * (lp1 - lp2);
            capPhase += step;
            if (capPhase >= 1)
            {
                capPhase -= 1;
                const auto f = (float) (capPhase / step);
                if (w - r < captured.size() - 1)
                {
                    captured[w & (captured.size() - 1)] = lp2 + f * (last - lp2);
                    ++w;
                }
            }
            last = lp2;
        }
        capWrite.store (w, std::memory_order_release);
    }
    const bool hear = listening.load (std::memory_order_relaxed);
    const float gain = volume.load (std::memory_order_relaxed);
    const double step = kVoiceRate / rate;
    for (auto& s : speakers)
    {
        auto r = s.read.load (std::memory_order_relaxed);
        const auto w = s.write.load (std::memory_order_acquire);
        if (s.flush.exchange (false) || ! hear)
        {
            s.read.store (w, std::memory_order_release);
            s.playing = false;
            continue;
        }
        // start once 80 ms are waiting, so that uneven arrival is not heard
        if (! s.playing && w - r >= (unsigned) (kVoiceRate * 8 / 100)) s.playing = true;
        if (! s.playing) continue;
        for (int i = 0; i < n; ++i)
        {
            s.phase += step;
            if (s.phase >= 1)
            {
                s.phase -= 1;
                if (r == w)
                {
                    s.playing = false;
                    s.a = s.b = 0;
                    break;
                }
                s.a = s.b;
                s.b = s.ring[r & (s.ring.size() - 1)];
                ++r;
            }
            const float x = gain * (s.a + (float) s.phase * (s.b - s.a));
            for (int c = 0; c < std::min (2, outs); ++c) out[c][i] += x;
        }
        s.read.store (r, std::memory_order_release);
    }
    juce::ignoreUnused (kDuckFree);
}
}
