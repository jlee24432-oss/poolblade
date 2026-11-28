// Motion: automation made for you. What controls do, read from their names; shapes in time; gestures, mutations and morphs;
// moves placed into the song; and a pump made by Motion heard ducking a tone.
#include "Check.h"
#include "Core/Motion.h"
#include "Core/ProjectIO.h"

using namespace lb;
using namespace lbtest;

namespace
{
namespace mo = lb::motion;

float lowest (const std::vector<Point>& p)
{
    float v = 1;
    for (auto& q : p) v = std::min (v, q.value);
    return v;
}
float highest (const std::vector<Point>& p)
{
    float v = 0;
    for (auto& q : p) v = std::max (v, q.value);
    return v;
}
// how many times a curve goes up through a value, sampled every few ticks between from and to
int crossings (const std::vector<Point>& p, Tick from, Tick to, float through)
{
    int n = 0;
    float was = evaluate (p, from);
    for (Tick t = from + 4; t <= to; t += 4)
    {
        const float v = evaluate (p, t);
        n += was < through && v >= through;
        was = v;
    }
    return n;
}

std::vector<mo::Control> someControls()
{
    return { mo::control ({ Target::Kind::trackGain, 2, 0 }, "Volume", "Bass", 0.75f),
             mo::control ({ Target::Kind::device, 5, 0 }, "Cutoff", "Filter", 0.4f),
             mo::control ({ Target::Kind::device, 5, 1 }, "Resonance", "Filter", 0.2f),
             mo::control ({ Target::Kind::device, 5, 2 }, "Filter Type", "Filter", 0.0f),
             mo::control ({ Target::Kind::device, 6, 0 }, "Mix", "Reverb", 0.3f),
             mo::control ({ Target::Kind::device, 7, 0 }, "Drive", "Distortion", 0.2f),
             mo::control ({ Target::Kind::device, 7, 1 }, "Bypass", "Distortion", 0.0f),
             mo::control ({ Target::Kind::device, 8, 0 }, "WT Pos", "Serrated Blade", 0.5f),
             mo::control ({ Target::Kind::device, 8, 1 }, "Coarse", "Serrated Blade", 0.5f) };
}

const Clip* onlyClip (const Project& p, const Target& t, int* count = nullptr)
{
    const Clip* found = nullptr;
    int n = 0;
    for (auto& l : p.lanes)
        for (auto& c : l.clips)
            if (c.type == ClipType::automation && c.target == t)
            {
                found = &c;
                ++n;
            }
    if (count != nullptr) *count = n;
    return found;
}
}

TEST ("motion: what a control does, read from its name")
{
    using R = mo::Role;
    CHECK (mo::roleOf ("Cutoff") == R::brightness);
    CHECK (mo::roleOf ("Filter 1 Freq") == R::brightness);
    CHECK (mo::roleOf ("High Gain", "EQ") == R::brightness);
    CHECK (mo::roleOf ("Resonance") == R::resonance);
    CHECK (mo::roleOf ("Filter Q") == R::resonance);
    CHECK (mo::roleOf ("Dry/Wet", "Reverb") == R::space);
    CHECK (mo::roleOf ("Mix", "Distortion") == R::dirt);
    CHECK (mo::roleOf ("Mix", "Chorus") == R::width);
    CHECK (mo::roleOf ("Mix", "Synth") == R::timbre);
    CHECK (mo::roleOf ("Decay", "Reverb") == R::space);
    CHECK (mo::roleOf ("Decay", "Synth") == R::envelope);
    CHECK (mo::roleOf ("Drive") == R::dirt);
    CHECK (mo::roleOf ("Bitcrush") == R::dirt);
    CHECK (mo::roleOf ("Detune") == R::width);
    CHECK (mo::roleOf ("Tune B") == R::pitch);
    CHECK (mo::roleOf ("WT Pos") == R::timbre);
    CHECK (mo::roleOf ("Formant") == R::timbre);
    CHECK (mo::roleOf ("LFO Rate") == R::rate);
    CHECK (mo::roleOf ("Feedback") == R::feedback);
    CHECK (mo::roleOf ("Pan") == R::pan);
    CHECK (mo::roleOf ("Expand") != R::pan);
    CHECK (mo::roleOf ("Volume") == R::level);
    CHECK (mo::roleOf ("Macro 3") == R::macro);
    for (auto* s : { "Bypass", "Program", "Filter Type", "Osc A On", "MIDI Channel", "Tempo Sync", "Preset" }) CHECK (mo::unsafe (s));
    for (auto* s : { "Cutoff", "Mix", "Drive", "Release", "Volume" }) CHECK (! mo::unsafe (s));
    // a track's own fader and pan know what they are whatever their names
    CHECK (mo::control ({ Target::Kind::trackGain, 2, 0 }, "Anything", "", 0.5f).role == R::level);
    CHECK (mo::control ({ Target::Kind::trackPan, 2, 0 }, "Anything", "", 0.5f).role == R::pan);
}

