#include "Engine/Decks.h"
#include <cmath>

namespace lb
{
namespace
{
float read (const juce::AudioBuffer<float>& b, int ch, double pos)
{
    const int n = b.getNumSamples();
    if (! (pos > -4 && pos < n + 4)) return 0;
    const auto* d = b.getReadPointer (ch);
    const int i = (int) std::floor (pos);
    const auto f = (float) (pos - i);
    const auto g = [d, n] (int k) { return k >= 0 && k < n ? d[k] : 0.0f; };
    if (f == 0) return g (i);
    const float y0 = g (i - 1), y1 = g (i), y2 = g (i + 1), y3 = g (i + 2);
    const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2 * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * f + c2) * f + c1) * f + y1;
}
// The tempo the whole song agrees with: an introduction without drums says little, the rest says it well.
double songTempo (const std::vector<float>& env, double hops)
{
    const int n = (int) env.size();
    std::vector<float> e (env);
    double mean = 0;
    for (float x : e) mean += x;
    mean /= std::max (1, n);
    for (auto& x : e) x -= (float) mean;
    double zero = 0;
    for (float x : e) zero += (double) x * x;
    zero /= std::max (1, n);
    if (! (zero > 1e-10)) return 0;
    // how alike it is to itself some hops later
    const int most = std::min (n / 2, (int) (hops * 60 / 70 * 4) + 4);
    std::vector<double> like ((size_t) std::max (2, most), 0.0);
    for (int lag = 1; lag < most; ++lag)
    {
        float s = 0;
        for (int i = 0; i + lag < n; ++i) s += e[(size_t) i] * e[(size_t) (i + lag)];
        like[(size_t) lag] = s / (n - lag);
    }
    const auto at = [&] (double lag)
    {
        const int l = (int) lag;
        return l + 1 < most ? like[(size_t) l] + (lag - l) * (like[(size_t) l + 1] - like[(size_t) l]) : 0.0;
    };
    // the highest near it: a beat falls between hops
    const auto near_ = [&] (double lag) { return std::max ({ at (lag - 0.5), at (lag), at (lag + 0.5) }); };
    double best = 0, bestScore = 0;
    for (double bpm = 70; bpm < 180; bpm += 0.25)
    {
        const double lag = 60 / bpm * hops;
        double s = near_ (lag) + 0.5 * near_ (lag / 2) + 0.7 * near_ (lag * 2) + 0.7 * near_ (lag * 4);
        s *= std::exp (-0.5 * std::pow (std::log2 (bpm / 132) / 0.75, 2));
        if (s > bestScore)
        {
            bestScore = s;
            best = bpm;
        }
    }
    return best;
}
// nothing to the left, unity in the middle, +6 dB to the right
float knobGain (float v)
{
    return v <= 0.5f ? std::pow (v * 2, 1.6f) : 1 + (v - 0.5f) * 2;
}
}

