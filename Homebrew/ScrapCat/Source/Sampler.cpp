#include "Sampler.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace smp
{
namespace
{
constexpr double kClipRate = 44100;
constexpr int kMaxHop = 1024, kFifo = 8192;

unsigned hash (unsigned a, unsigned b)
{
    unsigned x = a * 2654435761u ^ (b + 0x9e3779b9u + (a << 6) + (a >> 2));
    x ^= x >> 15;
    x *= 2246822519u;
    return x ^ (x >> 13);
}

float chance (unsigned h)
{
    return (float) (h & 0xffffff) / 16777216.0f;
}

// One read position with waveform-matched overlap-add (WSOLA) time stretching, so pitch stays put.
class Head
{
public:
    void start (const Clip* c, double sourcePosition, bool wrapAround)
    {
        clip = c;
        source = sourcePosition;
        wrap = wrapAround;
        hop = c->group == 0 ? 512 : kMaxHop;      // drums need sharper timing than sustained sounds
        count = 0;
        readPos = 0;
        first = true;
        gain = 0;
        target = 1;
    }
    void fadeOut() { target = 0; }
    bool active() const { return clip != nullptr; }
    void stop() { clip = nullptr; }
    double sourcePosition() const { return source; }

    // speed: how fast to move through the clip; rate: samples consumed per output sample
    void render (float* outL, float* outR, int n, double speed, double rate, float fadeStep)
    {
        for (int i = 0; i < n; ++i)
        {
            while (readPos + 3 >= count) produce (speed);
            const int p = (int) readPos;
            const auto f = (float) (readPos - p);
            gain = target > gain ? std::min (target, gain + fadeStep) : std::max (target, gain - fadeStep);
            outL[i] += gain * hermite (fifoL.data() + p, f);
            outR[i] += gain * hermite (fifoR.data() + p, f);
            readPos += rate;
        }
        if (target <= 0 && gain <= 0) clip = nullptr;
    }

private:
    static float hermite (const float* x, float f)
    {
        const float c1 = 0.5f * (x[2] - x[0]), c2 = x[0] - 2.5f * x[1] + 2 * x[2] - 0.5f * x[3], c3 = 0.5f * (x[3] - x[0]) + 1.5f * (x[1] - x[2]);
        return ((c3 * f + c2) * f + c1) * f + x[1];
    }

    int index (int p) const
    {
        if (wrap)
        {
            p %= clip->length;
            return p < 0 ? p + clip->length : p;
        }
        return p >= 0 && p < (int) clip->l.size() ? p : -1;
    }

    void copy (int from, int n, float* l, float* r) const
    {
        for (int i = 0; i < n; ++i)
        {
            const int p = index (from + i);
            l[i] = p < 0 ? 0.0f : clip->l[(size_t) p];
            r[i] = p < 0 ? 0.0f : clip->r[(size_t) p];
        }
    }

    float mono (int p) const
    {
        p = index (p);
        return p < 0 ? 0.0f : clip->l[(size_t) p] + clip->r[(size_t) p];
    }

    // the shift near the target that best continues the previous grain
    int bestShift (int targetPos) const
    {
        constexpr int coarse = 12, stride = 8;
        const int range = hop == kMaxHop ? 480 : 168;      // drums stay tighter; bass needs room for a whole cycle
        const int points = hop / stride;
        std::array<float, kMaxHop / stride> ref;
        for (int i = 0; i < points; ++i) ref[(size_t) i] = mono (natural + i * stride);
        const auto match = [&] (int shift)
        {
            float xy = 0, yy = 1.0e-6f;
            for (int i = 0; i < points; ++i)
            {
                const float y = mono (targetPos + shift + i * stride);
                xy += ref[(size_t) i] * y;
                yy += y * y;
            }
            return xy / std::sqrt (yy);
        };
        int best = 0;
        float score = match (0);
        for (int s = -range; s <= range; s += coarse)
        {
            const float m = match (s);
            if (m > score)
            {
                score = m;
                best = s;
            }
        }
        const int centre = best;
        for (int s = centre - coarse + 2; s < centre + coarse; s += 2)
        {
            const float m = match (s);
            if (m > score)
            {
                score = m;
                best = s;
            }
        }
        return best;
    }

    void produce (double speed)
    {
        if (count + hop > kFifo)
        {
            const int drop = (int) readPos;
            std::memmove (fifoL.data(), fifoL.data() + drop, sizeof (float) * (size_t) (count - drop));
            std::memmove (fifoR.data(), fifoR.data() + drop, sizeof (float) * (size_t) (count - drop));
            count -= drop;
            readPos -= drop;
        }
        float* l = fifoL.data() + count;
        float* r = fifoR.data() + count;
        int pos = (int) std::llround (source);
        if (! first) pos += std::abs (speed - 1) < 0.0005 && std::abs (pos - natural) < 4 ? natural - pos : bestShift (pos);
        copy (pos, 2 * hop, grainL.data(), grainR.data());
        for (int i = 0; i < hop; ++i)
        {
            const float x = (float) i / (float) hop, w = x * x * (3 - 2 * x);
            const auto k = (size_t) i;
            l[i] = first ? grainL[k] : tailL[k] + w * grainL[k];
            r[i] = first ? grainR[k] : tailR[k] + w * grainR[k];
            tailL[k] = (1 - w) * grainL[k + (size_t) hop];
            tailR[k] = (1 - w) * grainR[k + (size_t) hop];
        }
        first = false;
        natural = pos + hop;
        source += hop * speed;
        if (wrap && source >= clip->length)
        {
            source -= clip->length;
            natural -= clip->length;
        }
        count += hop;
    }

    const Clip* clip = nullptr;
    double source = 0, readPos = 0;
    int hop = kMaxHop, natural = 0, count = 0;
    bool wrap = false, first = true;
    float gain = 0, target = 1;
    std::array<float, kFifo> fifoL {}, fifoR {};
    std::array<float, kMaxHop> tailL {}, tailR {};
    std::array<float, 2 * kMaxHop> grainL {}, grainR {};
};
}

struct Player::Voice
{
    Head head[2];
    int current = 0;
    const Clip* clip = nullptr;
    bool loop = false, launched = false, releasing = false;
    float velocity = 1, gainSmooth = 0;
    double beat = 0;
    long slice = 0;
    unsigned seed = 1;

    bool active() const { return clip != nullptr; }

    void jump (double source)
    {
        head[current].fadeOut();
        current ^= 1;
        head[current].start (clip, source, loop);
    }
    void begin (const Clip* c, float vel, bool looping, bool isLaunched, unsigned newSeed)
    {
        clip = c;
        loop = looping;
        launched = isLaunched;
        releasing = false;
        velocity = vel;
        beat = 0;
        slice = 0;
        seed = newSeed;
        if (gainSmooth <= 0) gainSmooth = -1;
        jump (0);
    }
    void release()
    {
        releasing = true;
        for (auto& h : head) h.fadeOut();
    }
    void kill()
    {
        for (auto& h : head) h.stop();
        clip = nullptr;
        gainSmooth = 0;
    }

    // Decides where the next half-beat slice comes from. At zero the loop plays straight through.
    void nextSlice (float unfold)
    {
        const long perLoop = std::max (1L, std::lround (clip->beats * 2));
        const long home = slice % perLoop;
        const double sliceLength = (double) clip->length / (double) perLoop;
        const unsigned h = hash (seed, (unsigned) slice);
        const bool anchor = home % 8 == 0 && unfold < 0.85f;
        long play = home;
        if (unfold > 0 && ! anchor && chance (h) < 0.75f * unfold)
        {
            const float kind = chance (hash (h, 77));
            if (kind < 0.35f)
                play = home >= perLoop / 2 ? home - perLoop / 2 : home + perLoop / 2;      // same spot, other half
            else if (kind < 0.6f)
                play = std::max (0L, home - 1);      // repeat the previous slice
            else if (kind < 0.8f)
                play = home - home % 2;      // back to the start of the beat
            else
                play = home ^ 2;      // swap with a neighbouring beat
            play = ((play % perLoop) + perLoop) % perLoop;
        }
        const double expected = (double) play * sliceLength, gap = std::abs (head[current].sourcePosition() - expected);
        // stay on the running head when it is already heading for the right place
        if (play != home || moved || (home == 0 && slice > 0 && gap > 0.05 * kClipRate && gap < clip->length - 0.05 * kClipRate)) jump (expected);
        moved = play != home;
    }
    bool moved = false;
};

Player::Player()
{
    for (auto& v : voices) v = std::make_unique<Voice>();
    for (size_t i = 0; i < kPads; ++i)
    {
        level[i] = 0;
        position[i] = -1;
        waiting[i] = false;
    }
}

Player::~Player()
{
    delete incoming.load();
    delete outgoing.load();
}

void Player::prepare (double newRate)
{
    sampleRate = newRate;
    for (auto& v : voices) v->kill();
    pending.fill (false);
    wasRunning = false;
}

void Player::setBank (std::unique_ptr<Bank> b)
{
    collectGarbage();
    delete incoming.exchange (b.release());      // a bank the audio thread never picked up is simply dropped
}

void Player::collectGarbage()
{
    delete outgoing.exchange (nullptr);
}

void Player::startVoice (int pad, float velocity, bool loop, bool launched)
{
    const auto* clip = bank != nullptr ? bank->clip[(size_t) pad].get() : nullptr;
    if (clip == nullptr || clip->length < 64) return;
    if (clip->group >= 0)
        for (int i = 0; i < kPads; ++i)
            if (i != pad && voices[(size_t) i]->active() && voices[(size_t) i]->clip->group == clip->group) voices[(size_t) i]->release();
    voices[(size_t) pad]->begin (clip, velocity, loop, launched, seed++);
}

void Player::trigger (int pad, float velocity, bool loopUntilStopped)
{
    if (pad >= 0 && pad < kPads) startVoice (pad, velocity, loopUntilStopped, false);
}

void Player::launch (int pad, float velocity)
{
    if (pad < 0 || pad >= kPads) return;
    const auto p = (size_t) pad;
    if (voices[p]->active() && voices[p]->launched && ! voices[p]->releasing)
    {
        voices[p]->release();
        return;
    }
    if (pending[p])
    {
        pending[p] = false;
        return;
    }
    pending[p] = true;
    pendingVelocity[p] = velocity;
}

void Player::release (int pad)
{
    if (pad >= 0 && pad < kPads) voices[(size_t) pad]->release();
}

void Player::stopAll()
{
    for (auto& v : voices)
        if (v->active()) v->release();
    pending.fill (false);
}

void Player::process (float* left, float* right, int n, const Clock& clock, const std::array<PadSettings, kPads>& pads, int transpose, float unfold, float gain)
{
    // a new bank arrives only when the last one has been collected, so nothing is ever freed on this thread
    if (outgoing.load() == nullptr)
        if (auto* fresh = incoming.exchange (nullptr))
        {
            for (auto& v : voices) v->kill();
            outgoing = bank.release();
            bank.reset (fresh);
        }

    if (stopRequested.exchange (false)) stopAll();
    if (wasRunning && ! clock.running)
        stopAll();
    else if (! wasRunning && clock.running)
        for (size_t i = 0; i < kPads; ++i)
            if (voices[i]->active() && voices[i]->launched)      // loops started by hand line up with the song
            {
                voices[i]->release();
                pending[i] = true;
                pendingVelocity[i] = voices[i]->velocity;
            }
    wasRunning = clock.running;

    constexpr int chunk = 32;
    const double beatsPerSample = clock.bpm / 60.0 / sampleRate;
    for (int done = 0; done < n;)
    {
        const int m = std::min (chunk, n - done);
        const double ppq = clock.ppq + done * beatsPerSample;
        const double bar = ppq / 4;
        const bool barLine = ! clock.running || std::floor (bar + 1.0e-9) > std::floor ((ppq - m * beatsPerSample) / 4 + 1.0e-9);
        for (size_t i = 0; i < kPads; ++i)
            if (pending[i] && barLine)
            {
                pending[i] = false;
                startVoice ((int) i, pendingVelocity[i], true, true);
            }

        for (size_t i = 0; i < kPads; ++i)
        {
            auto& v = *voices[i];
            if (! v.active()) continue;
            const double clipBpm = v.clip->beats * 60 * kClipRate / v.clip->length;
            const double pitch = std::pow (2.0, (pads[i].semitones + (v.clip->group == 0 ? 0 : transpose)) / 12.0);
            const double rate = pitch * kClipRate / sampleRate, speed = std::clamp (clock.bpm / clipBpm / pitch, 0.2, 5.0);

            if (! v.releasing && (v.loop || unfold > 0) && v.clip->beats >= 2)
            {
                const auto now = (long) std::floor (v.beat * 2 + 1.0e-9);
                if (now != v.slice)
                {
                    v.slice = now;
                    v.nextSlice (unfold);
                }
            }
            if (! v.releasing && ! v.loop && v.beat >= v.clip->beats) v.release();

            float bl[chunk] {}, br[chunk] {};
            const auto fade = (float) (1.0 / (0.004 * sampleRate));
            for (auto& h : v.head)
                if (h.active()) h.render (bl, br, m, speed, rate, fade);
            const float wanted = gain * v.velocity * pads[i].gain * pads[i].gain * 1.7778f;
            if (v.gainSmooth < 0) v.gainSmooth = wanted;
            float peak = 0;
            for (int k = 0; k < m; ++k)
            {
                v.gainSmooth += 0.01f * (wanted - v.gainSmooth);
                left[done + k] += bl[k] * v.gainSmooth;
                right[done + k] += br[k] * v.gainSmooth;
                peak = std::max (peak, std::abs (bl[k]) + std::abs (br[k]));
            }
            level[i] = std::max (level[i].load() * 0.995f, std::min (1.0f, peak * 0.6f));
            v.beat += m * beatsPerSample;
            if (! v.head[0].active() && ! v.head[1].active()) v.kill();
        }
        done += m;
    }
    for (size_t i = 0; i < kPads; ++i)
    {
        const auto& v = *voices[i];
        position[i] = v.active() ? (float) std::fmod (v.beat / v.clip->beats, 1.0) : -1.0f;
        if (! v.active()) level[i] = level[i].load() * 0.9f;
        waiting[i] = pending[i];
    }
}
}