TEST ("motion: shapes in time with the song, inside the range")
{
    mo::Settings s;
    s.from = 0;
    s.to = kPpq * 4;
    s.rate = kPpq;
    s.centre = 0.5f;
    s.depth = 0.3f;
    s.shape = mo::Shape::sine;
    auto p = mo::shape (s);
    CHECK_NEAR (evaluate (p, kPpq / 4), 0.8f, 0.02);
    CHECK_NEAR (evaluate (p, kPpq * 3 / 4), 0.2f, 0.02);
    CHECK_NEAR (evaluate (p, kPpq * 2 + kPpq / 4), 0.8f, 0.02);
    CHECK (p.front().at == 0 && p.back().at == kPpq * 4);
    // near an end it moves its middle instead of flattening
    s.centre = 0.05f;
    p = mo::shape (s);
    CHECK (lowest (p) >= 0 && lowest (p) < 0.02f && highest (p) > 0.58f);
    s.centre = 0.5f;
    s.shape = mo::Shape::square;
    p = mo::shape (s);
    CHECK_NEAR (evaluate (p, kPpq / 4), 0.8f, 0.001);
    CHECK_NEAR (evaluate (p, kPpq * 3 / 4), 0.2f, 0.001);
    s.shape = mo::Shape::sawUp;
    p = mo::shape (s);
    CHECK (evaluate (p, kPpq / 10) < evaluate (p, kPpq * 9 / 10));
    // random steps: the same for the same dice, else not
    s.shape = mo::Shape::steps;
    s.seed = 7;
    const auto a = mo::shape (s), b = mo::shape (s);
    s.seed = 8;
    const auto c = mo::shape (s);
    bool same = a.size() == b.size(), differs = false;
    for (size_t i = 0; same && i < a.size(); ++i) same = a[i].value == b[i].value;
    for (size_t i = 0; i < std::min (a.size(), c.size()); ++i) differs = differs || a[i].value != c[i].value;
    CHECK (same && differs);
    for (auto& q : a) CHECK (q.value >= 0.2f - 1e-4f && q.value <= 0.8f + 1e-4f);
    // a Euclidean gate: five of eight
    const auto e = mo::euclid (5, 8);
    CHECK_EQ ((int) std::count (e.begin(), e.end(), true), 5);
    const auto e3 = mo::euclid (3, 16);
    CHECK_EQ ((int) std::count (e3.begin(), e3.end(), true), 3);
    s.shape = mo::Shape::gate;
    s.rate = kPpq / 4;
    s.pulses = 5;
    s.stepsPerCycle = 8;
    s.to = kPpq * 2;      // two cycles of eight sixteenths
    p = mo::shape (s);
    int off = 0;
    for (int i = 0; i < 8; ++i) off += evaluate (p, i * kPpq / 4 + kPpq / 8) < 0.3f;
    CHECK_EQ (off, 3);
    // a pump: down at each beat, back by most of it
    s.shape = mo::Shape::pump;
    s.rate = kPpq;
    s.to = kPpq * 4;
    p = mo::shape (s);
    for (int b4 = 0; b4 < 4; ++b4)
    {
        CHECK_NEAR (evaluate (p, b4 * kPpq), 0.2f, 0.001);
        CHECK_NEAR (evaluate (p, b4 * kPpq + kPpq * 8 / 10), 0.5f, 0.001);
        CHECK (evaluate (p, b4 * kPpq + kPpq / 4) > 0.35f);      // comes back fast first
    }
    // a rise that starts late
    s.shape = mo::Shape::rise;
    s.curve = 0.6f;
    p = mo::shape (s);
    CHECK_NEAR (p.front().value, 0.5f, 1e-4);
    CHECK_NEAR (p.back().value, 0.8f, 1e-4);
    CHECK (evaluate (p, kPpq * 2) < 0.65f - 0.02f);
    // growing: small at first, whole by the end; speeding up: more cycles at the end
    s.curve = 0;
    s.shape = mo::Shape::sine;
    s.to = kPpq * 16;
    s.grow = true;
    p = mo::shape (s);
    float early = 0, late = 0;
    for (Tick t = 0; t < kPpq * 2; t += 8) early = std::max (early, std::abs (evaluate (p, t) - 0.5f));
    for (Tick t = kPpq * 14; t < kPpq * 16; t += 8) late = std::max (late, std::abs (evaluate (p, t) - 0.5f));
    CHECK (early < 0.06f && late > 0.25f);
    s.grow = false;
    s.speedUp = true;
    p = mo::shape (s);
    CHECK (crossings (p, kPpq * 12, kPpq * 16, 0.5f) >= 2 * crossings (p, 0, kPpq * 4, 0.5f));
    // a whole song of thirty-second notes stays a sensible number of points
    s.speedUp = false;
    s.rate = kPpq / 8;
    s.to = kPpq * 4 * 1000;
    CHECK (mo::shape (s).size() <= 20000);
    for (int k = 0; k < (int) mo::Shape::count; ++k)
    {
        s.shape = (mo::Shape) k;
        s.to = kPpq * 8;
        s.rate = kPpq / 2;
        s.depth = 0.9f;
        s.centre = 0.9f;
        const auto q = mo::shape (s);
        bool inside = ! q.empty(), sorted = true;
        for (size_t i = 0; i < q.size(); ++i)
        {
            inside = inside && q[i].value >= 0 && q[i].value <= 1 && q[i].at >= 0 && q[i].at <= kPpq * 8;
            sorted = sorted && (i == 0 || q[i].at > q[i - 1].at);
        }
        CHECK (inside && sorted);
    }
}