// ================================================================ where the beats are
BeatGrid findGrid (const AudioAsset& a, double bpm)
{
    BeatGrid g;
    if (a.stream || a.audio.getNumSamples() < a.rate * 4) return g;
    if (bpm > 0 && ! (bpm >= 40 && bpm <= 260)) return g;
    // how much louder it gets, low sounds counting most: kicks mark the beat better than hats
    constexpr int hop = 256;
    const int n = std::min (a.audio.getNumSamples(), (int) (a.rate * 600)) / hop;
    std::vector<float> env ((size_t) n);
    const auto *l = a.audio.getReadPointer (0), *r = a.audio.getReadPointer (1);
    float low = 0, heldLow = 0, heldAll = 0;      // only what rises above what still rings
    const float k = 1 - std::exp (-6.2832f * 140 / (float) a.rate);
    for (int i = 0; i < n; ++i)
    {
        float sumLow = 0, sumAll = 0;
        for (int j = 0; j < hop; ++j)
        {
            const float x = l[i * hop + j] + r[i * hop + j];
            low += k * (x - low);
            sumLow += low * low;
            sumAll += x * x;
        }
        const float eLow = std::log1p (40 * std::sqrt (sumLow / hop)), eAll = std::log1p (40 * std::sqrt (sumAll / hop));
        env[(size_t) i] = std::max (0.0f, eLow - heldLow) + 0.25f * std::max (0.0f, eAll - heldAll);
        heldLow = std::max (eLow, heldLow - 0.04f);
        heldAll = std::max (eAll, heldAll - 0.04f);
    }
    // the tempo nearby that the whole recording agrees with, and the beat's place from the same sums
    const double hops = a.rate / hop, seconds = n / hops;
    if (bpm <= 0) bpm = songTempo (env, hops);
    if (bpm <= 0) return g;
    double best = 0, bestBpm = bpm, bestPhase = 0;
    const auto score = [&] (double tempo)
    {
        double total = 0, phase = 0;
        for (int harmonic : { 1, 2 })
        {
            const double w = juce::MathConstants<double>::twoPi * tempo / 60 * harmonic / hops, cw = std::cos (w), sw = std::sin (w);
            double c = 1, s = 0, re = 0, im = 0;
            for (int i = 0; i < n; ++i)
            {
                re += env[(size_t) i] * c;
                im += env[(size_t) i] * s;
                const double t = c * cw - s * sw;
                s = s * cw + c * sw;
                c = t;
                if ((i & 1023) == 1023)
                {
                    const double len = 1 / std::sqrt (c * c + s * s);
                    c *= len;
                    s *= len;
                }
            }
            total += std::sqrt (re * re + im * im) * (harmonic == 1 ? 1.0 : 0.4);
            if (harmonic == 1) phase = std::atan2 (im, re);
        }
        if (total > best)
        {
            best = total;
            bestBpm = tempo;
            bestPhase = phase;
        }
    };
    const double coarse = std::max (0.01, 15 / seconds);
    for (double t = bpm * 0.985; t <= bpm * 1.015; t += coarse) score (t);
    const double about = bestBpm;
    for (double t = about - coarse; t <= about + coarse; t += coarse / 12) score (t);
    // most music is at a whole tempo
    if (const double whole = std::round (bestBpm); std::abs (whole - bestBpm) < std::max (0.06, 3 / seconds))
    {
        best = 0;
        score (whole);
    }
    g.bpm = bestBpm;
    const double beat = 60 / bestBpm;
    // all beats laid over each other: the sharpest rise is the beat, also where a bass or a late snare pulls the wave above away from it
    {
        constexpr int bins = 96;
        double fold[bins] {}, smooth[bins] {};
        for (int i = 0; i < n; ++i)
        {
            const double x = i / hops / beat;
            fold[std::min (bins - 1, (int) ((x - std::floor (x)) * bins))] += env[(size_t) i];
        }
        for (int i = 0; i < bins; ++i)
            for (int d = -2; d <= 2; ++d) smooth[i] += fold[(i + d + bins) % bins] * (3 - std::abs (d));
        int top = 0;
        for (int i = 1; i < bins; ++i)
            if (smooth[i] > smooth[top]) top = i;
        bestPhase = (top + 0.5) / bins * juce::MathConstants<double>::twoPi;
    }
    double at = bestPhase / juce::MathConstants<double>::twoPi * beat + 0.5 * hop / a.rate;      // the middle of the rise
    // the strongest attack near it makes it exact
    if (! a.onsets.empty())
    {
        std::vector<double> off;
        for (int o : a.onsets)
        {
            const double t = o / a.rate - at, d = t - std::round (t / beat) * beat;
            if (std::abs (d) < 0.03) off.push_back (d);
        }
        if (off.size() >= 8)
        {
            std::nth_element (off.begin(), off.begin() + (int) off.size() / 2, off.end());
            at += off[off.size() / 2];
        }
    }
    while (at < 0) at += beat;
    g.first = std::fmod (at, beat);
    return g;
}

DeckTrack::DeckTrack (AssetPtr a) : asset (std::move (a))
{
    for (auto& c : cues) c = -1;
    plan.asset = asset;
    plan.markers = { { 0, 0 }, { 1, asset->rate } };
}

// ================================================================ decks
const std::vector<Decks::Fx>& Decks::fxList()
{
    static const std::vector<Fx> list { { "Echo", rackfx::echo },       { "Ping-pong", rackfx::pingPong }, { "Reverb", rackfx::hall },         { "Glow reverb", rackfx::shimmer },
                                        { "Flanger", rackfx::flanger }, { "Phaser", rackfx::phaser },      { "Chopper", rackfx::chopper },     { "Roll", rackfx::stutter },
                                        { "Brake", rackfx::tapeStop },  { "Backwards", rackfx::reverse },  { "Half speed", rackfx::halfTime }, { "Crush", rackfx::crush },
                                        { "Low-pass", rackfx::ladder }, { "High-pass", rackfx::highpass } };
    return list;
}

const std::vector<Decks::PadFx>& Decks::padFxList()
{
    static const std::vector<PadFx> list { { "Roll 1/2", rackfx::stutter, 2, 1 },      { "Roll 1/4", rackfx::stutter, 1, 1 },   { "Roll 1/8", rackfx::stutter, 0, 1 },
                                           { "Echo 1/2", rackfx::echo, 2, 0.75f },     { "Reverb", rackfx::hall, 6, 0.7f },     { "High-pass", rackfx::highpass, 3, 0.6f },
                                           { "Low-pass", rackfx::ladder, 3, 0.55f },   { "Brake", rackfx::tapeStop, 3, 1 },     { "Chop 1/4", rackfx::chopper, 1, 1 },
                                           { "Chop 1/8", rackfx::chopper, 0, 1 },      { "Flanger", rackfx::flanger, 5, 0.9f }, { "Phaser", rackfx::phaser, 5, 0.9f },
                                           { "Crush", rackfx::crush, 3, 0.6f },        { "Backwards", rackfx::reverse, 3, 1 },  { "Half speed", rackfx::halfTime, 4, 1 },
                                           { "Ping-pong", rackfx::pingPong, 2, 0.75f } };
    return list;
}

