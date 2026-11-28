#include "Core/Motion.h"
#include <cmath>
#include <map>

namespace lb::motion
{
// ================================================================ what a control does
namespace
{
bool hasAny (const juce::String& s, std::initializer_list<const char*> keys)
{
    for (auto* k : keys)
        if (s.contains (k)) return true;
    return false;
}
bool wordAny (const juce::StringArray& words, std::initializer_list<const char*> keys)
{
    for (auto* k : keys)
        if (words.contains (k)) return true;
    return false;
}
juce::StringArray wordsOf (const juce::String& s)
{
    juce::StringArray w;
    w.addTokens (s, " _-/.:()[]#,|", "");
    w.removeEmptyStrings();
    return w;
}
}

Role roleOf (const juce::String& param, const juce::String& device)
{
    const auto n = param.toLowerCase(), d = device.toLowerCase();
    const auto w = wordsOf (n);
    const bool reverbish = hasAny (d, { "reverb", "verb", "room", "hall", "plate", "vast", "space" });
    if (hasAny (n, { "macro" })) return Role::macro;
    if (wordAny (w, { "pan", "panning", "balance" }) || n.startsWith ("pan")) return Role::pan;
    if (hasAny (n, { "feedback", "regen" }) || wordAny (w, { "fb" })) return Role::feedback;
    if (hasAny (n, { "reso", "emphasis" }) || wordAny (w, { "q", "res", "peak" })) return Role::resonance;
    if (reverbish && hasAny (n, { "decay", "size", "time", "length", "tail" })) return Role::space;
    if (hasAny (n, { "attack", "decay", "sustain", "release" }) || wordAny (w, { "atk", "dec", "sus", "rel", "hold" })) return Role::envelope;
    if (hasAny (n, { "rate", "speed", "lfo" })
        || (wordAny (w, { "freq", "frequency", "hz" }) && hasAny (d, { "chorus", "flanger", "phaser", "tremolo", "vibrato", "rotary", "lfo" })))
        return Role::rate;
    if (hasAny (n, { "width", "spread", "stereo", "detune", "unison", "wide" })) return Role::width;
    // the bands of an EQ are its tone, not its loudness
    if (hasAny (n, { "gain" }) && hasAny (n, { "low", "mid", "high", "band", "shelf", "bass", "treble" })) return Role::brightness;
    if (hasAny (n, { "cutoff", "cut off", "filter", "tone", "bright", "lpf", "hpf", "lowpass", "highpass", "low pass", "high pass", "tilt", "freq", "cut" }))
        return Role::brightness;
    if (hasAny (n, { "pitch", "tune", "semi", "transpose", "coarse" }) || wordAny (w, { "fine" })) return Role::pitch;
    if (hasAny (n, { "drive", "dist", "satur", "crush", "bit", "fold", "fuzz", "grit", "overdrive", "clip", "growl", "heat", "warm" })) return Role::dirt;
    if (hasAny (n, { "reverb", "verb", "room", "size", "delay", "echo", "send", "space", "diffus", "ambien" })) return Role::space;
    if (wordAny (w, { "mix", "wet", "dry", "amount", "blend", "depth" }) || hasAny (n, { "dry/wet" }))
    {
        // how much of the effect: what the effect is says what that means
        if (reverbish || hasAny (d, { "delay", "echo" })) return Role::space;
        if (hasAny (d, { "dist", "drive", "fuzz", "satur", "crush", "overdrive", "cinder", "ember", "growl", "amp" })) return Role::dirt;
        if (hasAny (d, { "chorus", "flanger", "phaser", "ensemble" })) return Role::width;
        if (hasAny (d, { "filter", "wah" })) return Role::brightness;
        // on an instrument it mixes its own sounds: the timbre
        if (hasAny (d, { "synth", "serrated", "sampler", "piano", "organ", "keys", "pad", "lead", "bass", "drum" })) return Role::timbre;
        return Role::space;
    }
    if (hasAny (n, { "wavetable", "position", "morph", "warp", "formant", "shape", "wave", "timbre", "colour", "color", "harmonic", "character" })
        || wordAny (w, { "wt", "pos" }))
        return Role::timbre;
    if (hasAny (n, { "volume", "gain", "level", "output", "loud" }) || wordAny (w, { "vol", "amp" })) return Role::level;
    return Role::other;
}

const char* roleName (Role r)
{
    static const char* const n[] = { "other", "brightness", "resonance", "space", "dirt", "width", "level", "pitch", "rate", "envelope", "pan", "feedback", "timbre", "macro" };
    return n[juce::jlimit (0, (int) Role::count - 1, (int) r)];
}

bool unsafe (const juce::String& param)
{
    const auto n = param.toLowerCase();
    const auto w = wordsOf (n);
    return n.isEmpty()
           || hasAny (n, { "bypass", "on/off", "enable", "power", "active", "program", "preset", "midi", "channel", "mode", "type", "solo", "mute", "polyphon",
                           "voices", "quality", "oversampl", "sync", "retrig", "bank", "select", "algorithm", "routing", "input", "legato", "freeze",
                           "reset", "trigger", "learn", "link", "invert", "licen", "seed", "switch", "button", "octave", "keytrack", "key track" })
           || wordAny (w, { "on", "off" });
}

Control control (const Target& t, const juce::String& name, const juce::String& device, float value)
{
    Control c;
    c.target = t;
    c.name = name;
    c.device = device;
    c.value = juce::jlimit (0.0f, 1.0f, value);
    c.role = t.kind == Target::Kind::trackGain || t.kind == Target::Kind::channelGain ? Role::level
             : t.kind == Target::Kind::trackPan || t.kind == Target::Kind::channelPan  ? Role::pan
                                                                                     : roleOf (name, device);
    return c;
}

// ================================================================ shapes
const char* shapeName (Shape s)
{
    static const char* const n[] = { "Rise", "Fall", "Swell", "Sine", "Triangle", "Saw up", "Saw down", "Square", "Random steps", "Drift", "Gate", "Pump", "Bounce" };
    return n[juce::jlimit (0, (int) Shape::count - 1, (int) s)];
}

std::vector<bool> euclid (int pulses, int steps)
{
    steps = std::max (1, steps);
    pulses = juce::jlimit (0, steps, pulses);
    std::vector<bool> out ((size_t) steps);
    // each step is a hit when the running count of pulses crosses a whole number there
    for (int i = 0; i < steps; ++i) out[(size_t) i] = (i * pulses) % steps < pulses;
    return out;
}

std::vector<Point> shape (const Settings& s)
{
    std::vector<Point> out;
    const Tick from = std::max<Tick> (0, s.from), to = std::max (from + 1, s.to);
    const double span = (double) (to - from);
    const float d = juce::jlimit (0.0f, 1.0f, s.depth);
    float c = juce::jlimit (0.0f, 1.0f, s.centre);
    const auto clamp01 = [] (float v) { return juce::jlimit (0.0f, 1.0f, v); };
    const auto put = [&] (double at, float v, float bend = 0)
    {
        const Tick t = juce::jlimit (from, to, (Tick) std::llround (at));
        if (! out.empty() && t <= out.back().at)
        {
            if (t == out.back().at)
            {
                out.back().value = clamp01 (v);
                out.back().bend = bend;
            }
            return;
        }
        out.push_back ({ t, clamp01 (v), juce::jlimit (-1.0f, 1.0f, bend) });
    };
    const auto progress = [&] (double at) { return (float) juce::jlimit (0.0, 1.0, (at - (double) from) / span); };
    const auto depthAt = [&] (double at) { return s.grow ? d * progress (at) : d; };
    // at most a thousand cycles: a whole song of 1/32 notes is still a few thousand points
    const double rate = std::max ((double) std::max<Tick> (1, s.rate), span / 1000);
    const auto lengthAt = [&] (double at) { return s.speedUp ? rate * std::pow (4.0, -(double) progress (at)) : rate; };
    const double edge = std::min (rate * 0.02, (double) kPpq / 32);      // hard edges take this long: no clicks
    const bool bipolar = s.shape == Shape::sine || s.shape == Shape::triangle || s.shape == Shape::sawUp || s.shape == Shape::sawDown
                         || s.shape == Shape::square || s.shape == Shape::steps || s.shape == Shape::drift || s.shape == Shape::bounce;
    // swinging both ways, it stays inside the range instead of flattening at an end
    if (bipolar && d <= 0.5f) c = juce::jlimit (d, 1 - d, c);
    juce::Random random ((juce::int64) s.seed * 2654435761LL + 17);
    const auto any = [&] { return random.nextFloat() * 2 - 1; };

    switch (s.shape)
    {
        case Shape::rise:
            put ((double) from, c, s.curve);
            put ((double) to, c + d);
            break;
        case Shape::fall:
            put ((double) from, c, s.curve);
            put ((double) to, c - d);
            break;
        case Shape::swell:
            put ((double) from, c, s.curve);
            put ((double) from + span / 2, c + d, -s.curve);
            put ((double) to, c);
            break;
        case Shape::drift:
        {
            // a random value every cycle, joined by smooth curves
            float a = c + depthAt ((double) from) * any();
            for (double t = (double) from; t < (double) to;)
            {
                const double len = lengthAt (t);
                const float b = c + depthAt (t + len) * any();
                for (int i = 0; i < 4; ++i)
                {
                    const float f = (float) i / 4;
                    put (t + len * f, a + (b - a) * (1 - std::cos (f * juce::MathConstants<float>::pi)) / 2);
                }
                a = b;
                t += len;
            }
            put ((double) to, a);
            break;
        }
        default:
        {
            // one cycle (or step, or beat) at a time
            const auto pattern = euclid (s.pulses, s.stepsPerCycle);
            int index = 0;
            float held = c;
            for (double t = (double) from; t < (double) to; ++index)
            {
                const double len = lengthAt (t);
                const float dd = depthAt (t);
                switch (s.shape)
                {
                    case Shape::sine:
                        for (int i = 0; i < 16; ++i)
                            put (t + len * i / 16, c + depthAt (t + len * i / 16) * std::sin ((float) ((i / 16.0 + s.phase) * juce::MathConstants<double>::twoPi)));
                        break;
                    case Shape::triangle:
                    {
                        const auto tri = [&] (double f)
                        {
                            f = std::fmod (f + s.phase, 1.0);
                            return (float) (f < 0.25 ? f * 4 : f < 0.75 ? 2 - f * 4 : f * 4 - 4);
                        };
                        for (double f : { 0.0, 0.25, 0.5, 0.75 }) put (t + len * f, c + depthAt (t + len * f) * tri (f), s.curve);
                        break;
                    }
                    case Shape::sawUp:
                        put (t, c - dd, s.curve);
                        put (t + len - edge, c + dd);
                        break;
                    case Shape::sawDown:
                        put (t, c + dd, s.curve);
                        put (t + len - edge, c - dd);
                        break;
                    case Shape::square:
                        put (t, c + dd);
                        put (t + len / 2 - edge, c + dd);
                        put (t + len / 2, c - dd);
                        put (t + len - edge, c - dd);
                        break;
                    case Shape::steps:
                        held = c + dd * any();
                        put (t, held);
                        if (s.curve <= 0) put (t + len - edge, held);      // held; with a curve it glides to the next
                        break;
                    case Shape::gate:
                    {
                        const float v = pattern[(size_t) (index % (int) pattern.size())] ? c : c - dd;
                        put (t, v);
                        put (t + len - edge, v);
                        break;
                    }
                    case Shape::pump:
                        put (t, c - dd, juce::jlimit (-1.0f, 1.0f, -0.4f + s.curve * 0.6f));
                        put (t + len * 0.7, c);
                        put (t + len - edge, c);
                        break;
                    case Shape::bounce:
                    {
                        // swings, and settles over the span
                        for (int i = 0; i < 16; ++i)
                        {
                            const double at = t + len * i / 16;
                            put (at, c + dd * std::exp (-4.0f * progress (at)) * std::cos ((float) (i / 16.0 * juce::MathConstants<double>::twoPi)));
                        }
                        break;
                    }
                    default: break;
                }
                t += len;
            }
            // where the last cycle stood at the end
            if (! out.empty() && out.back().at < to) put ((double) to, out.back().value);
            break;
        }
    }
    return out;
}

// ================================================================ gestures
const char* gestureName (Gesture g)
{
    static const char* const n[] = { "Build", "Drop", "Wobble", "Pump", "Evolve", "Glitch", "Tension", "Open up", "Darken" };
    return n[juce::jlimit (0, (int) Gesture::count - 1, (int) g)];
}

const char* gestureBlurb (Gesture g)
{
    static const char* const n[] = {
        "Filters open, space, resonance and drive rise and the sound narrows, up to the drop",
        "Everything wide, open and a little dirty at once, drier and punchier",
        "The filter swings in eighth notes, its resonance with it",
        "Ducks on every beat and comes back, as a side-chain does",
        "Slow, separate drifts of tone, timbre, width and space: a sound that never stands still",
        "Stepped jumps of timbre, pitch and drive, and the sound chopped in a Euclidean rhythm",
        "A filter LFO that grows and speeds up while resonance and drive rise",
        "The filter opens slowly",
        "The filter closes slowly, a little more space",
    };
    return n[juce::jlimit (0, (int) Gesture::count - 1, (int) g)];
}

bool moves (Gesture g, Role r)
{
    using R = Role;
    switch (g)
    {
        case Gesture::build: return r == R::brightness || r == R::resonance || r == R::space || r == R::dirt || r == R::width || r == R::rate;
        case Gesture::drop: return r == R::brightness || r == R::dirt || r == R::width || r == R::space;
        case Gesture::wobble: return r == R::brightness || r == R::resonance;
        case Gesture::pump: return r == R::level || r == R::brightness;
        case Gesture::evolve: return r == R::timbre || r == R::brightness || r == R::width || r == R::space || r == R::rate || r == R::pan || r == R::macro;
        case Gesture::glitch: return r == R::pitch || r == R::timbre || r == R::dirt || r == R::level;
        case Gesture::tension: return r == R::brightness || r == R::resonance || r == R::dirt || r == R::pitch;
        case Gesture::openUp: return r == R::brightness || r == R::space;
        case Gesture::darken: return r == R::brightness || r == R::space;
        case Gesture::count: break;
    }
    return false;
}

std::vector<Move> gesture (Gesture g, const std::vector<Control>& all, Tick from, Tick to, float amount, juce::uint32 seed)
{
    amount = juce::jlimit (0.0f, 1.0f, amount);
    to = std::max (from + 1, to);
    std::vector<Move> out;
    std::map<Role, int> taken;
    constexpr Tick beat = kPpq;
    for (auto& c : all)
    {
        if (unsafe (c.name) || ! moves (g, c.role)) continue;
        // the first one or two of each kind: on a device, its main ones come first
        if (taken[c.role]++ >= (c.role == Role::level || c.role == Role::pan || c.role == Role::pitch ? 1 : 2)) continue;
        const float v = c.value;
        Settings s;
        s.from = from;
        s.to = to;
        s.centre = v;
        s.seed = seed + (juce::uint32) out.size() * 7919u;
        std::vector<Point> pts;
        const auto hold = [&] (float x) { pts = { { from, juce::jlimit (0.0f, 1.0f, x), 0 }, { to, juce::jlimit (0.0f, 1.0f, x), 0 } }; };
        const auto ramp = [&] (Shape sh, float depth, float curve)
        {
            s.shape = sh;
            s.depth = depth;
            s.curve = curve;
            pts = shape (s);
        };
        const auto lfo = [&] (Shape sh, Tick rate, float depth)
        {
            s.shape = sh;
            s.rate = rate;
            s.depth = depth;
            pts = shape (s);
        };
        switch (g)
        {
            case Gesture::build:
                if (c.role == Role::brightness) ramp (Shape::rise, std::max (0.0f, 0.95f - v) * amount, 0.55f);
                if (c.role == Role::resonance) ramp (Shape::rise, 0.3f * amount, 0.55f);
                if (c.role == Role::space) ramp (Shape::rise, 0.35f * amount, 0.55f);
                if (c.role == Role::dirt) ramp (Shape::rise, 0.25f * amount, 0.55f);
                if (c.role == Role::width) ramp (Shape::fall, v * 0.6f * amount, 0.55f);
                if (c.role == Role::rate) ramp (Shape::rise, 0.3f * amount, 0.55f);
                break;
            case Gesture::drop:
                if (c.role == Role::brightness) hold (v + (1 - v) * 0.6f * amount);
                if (c.role == Role::dirt) hold (v + 0.3f * amount);
                if (c.role == Role::width) hold (v + (1 - v) * amount);
                if (c.role == Role::space) hold (v * (1 - 0.7f * amount));
                break;
            case Gesture::wobble:
                lfo (Shape::sine, beat / 2, (c.role == Role::brightness ? 0.3f : 0.12f) * amount);
                break;
            case Gesture::pump:
                s.curve = 0;
                lfo (Shape::pump, beat, (c.role == Role::level ? 0.35f : 0.2f) * amount);
                break;
            case Gesture::evolve:
            {
                const float depth = c.role == Role::timbre ? 0.25f : c.role == Role::width || c.role == Role::pan ? 0.2f : 0.15f;
                lfo (Shape::drift, beat * 8, depth * amount);
                break;
            }
            case Gesture::glitch:
                if (c.role == Role::level)
                {
                    s.pulses = 5;
                    s.stepsPerCycle = 8;
                    lfo (Shape::gate, beat / 4, 0.8f * amount);
                }
                else
                    lfo (Shape::steps, c.role == Role::dirt ? beat / 2 : beat / 4, (c.role == Role::pitch ? 0.05f : 0.3f) * amount);
                break;
            case Gesture::tension:
                if (c.role == Role::brightness)
                {
                    s.grow = true;
                    s.speedUp = true;
                    lfo (Shape::sine, beat, 0.3f * amount);
                }
                if (c.role == Role::resonance) ramp (Shape::rise, 0.35f * amount, 0.6f);
                if (c.role == Role::dirt) ramp (Shape::rise, 0.3f * amount, 0.6f);
                if (c.role == Role::pitch) ramp (Shape::rise, 0.03f * amount, 0.8f);
                break;
            case Gesture::openUp:
                ramp (Shape::rise, c.role == Role::brightness ? (1 - v) * 0.9f * amount : 0.15f * amount, 0.3f);
                break;
            case Gesture::darken:
                if (c.role == Role::brightness) ramp (Shape::fall, v * 0.7f * amount, -0.3f);
                else ramp (Shape::rise, 0.1f * amount, 0.3f);
                break;
            case Gesture::count: break;
        }
        // loudness only ever goes down: Motion never makes anything louder than it was set
        if (c.role == Role::level)
            for (auto& q : pts) q.value = std::min (q.value, v);
        const bool any = std::any_of (pts.begin(), pts.end(), [&] (const Point& q) { return std::abs (q.value - v) > 0.01f; });
        if (! any) continue;
        out.push_back ({ c.target, c.name, std::move (pts), v });
    }
    return out;
}

// ================================================================ between two sounds
std::vector<float> mutate (const std::vector<Control>& all, float amount, juce::uint32 seed)
{
    juce::Random random ((juce::int64) seed * 40503 + 3);
    std::vector<float> out;
    for (auto& c : all)
    {
        float w = 0.4f;
        switch (c.role)
        {
            case Role::brightness:
            case Role::timbre: w = 1; break;
            case Role::width: w = 0.7f; break;
            case Role::envelope:
            case Role::space:
            case Role::dirt:
            case Role::macro: w = 0.6f; break;
            case Role::resonance:
            case Role::rate: w = 0.5f; break;
            case Role::feedback: w = 0.35f; break;
            case Role::pitch: w = 0.1f; break;
            case Role::level:
            case Role::pan: w = 0; break;
            case Role::other:
            case Role::count: break;
        }
        const float r = random.nextFloat() * 2 - 1;      // drawn for each, so one control's change leaves the others' alone
        out.push_back (unsafe (c.name) ? c.value : juce::jlimit (0.0f, 1.0f, c.value + r * juce::jlimit (0.0f, 1.0f, amount) * w));
    }
    return out;
}

std::vector<Move> morph (const std::vector<Control>& all, const std::vector<float>& a, const std::vector<float>& b, Tick from, Tick to, float curve)
{
    std::vector<Move> out;
    to = std::max (from + 1, to);
    for (size_t i = 0; i < all.size() && i < a.size() && i < b.size(); ++i)
    {
        if (unsafe (all[i].name) || std::abs (a[i] - b[i]) < 0.005f) continue;
        out.push_back ({ all[i].target, all[i].name, { { from, a[i], juce::jlimit (-1.0f, 1.0f, curve) }, { to, b[i], 0 } }, b[i] });
    }
    return out;
}

// ================================================================ into the song
void place (Project& p, const Move& m, Tick from, Tick to)
{
    const auto k = m.target.kind;
    if (m.points.empty() || k == Target::Kind::none || k == Target::Kind::tempo || k == Target::Kind::clipGain) return;
    from = std::max<Tick> (0, from);
    to = std::max (from + 1, to);
    const Tick tail = kPpq / 4;      // the clip goes on a moment after the span, to set the control where it is left
    const auto splice = [&] (Clip& c, float afterwards)
    {
        const Tick o = c.offset - c.start;      // a song tick, in the clip's own ticks
        auto& pts = c.points;
        // what it said just before the span stays, so the curve before it does not lean toward the move
        const bool pin = from - 1 + o >= 0;
        const float was = evaluate (pts, from - 1 + o);
        std::erase_if (pts, [&] (const Point& q) { return q.at >= (pin ? from - 1 : from) + o && q.at <= to + 1 + o; });
        std::vector<Point> add;
        if (pin) add.push_back ({ from - 1 + o, was, 0 });
        for (auto q : m.points)
            if (q.at >= from && q.at <= to) add.push_back ({ q.at + o, q.value, q.bend });
        add.push_back ({ to + 1 + o, afterwards, 0 });
        pts.insert (std::upper_bound (pts.begin(), pts.end(), add.front().at, [] (Tick a, const Point& q) { return a < q.at; }), add.begin(), add.end());
    };
    // a clip of this control over the whole span: its points there are replaced, and what it said after goes on
    for (auto& l : p.lanes)
        for (auto& c : l.clips)
            if (c.type == ClipType::automation && ! c.mute && c.target == m.target && c.start <= from && c.start + c.length > to + 1)
            {
                splice (c, evaluate (c.points, to + 1 + c.offset - c.start));
                return;
            }
    // others of this control that reach into the span give it up: one clip moves a control at a time
    const Tick end = to + tail;
    for (auto& l : p.lanes)
    {
        std::erase_if (l.clips, [&] (const Clip& c) { return c.type == ClipType::automation && c.target == m.target && c.start >= from && c.start + c.length <= end; });
        for (auto& c : l.clips)
        {
            if (c.type != ClipType::automation || c.target != m.target || c.start + c.length <= from || c.start >= end) continue;
            if (c.start < from)
                c.length = from - c.start;
            else
            {
                const Tick cut = end - c.start;
                c.offset += cut;
                c.length -= cut;
                c.start = end;
            }
        }
    }
    // a clip of the span on the control's own Motion lane
    const auto laneName = ("Motion: " + m.name).substring (0, 40);
    Lane* lane = nullptr;
    for (auto& l : p.lanes)
        if (l.name == laneName && std::none_of (l.clips.begin(), l.clips.end(), [&] (const Clip& c) { return c.start < end && c.start + c.length > from; }))
            lane = &l;
    if (lane == nullptr) lane = &p.addLane (laneName);
    Clip c;
    c.id = p.newId();
    c.type = ClipType::automation;
    c.name = m.name.substring (0, 60);
    c.start = from;
    c.length = end - from;
    c.target = m.target;
    for (auto q : m.points)
        if (q.at >= from && q.at <= to) c.points.push_back ({ q.at - from, q.value, q.bend });
    c.points.push_back ({ to + 1 - from, m.after, 0 });
    auto& clips = lane->clips;
    clips.insert (std::upper_bound (clips.begin(), clips.end(), c.start, [] (Tick a, const Clip& x) { return a < x.start; }), c);
}
}