TEST ("motion: gestures choose the right controls, and never make anything louder")
{
    const auto all = someControls();
    const Tick to = kPpq * 32;
    const auto moved = [] (const std::vector<mo::Move>& m, const juce::String& name)
    {
        for (auto& x : m)
            if (x.name == name) return &x;
        return (const mo::Move*) nullptr;
    };
    auto build = mo::gesture (mo::Gesture::build, all, 0, to, 0.7f, 1);
    CHECK (moved (build, "Cutoff") != nullptr && moved (build, "Resonance") != nullptr && moved (build, "Mix") != nullptr && moved (build, "Drive") != nullptr);
    CHECK (moved (build, "Volume") == nullptr && moved (build, "Filter Type") == nullptr && moved (build, "Bypass") == nullptr);
    if (auto* c = moved (build, "Cutoff"))
    {
        CHECK_NEAR (evaluate (c->points, 0), 0.4f, 1e-4);
        CHECK (evaluate (c->points, to) > 0.75f);
        CHECK (c->after == 0.4f);
    }
    auto pump = mo::gesture (mo::Gesture::pump, all, 0, to, 1, 1);
    CHECK (moved (pump, "Volume") != nullptr);
    if (auto* v = moved (pump, "Volume")) CHECK (highest (v->points) <= 0.75f + 1e-5f && lowest (v->points) < 0.5f);
    auto glitch = mo::gesture (mo::Gesture::glitch, all, 0, to, 1, 3);
    if (auto* v = moved (glitch, "Volume")) CHECK (highest (v->points) <= 0.75f + 1e-5f);
    CHECK (moved (glitch, "Coarse") != nullptr && moved (glitch, "WT Pos") != nullptr);
    auto wobble = mo::gesture (mo::Gesture::wobble, all, 0, kPpq * 8, 0.8f, 1);
    if (auto* c = moved (wobble, "Cutoff")) CHECK (crossings (c->points, 0, kPpq * 8, c->points.front().value + 0.01f) >= 14);      // eighth notes
    else CHECK (false);
    // the same dice, the same moves; another throw, another drift
    const auto e1 = mo::gesture (mo::Gesture::evolve, all, 0, to, 1, 5), e2 = mo::gesture (mo::Gesture::evolve, all, 0, to, 1, 5), e3 = mo::gesture (mo::Gesture::evolve, all, 0, to, 1, 6);
    CHECK (e1.size() == e2.size() && ! e1.empty() && e1[0].points.size() == e2[0].points.size() && e1[0].points[3].value == e2[0].points[3].value);
    CHECK (e1[0].points[3].value != e3[0].points[3].value);
    // nothing to move: nothing made
    CHECK (mo::gesture (mo::Gesture::wobble, { all[0] }, 0, to, 1, 1).empty());
    for (int g = 0; g < (int) mo::Gesture::count; ++g)
        for (auto& m : mo::gesture ((mo::Gesture) g, all, 0, to, 1, 9))
        {
            CHECK (! mo::unsafe (m.name));
            for (auto& q : m.points) CHECK (q.value >= 0 && q.value <= 1);
        }
}