// So many beats long, whatever the effect calls it: the clock is slowed down or sped up until its own beat is that long.
void Decks::setFx (rackfx::RackState& s, int type, int beat, float amount, double bpm)
{
    auto& x = s.slot[0];
    x.type = type;
    x.linked = false;
    x.amount = amount;
    beat = juce::jlimit (0, kFxBeatCount - 1, beat);
    const double seconds = kFxBeats[beat] * 60 / std::max (20.0, bpm);
    const auto between = [] (double v, double lo, double hi) { return (float) juce::jlimit (0.0, 1.0, std::log (v / lo) / std::log (hi / lo)); };
    switch (type)
    {
        case rackfx::echo:
        case rackfx::pingPong: x.a = 4.5f / 7; break;      // the time it has for one beat
        case rackfx::chopper:
        case rackfx::stutter: x.a = 0; break;
        case rackfx::halfTime:
        case rackfx::reverse: x.a = 0.375f; break;
        case rackfx::flanger: x.a = between (1 / seconds, 0.05, 4); break;
        case rackfx::phaser: x.a = between (1 / seconds, 0.04, 5); break;
        case rackfx::tapeStop: x.a = between (seconds, 2.2, 0.12); break;
        default: x.a = (float) beat / (kFxBeatCount - 1); break;
    }
}

rackfx::Clock Decks::clockOf (int d) const
{
    rackfx::Clock c;
    const auto& x = decks[d];
    const double b = beatFrames (x);
    c.bpm = b > 0 ? juce::jlimit (40.0, 300.0, 60 * rate / b * std::max (0.25, std::abs (x.speed))) : 120;
    c.running = x.playing && b > 0;
    c.ppq = b > 0 ? (x.pos - x.track->first.load (std::memory_order_relaxed) * rate) / b : 0;
    return c;
}

Decks::Decks()
{
    prepare (48000);
}
Decks::~Decks() = default;

void Decks::prepare (double r)
{
    rate = r;
    rack.prepare (r);
    for (auto& p : padRack) p.prepare (r);
    for (auto& d : decks)
    {
        for (auto& ch : d.split)
        {
            // two fourth-order crossovers, and the second one's turn for the low part, so that they add up flat
            constexpr double q = 0.7071;
            for (int i : { 0, 1 }) ch[i].low (250, q, r);
            for (int i : { 2, 3 }) ch[i].high (250, q, r);
            for (int i : { 4, 5 }) ch[i].low (2500, q, r);
            for (int i : { 6, 7 }) ch[i].high (2500, q, r);
            for (int i : { 8, 9 }) ch[i].low (2500, q, r);
            for (int i : { 10, 11 }) ch[i].high (2500, q, r);
            for (auto& f : ch) f.clear();
        }
        for (auto& s : d.svf) s[0] = s[1] = 0;
        d.jumped = true;
    }
}

void Decks::send (int d, DeckAct a, double v)
{
    if (d < 0 || d >= kDecks || ! std::isfinite (v)) return;
    const juce::ScopedLock sl (producers);
    acts.push ({ d, a, v });
}

void Decks::load (int d, std::unique_ptr<DeckTrack> t)
{
    shown[d] = t.get();
    wanted[d] = t.get();
    if (t) all.push_back (std::move (t));
}

void Decks::collect()
{
    std::erase_if (all,
                   [this] (auto& t)
                   {
                       for (int d = 0; d < kDecks; ++d)
                           if (shown[d] == t.get() || wanted[d] == t.get() || used[d] == t.get()) return false;
                       return true;
                   });
}

void Decks::setSink (InputSink* s)
{
    sink = s;
    while (sinkBusy.load() > 0) juce::Thread::sleep (1);
}

void Decks::stopAll()
{
    for (int d = 0; d < kDecks; ++d) send (d, DeckAct::playOn, 0);
}

double Decks::bpmNow (int d) const
{
    const auto* t = shown[d];
    return t != nullptr ? t->bpm.load() * view[d].tempo.load() : 0;
}

double Decks::beatFrames (const Deck& d) const
{
    const double b = d.track != nullptr ? d.track->bpm.load (std::memory_order_relaxed) : 0;
    return b > 0 ? 60 / b * rate : 0;
}

