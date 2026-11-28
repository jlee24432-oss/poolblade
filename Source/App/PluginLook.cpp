#include "App/PluginLook.h"
#include <cmath>

namespace lb
{
PlugGroupInfo groupInfo (PlugGroup g)
{
    // the colours as they were made; each is brought into the theme in use when it is asked for
    static const PlugGroupInfo all[] = {
        { "Song makers", "Songs", "Tools that write parts or whole songs for you", juce::Colour (0xffff2e97), "star" },
        { "Synths", "Synths", "Instruments that make sound from scratch", juce::Colour (0xffa66bff), "sine" },
        { "Drums & beats", "Drums", "Drum machines and beat makers", juce::Colour (0xffff7a1a), "drum" },
        { "Samples & loops", "Samples", "Play, chop and find recorded sounds", juce::Colour (0xffffc400), "waveform" },
        { "EQ & filters", "EQ", "Shape the tone: cut, boost and sweep", juce::Colour (0xff00c8ff), "eqCurve" },
        { "Dynamics", "Dynamics", "Control loudness and punch: compressors and limiters", juce::Colour (0xff3ddc84), "squash" },
        { "Reverb & delay", "Space", "Rooms, echoes and space around a sound", juce::Colour (0xff5b8cff), "spiral" },
        { "Drive & warmth", "Drive", "Distortion, saturation and grit", juce::Colour (0xffff4747), "flame" },
        { "Movement", "Motion", "Chorus, flanger, phaser and tremolo: sounds that move", juce::Colour (0xff00e0c0), "doubleWave" },
        { "Glitch & rhythm", "Glitch", "Stutters, repeats, slices and grains", juce::Colour (0xffd4ef1f), "stutter" },
        { "Voice & pitch", "Voice", "For singing: tuning, pitch and vocal chains", juce::Colour (0xfff07bff), "mic" },
        { "All-in-one", "Multi", "Racks and chains with many effects inside", juce::Colour (0xffc9d4dc), "chain" },
        { "Tools", "Tools", "Helpers: meters, listeners, links and utilities", juce::Colour (0xff8c9aa6), "radar" },
    };
    auto info = all[juce::jlimit (0, (int) PlugGroup::count - 1, (int) g)];
    info.colour = col::themed (info.colour);
    return info;
}

namespace
{
PlugLook make (PlugGroup g, const char* glyph, const juce::String& d)
{
    PlugLook l;
    l.group = g;
    l.glyph = glyph;
    l.description = d;
    return l;
}

struct Known
{
    const char* name;
    PlugGroup group;
    const char* glyph;
    const char* description;
};

// the ones on this computer, in plain words
const std::vector<Known>& known()
{
    using G = PlugGroup;
    static const std::vector<Known> k {
        // Homebrew: Loopblade's own
        { "AC3D", G::synths, "drop", "Acid bass line synth with its own step sequencer. Squelchy filter, slides and accents; can follow the song's key." },
        { "BEAT-8", G::drums, "steps", "Eight-voice drum machine with a step sequencer. Drag its pattern out as MIDI." },
        { "GRAIN-6", G::samples, "grains", "Granular sampler: drop in any sound and play it as clouds of tiny grains on six voices." },
        { "PUNCH-12", G::drums, "pads12", "Twelve-pad sampler for chopping and playing hits. Send any sound in Loopblade straight to a pad." },
        { "SCRAPCAT", G::songMakers, "cat", "Chord instrument: one key plays a whole chord, with strums, styles and a song ripper." },
        { "TRIVET", G::allInOne, "trivet", "EQ, compressor and reverb in one, with a one-click setting that listens and sets them for you." },
        { "VOICE-4", G::voice, "mic", "Vocal chain: pitch tracking, correction, effects and a looper for your voice." },
        // others
        { "Analog Lab V", G::synths, "keys", "Arturia's library of classic synth and keyboard sounds, all in one browser of presets." },
        { "BEAM", G::allInOne, "beam", "Lunacy Audio's creative multi-effect: filters, delays, reverbs, grains and drive chained together." },
        { "BEAM Bismuth", G::drive, "crystal", "Digital crunch from Lunacy BEAM: lo-fi, crushed and glittery." },
        { "BEAM Filter", G::eqFilter, "lowpass", "Filter from Lunacy BEAM, for sweeps and tone shaping." },
        { "BEAM Grains", G::glitch, "sparkle", "Granular effect from Lunacy BEAM: breaks a sound into tiny pieces and scatters them." },
        { "BEAM Haze", G::movement, "haze", "Blurry, moving haze from Lunacy BEAM, for soft width and wobble." },
        { "BEAM Space", G::space, "planet", "Reverb from Lunacy BEAM: from small rooms to huge spaces." },
        { "BEAM Taps", G::space, "taps", "Multi-tap delay from Lunacy BEAM: many echoes at once, in rhythm." },
        { "BEAM Time", G::space, "clock", "Delay from Lunacy BEAM, synced to the song's tempo." },
        { "BEAM Volt", G::drive, "bolt", "Distortion from Lunacy BEAM: adds heat, bite and power." },
        { "DJMFilter", G::eqFilter, "knob", "Xfer's one-knob DJ filter: turn left for low-pass, right for high-pass." },
        { "Groove Generator", G::songMakers, "dice", "From CRACKD Records: an instrument made for coming up with grooves." },
        { "Klimper Main", G::tools, "hub", "Works with the Klimper app. Main goes on the master track." },
        { "Klimper Track", G::tools, "node", "Works with the Klimper app. Put Track on each track the app should hear." },
        { "Loopcloud", G::samples, "cloud", "Loopmasters' sample library, linked to the Loopcloud app: find loops that fit your song." },
        { "Loopcloud Drum", G::drums, "cloudDrum", "Drum kit player for sounds from your Loopcloud library." },
        { "Loopcloud Play", G::samples, "cloudPlay", "Instrument that plays sounds and presets from Loopcloud." },
        { "Loopcloud Sounds", G::samples, "cloudWave", "Sounds from your Loopcloud library, played as an instrument." },
        { "noteGRABBER2", G::tools, "magnet", "Navie D's audio-to-MIDI catcher: turns what it hears into notes." },
        { "OTT", G::dynamics, "ott", "Xfer's three-band squash, up and down at once: the loud, bright, in-your-face sound." },
        { "Serato Hex FX", G::glitch, "hex", "Serato's DJ performance effects." },
        { "Serato Sample", G::samples, "scissors", "Serato's sample chopper: finds the hits in a song and puts them on pads, in your key and tempo." },
        { "Serum 2", G::synths, "wavetable", "Xfer's wavetable synth: draw, warp and morph waves for any sound, from basses to pads." },
        { "Serum 2 FX", G::allInOne, "chain", "Serum 2's whole effects rack on its own, for any track." },
        { "Splice INSTRUMENT", G::synths, "hexWave", "Splice's preset instrument: ready-made sounds to play." },
        { "Splice Sounds", G::samples, "rings", "Browse and play Splice samples inside your song." },
        { "Splice Sounds Listener", G::tools, "radar", "Lets Splice hear your track so it can suggest sounds that fit." },
        { "Stutter Master 2 Beat Repeater", G::glitch, "stutter", "Beat repeater from Vox Samples: catches bits of a beat and stutters them in time." },
        { "Vital", G::synths, "heartbeat", "Free wavetable synth with spectral warping and lots of modulation." },
    };
    return k;
}

bool has (const juce::String& hay, const char* word)
{
    return hay.containsIgnoreCase (word);
}
}

PlugLook lookFor (const juce::String& name, const juce::String& maker, const juce::String& category, bool instrument)
{
    for (auto& k : known())
        if (name.equalsIgnoreCase (k.name)) return make (k.group, k.glyph, k.description);
    // from what it says about itself
    const auto all = name + " " + category;
    const auto by = maker.isNotEmpty() ? " by " + maker : juce::String();
    using G = PlugGroup;
    if (instrument)
    {
        if (has (all, "drum") || has (all, "beat") || has (all, "percussion")) return make (G::drums, "drum", "Drum instrument" + by + ".");
        if (has (all, "sampler") || has (all, "sample") || has (all, "loop")) return make (G::samples, "waveform", "Sample instrument" + by + ".");
        if (has (all, "generat") || has (all, "chord") || has (all, "arp")) return make (G::songMakers, "star", "Pattern and chord maker" + by + ".");
        return make (G::synths, "sine", "Instrument" + by + ".");
    }
    if (has (all, "analy") || has (all, "meter") || has (all, "tool") || has (all, "utility")) return make (G::tools, "radar", "Helper" + by + ".");
    if (has (all, "pitch") || has (all, "vocal") || has (all, "voice") || has (all, "tune")) return make (G::voice, "mic", "Voice and pitch effect" + by + ".");
    if (has (all, "reverb") || has (all, "delay") || has (all, "echo") || has (all, "room")) return make (G::space, "spiral", "Reverb or delay" + by + ".");
    if (has (all, "dynamics") || has (all, "compress") || has (all, "limit") || has (all, "gate")) return make (G::dynamics, "squash", "Dynamics" + by + ": compression and level.");
    if (has (all, "distort") || has (all, "saturat") || has (all, "drive") || has (all, "crush")) return make (G::drive, "flame", "Drive and distortion" + by + ".");
    if (has (all, "chorus") || has (all, "flang") || has (all, "phase") || has (all, "modulation") || has (all, "trem"))
        return make (G::movement, "doubleWave", "Modulation effect" + by + ".");
    if (has (all, "eq") || has (all, "filter")) return make (G::eqFilter, "eqCurve", "EQ or filter" + by + ".");
    if (has (all, "stutter") || has (all, "glitch") || has (all, "repeat") || has (all, "gran")) return make (G::glitch, "stutter", "Glitch and rhythm effect" + by + ".");
    return make (G::allInOne, "chain", "Effect" + by + ".");
}

PlugLook lookFor (DeviceKind k)
{
    using G = PlugGroup;
    const juce::String b = kindInfo (k).blurb;
    switch (k)
    {
        case DeviceKind::sampler: return make (G::samples, "waveform", "Loopblade's sampler. " + b + ".");
        case DeviceKind::drums: return make (G::drums, "drum", "Loopblade's drum voice. " + b + ": kick, snare, hats and more.");
        case DeviceKind::synth: return make (G::synths, "sine", "Loopblade's simple synth. " + b + ".");
        case DeviceKind::slicer: return make (G::samples, "slices", b + ". Good for chopping breaks.");
        case DeviceKind::growl: return make (G::synths, "teeth", b + ".");
        case DeviceKind::loom: return make (G::synths, "threads", b + ".");
        case DeviceKind::eq: return make (G::eqFilter, "eqCurve", "EQ. " + b + ".");
        case DeviceKind::filter: return make (G::eqFilter, "bandpass", b + ".");
        case DeviceKind::wah: return make (G::eqFilter, "wah", "Wah pedal. " + b + ".");
        case DeviceKind::poise: return make (G::eqFilter, "balance", b + ".");
        case DeviceKind::compressor: return make (G::dynamics, "squash", "Compressor. " + b + ": evens out loud and quiet.");
        case DeviceKind::limiter: return make (G::dynamics, "ceiling", b + ". Keeps the master from going over.");
        case DeviceKind::squeezer: return make (G::dynamics, "clamp", b + ".");
        case DeviceKind::deesser: return make (G::voice, "sCut", b + ".");
        case DeviceKind::ember: return make (G::dynamics, "ember", b + ".");
        case DeviceKind::spark: return make (G::dynamics, "spark", b + ".");
        case DeviceKind::snap: return make (G::dynamics, "snap", b + ": make hits punchier or softer.");
        case DeviceKind::strata: return make (G::dynamics, "layers", b + ".");
        case DeviceKind::reverb: return make (G::space, "spiral", "Reverb. " + b + ".");
        case DeviceKind::delay: return make (G::space, "echoes", b + ".");
        case DeviceKind::vast: return make (G::space, "mountain", b + ".");
        case DeviceKind::drift: return make (G::space, "driftWave", b + ".");
        case DeviceKind::amp: return make (G::drive, "amp", b + ".");
        case DeviceKind::overdrive: return make (G::drive, "flame", "Pedal. " + b + ".");
        case DeviceKind::distortion: return make (G::drive, "zigzag", "Pedal. " + b + ".");
        case DeviceKind::fuzz: return make (G::drive, "fuzz", "Pedal. " + b + ".");
        case DeviceKind::cinder: return make (G::drive, "bands3", b + ".");
        case DeviceKind::chorus: return make (G::movement, "doubleWave", "Pedal. " + b + ".");
        case DeviceKind::flanger: return make (G::movement, "comb", "Pedal. " + b + ".");
        case DeviceKind::phaser: return make (G::movement, "phase", "Pedal. " + b + ".");
        case DeviceKind::tremolo: return make (G::movement, "tremolo", "Pedal. " + b + ".");
        case DeviceKind::octaver: return make (G::voice, "octave", "Pedal. " + b + ".");
        case DeviceKind::tune: return make (G::voice, "fork", b + ". Loopblade's own auto tune.");
        case DeviceKind::looper: return make (G::glitch, "loop", b + ".");
        case DeviceKind::beatRepeat: return make (G::glitch, "repeat", b + ".");
        case DeviceKind::pulse: return make (G::glitch, "gate", b + ".");
        case DeviceKind::core: return make (G::allInOne, "core", "FX CORE: " + juce::String (b).fromFirstOccurrenceOf (": ", false, false) + ", from your Homebrew SCRAPCAT.");
        case DeviceKind::utility: return make (G::tools, "utility", b + ".");
        case DeviceKind::rack:
            return make (G::allInOne, "chain", "Rack: up to eight chains of this track's effects side by side, and eight macros that each move any controls. Put an effect in from its ... menu.");
        case DeviceKind::serrated:
            return make (G::synths, "serrated", "Loopblade's big synth: three wavetable oscillators, unison, warps, two filters, eight LFOs and a 32-slot matrix, with a sixteen-layer rave generator inside. Opens on its own blade.");
        default: return make (G::tools, "dot", b);
    }
}

PlugLook lookForTool (const juce::String& name)
{
    if (name == "Dubstep") return make (PlugGroup::songMakers, "wobble", "Loopblade's Dubstep maker: growling bass ideas and drops in your key, then a whole song built from them.");
    return make (PlugGroup::songMakers, "houseNote", "Loopblade's House maker: chords, bass and drums that go together. It listens to your song and fills its gaps.");
}

juce::StringArray allGlyphs()
{
    return { "star", "sine", "drum", "waveform", "eqCurve", "squash", "spiral", "flame", "doubleWave", "stutter", "mic", "chain", "radar", "drop", "steps", "grains", "pads12", "cat",
             "trivet", "keys", "beam", "crystal", "lowpass", "sparkle", "haze", "planet", "taps", "clock", "bolt", "knob", "dice", "hub", "node", "cloud", "cloudDrum",
             "cloudPlay", "cloudWave", "magnet", "ott", "hex", "scissors", "wavetable", "hexWave", "rings", "heartbeat", "slices", "teeth", "threads", "bandpass", "wah",
             "balance", "ceiling", "clamp", "sCut", "ember", "spark", "snap", "layers", "echoes", "mountain", "driftWave", "amp", "zigzag", "fuzz", "bands3", "comb", "phase",
             "tremolo", "octave", "fork", "loop", "repeat", "gate", "core", "utility", "wobble", "houseNote", "serrated" };
}

void drawGlyph (juce::Graphics& g, const juce::String& id, juce::Rectangle<float> area, juce::Colour c)
{
    const float s = std::min (area.getWidth(), area.getHeight());
    const auto r = area.withSizeKeepingCentre (s, s);
    const auto P = [&] (float x, float y) { return juce::Point<float> (r.getX() + x * s, r.getY() + y * s); };
    const float w = std::max (1.3f, s * 0.08f);
    const juce::PathStrokeType line (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    const juce::PathStrokeType thin (w * 0.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (c);
    const auto polyPath = [&] (std::initializer_list<juce::Point<float>> pts, bool closed)
    {
        juce::Path p;
        bool first = true;
        for (auto q : pts)
        {
            first ? p.startNewSubPath (P (q.x, q.y)) : p.lineTo (P (q.x, q.y));
            first = false;
        }
        if (closed) p.closeSubPath();
        return p;
    };
    const auto stroke = [&] (std::initializer_list<juce::Point<float>> pts, bool closed = false) { g.strokePath (polyPath (pts, closed), line); };
    const auto fill = [&] (std::initializer_list<juce::Point<float>> pts) { g.fillPath (polyPath (pts, true)); };
    const auto ln = [&] (float x1, float y1, float x2, float y2) { g.drawLine ({ P (x1, y1), P (x2, y2) }, w); };
    const auto dot = [&] (float x, float y, float rad) { g.fillEllipse (juce::Rectangle<float> (rad * 2 * s, rad * 2 * s).withCentre (P (x, y))); };
    const auto ring = [&] (float x, float y, float rad) { g.drawEllipse (juce::Rectangle<float> (rad * 2 * s, rad * 2 * s).withCentre (P (x, y)), w); };
    const auto box = [&] (float x, float y, float bw, float bh, bool filled, float corner = 0.06f)
    {
        const juce::Rectangle<float> b (r.getX() + x * s, r.getY() + y * s, bw * s, bh * s);
        if (filled)
            g.fillRoundedRectangle (b, corner * s);
        else
            g.drawRoundedRectangle (b, corner * s, w);
    };
    const auto arc = [&] (float x, float y, float rad, float a0, float a1, const juce::PathStrokeType& st)
    {
        juce::Path p;
        p.addCentredArc (P (x, y).x, P (x, y).y, rad * s, rad * s, 0, a0, a1, true);
        g.strokePath (p, st);
    };
    // y = yc + amp(t) * sin, from x0 to x1
    const auto wave = [&] (float x0, float x1, float yc, std::function<float (float)> amp, float cycles, float phase, const juce::PathStrokeType& st)
    {
        juce::Path p;
        const int n = 48;
        for (int i = 0; i <= n; ++i)
        {
            const float t = (float) i / n;
            const auto q = P (x0 + (x1 - x0) * t, yc - amp (t) * std::sin (phase + t * cycles * juce::MathConstants<float>::twoPi));
            i == 0 ? p.startNewSubPath (q) : p.lineTo (q);
        }
        g.strokePath (p, st);
    };
    const auto flat = [] (float a) { return [a] (float) { return a; }; };
    const auto cloudTop = [&]
    {
        dot (0.34f, 0.36f, 0.15f);
        dot (0.54f, 0.28f, 0.19f);
        dot (0.72f, 0.38f, 0.13f);
        box (0.19f, 0.36f, 0.66f, 0.16f, true, 0.08f);
    };
    const auto hexagon = [&] (float cx, float cy, float rad, bool filled)
    {
        juce::Path p;
        for (int i = 0; i < 6; ++i)
        {
            const float a = juce::MathConstants<float>::pi / 3 * (float) i + juce::MathConstants<float>::pi / 6;
            const auto q = P (cx + rad * std::cos (a), cy + rad * std::sin (a));
            i == 0 ? p.startNewSubPath (q) : p.lineTo (q);
        }
        p.closeSubPath();
        filled ? g.fillPath (p) : g.strokePath (p, line);
    };
    const float pi = juce::MathConstants<float>::pi;

    if (id == "star" || id == "mic" || id == "loop" || id == "note" || id == "sliders")
        drawIcon (g, id == "star" ? Icon::star : id == "mic" ? Icon::mic : id == "loop" ? Icon::loop : id == "note" ? Icon::note : Icon::sliders, r.reduced (s * 0.06f), c);
    else if (id == "sine")
        wave (0.1f, 0.9f, 0.5f, flat (0.26f), 1, 0, line);
    else if (id == "wavetable")
    {
        g.setColour (c.withMultipliedAlpha (0.45f));
        wave (0.28f, 0.92f, 0.3f, flat (0.1f), 2, 0, thin);
        g.setColour (c.withMultipliedAlpha (0.7f));
        wave (0.18f, 0.84f, 0.48f, flat (0.12f), 2, 0, thin);
        g.setColour (c);
        stroke ({ { 0.08f, 0.82f }, { 0.25f, 0.58f }, { 0.25f, 0.82f }, { 0.42f, 0.58f }, { 0.42f, 0.82f }, { 0.59f, 0.58f }, { 0.59f, 0.82f }, { 0.76f, 0.6f } });
    }
    else if (id == "drop")
    {
        juce::Path p;
        p.startNewSubPath (P (0.5f, 0.08f));
        p.cubicTo (P (0.62f, 0.3f), P (0.82f, 0.46f), P (0.8f, 0.64f));
        p.cubicTo (P (0.78f, 0.86f), P (0.6f, 0.94f), P (0.5f, 0.94f));
        p.cubicTo (P (0.4f, 0.94f), P (0.22f, 0.86f), P (0.2f, 0.64f));
        p.cubicTo (P (0.18f, 0.46f), P (0.38f, 0.3f), P (0.5f, 0.08f));
        g.strokePath (p, line);
        wave (0.3f, 0.7f, 0.66f, flat (0.07f), 1.5f, 0, thin);
    }
    else if (id == "steps")
        for (int i = 0; i < 8; ++i) box (0.1f + 0.21f * (float) (i % 4), 0.26f + 0.27f * (float) (i / 4), 0.16f, 0.2f, i == 0 || i == 3 || i == 5 || i == 6);
    else if (id == "grains")
    {
        const float d[][3] = { { 0.2f, 0.3f, 0.07f }, { 0.42f, 0.2f, 0.05f }, { 0.66f, 0.28f, 0.09f }, { 0.3f, 0.55f, 0.1f }, { 0.55f, 0.5f, 0.06f }, { 0.8f, 0.55f, 0.05f },
                               { 0.2f, 0.8f, 0.05f }, { 0.48f, 0.78f, 0.08f }, { 0.75f, 0.8f, 0.07f } };
        for (auto& q : d) dot (q[0], q[1], q[2]);
    }
    else if (id == "pads12")
        for (int i = 0; i < 12; ++i) box (0.12f + 0.2f * (float) (i % 4), 0.2f + 0.21f * (float) (i / 4), 0.15f, 0.16f, i == 6, 0.03f);
    else if (id == "cat")
    {
        fill ({ { 0.2f, 0.42f }, { 0.22f, 0.1f }, { 0.42f, 0.28f } });
        fill ({ { 0.8f, 0.42f }, { 0.78f, 0.1f }, { 0.58f, 0.28f } });
        ring (0.5f, 0.56f, 0.3f);
        dot (0.39f, 0.52f, 0.045f);
        dot (0.61f, 0.52f, 0.045f);
        fill ({ { 0.46f, 0.63f }, { 0.54f, 0.63f }, { 0.5f, 0.68f } });
        g.strokePath (polyPath ({ { 0.02f, 0.6f }, { 0.3f, 0.64f } }, false), thin);
        g.strokePath (polyPath ({ { 0.98f, 0.6f }, { 0.7f, 0.64f } }, false), thin);
        g.strokePath (polyPath ({ { 0.04f, 0.74f }, { 0.3f, 0.7f } }, false), thin);
        g.strokePath (polyPath ({ { 0.96f, 0.74f }, { 0.7f, 0.7f } }, false), thin);
    }
    else if (id == "trivet")
    {
        ln (0.12f, 0.3f, 0.88f, 0.3f);
        ln (0.22f, 0.3f, 0.12f, 0.88f);
        ln (0.5f, 0.3f, 0.5f, 0.88f);
        ln (0.78f, 0.3f, 0.88f, 0.88f);
        dot (0.5f, 0.16f, 0.07f);
    }
    else if (id == "keys")
    {
        box (0.08f, 0.22f, 0.84f, 0.56f, false, 0.04f);
        for (int i = 1; i < 5; ++i) ln (0.08f + 0.168f * (float) i, 0.5f, 0.08f + 0.168f * (float) i, 0.78f);
        for (float x : { 0.2f, 0.37f, 0.71f }) box (x, 0.22f, 0.1f, 0.3f, true, 0.01f);
    }
    else if (id == "beam")
    {
        dot (0.14f, 0.5f, 0.09f);
        for (float y : { 0.12f, 0.31f, 0.5f, 0.69f, 0.88f }) ln (0.26f, 0.5f + (y - 0.5f) * 0.25f, 0.92f, y);
    }
    else if (id == "crystal")
    {
        stroke ({ { 0.1f, 0.9f }, { 0.1f, 0.1f }, { 0.9f, 0.1f }, { 0.9f, 0.9f }, { 0.26f, 0.9f }, { 0.26f, 0.26f }, { 0.74f, 0.26f }, { 0.74f, 0.74f }, { 0.42f, 0.74f },
                  { 0.42f, 0.42f }, { 0.58f, 0.42f }, { 0.58f, 0.58f } });
    }
    else if (id == "lowpass" || id == "bandpass")
    {
        juce::Path p;
        if (id == "lowpass")
        {
            p.startNewSubPath (P (0.06f, 0.42f));
            p.lineTo (P (0.5f, 0.42f));
            p.quadraticTo (P (0.62f, 0.3f), P (0.68f, 0.5f));
            p.quadraticTo (P (0.76f, 0.82f), P (0.94f, 0.86f));
        }
        else
        {
            p.startNewSubPath (P (0.06f, 0.86f));
            p.quadraticTo (P (0.32f, 0.84f), P (0.4f, 0.5f));
            p.quadraticTo (P (0.5f, 0.12f), P (0.6f, 0.5f));
            p.quadraticTo (P (0.68f, 0.84f), P (0.94f, 0.86f));
        }
        g.strokePath (p, line);
        g.setColour (c.withMultipliedAlpha (0.5f));
        g.strokePath (polyPath ({ { 0.06f, 0.94f }, { 0.94f, 0.94f } }, false), thin);
    }
    else if (id == "eqCurve")
    {
        juce::Path p;
        p.startNewSubPath (P (0.05f, 0.6f));
        p.cubicTo (P (0.2f, 0.6f), P (0.25f, 0.22f), P (0.38f, 0.22f));
        p.cubicTo (P (0.5f, 0.22f), P (0.52f, 0.76f), P (0.66f, 0.76f));
        p.cubicTo (P (0.78f, 0.76f), P (0.82f, 0.45f), P (0.95f, 0.45f));
        g.strokePath (p, line);
        dot (0.38f, 0.22f, 0.07f);
        dot (0.66f, 0.76f, 0.07f);
    }
    else if (id == "knob")
    {
        ring (0.5f, 0.55f, 0.27f);
        ln (0.5f, 0.55f, 0.66f, 0.36f);
        arc (0.5f, 0.55f, 0.42f, -pi * 0.75f, pi * 0.75f, thin);
        dot (0.15f, 0.84f, 0.05f);
        dot (0.85f, 0.84f, 0.05f);
    }
    else if (id == "sparkle" || id == "spark")
    {
        const auto star4 = [&] (float cx, float cy, float rad)
        {
            const float k = rad * 0.28f;
            fill ({ { cx, cy - rad }, { cx + k, cy - k }, { cx + rad, cy }, { cx + k, cy + k }, { cx, cy + rad }, { cx - k, cy + k }, { cx - rad, cy }, { cx - k, cy - k } });
        };
        if (id == "spark")
        {
            star4 (0.44f, 0.54f, 0.4f);
            star4 (0.8f, 0.2f, 0.16f);
        }
        else
        {
            star4 (0.32f, 0.36f, 0.24f);
            star4 (0.7f, 0.66f, 0.2f);
            star4 (0.76f, 0.22f, 0.1f);
            star4 (0.24f, 0.8f, 0.08f);
        }
    }
    else if (id == "haze")
    {
        for (int i = 0; i < 3; ++i)
        {
            g.setColour (c.withMultipliedAlpha (1.0f - 0.25f * (float) i));
            wave (0.08f, 0.92f, 0.3f + 0.2f * (float) i, flat (0.06f), 2, (float) i, line);
        }
    }
    else if (id == "planet")
    {
        dot (0.5f, 0.5f, 0.24f);
        g.saveState();
        g.addTransform (juce::AffineTransform::rotation (-0.4f, P (0.5f, 0.5f).x, P (0.5f, 0.5f).y));
        g.drawEllipse (juce::Rectangle<float> (0.92f * s, 0.3f * s).withCentre (P (0.5f, 0.5f)), w * 0.8f);
        g.restoreState();
    }
    else if (id == "taps")
    {
        dot (0.16f, 0.5f, 0.12f);
        g.setColour (c.withMultipliedAlpha (0.8f));
        dot (0.43f, 0.5f, 0.095f);
        g.setColour (c.withMultipliedAlpha (0.6f));
        dot (0.65f, 0.5f, 0.07f);
        g.setColour (c.withMultipliedAlpha (0.4f));
        dot (0.84f, 0.5f, 0.05f);
    }
    else if (id == "clock")
    {
        ring (0.5f, 0.52f, 0.38f);
        ln (0.5f, 0.52f, 0.5f, 0.28f);
        ln (0.5f, 0.52f, 0.68f, 0.62f);
    }
    else if (id == "bolt")
        fill ({ { 0.58f, 0.04f }, { 0.2f, 0.56f }, { 0.46f, 0.56f }, { 0.38f, 0.96f }, { 0.8f, 0.4f }, { 0.54f, 0.4f } });
    else if (id == "dice")
    {
        box (0.14f, 0.14f, 0.72f, 0.72f, false, 0.14f);
        dot (0.32f, 0.32f, 0.065f);
        dot (0.5f, 0.5f, 0.065f);
        dot (0.68f, 0.68f, 0.065f);
        dot (0.68f, 0.32f, 0.065f);
        dot (0.32f, 0.68f, 0.065f);
    }
    else if (id == "hub")
    {
        dot (0.5f, 0.5f, 0.14f);
        for (auto q : { juce::Point<float> (0.16f, 0.2f), { 0.84f, 0.24f }, { 0.5f, 0.9f } })
        {
            ln (0.5f, 0.5f, q.x, q.y);
            ring (q.x, q.y, 0.08f);
        }
    }
    else if (id == "node")
    {
        ring (0.3f, 0.66f, 0.16f);
        ln (0.42f, 0.55f, 0.66f, 0.32f);
        dot (0.74f, 0.26f, 0.12f);
    }
    else if (id.startsWith ("cloud"))
    {
        cloudTop();
        if (id == "cloud")
            for (float x : { 0.32f, 0.52f, 0.72f }) ln (x, 0.64f, x - 0.06f, 0.88f);
        else if (id == "cloudDrum")
        {
            box (0.3f, 0.66f, 0.4f, 0.22f, false, 0.03f);
            ln (0.3f, 0.66f, 0.7f, 0.66f);
        }
        else if (id == "cloudPlay")
            fill ({ { 0.4f, 0.62f }, { 0.64f, 0.77f }, { 0.4f, 0.92f } });
        else
            wave (0.16f, 0.84f, 0.77f, flat (0.08f), 2, 0, line);
    }
    else if (id == "magnet")
    {
        juce::Path p;
        p.startNewSubPath (P (0.24f, 0.12f));
        p.lineTo (P (0.24f, 0.56f));
        p.addCentredArc (P (0.5f, 0.56f).x, P (0.5f, 0.56f).y, 0.26f * s, 0.26f * s, 0, -pi / 2, pi / 2, false);
        p.lineTo (P (0.76f, 0.12f));
        g.strokePath (p, juce::PathStrokeType (w * 1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        box (0.14f, 0.08f, 0.2f, 0.1f, true, 0.02f);
        box (0.66f, 0.08f, 0.2f, 0.1f, true, 0.02f);
    }
    else if (id == "ott")
    {
        g.setColour (c.withMultipliedAlpha (0.5f));
        g.strokePath (polyPath ({ { 0.04f, 0.5f }, { 0.96f, 0.5f } }, false), thin);
        g.setColour (c);
        for (float x : { 0.2f, 0.5f, 0.8f })
        {
            stroke ({ { x, 0.08f }, { x, 0.36f } });
            fill ({ { x - 0.08f, 0.32f }, { x + 0.08f, 0.32f }, { x, 0.44f } });
            stroke ({ { x, 0.92f }, { x, 0.64f } });
            fill ({ { x - 0.08f, 0.68f }, { x + 0.08f, 0.68f }, { x, 0.56f } });
        }
    }
    else if (id == "hex")
    {
        hexagon (0.5f, 0.5f, 0.4f, false);
        hexagon (0.5f, 0.5f, 0.16f, true);
    }
    else if (id == "scissors")
    {
        ring (0.28f, 0.74f, 0.13f);
        ring (0.72f, 0.74f, 0.13f);
        ln (0.36f, 0.64f, 0.74f, 0.1f);
        ln (0.64f, 0.64f, 0.26f, 0.1f);
    }
    else if (id == "hexWave")
    {
        hexagon (0.5f, 0.5f, 0.42f, false);
        wave (0.28f, 0.72f, 0.5f, flat (0.12f), 1, 0, thin);
    }
    else if (id == "rings")
    {
        ring (0.37f, 0.5f, 0.24f);
        ring (0.63f, 0.5f, 0.24f);
    }
    else if (id == "heartbeat")
        stroke ({ { 0.04f, 0.56f }, { 0.28f, 0.56f }, { 0.38f, 0.3f }, { 0.5f, 0.86f }, { 0.6f, 0.14f }, { 0.7f, 0.56f }, { 0.96f, 0.56f } });
    else if (id == "slices")
    {
        for (int i = 0; i < 4; ++i)
        {
            const float h = i % 2 == 0 ? 0.5f : 0.34f;
            box (0.08f + 0.22f * (float) i, 0.5f - h / 2, 0.16f, h, true, 0.02f);
        }
    }
    else if (id == "waveform")
    {
        const float h[] = { 0.18f, 0.42f, 0.7f, 0.5f, 0.82f, 0.36f, 0.56f, 0.24f };
        for (int i = 0; i < 8; ++i) ln (0.12f + 0.108f * (float) i, 0.5f - h[i] / 2, 0.12f + 0.108f * (float) i, 0.5f + h[i] / 2);
    }
    else if (id == "drum")
    {
        g.drawEllipse (juce::Rectangle<float> (0.7f * s, 0.24f * s).withCentre (P (0.5f, 0.42f)), w);
        ln (0.15f, 0.42f, 0.15f, 0.76f);
        ln (0.85f, 0.42f, 0.85f, 0.76f);
        arc (0.5f, 0.76f, 0.35f, pi * 0.5f, pi * 1.5f, line);
        ln (0.2f, 0.06f, 0.44f, 0.36f);
        ln (0.8f, 0.06f, 0.56f, 0.36f);
    }
    else if (id == "teeth")
    {
        stroke ({ { 0.06f, 0.2f }, { 0.2f, 0.46f }, { 0.34f, 0.2f }, { 0.5f, 0.46f }, { 0.66f, 0.2f }, { 0.8f, 0.46f }, { 0.94f, 0.2f } });
        stroke ({ { 0.06f, 0.82f }, { 0.2f, 0.56f }, { 0.34f, 0.82f }, { 0.5f, 0.56f }, { 0.66f, 0.82f }, { 0.8f, 0.56f }, { 0.94f, 0.82f } });
    }
    else if (id == "threads")
    {
        wave (0.06f, 0.94f, 0.5f, flat (0.26f), 1.5f, 0, line);
        g.setColour (c.withMultipliedAlpha (0.6f));
        wave (0.06f, 0.94f, 0.5f, flat (0.26f), 1.5f, pi, line);
    }
    else if (id == "wah")
    {
        fill ({ { 0.1f, 0.84f }, { 0.9f, 0.84f }, { 0.9f, 0.74f }, { 0.1f, 0.74f } });
        stroke ({ { 0.16f, 0.66f }, { 0.86f, 0.32f }, { 0.88f, 0.42f }, { 0.2f, 0.72f } }, true);
        dot (0.5f, 0.58f, 0.06f);
    }
    else if (id == "balance")
    {
        ln (0.5f, 0.2f, 0.5f, 0.86f);
        ln (0.3f, 0.86f, 0.7f, 0.86f);
        ln (0.14f, 0.24f, 0.86f, 0.24f);
        arc (0.2f, 0.42f, 0.14f, pi * 0.5f, pi * 1.5f, line);
        arc (0.8f, 0.42f, 0.14f, pi * 0.5f, pi * 1.5f, line);
        ln (0.2f, 0.24f, 0.06f, 0.42f);
        ln (0.2f, 0.24f, 0.34f, 0.42f);
        ln (0.8f, 0.24f, 0.66f, 0.42f);
        ln (0.8f, 0.24f, 0.94f, 0.42f);
    }
    else if (id == "ceiling")
    {
        ln (0.06f, 0.24f, 0.94f, 0.24f);
        stroke ({ { 0.06f, 0.7f }, { 0.18f, 0.32f }, { 0.3f, 0.32f }, { 0.4f, 0.8f }, { 0.52f, 0.32f }, { 0.66f, 0.32f }, { 0.76f, 0.76f }, { 0.94f, 0.5f } });
    }
    else if (id == "squash" || id == "clamp")
    {
        if (id == "clamp")
        {
            g.drawEllipse (juce::Rectangle<float> (0.6f * s, 0.24f * s).withCentre (P (0.5f, 0.5f)), w);
            box (0.12f, 0.16f, 0.76f, 0.1f, true, 0.02f);
            box (0.12f, 0.74f, 0.76f, 0.1f, true, 0.02f);
            ln (0.5f, 0.04f, 0.5f, 0.16f);
            ln (0.5f, 0.84f, 0.5f, 0.96f);
        }
        else
        {
            ln (0.08f, 0.5f, 0.92f, 0.5f);
            for (float x : { 0.32f, 0.68f })
            {
                stroke ({ { x, 0.06f }, { x, 0.34f } });
                fill ({ { x - 0.1f, 0.28f }, { x + 0.1f, 0.28f }, { x, 0.4f } });
                stroke ({ { x, 0.94f }, { x, 0.66f } });
                fill ({ { x - 0.1f, 0.72f }, { x + 0.1f, 0.72f }, { x, 0.6f } });
            }
        }
    }
    else if (id == "sCut")
    {
        g.setFont (uiFont (s * 0.86f, true));
        g.drawText ("S", r, juce::Justification::centred);
        g.setColour (c.withMultipliedAlpha (0.8f));
        ln (0.16f, 0.86f, 0.84f, 0.14f);
    }
    else if (id == "ember" || id == "flame")
    {
        juce::Path p;
        if (id == "flame")
        {
            p.startNewSubPath (P (0.5f, 0.04f));
            p.cubicTo (P (0.62f, 0.3f), P (0.86f, 0.42f), P (0.82f, 0.66f));
            p.cubicTo (P (0.78f, 0.9f), P (0.58f, 0.96f), P (0.5f, 0.96f));
            p.cubicTo (P (0.3f, 0.96f), P (0.16f, 0.82f), P (0.2f, 0.6f));
            p.cubicTo (P (0.22f, 0.48f), P (0.32f, 0.42f), P (0.36f, 0.3f));
            p.cubicTo (P (0.42f, 0.42f), P (0.44f, 0.5f), P (0.46f, 0.54f));
            p.cubicTo (P (0.52f, 0.36f), P (0.52f, 0.2f), P (0.5f, 0.04f));
            p.closeSubPath();
            g.fillPath (p);
        }
        else
        {
            g.fillEllipse (juce::Rectangle<float> (0.64f * s, 0.34f * s).withCentre (P (0.5f, 0.74f)));
            dot (0.36f, 0.4f, 0.05f);
            dot (0.56f, 0.26f, 0.06f);
            dot (0.7f, 0.46f, 0.04f);
            dot (0.46f, 0.1f, 0.035f);
        }
    }
    else if (id == "snap")
        stroke ({ { 0.04f, 0.8f }, { 0.24f, 0.8f }, { 0.3f, 0.1f }, { 0.38f, 0.62f }, { 0.52f, 0.72f }, { 0.7f, 0.77f }, { 0.96f, 0.8f } });
    else if (id == "layers")
        for (int i = 0; i < 3; ++i)
        {
            const float y = 0.2f + 0.24f * (float) i;
            g.setColour (c.withMultipliedAlpha (1.0f - 0.22f * (float) i));
            fill ({ { 0.22f, y }, { 0.92f, y }, { 0.78f, y + 0.16f }, { 0.08f, y + 0.16f } });
        }
    else if (id == "spiral")
    {
        juce::Path p;
        for (int i = 0; i <= 80; ++i)
        {
            const float t = (float) i / 80, a = t * pi * 5, rad = 0.04f + t * 0.4f;
            const auto q = P (0.5f + rad * std::cos (a), 0.5f + rad * std::sin (a));
            i == 0 ? p.startNewSubPath (q) : p.lineTo (q);
        }
        g.strokePath (p, line);
    }
    else if (id == "echoes")
    {
        dot (0.16f, 0.5f, 0.08f);
        for (int i = 0; i < 3; ++i)
        {
            g.setColour (c.withMultipliedAlpha (1.0f - 0.25f * (float) i));
            arc (0.16f, 0.5f, 0.24f + 0.22f * (float) i, pi * 0.25f, pi * 0.75f, line);
        }
    }
    else if (id == "mountain")
    {
        fill ({ { 0.04f, 0.88f }, { 0.4f, 0.22f }, { 0.62f, 0.6f }, { 0.72f, 0.46f }, { 0.96f, 0.88f } });
        dot (0.8f, 0.18f, 0.08f);
    }
    else if (id == "driftWave")
        wave (0.06f, 0.94f, 0.5f, [] (float t) { return 0.34f * (1.0f - t) + 0.02f; }, 3, 0, line);
    else if (id == "amp")
    {
        box (0.1f, 0.14f, 0.8f, 0.74f, false, 0.06f);
        ring (0.5f, 0.6f, 0.2f);
        dot (0.5f, 0.6f, 0.06f);
        for (float x : { 0.24f, 0.38f, 0.76f }) dot (x, 0.26f, 0.035f);
    }
    else if (id == "zigzag")
        stroke ({ { 0.04f, 0.5f }, { 0.12f, 0.2f }, { 0.36f, 0.2f }, { 0.44f, 0.8f }, { 0.66f, 0.8f }, { 0.74f, 0.2f }, { 0.96f, 0.2f } });
    else if (id == "fuzz")
    {
        juce::Path p;
        for (int i = 0; i < 24; ++i)
        {
            const float a = pi * 2 * (float) i / 24, rad = i % 2 == 0 ? 0.44f : 0.28f;
            const auto q = P (0.5f + rad * std::cos (a), 0.5f + rad * std::sin (a));
            i == 0 ? p.startNewSubPath (q) : p.lineTo (q);
        }
        p.closeSubPath();
        g.fillPath (p);
    }
    else if (id == "bands3")
        for (int i = 0; i < 3; ++i)
        {
            const float x = 0.06f + 0.31f * (float) i, h = i == 1 ? 0.78f : 0.52f;
            fill ({ { x, 0.9f }, { x + 0.13f, 0.9f - h }, { x + 0.26f, 0.9f } });
        }
    else if (id == "doubleWave")
    {
        wave (0.06f, 0.94f, 0.44f, flat (0.22f), 1.5f, 0, line);
        g.setColour (c.withMultipliedAlpha (0.55f));
        wave (0.06f, 0.94f, 0.56f, flat (0.22f), 1.5f, 0.6f, line);
    }
    else if (id == "comb")
    {
        box (0.08f, 0.16f, 0.84f, 0.14f, true, 0.02f);
        for (int i = 0; i < 7; ++i) ln (0.13f + 0.124f * (float) i, 0.3f, 0.13f + 0.124f * (float) i, i % 2 == 0 ? 0.88f : 0.7f);
    }
    else if (id == "phase")
    {
        ring (0.3f, 0.5f, 0.2f);
        g.setColour (c.withMultipliedAlpha (0.75f));
        ring (0.5f, 0.5f, 0.2f);
        g.setColour (c.withMultipliedAlpha (0.5f));
        ring (0.7f, 0.5f, 0.2f);
    }
    else if (id == "tremolo")
        for (int i = 0; i < 9; ++i)
        {
            const float h = 0.14f + 0.66f * (0.5f + 0.5f * std::sin ((float) i * 0.8f));
            ln (0.1f + 0.1f * (float) i, 0.5f - h / 2, 0.1f + 0.1f * (float) i, 0.5f + h / 2);
        }
    else if (id == "octave")
    {
        g.fillEllipse (juce::Rectangle<float> (0.26f * s, 0.18f * s).withCentre (P (0.3f, 0.32f)));
        g.fillEllipse (juce::Rectangle<float> (0.26f * s, 0.18f * s).withCentre (P (0.62f, 0.76f)));
        ln (0.42f, 0.32f, 0.42f, 0.04f);
        ln (0.74f, 0.76f, 0.74f, 0.46f);
        g.setColour (c.withMultipliedAlpha (0.5f));
        stroke ({ { 0.42f, 0.5f }, { 0.5f, 0.6f } });
    }
    else if (id == "fork")
    {
        juce::Path p;
        p.startNewSubPath (P (0.34f, 0.06f));
        p.lineTo (P (0.34f, 0.46f));
        p.addCentredArc (P (0.5f, 0.46f).x, P (0.5f, 0.46f).y, 0.16f * s, 0.16f * s, 0, -pi / 2, pi / 2, false);
        p.lineTo (P (0.66f, 0.06f));
        g.strokePath (p, line);
        ln (0.5f, 0.62f, 0.5f, 0.94f);
    }
    else if (id == "repeat")
    {
        for (int i = 0; i < 3; ++i) box (0.1f + 0.28f * (float) i, 0.2f, 0.2f, 0.3f, true, 0.03f);
        stroke ({ { 0.86f, 0.64f }, { 0.86f, 0.82f }, { 0.14f, 0.82f }, { 0.14f, 0.66f } });
        fill ({ { 0.06f, 0.7f }, { 0.22f, 0.7f }, { 0.14f, 0.58f } });
    }
    else if (id == "stutter")
    {
        const float xs[] = { 0.1f, 0.34f, 0.52f, 0.66f, 0.76f, 0.84f, 0.9f };
        for (int i = 0; i < 7; ++i) ln (xs[i], 0.2f + 0.04f * (float) i, xs[i], 0.8f - 0.04f * (float) i);
    }
    else if (id == "gate")
        stroke ({ { 0.04f, 0.78f }, { 0.12f, 0.78f }, { 0.12f, 0.24f }, { 0.3f, 0.24f }, { 0.3f, 0.78f }, { 0.42f, 0.78f }, { 0.42f, 0.24f }, { 0.52f, 0.24f },
                  { 0.52f, 0.78f }, { 0.66f, 0.78f }, { 0.66f, 0.24f }, { 0.86f, 0.24f }, { 0.86f, 0.78f }, { 0.96f, 0.78f } });
    else if (id == "core")
    {
        hexagon (0.5f, 0.5f, 0.42f, false);
        ring (0.5f, 0.5f, 0.12f);
        for (int i = 0; i < 6; ++i)
        {
            const float a = pi / 3 * (float) i;
            dot (0.5f + 0.27f * std::cos (a), 0.5f + 0.27f * std::sin (a), 0.045f);
        }
    }
    else if (id == "utility")
    {
        ln (0.1f, 0.34f, 0.4f, 0.34f);
        ln (0.25f, 0.19f, 0.25f, 0.49f);
        ln (0.6f, 0.34f, 0.9f, 0.34f);
        box (0.1f, 0.66f, 0.8f, 0.12f, false, 0.06f);
        box (0.1f, 0.66f, 0.5f, 0.12f, true, 0.06f);
    }
    else if (id == "chain")
    {
        g.saveState();
        g.addTransform (juce::AffineTransform::rotation (-0.6f, P (0.5f, 0.5f).x, P (0.5f, 0.5f).y));
        box (0.06f, 0.38f, 0.5f, 0.24f, false, 0.12f);
        box (0.44f, 0.38f, 0.5f, 0.24f, false, 0.12f);
        g.restoreState();
    }
    else if (id == "radar")
    {
        dot (0.2f, 0.8f, 0.07f);
        for (int i = 1; i <= 3; ++i)
        {
            g.setColour (c.withMultipliedAlpha (1.0f - 0.2f * (float) (i - 1)));
            arc (0.2f, 0.8f, 0.22f * (float) i, 0, pi / 2, line);
        }
    }
    else if (id == "wobble")
        wave (0.04f, 0.96f, 0.5f, [] (float t) { return 0.06f + 0.34f * std::abs (std::sin (t * 3.1f)); }, 4, 0, line);
    else if (id == "serrated")
    {
        // a blade with teeth along its back
        fill ({ { 0.06f, 0.62f }, { 0.12f, 0.42f }, { 0.2f, 0.52f }, { 0.28f, 0.36f }, { 0.36f, 0.48f }, { 0.44f, 0.3f }, { 0.52f, 0.42f }, { 0.6f, 0.24f }, { 0.68f, 0.36f },
                { 0.76f, 0.18f }, { 0.96f, 0.1f }, { 0.84f, 0.42f }, { 0.5f, 0.66f }, { 0.2f, 0.74f } });
        ln (0.08f, 0.8f, 0.24f, 0.72f);
    }
    else if (id == "houseNote")
    {
        stroke ({ { 0.08f, 0.48f }, { 0.5f, 0.1f }, { 0.92f, 0.48f } });
        stroke ({ { 0.2f, 0.4f }, { 0.2f, 0.9f }, { 0.8f, 0.9f }, { 0.8f, 0.4f } });
        for (float x : { 0.36f, 0.5f, 0.64f }) ln (x, 0.56f, x, 0.76f);
    }
    else
        dot (0.5f, 0.5f, 0.16f);
}

void drawPlugBadge (juce::Graphics& g, const PlugLook& l, juce::Rectangle<float> r, bool lit)
{
    const auto c = groupInfo (l.group).colour;
    if (lit)
    {
        g.setColour (c.withAlpha (0.35f));
        g.fillRoundedRectangle (r.expanded (3), r.getHeight() * 0.28f);
    }
    g.setGradientFill (juce::ColourGradient (c.brighter (0.25f), r.getX(), r.getY(), c.darker (0.25f), r.getRight(), r.getBottom(), false));
    g.fillRoundedRectangle (r, r.getHeight() * 0.22f);
    drawGlyph (g, l.glyph, r.reduced (r.getHeight() * 0.2f), col::themed (0xff0b1015));
}
}