TEST ("motion: mutate and morph between two sounds")
{
    const auto all = someControls();
    const auto m1 = mo::mutate (all, 0.5f, 11), m2 = mo::mutate (all, 0.5f, 11);
    CHECK (m1 == m2 && m1.size() == all.size());
    int changed = 0;
    for (size_t i = 0; i < all.size(); ++i)
    {
        if (all[i].role == mo::Role::level || mo::unsafe (all[i].name)) CHECK_EQ (m1[i], all[i].value);
        CHECK (std::abs (m1[i] - all[i].value) <= 0.5f + 1e-5f);
        changed += std::abs (m1[i] - all[i].value) > 0.01f;
    }
    CHECK (changed >= 3);
    std::vector<float> a, b;
    for (auto& c : all) a.push_back (c.value);
    b = a;
    b[1] = 0.9f;      // cutoff
    b[7] = 0.1f;      // wavetable position
    const auto mv = mo::morph (all, a, b, kPpq * 4, kPpq * 12, 0.3f);
    CHECK_EQ ((int) mv.size(), 2);
    for (auto& m : mv)
    {
        CHECK (m.name == "Cutoff" || m.name == "WT Pos");
        const float from = m.name == "Cutoff" ? 0.4f : 0.5f, to = m.name == "Cutoff" ? 0.9f : 0.1f;
        CHECK_NEAR (evaluate (m.points, kPpq * 4), from, 1e-4);
        CHECK_NEAR (evaluate (m.points, kPpq * 12), to, 1e-4);
        CHECK_EQ (m.after, to);      // it stays where the morph ends
    }
}