double Decks::nearestBeat (const Deck& d, double frame) const
{
    const double b = beatFrames (d);
    if (b <= 0) return frame;
    const double first = d.track->first.load (std::memory_order_relaxed) * rate;
    return first + std::round ((frame - first) / b) * b;
}

double Decks::tempoOf (int i) const
{
    const auto& s = deck[i];
    return 1 + (double) s.tempo.load (std::memory_order_relaxed) * s.range.load (std::memory_order_relaxed);
}

double Decks::runningTempo (int i) const
{
    const auto &d = decks[i], &o = decks[1 - i];
    if (! d.synced || beatFrames (d) <= 0 || beatFrames (o) <= 0) return tempoOf (i);
    const double ratio = o.track->bpm.load (std::memory_order_relaxed) * tempoOf (1 - i) / d.track->bpm.load (std::memory_order_relaxed);
    return ratio > 1.5 ? ratio / 2 : ratio < 0.67 ? ratio * 2 : ratio;
}

void Decks::jump (Deck& d, double frame, bool keepPhase)
{
    if (const double b = beatFrames (d); keepPhase && b > 0 && d.playing)
    {
        // as far past the beat as it is now
        const double off = d.pos - nearestBeat (d, d.pos);
        frame = nearestBeat (d, frame) + off;
    }
    d.pos = juce::jlimit (0.0, d.track != nullptr ? (double) d.track->asset->length() : 0.0, frame);
    if (d.looping && (d.pos < d.loopIn - 1 || d.pos >= d.loopOut)) d.looping = false;
    d.jumped = true;
}

// Beats on the beats of the other deck.
void Decks::align (int i)
{
    auto &me = decks[i], &other = decks[1 - i];
    const double mine = beatFrames (me), theirs = beatFrames (other);
    if (mine <= 0 || theirs <= 0 || ! other.playing || other.touched) return;
    double want = (other.pos - other.track->first.load() * rate) / theirs, have = (me.pos - me.track->first.load() * rate) / mine;
    // a tempo at half or double: only every other beat can meet
    const double ratio = (me.track->bpm.load() * me.speed) / std::max (1e-6, other.track->bpm.load() * tempoOf (1 - i));
    if (ratio > 1.5) want *= 2;
    if (ratio < 0.67) want /= 2;
    const double step = ratio < 0.67 ? 0.5 : 1.0;
    double diff = want - have;
    diff -= std::round (diff / step) * step;
    double to = me.pos + diff * mine;
    while (to < 0) to += step * mine;
    me.pos = to;
    me.jumped = true;
}

void Decks::setLoop (Deck& d, double from, double beats)
{
    const double b = beatFrames (d);
    if (b <= 0) return;
    d.loopIn = std::max (0.0, from);
    d.loopOut = d.loopIn + beats * b;
    d.beats = beats;
    d.looping = true;
}

void Decks::run (const Act& a)
{
    auto& d = decks[a.deck];
    if (a.act == DeckAct::touch)
    {
        d.touched = a.value > 0.5;
        d.hand = 0;
        return;
    }
    if (d.track == nullptr) return;
    const bool q = deck[a.deck].quantise.load (std::memory_order_relaxed) && beatFrames (d) > 0;
    const auto snap = [&] (double f) { return q ? nearestBeat (d, f) : f; };
    const auto start = [&] (bool on)
    {
        if (on && ! d.playing && d.synced)
        {
            d.playing = true;
            d.speed = runningTempo (a.deck);
            align (a.deck);
        }
        d.playing = on;
        d.cueing = false;
    };
    switch (a.act)
    {
        case DeckAct::play: start (d.cueing || ! d.playing); break;
        case DeckAct::playOn: start (a.value > 0.5); break;
        case DeckAct::cueDown:
            if (d.playing)
            {
                d.playing = false;
                d.pos = d.cue;
                d.jumped = true;
                d.looping = false;
            }
            else if (std::abs (d.pos - d.cue) > rate * 0.02)
            {
                d.cue = snap (d.pos);
                d.pos = d.cue;
                d.jumped = true;
            }
            else
                d.playing = d.cueing = true;      // heard while it is held
            break;
        case DeckAct::cueUp:
            if (! d.cueing) break;
            d.playing = d.cueing = false;
            d.pos = d.cue;
            d.jumped = true;
            break;
        case DeckAct::hotCue:
        {
            auto& c = d.track->cues[juce::jlimit (0, kHotCues - 1, (int) a.value)];
            if (c.load() < 0)
                c = snap (d.pos) / rate;
            else
            {
                jump (d, c.load() * rate, q);
                d.cueing = false;
                d.playing = true;
            }
            break;
        }
        case DeckAct::playCue:
            if (const double at = d.track->cues[juce::jlimit (0, kHotCues - 1, (int) a.value)].load(); at >= 0)
            {
                jump (d, at * rate, false);
                d.cueing = false;
                d.playing = true;
            }
            break;
        case DeckAct::callCue:
        {
            double best = -1;
            for (auto& c : d.track->cues)
            {
                const double at = c.load() * rate;
                if (at < 0) continue;
                // going back soon after one goes to the one before it
                if (a.value > 0 ? at > d.pos + rate * 0.02 && (best < 0 || at < best) : at < d.pos - rate * (d.playing ? 0.5 : 0.02) && at > best) best = at;
            }
            if (best < 0) break;
            jump (d, best, q);
            if (! d.playing) d.cue = d.pos;
            break;
        }
        case DeckAct::loopFrom:
            if (d.loopIn >= 0 && ! d.looping) setLoop (d, d.loopIn, a.value);
            break;
        case DeckAct::clearCue: d.track->cues[juce::jlimit (0, kHotCues - 1, (int) a.value)] = -1; break;
        case DeckAct::loopIn:
            d.loopIn = snap (d.pos);
            d.loopOut = -1;
            d.looping = false;
            break;
        case DeckAct::loopOut:
            if (d.loopIn < 0) break;
            d.loopOut = snap (d.pos);
            d.looping = d.loopOut > d.loopIn + rate * 0.01;
            d.beats = beatFrames (d) > 0 ? (d.loopOut - d.loopIn) / beatFrames (d) : 0;
            break;
        case DeckAct::reloop:
            if (d.looping)
                d.looping = false;
            else if (d.loopOut > d.loopIn && d.loopIn >= 0)
            {
                if (d.pos < d.loopIn || d.pos >= d.loopOut)
                {
                    d.pos = d.loopIn;
                    d.jumped = true;
                }
                d.looping = true;
            }
            break;
        case DeckAct::beatLoop:
            if (d.looping && std::abs (d.beats - a.value) < 1e-6)
                d.looping = false;
            else if (d.looping)
                setLoop (d, d.loopIn, a.value);
            else
                setLoop (d, q && a.value >= 1 ? nearestBeat (d, d.pos) : d.pos, a.value);
            break;
        case DeckAct::scaleLoop:
            if (d.looping && d.loopOut > d.loopIn)
            {
                const double len = (d.loopOut - d.loopIn) * a.value;
                if (len < rate * 0.005 || len > rate * 120) break;
                d.loopOut = d.loopIn + len;
                d.beats *= a.value;
            }
            break;
        case DeckAct::beatJump:
            if (const double b = beatFrames (d); b > 0)
            {
                const double by = a.value * b;
                if (d.looping)
                {
                    d.loopIn = std::max (0.0, d.loopIn + by);
                    d.loopOut += by;
                }
                const bool loop = d.looping;
                d.pos = juce::jlimit (0.0, (double) d.track->asset->length(), d.pos + by);
                d.looping = loop;
                d.jumped = true;
            }
            break;
        case DeckAct::seek: jump (d, a.value * rate, q && d.playing); break;
        case DeckAct::sync:
            d.synced = ! d.synced;
            if (d.synced)
            {
                const auto& o = decks[1 - a.deck];
                if (beatFrames (d) <= 0 || beatFrames (o) <= 0)
                    d.synced = false;
                else
                {
                    decks[1 - a.deck].synced = false;      // one follows, one leads
                    if (d.playing)
                    {
                        d.speed = runningTempo (a.deck);
                        align (a.deck);
                    }
                }
            }
            break;
        case DeckAct::turn: d.hand += a.value * rate; break;
        case DeckAct::nudge: d.push = juce::jlimit (-1.0, 1.0, d.push + a.value); break;
        case DeckAct::reverse:
            d.reverse = a.value > 0.5;
            d.jumped = true;
            break;
        case DeckAct::gridHere: d.track->first = std::fmod (d.pos / rate, d.track->grid().beat() > 0 ? 4 * d.track->grid().beat() : 1.0); break;
        case DeckAct::touch: break;
    }
}