TEST ("motion: moves into the song, one clip of a control at a time")
{
    auto p = emptyProject();
    const Id t = p.addTrack ("T").id;
    const Target vol { Target::Kind::trackGain, t, 0 };
    const Tick bar = p.barLength();
    mo::Settings s;
    s.shape = mo::Shape::rise;
    s.from = 0;
    s.to = bar * 4;
    s.centre = 0.5f;
    s.depth = 0.2f;
    mo::Move m { vol, "T volume", mo::shape (s), 0.5f };
    const auto lanes = p.lanes.size();
    mo::place (p, m, 0, bar * 4);
    CHECK_EQ (p.lanes.size(), lanes + 1);
    CHECK (p.lanes.back().name == "Motion: T volume");
    int n = 0;
    auto* c = onlyClip (p, vol, &n);
    CHECK (n == 1 && c != nullptr);
    if (c != nullptr)
    {
        CHECK (c->start == 0 && c->length > bar * 4);
        CHECK_NEAR (evaluate (c->points, bar * 2), 0.6f, 1e-3);
        CHECK_NEAR (evaluate (c->points, bar * 4 + 1), 0.5f, 1e-4);      // back where it stood
    }
    // again over the same span: the same clip, its points replaced
    s.depth = 0.4f;
    m.points = mo::shape (s);
    mo::place (p, m, 0, bar * 4);
    c = onlyClip (p, vol, &n);
    CHECK (n == 1 && p.lanes.size() == lanes + 1);
    if (c != nullptr) CHECK_NEAR (evaluate (c->points, bar * 4), 0.9f, 1e-3);
    // over part of it: the old one gives up the overlap, and the new one goes on the same lane
    s.from = bar * 2;
    s.to = bar * 6;
    m.points = mo::shape (s);
    mo::place (p, m, bar * 2, bar * 6);
    onlyClip (p, vol, &n);
    CHECK_EQ (n, 2);
    CHECK_EQ (p.lanes.size(), lanes + 1);
    std::vector<std::pair<Tick, Tick>> spans;
    for (auto& x : p.lanes.back().clips) spans.push_back ({ x.start, x.start + x.length });
    std::sort (spans.begin(), spans.end());
    CHECK (spans.size() == 2 && spans[0].second <= spans[1].first);
    // a long clip of the control already there: spliced into, and what it said after the span goes on
    auto q = emptyProject();
    const Id u = q.addTrack ("U").id;
    const Target pan { Target::Kind::trackPan, u, 0 };
    auto& l = q.addLane ("Pan by hand");
    Clip hand;
    hand.id = q.newId();
    hand.type = ClipType::automation;
    hand.target = pan;
    hand.length = bar * 16;
    hand.points = { { 0, 0.2f, 0 }, { bar * 16, 0.8f, 0 } };
    l.clips.push_back (hand);
    const auto qLanes = q.lanes.size();
    mo::place (q, { pan, "U pan", { { bar * 4, 0.9f, 0 }, { bar * 8, 0.9f, 0 } }, 0.5f }, bar * 4, bar * 8);
    CHECK_EQ (q.lanes.size(), qLanes);
    auto* h = onlyClip (q, pan, &n);
    CHECK (n == 1 && h != nullptr);
    if (h != nullptr)
    {
        CHECK_NEAR (evaluate (h->points, bar * 6), 0.9f, 1e-4);
        CHECK_NEAR (evaluate (h->points, bar * 12), 0.65f, 1e-3);      // the hand-drawn line, after
        CHECK_NEAR (evaluate (h->points, bar * 2), 0.275f, 1e-3);      // and before
    }
    // tempo and clip gain are not Motion's
    const auto before = q.lanes.size();
    mo::place (q, { { Target::Kind::tempo, 0, 0 }, "Tempo", { { 0, 0.5f, 0 } }, 0.5f }, 0, bar);
    CHECK_EQ (q.lanes.size(), before);
    // kept in a song file
    validate (q);
    const auto text = toText (q);
    const auto r = fromText ({ text.toRawUTF8(), text.getNumBytesAsUTF8() });
    CHECK (r.ok && onlyClip (r.project, pan) != nullptr && onlyClip (r.project, pan)->points.size() == h->points.size());
}

TEST ("motion: a pump made by Motion ducks a tone on every beat")
{
    // a steady tone, its track's fader pumped by Motion
    const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-motion-tone.wav");
    {
        juce::AudioBuffer<float> b (2, 48000 * 4);
        for (int i = 0; i < b.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch) b.setSample (ch, i, 0.3f * (float) std::sin (i * 440 * 6.283185307 / 48000));
        f.deleteFile();
        std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), 48000, 2, 24, {}, 0));
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    Bench b;
    auto p = emptyProject();
    p.bpm = 120;      // a beat is 24000 samples
    const Id t = p.addTrack ("T").id;
    p.lanes[0].track = t;
    Clip c;
    c.id = p.newId();
    c.type = ClipType::audio;
    c.length = kPpq * 8;
    c.audio.file = f.getFullPathName();
    c.audio.warp = false;
    c.audio.markers = { { 0, 0 }, { 8, 4 } };
    p.lanes[0].clips.push_back (c);
    const auto controls = std::vector<mo::Control> { mo::control ({ Target::Kind::trackGain, t, 0 }, "Volume", "T", gainToFader (1)) };
    const auto moves = mo::gesture (mo::Gesture::pump, controls, 0, kPpq * 8, 1, 1);
    CHECK_EQ ((int) moves.size(), 1);
    for (auto& m : moves) mo::place (p, m, 0, kPpq * 8);
    validate (p);
    b.engine.assets.loadNow (f.getFullPathName());
    b.engine.sync (p);
    b.engine.play();
    const auto out = b.run (48000 * 3);
    for (int beat = 1; beat < 5; ++beat)
    {
        const int at = beat * 24000;
        const float dip = out.getMagnitude (0, at + 200, 1200), back = out.getMagnitude (0, at + 19000, 2400);
        CHECK (back > 0.25f && dip < back * 0.6f);
        if (! (dip < back * 0.6f)) std::printf ("    beat %d: dip %.3f, back %.3f\n", beat, dip, back);
    }
}