// The recording itself, at the speed of the moment.
void Decks::source (int i, float* l, float* r, int n)
{
    auto& d = decks[i];
    juce::FloatVectorOperations::clear (l, n);
    juce::FloatVectorOperations::clear (r, n);
    if (d.track == nullptr)
    {
        // what was playing fades
        for (int k = 0; k < n; ++k)
        {
            l[k] = d.last[0] *= 0.98f;
            r[k] = d.last[1] *= 0.98f;
        }
        return;
    }
    const auto& audio = d.track->asset->audio;
    const double length = audio.getNumSamples();
    const double tempo = runningTempo (i);
    view[i].tempo.store (tempo, std::memory_order_relaxed);
    d.push *= std::exp (-(double) n / (0.12 * rate));
    if (std::abs (d.push) < 0.003) d.push = 0;
    const double bent = tempo * (1 + 0.12 * d.push);
    int done = 0;
    while (done < n)
    {
        int m = std::min (n - done, 64);
        double want = d.playing ? (d.reverse ? -bent : bent) : 0;
        if (d.touched)
        {
            // the hand moves it: what it has moved is caught up with over some milliseconds
            const double catchUp = 0.012 * rate;
            want = d.hand / catchUp;
        }
        const double before = d.speed;
        // a hand or a motor, not a switch: but a press of play is at once, so that beats fall where they should
        const bool motor = ! d.touched && d.playing && std::abs (before) > 0.01;
        if (d.touched)
            d.speed += (want - d.speed) * std::min (1.0, m / (0.003 * rate));
        else if (motor && std::abs (want - before) > 0.2 && ! d.jumped)
            d.speed += (want - d.speed) * std::min (1.0, m / (0.02 * rate));
        else
            d.speed = want;
        if (d.touched) d.hand -= d.speed * m;
        const bool straight = ! d.touched && d.speed == want && d.playing && ! d.reverse;
        // the key: kept, shifted, or going with the tempo
        const float shift = deck[i].shift.load (std::memory_order_relaxed);
        const bool lock = deck[i].keyLock.load (std::memory_order_relaxed);
        const bool stretch = straight && d.speed > 0.3 && d.speed < 3 && ((lock && std::abs (d.speed - 1) > 0.0004) || std::abs (shift) > 0.01f);
        if (stretch) d.track->plan.pitch = std::pow (2.0, shift / 12.0) * (lock ? 1.0 : d.speed);
        // to the end of the loop, no further
        if (d.looping && d.speed > 0 && d.loopOut > d.loopIn)
        {
            if (d.pos >= d.loopOut)
            {
                d.pos = d.loopIn + std::fmod (d.pos - d.loopOut, d.loopOut - d.loopIn);
                d.jumped = true;
            }
            m = std::min (m, std::max (1, (int) std::ceil ((d.loopOut - d.pos) / d.speed)));
        }
        if (stretch != d.stretching) d.jumped = true;
        if (d.jumped && stretch) d.stretch.start (d.track->plan);
        float *ol = l + done, *or_ = r + done;
        if (std::abs (d.speed) > 1e-5 || std::abs (before) > 1e-5)
        {
            if (stretch)
                d.stretch.render (d.track->plan, ol, or_, m, d.pos / rate, d.speed / rate, 60, 1, 0);
            else
            {
                double p = d.pos;
                const double grow = (d.speed - before) / m;
                double s = d.jumped || straight ? d.speed : before;
                const double up = d.jumped || straight ? 0 : grow;
                for (int k = 0; k < m; ++k)
                {
                    ol[k] = read (audio, 0, p);
                    or_[k] = read (audio, 1, p);
                    p += s;
                    s += up;
                }
                // standing still is silence
                if (d.touched || ! straight)
                {
                    const auto g = (float) juce::jlimit (0.0, 1.0, std::abs (d.speed) * 12);
                    juce::FloatVectorOperations::multiply (ol, g, m);
                    juce::FloatVectorOperations::multiply (or_, g, m);
                }
            }
            d.pos += d.speed * m;
        }
        d.stretching = stretch;
        // from where the sound was to where it is
        float* both[2] = { ol, or_ };
        if (d.jumped)
        {
            for (int c = 0; c < 2; ++c) d.step[c] += d.last[c] - both[c][0];
            d.jumped = false;
        }
        else if (std::abs (d.speed) <= 1e-5 && std::abs (before) > 1e-5 && ! d.touched)
            for (int c = 0; c < 2; ++c) d.step[c] += d.last[c] - both[c][0];
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < m; ++k)
            {
                both[c][k] += d.step[c];
                d.step[c] *= 0.985f;
                d.last[c] = both[c][k];
            }
        if (d.pos >= length && d.playing && ! d.reverse && ! d.touched)
        {
            d.pos = length;
            d.playing = d.cueing = false;
            d.speed = 0;
        }
        if (d.pos <= 0)
        {
            d.pos = 0;
            if (d.reverse && d.playing) d.reverse = false;
            d.hand = std::max (0.0, d.hand);
        }
        d.pos = std::min (d.pos, length);
        done += m;
    }
}

// Trim, three bands, filter.
void Decks::channel (int i, float* l, float* r, int n)
{
    auto& d = decks[i];
    const auto& s = deck[i];
    const float target[4] = { knobGain (s.low), knobGain (s.mid), knobGain (s.high), knobGain (s.trim) };
    const float f = s.filter.load (std::memory_order_relaxed);
    const float k = 1 - std::exp (-1 / (0.005f * (float) rate));
    float gains[4];
    std::copy (std::begin (d.gains), std::end (d.gains), gains);
    float fNow = d.filterNow;
    float* both[2] = { l, r };
    float peak = 0;
    for (int c = 0; c < 2; ++c)
    {
        std::copy (std::begin (d.gains), std::end (d.gains), gains);
        fNow = d.filterNow;
        auto& sp = d.split[c];
        float co = 0, kq = 1.1f;
        bool lowPass = true;
        for (int j = 0; j < n; ++j)
        {
            for (int g = 0; g < 4; ++g) gains[g] += k * (target[g] - gains[g]);
            fNow += k * 0.3f * (f - fNow);
            const float x = both[c][j] * gains[3];
            const float low2 = sp[1].run (sp[0].run (x)), rest = sp[3].run (sp[2].run (x));
            const float mid = sp[5].run (sp[4].run (rest)), high = sp[7].run (sp[6].run (rest));
            const float low = sp[9].run (sp[8].run (low2)) + sp[11].run (sp[10].run (low2));
            float y = low * gains[0] + mid * gains[1] + high * gains[2];
            if ((j & 15) == 0)
            {
                lowPass = fNow < 0.5f;
                const float far = std::min (1.0f, std::abs (fNow - 0.5f) * 2);
                const float hz = lowPass ? 19000 * std::pow (80.0f / 19000, far) : 20 * std::pow (9000.0f / 20, far);
                co = std::tan (juce::MathConstants<float>::pi * std::min (hz, 0.45f * (float) rate) / (float) rate);
                kq = 1.4f - 0.9f * far;
            }
            const float a1 = 1 / (1 + co * (co + kq)), hp = (y - (kq + co) * d.svf[c][0] - d.svf[c][1]) * a1;
            const float bp = co * hp + d.svf[c][0], lp = co * bp + d.svf[c][1];
            d.svf[c][0] = co * hp + bp;
            d.svf[c][1] = co * bp + lp;
            const float wet = juce::jlimit (0.0f, 1.0f, (std::abs (fNow - 0.5f) - 0.015f) * 40);
            y += wet * ((lowPass ? lp : hp) - y);
            both[c][j] = y;
            peak = std::max (peak, std::abs (y));
        }
    }
    std::copy (std::begin (gains), std::end (gains), d.gains);
    d.filterNow = fNow;
    d.peak = std::max (peak, d.peak * (1 - std::min (0.5f, (float) n / 4800)));
    view[i].peak.store (d.peak, std::memory_order_relaxed);
}

void Decks::block (float* const* out, int outs, int n)
{
    float* m[2] = { mix[0], mix[1] };
    for (int c = 0; c < 2; ++c)
    {
        juce::FloatVectorOperations::clear (mix[c], n);
        juce::FloatVectorOperations::clear (cueBuf[c], n);
    }
    const float x = crossfader.load (std::memory_order_relaxed);
    const bool sharp = sharpFader.load (std::memory_order_relaxed);
    const float to[2] = { sharp       ? std::min (1.0f, (1 - x) * 16)
                          : x <= 0.5f ? 1.0f
                                      : std::cos ((x - 0.5f) * juce::MathConstants<float>::pi),
                          sharp       ? std::min (1.0f, x * 16)
                          : x >= 0.5f ? 1.0f
                                      : std::cos ((0.5f - x) * juce::MathConstants<float>::pi) };
    const float k = 1 - std::exp (-1 / (0.003f * (float) rate));
    // the effect: changes of place or kind come in silence
    const int kind = juce::jlimit (0, (int) fxList().size() - 1, fxKind.load (std::memory_order_relaxed)), place = juce::jlimit (0, 2, fxTo.load (std::memory_order_relaxed));
    rackfx::RackState fx;
    const int lead = place < 2 ? place : decks[0].playing || ! decks[1].playing ? 0 : 1, beat = juce::jlimit (0, kFxBeatCount - 1, fxBeat.load (std::memory_order_relaxed));
    auto clock = clockOf (lead);
    fxBpmNow.store (beatFrames (decks[lead]) > 0 ? clock.bpm : 0, std::memory_order_relaxed);
    setFx (fx, fxList()[(size_t) kind].type, beat, fxAmount.load (std::memory_order_relaxed), clock.bpm);
    fx.slot[0].on = fxOn.load (std::memory_order_relaxed);
    if (beat != rackBeat)      // a roll takes hold anew
    {
        rackBeat = beat;
        if (fx.slot[0].type == rackfx::stutter) fx.slot[0].on = false;
    }
    clock.bpm /= kFxBeats[beat];
    clock.ppq /= kFxBeats[beat];
    if (place != rackTo && ! fx.slot[0].on) rackTo = place;
    if (place != rackTo)
    {
        rack.reset();
        rackTo = place;
    }
    for (int i = 0; i < kDecks; ++i)
    {
        auto& d = decks[i];
        source (i, buf[i][0], buf[i][1], n);
        channel (i, buf[i][0], buf[i][1], n);
        if (const int want = juce::jlimit (-1, (int) padFxList().size() - 1, padFx[i].load (std::memory_order_relaxed)); want >= 0 || padType[i] >= 0)
        {
            const bool held = want >= 0;
            if (held) padType[i] = want;
            const auto& pf = padFxList()[(size_t) padType[i]];
            auto pc = clockOf (i);
            rackfx::RackState ps;
            setFx (ps, pf.type, pf.beat, pf.amount, pc.bpm);
            ps.slot[0].on = held;
            pc.bpm /= kFxBeats[pf.beat];
            pc.ppq /= kFxBeats[pf.beat];
            padRack[i].process (buf[i][0], buf[i][1], n, ps, 0.5f, true, 0, pc);
        }
        const bool ears = deck[i].headphones.load (std::memory_order_relaxed);
        const float fader = deck[i].fader.load (std::memory_order_relaxed), wantFader = fader * fader;
        for (int j = 0; j < n; ++j)
        {
            if (ears)
            {
                cueBuf[0][j] += buf[i][0][j];
                cueBuf[1][j] += buf[i][1][j];
            }
            d.faderNow += k * (wantFader - d.faderNow);
            cross[i] += k * (to[i] - cross[i]);
            const float g = d.faderNow * cross[i];
            buf[i][0][j] *= g;
            buf[i][1][j] *= g;
        }
    }
    for (int i = 0; i < kDecks; ++i)
    {
        if (rackTo == i) rack.process (buf[i][0], buf[i][1], n, fx, 0.5f, true, 0, clock);
        for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::add (mix[c], buf[i][c], n);
    }
    if (rackTo == 2) rack.process (mix[0], mix[1], n, fx, 0.5f, true, 0, clock);
    // never over: what is too loud is rounded off
    const float want = level.load (std::memory_order_relaxed) * 1.25f;
    float peak = 0;
    for (int j = 0; j < n; ++j)
    {
        levelNow += k * (want - levelNow);
        for (int c = 0; c < 2; ++c)
        {
            float y = mix[c][j];
            const float a = std::abs (y);
            if (a > 0.8f) y = std::copysign (0.8f + 0.19f * std::tanh ((a - 0.8f) / 0.19f), y);
            mix[c][j] = y;
        }
    }
    ++sinkBusy;
    if (auto* s = sink.load()) s->push (m, 2, n, 0);
    --sinkBusy;
    const float ear = phones.load (std::memory_order_relaxed), blend = phonesMix.load (std::memory_order_relaxed);
    for (int j = 0; j < n; ++j)
        for (int c = 0; c < 2; ++c)
        {
            const float y = mix[c][j] * std::min (1.0f, levelNow);
            peak = std::max (peak, std::abs (y));
            if (c < outs) out[c][j] += y;
            if (outs >= 4) out[2 + c][j] += ear * (blend * mix[c][j] + (1 - blend) * cueBuf[c][j]);
        }
    if (outs == 1)
        for (int j = 0; j < n; ++j) out[0][j] += mix[1][j] * std::min (1.0f, levelNow);
    masterPeak.store (std::max (peak, masterPeak.load (std::memory_order_relaxed) * (1 - std::min (0.5f, (float) n / 4800))), std::memory_order_relaxed);
}

void Decks::process (float* const* out, int outs, int n)
{
    for (int i = 0; i < kDecks; ++i)
        if (auto* t = wanted[i].load (std::memory_order_acquire); t != decks[i].track)
        {
            auto& d = decks[i];
            d.track = t;
            used[i].store (t, std::memory_order_release);
            d.pos = d.cue = d.speed = d.hand = d.push = 0;
            d.loopIn = d.loopOut = -1;
            d.playing = d.cueing = d.looping = d.touched = d.reverse = d.synced = false;
            d.jumped = true;
        }
    Act a;
    while (acts.pop (a)) run (a);
    for (int at = 0; at < n;)
    {
        const int m = std::min (kMost, n - at);
        float* to[8] {};
        for (int c = 0; c < std::min (8, outs); ++c) to[c] = out[c] + at;
        block (to, std::min (8, outs), m);
        at += m;
    }
    for (int i = 0; i < kDecks; ++i)
    {
        auto& v = view[i];
        const auto& d = decks[i];
        v.position.store (d.pos / rate, std::memory_order_relaxed);
        v.cue.store (d.cue / rate, std::memory_order_relaxed);
        v.loopStart.store (d.loopIn / rate, std::memory_order_relaxed);
        v.loopEnd.store (d.loopOut / rate, std::memory_order_relaxed);
        v.speed.store (d.speed, std::memory_order_relaxed);
        v.playing.store (d.playing, std::memory_order_relaxed);
        v.looping.store (d.looping, std::memory_order_relaxed);
        v.synced.store (d.synced, std::memory_order_relaxed);
        v.touched.store (d.touched, std::memory_order_relaxed);
    }
}
}
