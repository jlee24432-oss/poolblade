#include "Core/Serrated.h"
#include "Core/Model.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <set>

namespace lb
{
using Curve = ParamInfo::Curve;

float ParamInfo::toNorm (float v) const
{
    v = juce::jlimit (min, max, v);
    if (curve == Curve::logarithmic) return std::log (v / min) / std::log (max / min);
    return max > min ? (v - min) / (max - min) : 0.0f;
}

float ParamInfo::fromNorm (float n) const
{
    n = juce::jlimit (0.0f, 1.0f, n);
    if (curve == Curve::logarithmic) return min * std::pow (max / min, n);
    const float v = min + n * (max - min);
    return curve == Curve::choice || curve == Curve::toggle ? std::round (v) : v;
}

juce::String ParamInfo::text (float v) const
{
    if (curve == Curve::toggle) return v >= 0.5f ? "On" : "Off";
    if (curve == Curve::choice) return juce::StringArray::fromTokens (choices, "|", "")[(int) std::round (v)];
    const juce::String u (unit);
    if (u == "Hz") return v >= 1000 ? juce::String (v / 1000, 2) + " kHz" : juce::String (v, 0) + " Hz";
    if (u == "ms") return v >= 1000 ? juce::String (v / 1000, 2) + " s" : juce::String (v, 1) + " ms";
    if (u == "%") return juce::String (v * 100, 0) + " %";
    return juce::String (v, 2) + (u.isEmpty() ? "" : " " + u);
}

namespace
{
std::vector<KindInfo> buildKinds()
{
    const auto lin = Curve::linear;
    const auto log = Curve::logarithmic;
    const auto pick = Curve::choice;
    const auto flag = Curve::toggle;
    std::vector<KindInfo> k;
    k.push_back ({ DeviceKind::none, "none", "Empty", "", false, {} });
    k.push_back ({ DeviceKind::plugin, "plugin", "Plug-in", "", false, {} });
    k.push_back ({ DeviceKind::sampler,
                   "sampler",
                   "Sampler",
                   "Plays any audio file across the keyboard",
                   true,
                   { { "start", "Start", 0, 1, 0, lin, "%" },
                     { "end", "End", 0, 1, 1, lin, "%" },
                     { "attack", "Attack", 0.1f, 5000, 0.5f, log, "ms" },
                     { "decay", "Decay", 1, 10000, 500, log, "ms" },
                     { "sustain", "Sustain", 0, 1, 1, lin, "%" },
                     { "release", "Release", 1, 10000, 60, log, "ms" },
                     { "tune", "Tune", -24, 24, 0, lin, "st" },
                     { "cutoff", "Cutoff", 30, 20000, 20000, log, "Hz" },
                     { "res", "Resonance", 0, 1, 0, lin, "%" },
                     { "mode", "Play", 0, 2, 1, pick, "", "Gate|One-shot|Loop" },
                     { "reverse", "Reverse", 0, 1, 0, flag },
                     { "mono", "Cut itself", 0, 1, 0, flag },
                     { "level", "Level", 0, 1.5f, 1, lin, "%" } } });
    k.push_back ({ DeviceKind::drums,
                   "drums",
                   "Drum voice",
                   "A synthesised drum",
                   true,
                   { { "type", "Drum", 0, 7, 0, pick, "", "Kick|Snare|Clap|Closed hat|Open hat|Rim|Tom|Shaker" },
                     { "tune", "Tune", -24, 24, 0, lin, "st" },
                     { "decay", "Decay", 0.1f, 4, 1, log, "x" },
                     { "tone", "Tone", 0, 1, 0.5f, lin, "%" },
                     { "snap", "Snap", 0, 1, 0.5f, lin, "%" },
                     { "drive", "Drive", 0, 1, 0.15f, lin, "%" },
                     { "level", "Level", 0, 1.5f, 1, lin, "%" } } });
    k.push_back ({ DeviceKind::synth,
                   "synth",
                   "Synth",
                   "Two oscillators, filter, envelopes",
                   true,
                   { { "wave1", "Wave A", 0, 3, 0, pick, "", "Saw|Square|Triangle|Sine" },
                     { "wave2", "Wave B", 0, 3, 1, pick, "", "Saw|Square|Triangle|Sine" },
                     { "mix", "Mix", 0, 1, 0.4f, lin, "%" },
                     { "tune2", "Tune B", -24, 24, 0, lin, "st" },
                     { "detune", "Detune", 0, 50, 12, lin, "ct" },
                     { "unison", "Unison", 1, 5, 1, pick, "", "|1|2|3|4|5" },
                     { "sub", "Sub", 0, 1, 0, lin, "%" },
                     { "noise", "Noise", 0, 1, 0, lin, "%" },
                     { "cutoff", "Cutoff", 30, 18000, 3000, log, "Hz" },
                     { "res", "Resonance", 0, 1, 0.2f, lin, "%" },
                     { "envamt", "Filter env", -1, 1, 0.3f, lin, "%" },
                     { "fdecay", "Filter decay", 5, 5000, 300, log, "ms" },
                     { "attack", "Attack", 0.5f, 5000, 2, log, "ms" },
                     { "decay", "Decay", 5, 5000, 400, log, "ms" },
                     { "sustain", "Sustain", 0, 1, 0.7f, lin, "%" },
                     { "release", "Release", 5, 8000, 120, log, "ms" },
                     { "glide", "Glide", 0, 1, 0, lin, "%" },
                     { "mono", "Mono", 0, 1, 0, flag },
                     { "level", "Level", 0, 1.5f, 0.7f, lin, "%" } } });
    std::vector<ParamInfo> eq;
    eq.push_back ({ "lowcut", "Low cut", 10, 1000, 10, log, "Hz" });
    eq.push_back ({ "lsf", "Low", 20, 1000, 100, log, "Hz" });
    eq.push_back ({ "lsg", "Low gain", -18, 18, 0, lin, "dB" });
    eq.push_back ({ "p1f", "Mid A", 40, 16000, 400, log, "Hz" });
    eq.push_back ({ "p1g", "Mid A gain", -18, 18, 0, lin, "dB" });
    eq.push_back ({ "p1q", "Mid A Q", 0.2f, 12, 1, log });
    eq.push_back ({ "p2f", "Mid B", 40, 16000, 2500, log, "Hz" });
    eq.push_back ({ "p2g", "Mid B gain", -18, 18, 0, lin, "dB" });
    eq.push_back ({ "p2q", "Mid B Q", 0.2f, 12, 1, log });
    eq.push_back ({ "hsf", "High", 500, 18000, 8000, log, "Hz" });
    eq.push_back ({ "hsg", "High gain", -18, 18, 0, lin, "dB" });
    eq.push_back ({ "highcut", "High cut", 500, 22000, 22000, log, "Hz" });
    eq.push_back ({ "ms", "Apply to", 0, 2, 0, pick, "", "Stereo|Mid|Side" });      // mid/side: only the middle, or only the sides
    k.push_back ({ DeviceKind::eq, "eq", "EQ", "Cuts, shelves and two bells; on the middle or the sides alone", false, eq });
    k.push_back ({ DeviceKind::compressor,
                   "compressor",
                   "Compressor",
                   "With side-chain input",
                   false,
                   { { "thresh", "Threshold", -60, 0, -18, lin, "dB" },
                     { "ratio", "Ratio", 1, 20, 4, log, ":1" },
                     { "attack", "Attack", 0.1f, 200, 10, log, "ms" },
                     { "release", "Release", 5, 2000, 120, log, "ms" },
                     { "knee", "Knee", 0, 24, 6, lin, "dB" },
                     { "makeup", "Make-up", -12, 24, 0, lin, "dB" },
                     { "mix", "Mix", 0, 1, 1, lin, "%" } } });
    k.push_back ({ DeviceKind::reverb,
                   "reverb",
                   "Reverb",
                   "Eight-line feedback network",
                   false,
                   { { "size", "Size", 0.3f, 2, 1, lin, "x" },
                     { "decay", "Decay", 0.2f, 20, 2, log, "s" },
                     { "predelay", "Pre-delay", 0, 200, 15, lin, "ms" },
                     { "damp", "Damping", 500, 20000, 6000, log, "Hz" },
                     { "lowcut", "Low cut", 20, 1000, 150, log, "Hz" },
                     { "width", "Width", 0, 1, 1, lin, "%" },
                     { "mix", "Mix", 0, 1, 0.3f, lin, "%" } } });
    k.push_back ({ DeviceKind::delay,
                   "delay",
                   "Delay",
                   "Tempo-synced stereo delay",
                   false,
                   { { "time", "Time", 0, 8, 3, pick, "", "1/32|1/16|1/16 dot|1/8|1/8 dot|1/4|1/4 dot|1/2|1/1" },
                     { "feedback", "Feedback", 0, 0.95f, 0.4f, lin, "%" },
                     { "ping", "Ping-pong", 0, 1, 1, flag },
                     { "lowcut", "Low cut", 20, 2000, 150, log, "Hz" },
                     { "highcut", "High cut", 500, 20000, 7000, log, "Hz" },
                     { "mix", "Mix", 0, 1, 0.25f, lin, "%" } } });
    k.push_back ({ DeviceKind::limiter,
                   "limiter",
                   "Limiter",
                   "Look-ahead peak limiter",
                   false,
                   { { "gain", "Input gain", 0, 24, 0, lin, "dB" }, { "ceiling", "Ceiling", -12, 0, -0.5f, lin, "dB" }, { "release", "Release", 10, 1000, 120, log, "ms" } } });
    k.push_back ({ DeviceKind::filter,
                   "filter",
                   "Filter",
                   "Low, band or high pass with drive",
                   false,
                   { { "mode", "Type", 0, 2, 0, pick, "", "Low pass|Band pass|High pass" },
                     { "cutoff", "Cutoff", 20, 20000, 20000, log, "Hz" },
                     { "res", "Resonance", 0, 1, 0.1f, lin, "%" },
                     { "drive", "Drive", 0, 24, 0, lin, "dB" },
                     { "mix", "Mix", 0, 1, 1, lin, "%" } } });
    k.push_back ({ DeviceKind::utility,
                   "utility",
                   "Utility",
                   "Gain, width and phase",
                   false,
                   { { "gain", "Gain", -60, 24, 0, lin, "dB" },
                     { "width", "Width", 0, 2, 1, lin, "%" },
                     { "bassmono", "Bass mono", 0, 1, 0, flag },
                     { "invert", "Invert", 0, 1, 0, flag } } });
    k.push_back ({ DeviceKind::looper,
                   "looper",
                   "Looper",
                   "Record a loop, play over it, take it back",
                   false,
                   { { "state", "State", 0, 3, 0, pick, "", "Stop|Record|Play|Overdub" },
                     { "quantise", "Starts on", 0, 5, 3, pick, "", "At once|1/4|1/2|1 bar|2 bars|4 bars" },
                     { "length", "Length", 0, 5, 0, pick, "", "Free|1 bar|2 bars|4 bars|8 bars|16 bars" },
                     { "after", "Then", 0, 1, 1, pick, "", "Overdub|Play" },
                     { "feedback", "Feedback", 0, 1, 1, lin, "%" },
                     { "speed", "Speed", -24, 24, 0, lin, "st" },
                     { "reverse", "Reverse", 0, 1, 0, flag },
                     { "monitor", "Input", 0, 2, 0, pick, "", "Always|Recording|Never" },
                     { "level", "Level", -60, 12, 0, lin, "dB" },
                     { "undo", "Undo", 0, 1, 0, flag },
                     { "clear", "Clear", 0, 1, 0, flag } } });
    k.push_back ({ DeviceKind::beatRepeat,
                   "beatrepeat",
                   "Beat repeat",
                   "Catches slices and repeats them in time",
                   false,
                   { { "interval", "Every", 0, 4, 2, pick, "", "1/4|1/2|1 bar|2 bars|4 bars" },
                     { "offset", "Offset", 0, 15, 0, pick, "", "0|1|2|3|4|5|6|7|8|9|10|11|12|13|14|15" },
                     { "gate", "For", 1, 16, 4, pick, "", "|1/16|2/16|3/16|1/4|5/16|6/16|7/16|1/2|9/16|10/16|11/16|3/4|13/16|14/16|15/16|1 bar" },
                     { "grid", "Grid", 0, 6, 3, pick, "", "1/4|1/8|1/8T|1/16|1/16T|1/32|1/64" },
                     { "variation", "Variation", 0, 1, 0, lin, "%" },
                     { "chance", "Chance", 0, 1, 1, lin, "%" },
                     { "pitch", "Pitch", 0, 12, 0, lin, "st" },
                     { "decay", "Decay", 0, 1, 0, lin, "%" },
                     { "cutoff", "Low pass", 100, 20000, 20000, log, "Hz" },
                     { "mode", "Output", 0, 2, 1, pick, "", "Mix|Insert|Repeats" },
                     { "level", "Level", -60, 12, 0, lin, "dB" },
                     { "hold", "Repeat", 0, 1, 0, flag } } });
    k.push_back ({ DeviceKind::slicer,
                   "slicer",
                   "Slicer",
                   "Slices of a recording, one to a key",
                   true,
                   { { "mode", "Play", 0, 2, 0, pick, "", "Gate|One-shot|Through" },
                     { "attack", "Attack", 0.1f, 2000, 0.1f, log, "ms" },
                     { "release", "Release", 1, 5000, 15, log, "ms" },
                     { "tune", "Tune", -24, 24, 0, lin, "st" },
                     { "cutoff", "Cutoff", 30, 20000, 20000, log, "Hz" },
                     { "res", "Resonance", 0, 1, 0, lin, "%" },
                     { "reverse", "Reverse", 0, 1, 0, flag },
                     { "mono", "Cut itself", 0, 1, 1, flag },
                     { "level", "Level", 0, 1.5f, 1, lin, "%" } } });
    k.push_back ({ DeviceKind::amp,
                   "amp",
                   "Amp",
                   "Guitar and bass amplifier",
                   false,
                   { { "model", "Amp", 0, 3, 1, pick, "", "Clean|Crunch|Lead|Bass" },
                     { "gain", "Gain", 0, 1, 0.4f, lin, "%" },
                     { "bass", "Bass", -12, 12, 0, lin, "dB" },
                     { "middle", "Middle", -12, 12, 0, lin, "dB" },
                     { "treble", "Treble", -12, 12, 0, lin, "dB" },
                     { "presence", "Presence", -12, 12, 0, lin, "dB" },
                     { "speaker", "Speaker", 0, 1, 1, flag },
                     { "gate", "Gate", -90, -20, -60, lin, "dB" },
                     { "level", "Level", -30, 12, -6, lin, "dB" } } });
    k.push_back ({ DeviceKind::overdrive,
                   "overdrive",
                   "Overdrive",
                   "Warm, pushes the middle",
                   false,
                   { { "drive", "Drive", 0, 1, 0.4f, lin, "%" },
                     { "tone", "Tone", 0, 1, 0.6f, lin, "%" },
                     { "blend", "Blend", 0, 1, 1, lin, "%" },
                     { "level", "Level", -30, 12, 0, lin, "dB" } } });
    k.push_back ({ DeviceKind::distortion,
                   "distortion",
                   "Distortion",
                   "Harder and brighter",
                   false,
                   { { "drive", "Drive", 0, 1, 0.5f, lin, "%" },
                     { "tone", "Tone", 0, 1, 0.6f, lin, "%" },
                     { "blend", "Blend", 0, 1, 1, lin, "%" },
                     { "level", "Level", -30, 12, 0, lin, "dB" } } });
    k.push_back ({ DeviceKind::fuzz,
                   "fuzz",
                   "Fuzz",
                   "Thick and broken up",
                   false,
                   { { "drive", "Drive", 0, 1, 0.6f, lin, "%" },
                     { "tone", "Tone", 0, 1, 0.6f, lin, "%" },
                     { "blend", "Blend", 0, 1, 1, lin, "%" },
                     { "level", "Level", -30, 12, 0, lin, "dB" } } });
    k.push_back ({ DeviceKind::squeezer,
                   "squeezer",
                   "Squeezer",
                   "Pedal compressor with long sustain",
                   false,
                   { { "sustain", "Sustain", 0, 1, 0.4f, lin, "%" },
                     { "attack", "Attack", 0.5f, 60, 8, log, "ms" },
                     { "blend", "Blend", 0, 1, 1, lin, "%" },
                     { "level", "Level", -24, 12, 0, lin, "dB" } } });
    k.push_back ({ DeviceKind::wah,
                   "wah",
                   "Wah",
                   "By hand, by how hard you play, or by itself",
                   false,
                   { { "mode", "Mode", 0, 2, 1, pick, "", "By hand|Touch|Rocking" },
                     { "position", "Pedal", 0, 1, 0.3f, lin, "%" },
                     { "sense", "Touch", 0, 1, 0.5f, lin, "%" },
                     { "peak", "Peak", 0, 1, 0.4f, lin, "%" },
                     { "rate", "Rate", 0.1f, 10, 2, log, "Hz" },
                     { "blend", "Blend", 0, 1, 1, lin, "%" } } });
    k.push_back ({ DeviceKind::chorus,
                   "chorus",
                   "Chorus",
                   "Wide and shimmering",
                   false,
                   { { "rate", "Rate", 0.05f, 8, 0.7f, log, "Hz" },
                     { "depth", "Depth", 0, 1, 0.5f, lin, "%" },
                     { "dark", "Darker", 0, 1, 0.2f, lin, "%" },
                     { "mix", "Mix", 0, 1, 0.7f, lin, "%" } } });
    k.push_back ({ DeviceKind::flanger,
                   "flanger",
                   "Flanger",
                   "A sweeping comb",
                   false,
                   { { "rate", "Rate", 0.02f, 8, 0.25f, log, "Hz" },
                     { "depth", "Depth", 0, 1, 0.7f, lin, "%" },
                     { "feedback", "Feedback", 0, 1, 0.5f, lin, "%" },
                     { "mix", "Mix", 0, 1, 0.8f, lin, "%" } } });
    k.push_back ({ DeviceKind::phaser,
                   "phaser",
                   "Phaser",
                   "Six stages, slowly turning",
                   false,
                   { { "rate", "Rate", 0.02f, 8, 0.4f, log, "Hz" },
                     { "depth", "Depth", 0, 1, 0.8f, lin, "%" },
                     { "feedback", "Feedback", 0, 1, 0.35f, lin, "%" },
                     { "mix", "Mix", 0, 1, 1, lin, "%" } } });
    k.push_back ({ DeviceKind::tremolo,
                   "tremolo",
                   "Tremolo",
                   "Up and down, free or in time",
                   false,
                   { { "rate", "Rate", 0.2f, 16, 5, log, "Hz" },
                     { "sync", "In time", 0, 6, 0, pick, "", "Free|1/2|1/4|1/8.|1/8|1/8T|1/16" },
                     { "depth", "Depth", 0, 1, 0.6f, lin, "%" },
                     { "shape", "Shape", 0, 1, 0, lin, "%" },
                     { "wide", "Side to side", 0, 1, 0, lin, "%" } } });
    k.push_back ({ DeviceKind::octaver,
                   "octaver",
                   "Octaver",
                   "One and two octaves down, and one up; one note at a time",
                   false,
                   { { "down", "Octave down", 0, 1, 0.6f, lin, "%" },
                     { "down2", "Two down", 0, 1, 0, lin, "%" },
                     { "up", "Octave up", 0, 1, 0, lin, "%" },
                     { "dry", "Own sound", 0, 1, 1, lin, "%" } } });
    k.push_back ({ DeviceKind::deesser,
                   "deesser",
                   "De-esser",
                   "Softens sharp S sounds",
                   false,
                   { { "freq", "Frequency", 3000, 12000, 6000, log, "Hz" }, { "amount", "Amount", 0, 1, 0.5f, lin, "%" }, { "range", "At most", 0, 24, 10, lin, "dB" } } });
    k.push_back ({ DeviceKind::growl,
                   "growl",
                   "Growl",
                   "Dubstep bass: wobbles, talks and bites",
                   true,
                   { { "shape", "Saw", 0, 1, 0.6f, lin, "%" },
                     { "fm", "FM", 0, 1, 0.5f, lin, "%" },
                     { "ratio", "FM ratio", 0, 6, 1, pick, "", "1/2|1|2|3|1.5|2.5|5" },
                     { "rate", "Wobble", 0, 9, 5, pick, "", "Off|1 bar|1/2|1/4|1/4T|1/8|1/8T|1/16|1/16T|1/32" },
                     { "depth", "Depth", 0, 1, 0.8f, lin, "%" },
                     { "lfo", "Wobble shape", 0, 2, 0, pick, "", "Round|Falling|Chopped" },
                     { "vowel", "Talk", 0, 1, 0.6f, lin, "%" },
                     { "place", "Vowel", 0, 1, 0.4f, lin, "%" },
                     { "dive", "Dive", 0, 1, 0, lin, "%" },
                     { "cutoff", "Cutoff", 80, 18000, 2000, log, "Hz" },
                     { "res", "Resonance", 0, 1, 0.35f, lin, "%" },
                     { "drive", "Drive", 0, 1, 0.5f, lin, "%" },
                     { "crush", "Crush", 0, 1, 0, lin, "%" },
                     { "detune", "Detune", 0, 1, 0.15f, lin, "%" },
                     { "sub", "Sub", 0, 1, 0.3f, lin, "%" },
                     { "body", "Body", 0, 1, 1, lin, "%" },
                     { "attack", "Attack", 0.3f, 500, 2, log, "ms" },
                     { "release", "Release", 1, 1000, 25, log, "ms" },
                     { "glide", "Glide", 0, 500, 0, lin, "ms" },
                     { "level", "Level", 0, 1.5f, 0.7f, lin, "%" } } });
    k.push_back ({ DeviceKind::loom,
                   "loom",
                   "Loom",
                   "Synth: two threads of sound that change shape",
                   true,
                   { { "shapeA", "Thread A", 0, 1, 0.45f, lin, "%" },
                     { "shapeB", "Thread B", 0, 1, 0.8f, lin, "%" },
                     { "blend", "A to B", 0, 1, 0.3f, lin, "%" },
                     { "tune", "B tune", -24, 24, 0, lin, "st" },
                     { "spread", "Spread", 0, 1, 0.35f, lin, "%" },
                     { "sub", "Sub", 0, 1, 0.2f, lin, "%" },
                     { "sway", "Sway", 0, 1, 0.25f, lin, "%" },
                     { "swayRate", "Sway speed", 0.02f, 8, 0.2f, log, "Hz" },
                     { "cutoff", "Cutoff", 60, 18000, 3500, log, "Hz" },
                     { "res", "Resonance", 0, 1, 0.15f, lin, "%" },
                     { "bite", "Bite", 0, 1, 0.3f, lin, "%" },
                     { "attack", "Attack", 0.5f, 4000, 6, log, "ms" },
                     { "decay", "Decay", 5, 6000, 500, log, "ms" },
                     { "sustain", "Sustain", 0, 1, 0.7f, lin, "%" },
                     { "release", "Release", 5, 8000, 250, log, "ms" },
                     { "glide", "Glide", 0, 1000, 0, lin, "ms" },
                     { "level", "Level", 0, 1.5f, 0.7f, lin, "%" } } });
    k.push_back ({ DeviceKind::ember,
                   "ember",
                   "Ember",
                   "Slow, warm levelling for voices and basses",
                   false,
                   { { "squeeze", "Squeeze", 0, 1, 0.4f, lin, "%" },
                     { "recover", "Recover", 0, 1, 0.4f, lin, "%" },
                     { "warm", "Warmth", 0, 1, 0.3f, lin, "%" },
                     { "mix", "Mix", 0, 1, 1, lin, "%" },
                     { "level", "Level", -24, 12, -2, lin, "dB" } } });
    k.push_back ({ DeviceKind::spark,
                   "spark",
                   "Spark",
                   "Fast, punchy compression with grit",
                   false,
                   { { "drive", "Drive", 0, 36, 8, lin, "dB" },
                     { "ratio", "Hardness", 0, 3, 1, pick, "", "Easy|Firm|Hard|Wall" },
                     { "attack", "Attack", 0.05f, 30, 1.5f, log, "ms" },
                     { "release", "Release", 15, 1000, 90, log, "ms" },
                     { "grit", "Grit", 0, 1, 0.2f, lin, "%" },
                     { "mix", "Mix", 0, 1, 1, lin, "%" },
                     { "level", "Level", -24, 12, 0, lin, "dB" } } });
    k.push_back ({ DeviceKind::poise,
                   "poise",
                   "Poise",
                   "Three bands of EQ that move only when the sound does",
                   false,
                   { { "freq1", "Low", 30, 2000, 200, log, "Hz" },
                     { "gain1", "Low gain", -12, 12, 0, lin, "dB" },
                     { "thr1", "Low from", -60, 0, -24, lin, "dB" },
                     { "range1", "Low moves", -18, 18, -4, lin, "dB" },
                     { "freq2", "Mid", 150, 8000, 1800, log, "Hz" },
                     { "gain2", "Mid gain", -12, 12, 0, lin, "dB" },
                     { "thr2", "Mid from", -60, 0, -28, lin, "dB" },
                     { "range2", "Mid moves", -18, 18, -4, lin, "dB" },
                     { "freq3", "High", 1000, 16000, 7000, log, "Hz" },
                     { "gain3", "High gain", -12, 12, 0, lin, "dB" },
                     { "thr3", "High from", -60, 0, -32, lin, "dB" },
                     { "range3", "High moves", -18, 18, -4, lin, "dB" },
                     { "speed", "Speed", 0, 1, 0.6f, lin, "%" },
                     { "level", "Level", -24, 12, 0, lin, "dB" } } });
    k.push_back ({ DeviceKind::cinder,
                   "cinder",
                   "Cinder",
                   "Warmth and edge in three bands",
                   false,
                   { { "low", "Low heat", 0, 1, 0.2f, lin, "%" },
                     { "mid", "Mid heat", 0, 1, 0.3f, lin, "%" },
                     { "high", "High heat", 0, 1, 0.2f, lin, "%" },
                     { "split1", "Low split", 60, 600, 180, log, "Hz" },
                     { "split2", "High split", 1000, 10000, 3200, log, "Hz" },
                     { "colour", "Colour", 0, 3, 0, pick, "", "Glow|Coal|Flint|Smoke" },
                     { "mix", "Mix", 0, 1, 1, lin, "%" },
                     { "level", "Level", -24, 12, 0, lin, "dB" } } });
    k.push_back ({ DeviceKind::vast,
                   "vast",
                   "Vast",
                   "Very large, moving reverb that can rise an octave",
                   false,
                   { { "size", "Size", 0, 1, 0.6f, lin, "%" },
                     { "decay", "Decay", 0.3f, 30, 4, log, "s" },
                     { "pre", "Wait", 0, 250, 20, lin, "ms" },
                     { "damp", "Brightness", 800, 16000, 7000, log, "Hz" },
                     { "cut", "Low cut", 20, 800, 120, log, "Hz" },
                     { "sway", "Sway", 0, 1, 0.4f, lin, "%" },
                     { "shimmer", "Rise", 0, 1, 0, lin, "%" },
                     { "wide", "Width", 0, 1, 0.6f, lin, "%" },
                     { "mix", "Mix", 0, 1, 0.3f, lin, "%" } } });
    k.push_back ({ DeviceKind::drift,
                   "drift",
                   "Drift",
                   "Echo that wobbles, ages and gets out of the way",
                   false,
                   { { "time", "Time", 5, 2000, 350, log, "ms" },
                     { "sync", "In time", 0, 6, 3, pick, "", "Free|1/2|1/4|1/8.|1/8|1/8T|1/16" },
                     { "repeat", "Repeats", 0, 1.1f, 0.45f, lin, "%" },
                     { "wobble", "Wobble", 0, 1, 0.25f, lin, "%" },
                     { "dark", "Brightness", 400, 16000, 4500, log, "Hz" },
                     { "age", "Age", 0, 1, 0.3f, lin, "%" },
                     { "cross", "Side to side", 0, 1, 0, flag },
                     { "duck", "Make room", 0, 1, 0.3f, lin, "%" },
                     { "mix", "Mix", 0, 1, 0.35f, lin, "%" } } });
    k.push_back ({ DeviceKind::snap,
                   "snap",
                   "Snap",
                   "The front and the rest of every hit",
                   false,
                   { { "attack", "Front", -18, 18, 5, lin, "dB" },
                     { "sustain", "Rest", -18, 18, 0, lin, "dB" },
                     { "length", "Length", 5, 120, 30, log, "ms" },
                     { "round", "Round peaks", 0, 1, 1, flag },
                     { "mix", "Mix", 0, 1, 1, lin, "%" },
                     { "level", "Level", -24, 12, 0, lin, "dB" } } });
    k.push_back ({ DeviceKind::strata,
                   "strata",
                   "Strata",
                   "Three layers, pressed from above and lifted from below",
                   false,
                   { { "press", "Press", 0, 1, 0.4f, lin, "%" },
                     { "raise", "Lift", 0, 1, 0.4f, lin, "%" },
                     { "time", "Time", 10, 1000, 120, log, "ms" },
                     { "lowLift", "Low", -12, 12, 2, lin, "dB" },
                     { "midLift", "Mid", -12, 12, 1, lin, "dB" },
                     { "highLift", "High", -12, 12, 2, lin, "dB" },
                     { "split1", "Low split", 50, 500, 120, log, "Hz" },
                     { "split2", "High split", 1000, 9000, 2600, log, "Hz" },
                     { "mix", "Mix", 0, 1, 0.5f, lin, "%" },
                     { "level", "Level", -24, 12, 0, lin, "dB" } } });
    k.push_back ({ DeviceKind::pulse,
                   "pulse",
                   "Pulse",
                   "Cuts the rhythm of the song into a sound",
                   false,
                   { { "rate", "Every", 0, 7, 2, pick, "", "1 bar|1/2|1/4|1/8.|1/8|1/8T|1/16|1/32" },
                     { "shape", "Shape", 0, 5, 0, pick, "", "Duck|Pluck|Gate|Swell|Skip|Stairs" },
                     { "depth", "Depth", 0, 1, 0.7f, lin, "%" },
                     { "smooth", "Smooth", 0, 1, 0.3f, lin, "%" },
                     { "target", "Moves", 0, 2, 0, pick, "", "Volume|Filter|Both" },
                     { "offset", "Offset", 0, 1, 0, lin, "%" },
                     { "wide", "Side to side", 0, 1, 0, lin, "%" } } });
    {
        static constexpr const char* effects =
            "Empty|Crusher|Low res|Vacuum|Shred|Wavefold|Sewer pipe|Airlock|Mouthpiece|Phase|Jet wash|Swarm|Ringer|Chopper|Piston|Crush comp|Spread|Echo|"
            "Ricochet|Bunker|Cathedral|Aurora|Stutter|Power cut|Half speed|Rewind|Old wax";
        static constexpr const char* names[6][8] = {
            { "type1", "Slot 1", "amount1", "Amount 1", "a1", "1 A", "b1", "1 B" }, { "type2", "Slot 2", "amount2", "Amount 2", "a2", "2 A", "b2", "2 B" },
            { "type3", "Slot 3", "amount3", "Amount 3", "a3", "3 A", "b3", "3 B" }, { "type4", "Slot 4", "amount4", "Amount 4", "a4", "4 A", "b4", "4 B" },
            { "type5", "Slot 5", "amount5", "Amount 5", "a5", "5 A", "b5", "5 B" }, { "type6", "Slot 6", "amount6", "Amount 6", "a6", "6 A", "b6", "6 B" }
        };
        static constexpr float first[6][4] = { { 11, 0.4f, 0.25f, 0.7f }, { 17, 0.3f, 0.55f, 0.4f }, { 20, 0.3f, 0.6f, 0.4f },
                                               { 0, 0.5f, 0.5f, 0.5f },   { 0, 0.5f, 0.5f, 0.5f },   { 0, 0.5f, 0.5f, 0.5f } };
        std::vector<ParamInfo> v;
        for (int q = 0; q < 6; ++q)
        {
            v.push_back ({ names[q][0], names[q][1], 0, 26, first[q][0], pick, "", effects });
            for (int j = 1; j < 4; ++j) v.push_back ({ names[q][j * 2], names[q][j * 2 + 1], 0, 1, first[q][j], lin, "%" });
        }
        v.push_back ({ "core", "CORE", 0, 1, 0.5f, lin, "%" });
        v.push_back ({ "in", "In", 0, 1, 0.5f, lin, "%" });
        v.push_back ({ "filter", "Filter", 0, 1, 0.5f, lin, "%" });
        v.push_back ({ "width", "Width", 0, 1, 0.5f, lin, "%" });
        v.push_back ({ "tone", "Tone", 0, 1, 0.5f, lin, "%" });
        v.push_back ({ "mix", "Mix", 0, 1, 1, lin, "%" });
        v.push_back ({ "out", "Out", 0, 1, 0.5f, lin, "%" });
        k.push_back ({ DeviceKind::core, "core", "FX CORE", "Homebrew rack: six slots, 26 effects", false, std::move (v) });
    }
    {
        std::vector<ParamInfo> v { { "key", "Key", 0, 11, 0, pick, "", "C|C#|D|D#|E|F|F#|G|G#|A|A#|B" },
                                   { "scale", "Scale", 0, 7, 2, pick, "", "Major|Minor|All notes|Major, five notes|Minor, five notes|Harmonic minor|Dorian|Mixolydian" },
                                   { "speed", "Speed", 0, 400, 30, lin, "ms" },
                                   { "human", "Human", 0, 1, 0.25f, lin, "%" },
                                   { "flex", "Flex", 0, 1, 0.1f, lin, "%" },
                                   { "amount", "Amount", 0, 1, 1, lin, "%" },
                                   { "vibrato", "Vibrato", 0, 1, 0, lin, "%" },
                                   { "vibRate", "Vibrato speed", 3, 8, 5.5f, lin, "Hz" },
                                   { "shift", "Shift", -12, 12, 0, lin, "st" },
                                   { "formant", "Voice size", -12, 12, 0, lin, "st" },
                                   { "ref", "A is at", 425, 455, 440, lin, "Hz" },
                                   { "mix", "Mix", 0, 1, 1, lin, "%" } };
        static constexpr const char* notes[12][2] = { { "n0", "C" }, { "n1", "C#" }, { "n2", "D" }, { "n3", "D#" }, { "n4", "E" }, { "n5", "F" },
                                                      { "n6", "F#" }, { "n7", "G" }, { "n8", "G#" }, { "n9", "A" }, { "n10", "A#" }, { "n11", "B" } };
        for (auto& n : notes) v.push_back ({ n[0], n[1], 0, 1, 1, flag });
        k.push_back ({ DeviceKind::tune, "tune", "Tune", "Pulls a voice to the notes of a key", false, std::move (v) });
    }
    k.push_back ({ DeviceKind::serrated, "serrated", "Serrated Blade", "Wavetable synth and sixteen-layer rave generator", true, ser::makeParams() });
    {
        // eight macros, then each chain's level and whether it plays
        static constexpr const char* names[3][8][2] = {
            { { "m1", "Macro 1" }, { "m2", "Macro 2" }, { "m3", "Macro 3" }, { "m4", "Macro 4" }, { "m5", "Macro 5" }, { "m6", "Macro 6" }, { "m7", "Macro 7" }, { "m8", "Macro 8" } },
            { { "level1", "Chain 1" }, { "level2", "Chain 2" }, { "level3", "Chain 3" }, { "level4", "Chain 4" }, { "level5", "Chain 5" }, { "level6", "Chain 6" }, { "level7", "Chain 7" }, { "level8", "Chain 8" } },
            { { "on1", "Chain 1 on" }, { "on2", "Chain 2 on" }, { "on3", "Chain 3 on" }, { "on4", "Chain 4 on" }, { "on5", "Chain 5 on" }, { "on6", "Chain 6 on" }, { "on7", "Chain 7 on" }, { "on8", "Chain 8 on" } }
        };
        std::vector<ParamInfo> v;
        for (auto& n : names[0]) v.push_back ({ n[0], n[1], 0, 1, 0, lin, "%" });
        for (auto& n : names[1]) v.push_back ({ n[0], n[1], 0, 1, 1, lin, "%" });
        for (auto& n : names[2]) v.push_back ({ n[0], n[1], 0, 1, 1, flag });
        k.push_back ({ DeviceKind::rack, "rack", "Rack", "Parallel chains of effects, and eight macros that move any control", false, std::move (v) });
    }
    return k;
}

float sane (float v, float lo, float hi, float def)
{
    return std::isfinite (v) ? juce::jlimit (lo, hi, v) : def;
}
double sane (double v, double lo, double hi, double def)
{
    return std::isfinite (v) ? juce::jlimit (lo, hi, v) : def;
}
Tick sane (Tick v, Tick lo, Tick hi)
{
    return juce::jlimit (lo, hi, v);
}

void addFour (Pattern& p, Id ch, std::initializer_list<int> steps, int key, float vel = 0.8f)
{
    for (int s : steps) toggleStep (p, ch, s, key, vel);
}
}

const std::vector<KindInfo>& allKinds()
{
    static const std::vector<KindInfo> kinds = buildKinds();
    return kinds;
}

const KindInfo& kindInfo (DeviceKind k)
{
    return allKinds()[(size_t) k];
}

namespace
{
std::vector<juce::uint32>& themePalette()
{
    static std::vector<juce::uint32> p;
    return p;
}
}

void setPalette (const std::vector<juce::uint32>& colours)
{
    themePalette() = colours;
}

juce::uint32 paletteColour (int i)
{
    if (const auto& p = themePalette(); ! p.empty()) return p[(size_t) (std::abs (i) % (int) p.size())];
    static constexpr juce::uint32 c[] = { 0xff7dc832, 0xff39b5e0, 0xffe8a33a, 0xffd9534f, 0xffa07ce0, 0xff3fc6a4, 0xffe0d24a, 0xffe07cb8, 0xff8fa7b5, 0xffb5d46a };
    return c[(size_t) (std::abs (i) % 10)];
}

juce::String DeviceModel::label() const
{
    return kind == DeviceKind::plugin ? plugin.name : juce::String (kindInfo (kind).name);
}

// ------------------------------------------------------------ lookup
namespace
{
template <typename V>
auto* findId (V& v, Id id)
{
    auto it = std::find_if (v.begin(), v.end(), [id] (auto& x) { return x.id == id; });
    return it == v.end() ? nullptr : &*it;
}

template <typename P>
auto findDevice (P& p, Id id) -> decltype (&p.channels.front().inst)
{
    for (auto& c : p.channels)
        if (c.inst.id == id) return &c.inst;
    for (auto& t : p.tracks)
        for (auto& d : t.fx)
            if (d.id == id) return &d;
    return nullptr;
}

template <typename P>
auto findClip (P& p, Id id) -> decltype (&p.lanes.front().clips.front())
{
    for (auto& l : p.lanes)
    {
        for (auto& c : l.clips)
            if (c.id == id) return &c;
        for (auto& s : l.slots)
            if (s && s->id == id) return &*s;
    }
    return nullptr;
}
}

Channel* Project::channel (Id i)
{
    return findId (channels, i);
}
MixTrack* Project::track (Id i)
{
    return findId (tracks, i);
}
Lane* Project::lane (Id i)
{
    return findId (lanes, i);
}
const Channel* Project::channel (Id i) const
{
    return findId (channels, i);
}
const MixTrack* Project::track (Id i) const
{
    return findId (tracks, i);
}
const Lane* Project::lane (Id i) const
{
    return findId (lanes, i);
}
DeviceModel* Project::device (Id i)
{
    return findDevice (*this, i);
}
const DeviceModel* Project::device (Id i) const
{
    return findDevice (*this, i);
}
Clip* Project::clip (Id i)
{
    return findClip (*this, i);
}
const Clip* Project::clip (Id i) const
{
    return findClip (*this, i);
}

PatternPtr Project::pattern (Id id) const
{
    for (auto& p : patterns)
        if (p->id == id) return p;
    return {};
}

Pattern* Project::editPattern (Id id)
{
    for (auto& p : patterns)
        if (p->id == id)
        {
            auto copy = std::make_shared<Pattern> (*p);
            auto* raw = copy.get();
            p = std::move (copy);
            return raw;
        }
    return nullptr;
}

Tick Project::songLength() const
{
    Tick end = 0;
    for (auto& l : lanes)
        for (auto& c : l.clips) end = std::max (end, c.start + c.length);
    return end;
}

bool Project::usesPlugin() const
{
    bool any = false;
    forEachDevice ([&] (auto& d) { any = any || d.kind == DeviceKind::plugin; });
    return any;
}

// ------------------------------------------------------------ editing helpers
DeviceModel Project::makeDevice (DeviceKind kind)
{
    DeviceModel d;
    d.id = newId();
    d.kind = kind;
    for (auto& p : kindInfo (kind).params) d.params.push_back (p.def);
    return d;
}

Channel& Project::addChannel (DeviceKind kind, const juce::String& name)
{
    Channel c;
    c.id = newId();
    c.name = name;
    c.colour = paletteColour ((int) channels.size());
    c.inst = makeDevice (kind);
    if (kind == DeviceKind::drums) c.rootKey = 60;
    channels.push_back (std::move (c));
    return channels.back();
}

Channel& Project::addPluginChannel (const PluginRef& ref)
{
    // A plug-in gets its own mixer track, so its level, effects and meters are there from the first note.
    const Id mix = addTrack (ref.name).id;
    auto& c = addChannel (DeviceKind::plugin, ref.name);
    c.inst.plugin = ref;
    c.track = mix;
    if (auto* t = track (mix)) t->colour = c.colour;
    return c;
}

MixTrack& Project::addTrack (const juce::String& name, bool isReturn)
{
    MixTrack t;
    t.id = newId();
    t.name = name;
    t.isReturn = isReturn;
    t.colour = paletteColour ((int) tracks.size());
    tracks.push_back (std::move (t));
    return tracks.back();
}

Pattern& Project::addPattern (const juce::String& name)
{
    auto p = std::make_shared<Pattern>();
    p->id = newId();
    p->name = name;
    p->colour = paletteColour ((int) patterns.size());
    p->length = barLength();
    auto* raw = p.get();
    patterns.push_back (std::move (p));
    return *raw;
}

Lane& Project::addLane (const juce::String& name)
{
    Lane l;
    l.id = newId();
    l.name = name;
    l.colour = paletteColour ((int) lanes.size());
    l.slots.resize (scenes.size());
    lanes.push_back (std::move (l));
    return lanes.back();
}

void Project::addScene()
{
    scenes.push_back ("Scene " + juce::String ((int) scenes.size() + 1));
    for (auto& l : lanes) l.slots.resize (scenes.size());
}

Clip Project::makePatternClip (Id pat, Tick start)
{
    Clip c;
    c.id = newId();
    c.pattern = pat;
    c.start = start;
    if (auto p = pattern (pat))
    {
        c.length = p->length;
        c.name = p->name;
    }
    return c;
}

void Project::removeChannel (Id id)
{
    std::erase_if (channels, [id] (auto& c) { return c.id == id; });
    for (size_t i = 0; i < patterns.size(); ++i)
        if (patterns[i]->notes.contains (id)) editPattern (patterns[i]->id)->notes.erase (id);
    validate (*this);
}

bool Project::removeTrack (Id id)
{
    if (id == 1) return false;
    std::erase_if (tracks, [id] (auto& t) { return t.id == id; });
    validate (*this);
    return true;
}

void Project::removePattern (Id id)
{
    std::erase_if (patterns, [id] (auto& p) { return p->id == id; });
    validate (*this);
}

// ------------------------------------------------------------ routing
namespace
{
std::vector<Id> outgoing (const Project& p, const MixTrack& t)
{
    std::vector<Id> out;
    if (t.id != 1) out.push_back (t.output);
    for (auto& s : t.sends) out.push_back (s.to);
    for (auto& other : p.tracks)
        for (auto& d : other.fx)
            if (d.sidechain == t.id) out.push_back (other.id);
    return out;
}

bool reaches (const Project& p, Id from, Id to)
{
    std::set<Id> seen;
    std::vector<Id> todo { from };
    while (! todo.empty())
    {
        const Id id = todo.back();
        todo.pop_back();
        if (id == to) return true;
        if (! seen.insert (id).second) continue;
        if (auto* t = p.track (id))
            for (Id next : outgoing (p, *t)) todo.push_back (next);
    }
    return false;
}
}

bool Project::canRoute (Id from, Id to) const
{
    return from != to && track (from) != nullptr && track (to) != nullptr && ! reaches (*this, to, from);
}

bool Project::hasRoutingCycle() const
{
    for (auto& t : tracks)
        for (Id next : outgoing (*this, t))
            if (reaches (*this, next, t.id)) return true;
    return false;
}

// ------------------------------------------------------------ notes
void sortNotes (std::vector<Note>& n)
{
    std::sort (n.begin(), n.end(), [] (const Note& a, const Note& b) { return a.start != b.start ? a.start < b.start : a.key < b.key; });
}

bool hasStep (const Pattern& p, Id ch, int step)
{
    auto it = p.notes.find (ch);
    if (it == p.notes.end()) return false;
    const Tick at = step * kStep;
    return std::any_of (it->second.begin(), it->second.end(), [at] (auto& n) { return n.start >= at && n.start < at + kStep; });
}

void toggleStep (Pattern& p, Id ch, int step, int key, float vel)
{
    auto& n = p.notes[ch];
    const Tick at = step * kStep;
    if (hasStep (p, ch, step))
        std::erase_if (n, [at] (auto& x) { return x.start >= at && x.start < at + kStep; });
    else
        n.push_back ({ at, kStep, key, vel });
    sortNotes (n);
}

float evaluate (const std::vector<Point>& pts, Tick at)
{
    return evaluateAt (pts, (double) at);
}

float evaluateAt (const std::vector<Point>& pts, double at)
{
    if (pts.empty()) return 0.5f;
    if (at <= (double) pts.front().at) return pts.front().value;
    if (at >= (double) pts.back().at) return pts.back().value;
    auto b = std::upper_bound (pts.begin(), pts.end(), at, [] (double t, const Point& p) { return t < (double) p.at; });
    auto a = b - 1;
    float x = (float) ((at - (double) a->at) / (double) std::max<Tick> (1, b->at - a->at));
    if (a->bend != 0) x = std::pow (x, std::exp2 (a->bend * 3));
    return a->value + (b->value - a->value) * x;
}

float fadeShape (float x, float bend)
{
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    if (bend != 0) x = std::pow (x, std::exp2 (-2 * bend));
    return std::sin (x * juce::MathConstants<float>::halfPi);
}
// ------------------------------------------------------------ validation
juce::StringArray validate (Project& p)
{
    juce::StringArray log;
    auto note = [&log] (const juce::String& s)
    {
        if (log.size() < 100) log.add (s);
    };
    Id top = std::max<Id> ({ p.nextId, 2, p.idBase });
    const auto mine = [&p] (Id id) { return p.idBase == 0 || (id >= p.idBase && id < p.idBase + 0x400000); };
    std::set<Id> ids;
    auto claim = [&] (Id& id, const char* what)
    {
        if (id == 0 || id > 0x7fffffff || ! ids.insert (id).second)
        {
            note (juce::String (what) + " had a bad or repeated id");
            while (ids.contains (top)) ++top;
            id = top++;
            ids.insert (id);
        }
        if (id >= top && mine (id)) top = id + 1;
    };
    auto text = [] (juce::String& s)
    {
        if (s.length() > 200) s = s.substring (0, 200);
    };

    p.bpm = sane (p.bpm, kMinBpm, kMaxBpm, 120.0);
    p.beatsPerBar = juce::jlimit (1, 16, p.beatsPerBar);
    if (p.key < -1 || p.key > 11) p.key = -1;
    p.loopStart = sane (p.loopStart, 0, kMaxTick);
    p.loopEnd = sane (p.loopEnd, p.loopStart + kStep, kMaxTick + kStep);
    p.launchQuantum = sane (p.launchQuantum, 0, kPpq * 64);
    text (p.title);

    // the master must be first and have id 1
    auto m = std::find_if (p.tracks.begin(), p.tracks.end(), [] (auto& t) { return t.id == 1; });
    if (m == p.tracks.end())
    {
        MixTrack master;
        master.id = 1;
        master.name = "Master";
        master.colour = 0xffc8ccd0;
        p.tracks.insert (p.tracks.begin(), master);
        note ("The master track was missing");
    }
    else if (m != p.tracks.begin())
        std::rotate (p.tracks.begin(), m, m + 1);

    auto cut = [&] (auto& v, size_t n, const char* what)
    {
        if (v.size() > n)
        {
            v.resize (n);
            note (juce::String ("Too many ") + what);
        }
    };
    cut (p.channels, (size_t) kMaxChannels, "channels");
    cut (p.tracks, (size_t) kMaxTracks, "tracks");
    cut (p.lanes, (size_t) kMaxLanes, "lanes");
    cut (p.scenes, (size_t) kMaxScenes, "scenes");
    cut (p.locators, 500, "locators");
    for (auto& l : p.locators)
    {
        claim (l.id, "A locator");
        text (l.name);
        l.at = sane (l.at, 0, kMaxTick);
    }
    std::stable_sort (p.locators.begin(), p.locators.end(), [] (auto& a, auto& b) { return a.at < b.at; });
    const auto badGroove = [&] (const Groove& g)
    {
        bool bad = g.perBeat < 1 || g.perBeat > 12 || g.steps.size() > 128 || g.name.length() > 200;
        for (auto& s : g.steps) bad = bad || ! (s.shift >= -0.5f && s.shift <= 0.5f) || ! (s.velocity >= 0.1f && s.velocity <= 2);
        return bad;
    };
    const auto fixGroove = [&] (Groove& g)
    {
        text (g.name);
        g.perBeat = juce::jlimit (1, 12, g.perBeat);
        if (g.steps.size() > 128) g.steps.resize (128);
        for (auto& s : g.steps)
        {
            s.shift = sane (s.shift, -0.5f, 0.5f, 0.0f);
            s.velocity = sane (s.velocity, 0.1f, 2.0f, 1.0f);
        }
    };
    for (auto& t : p.tracks)
    {
        auto& z = t.frozen;
        if (! z.on()) continue;
        double b = -1, s = -1;
        bool good = z.markers.size() >= 2 && z.markers.size() <= 20000 && z.length > 0 && z.length <= kMaxTick && ! t.isReturn && juce::File::isAbsolutePath (z.file);
        for (auto& k : z.markers)
        {
            good = good && std::isfinite (k.beat) && std::isfinite (k.seconds) && k.beat > b && k.seconds > s && k.seconds < 1e6;
            b = k.beat;
            s = k.seconds;
        }
        if (! good) z = {};
    }
    if (p.lyrics.length() > 50000) p.lyrics = p.lyrics.substring (0, 50000);
    cut (p.modulators, 64, "modulators");
    for (auto& mod : p.modulators)
    {
        claim (mod.id, "A modulator");
        text (mod.name);
        mod.kind = (Modulator::Kind) juce::jlimit (0, 3, (int) mod.kind);
        mod.rate = juce::jlimit (0, 13, mod.rate);
        mod.shape = juce::jlimit (0, 4, mod.shape);
        mod.hz = sane (mod.hz, 0.01f, 30.0f, 1.0f);
        mod.phase = sane (mod.phase, 0.0f, 1.0f, 0.0f);
        mod.smooth = sane (mod.smooth, 0.0f, 1.0f, 0.0f);
        mod.attack = sane (mod.attack, 0.1f, 500.0f, 5.0f);
        mod.release = sane (mod.release, 1.0f, 2000.0f, 120.0f);
        if (mod.steps.size() > 64) mod.steps.resize (64);
        for (auto& v : mod.steps) v = sane (v, 0.0f, 1.0f, 0.5f);
        if (mod.routes.size() > 32) mod.routes.resize (32);
        for (auto& r : mod.routes)
        {
            r.amount = sane (r.amount, -1.0f, 1.0f, 0.0f);
            r.base = sane (r.base, 0.0f, 1.0f, 0.5f);
            if (r.target.param < 0) r.target.param = 0;
        }
        // what is gone cannot be moved; the tempo must not be
        std::erase_if (mod.routes,
                       [&] (const ModRoute& r)
                       {
                           switch (r.target.kind)
                           {
                               case Target::Kind::device: return p.device (r.target.id) == nullptr;
                               case Target::Kind::trackGain:
                               case Target::Kind::trackPan: return p.track (r.target.id) == nullptr;
                               case Target::Kind::channelGain:
                               case Target::Kind::channelPan: return p.channel (r.target.id) == nullptr;
                               default: return true;
                           }
                       });
        if (p.track (mod.source) == nullptr) mod.source = 1;
    }
    cut (p.layout, 32, "windows");
    for (auto& w : p.layout)
    {
        text (w.what);
        text (w.page);
        w.w = juce::jlimit (0, 100000, w.w);
        w.h = juce::jlimit (0, 100000, w.h);
    }
    cut (p.grooves, 256, "grooves");
    for (auto& g : p.grooves)
    {
        claim (g.id, "A groove");
        fixGroove (g);
    }
    cut (p.patterns, 2000, "patterns");
    cut (p.bindings, 128, "bindings");

    auto fixDevice = [&] (DeviceModel& d, bool instrument)
    {
        claim (d.id, "A device");
        if ((int) d.kind < 0 || (int) d.kind > (int) DeviceKind::rack) d.kind = DeviceKind::none;
        d.chain = juce::jlimit (0, 7, d.chain);
        if (d.kind != DeviceKind::rack)
        {
            d.maps.clear();
            d.labels.clear();
        }
        if (d.labels.size() > 16) d.labels.resize (16);
        for (auto& s : d.labels) text (s);
        if (d.maps.size() > 128) d.maps.resize (128);
        for (auto& m : d.maps)
        {
            m.macro = juce::jlimit (0, 7, m.macro);
            m.param = juce::jlimit (0, 100000, m.param);
            m.from = sane (m.from, 0.0f, 1.0f, 0.0f);
            m.to = sane (m.to, 0.0f, 1.0f, 1.0f);
        }
        auto& info = kindInfo (d.kind);
        if (d.kind != DeviceKind::plugin && d.kind != DeviceKind::none && info.instrument != instrument)
        {
            note ("A device was in the wrong place");
            d.kind = DeviceKind::none;
            d.params.clear();
            return;
        }
        if (d.kind != DeviceKind::slicer) d.cuts.clear();
        std::erase_if (d.cuts, [] (double t) { return ! (t >= 0 && t < 40000); });
        std::sort (d.cuts.begin(), d.cuts.end());
        if (d.cuts.size() > 128) d.cuts.resize (128);
        if (d.kind == DeviceKind::plugin)
        {
            if (d.params.size() > 4096) d.params.resize (4096);
            return;
        }
        const auto& params = kindInfo (d.kind).params;
        for (size_t i = d.params.size(); i < params.size(); ++i) d.params.push_back (params[i].def);
        d.params.resize (params.size());
        for (size_t i = 0; i < params.size(); ++i) d.params[i] = sane (d.params[i], params[i].min, params[i].max, params[i].def);
    };

    for (auto& t : p.tracks) claim (t.id, "A track");
    for (auto& c : p.channels) claim (c.id, "A channel");
    for (auto& l : p.lanes) claim (l.id, "A lane");
    for (auto& pat : p.patterns)
        if (pat->id == 0 || ids.contains (pat->id))
        {
            auto copy = std::make_shared<Pattern> (*pat);
            claim (copy->id, "A pattern");
            pat = std::move (copy);
        }
        else
        {
            ids.insert (pat->id);
            if (pat->id >= top && mine (pat->id)) top = pat->id + 1;
        }

    for (auto& t : p.tracks)
    {
        text (t.name);
        cut (t.fx, (size_t) kMaxFx, "effects");
        for (auto& d : t.fx) fixDevice (d, false);
        t.gain = sane (t.gain, 0.0f, kMaxGain, 1.0f);
        t.pan = sane (t.pan, -1.0f, 1.0f, 0.0f);
        t.width = sane (t.width, 0.0f, 2.0f, 1.0f);
        if (t.id == 1)
        {
            t.output = 0;
            t.sends.clear();
            t.isReturn = false;
            t.frozen = {};
        }
        else if (p.track (t.output) == nullptr || t.output == t.id)
            t.output = 1;
        std::erase_if (t.sends, [&] (auto& s) { return s.to == 1 || s.to == t.id || p.track (s.to) == nullptr; });
        cut (t.sends, 16, "sends");
        for (auto& s : t.sends) s.gain = sane (s.gain, 0.0f, kMaxGain, 0.0f);
        for (auto& d : t.fx)
            if (d.sidechain != 0 && (p.track (d.sidechain) == nullptr || d.sidechain == t.id)) d.sidechain = 0;
        // a rack's members follow it straight after, in their order; anything else is not in a rack
        {
            std::vector<DeviceModel> ordered;
            std::vector<bool> taken (t.fx.size(), false);
            for (size_t i = 0; i < t.fx.size(); ++i)
            {
                if (taken[i]) continue;
                auto& d = t.fx[i];
                const bool member = d.rack != 0 && d.kind != DeviceKind::rack &&
                                    std::any_of (t.fx.begin(), t.fx.end(), [&] (auto& r) { return r.id == d.rack && r.kind == DeviceKind::rack; });
                if (! member) d.rack = 0;
                if (d.rack != 0) continue;      // placed after its rack
                ordered.push_back (d);
                taken[i] = true;
                if (d.kind != DeviceKind::rack) continue;
                for (size_t j = 0; j < t.fx.size(); ++j)
                    if (! taken[j] && t.fx[j].rack == d.id && t.fx[j].kind != DeviceKind::rack)
                    {
                        ordered.push_back (t.fx[j]);
                        taken[j] = true;
                    }
            }
            for (size_t i = 0; i < t.fx.size(); ++i)
                if (! taken[i])
                {
                    auto d = t.fx[i];      // a rack inside a rack, or one whose rack came later: on its own
                    d.rack = 0;
                    ordered.push_back (d);
                }
            t.fx = std::move (ordered);
        }
    }
    // a macro's control must exist
    for (auto& t : p.tracks)
        for (auto& d : t.fx)
            std::erase_if (d.maps, [&] (const MacroMap& m) { return p.device (m.device) == nullptr || m.device == d.id; });
    if (p.hasRoutingCycle())
    {
        note ("The mixer routing contained a loop");
        for (auto& t : p.tracks)
        {
            if (t.id != 1) t.output = 1;
            t.sends.clear();
            for (auto& d : t.fx) d.sidechain = 0;
        }
    }

    for (auto& c : p.channels)
    {
        text (c.name);
        fixDevice (c.inst, true);
        c.inst.sidechain = 0;
        {
            auto& v = c.velocity;
            v.mode = juce::jlimit (0, 2, v.mode);
            v.drive = sane (v.drive, -1.0f, 1.0f, 0.0f);
            v.compand = sane (v.compand, -1.0f, 1.0f, 0.0f);
            v.outHigh = sane (v.outHigh, 0.005f, 1.0f, 1.0f);
            v.outLow = sane (v.outLow, 0.005f, 1.0f, 1.0f / 127);
            v.lowest = sane (v.lowest, 0.0f, 1.0f, 0.0f);
            v.range = sane (v.range, 0.0f, 1.0f, 1.0f);
            v.random = sane (v.random, 0.0f, 0.5f, 0.0f);
        }
        c.gain = sane (c.gain, 0.0f, kMaxGain, 0.8f);
        c.pan = sane (c.pan, -1.0f, 1.0f, 0.0f);
        c.rootKey = juce::jlimit (0, 127, c.rootKey);
        c.bendRange = juce::jlimit (1, 48, c.bendRange);
        if (p.track (c.track) == nullptr) c.track = 1;
        if (c.midiTo == c.id || p.channel (c.midiTo) == nullptr) c.midiTo = 0;
    }
    for (auto& c : p.channels)      // chains of MIDI must end
    {
        Id at = c.midiTo;
        for (int hops = 0; at != 0; ++hops)
        {
            if (at == c.id || hops > kMaxChannels)
            {
                c.midiTo = 0;
                note ("A MIDI route looped");
                break;
            }
            at = p.channel (at)->midiTo;
        }
    }

    for (auto& pat : p.patterns)
    {
        bool bad = pat->length < kStep || pat->length > kPpq * 4 * 256 || ! (pat->swing >= 0 && pat->swing <= 1) || pat->name.length() > 200 || badGroove (pat->groove) ||
                   pat->groove.id != 0 || ! (pat->grooveTiming >= 0 && pat->grooveTiming <= 1.5f) || ! (pat->grooveVelocity >= 0 && pat->grooveVelocity <= 1) ||
                   ! (pat->grooveRandom >= 0 && pat->grooveRandom <= 1);
        for (auto& [id, notes] : pat->notes)
        {
            bad = bad || p.channel (id) == nullptr || notes.size() > 100000;
            for (size_t i = 0; i < notes.size(); ++i)
            {
                auto& n = notes[i];
                bad = bad || n.start < 0 || n.start > kMaxTick || n.length < 1 || n.length > kMaxTick || n.key < 0 || n.key > 127 || ! (n.velocity > 0 && n.velocity <= 1) ||
                      ! (n.deviation >= 0 && n.deviation <= 1) || ! (n.chance >= 0 && n.chance <= 1) || ! (n.release >= 0 && n.release <= 1) ||
                      ! (n.pan >= -1 && n.pan <= 1) || ! (n.slide >= -48 && n.slide <= 48);
                bad = bad || (i > 0 && n.start < notes[i - 1].start);
            }
        }
        if (! bad) continue;
        auto copy = std::make_shared<Pattern> (*pat);
        copy->length = sane (copy->length, kStep, kPpq * 4 * 256);
        copy->swing = sane (copy->swing, 0.0f, 1.0f, 0.0f);
        fixGroove (copy->groove);
        copy->groove.id = 0;
        copy->grooveTiming = sane (copy->grooveTiming, 0.0f, 1.5f, 1.0f);
        copy->grooveVelocity = sane (copy->grooveVelocity, 0.0f, 1.0f, 0.5f);
        copy->grooveRandom = sane (copy->grooveRandom, 0.0f, 1.0f, 0.0f);
        text (copy->name);
        for (auto it = copy->notes.begin(); it != copy->notes.end();)
        {
            if (p.channel (it->first) == nullptr)
            {
                it = copy->notes.erase (it);
                continue;
            }
            auto& notes = it->second;
            if (notes.size() > 100000) notes.resize (100000);
            for (auto& n : notes)
            {
                n.start = sane (n.start, 0, kMaxTick);
                n.length = sane (n.length, 1, kMaxTick);
                n.key = juce::jlimit (0, 127, n.key);
                n.velocity = sane (n.velocity, 0.005f, 1.0f, 0.8f);
                n.deviation = sane (n.deviation, 0.0f, 1.0f, 0.0f);
                n.chance = sane (n.chance, 0.0f, 1.0f, 1.0f);
                n.release = sane (n.release, 0.0f, 1.0f, 0.5f);
                n.pan = sane (n.pan, -1.0f, 1.0f, 0.0f);
                n.slide = sane (n.slide, -48.0f, 48.0f, 0.0f);
            }
            sortNotes (notes);
            ++it;
        }
        pat = std::move (copy);
    }

    auto fixTarget = [&] (Target& t)
    {
        bool ok = true;
        switch (t.kind)
        {
            case Target::Kind::device: ok = p.device (t.id) != nullptr && t.param >= 0 && t.param < 100000; break;
            case Target::Kind::trackGain:
            case Target::Kind::trackPan: ok = p.track (t.id) != nullptr; break;
            case Target::Kind::channelGain:
            case Target::Kind::channelPan: ok = p.channel (t.id) != nullptr; break;
            case Target::Kind::none:
            case Target::Kind::tempo:
            case Target::Kind::clipGain: break;
            default: ok = false;
        }
        if (! ok) t = {};
    };
    auto fixClip = [&] (Clip& c) -> bool
    {
        claim (c.id, "A clip");
        text (c.name);
        if ((int) c.type < 0 || (int) c.type > 2) return false;
        c.start = sane (c.start, 0, kMaxTick);
        c.length = sane (c.length, kPpq / 64, kMaxTick);
        c.offset = sane (c.offset, 0, kMaxTick);
        c.loopLength = sane (c.loopLength, 0, kMaxTick);
        if (c.loopLength > 0) c.loopLength = std::max<Tick> (c.loopLength, kPpq / 16);
        c.fadeIn = c.type == ClipType::audio ? sane (c.fadeIn, 0, c.length) : 0;
        c.fadeOut = c.type == ClipType::audio ? sane (c.fadeOut, 0, c.length - c.fadeIn) : 0;
        c.fadeInBend = sane (c.fadeInBend, -1.0f, 1.0f, 0.0f);
        c.fadeOutBend = sane (c.fadeOutBend, -1.0f, 1.0f, 0.0f);
        c.rating = juce::jlimit (0, 3, c.rating);
        if ((int) c.followA < 0 || (int) c.followA > (int) Follow::stop) c.followA = Follow::none;
        if ((int) c.followB < 0 || (int) c.followB > (int) Follow::stop) c.followB = Follow::none;
        c.followChance = sane (c.followChance, 0.0f, 1.0f, 1.0f);
        c.followAfter = sane (c.followAfter, 0, kPpq * 4 * 1024);
        if (c.type == ClipType::automation) c.envelopes.clear();
        cut (c.envelopes, 64, "clip envelopes");
        for (auto& e : c.envelopes)
        {
            fixTarget (e.target);
            if (e.target.kind == Target::Kind::tempo || (e.target.kind == Target::Kind::clipGain && c.type != ClipType::audio)) e.target = {};
            cut (e.points, 10000, "envelope points");
            for (auto& pt : e.points)
            {
                pt.at = sane (pt.at, 0, kMaxTick);
                pt.value = sane (pt.value, 0.0f, 1.0f, 0.5f);
                pt.bend = sane (pt.bend, -1.0f, 1.0f, 0.0f);
            }
            std::stable_sort (e.points.begin(), e.points.end(), [] (auto& a, auto& b) { return a.at < b.at; });
        }
        std::erase_if (c.envelopes, [] (auto& e) { return e.target.kind == Target::Kind::none || e.points.empty(); });
        if (c.type == ClipType::pattern && ! p.pattern (c.pattern)) return false;
        if (c.type == ClipType::audio)
        {
            auto& a = c.audio;
            a.gain = sane (a.gain, 0.0f, 4.0f, 1.0f);
            a.semitones = sane (a.semitones, -48.0f, 48.0f, 0.0f);
            cut (a.markers, 1000, "warp markers");
            for (auto& w : a.markers)
            {
                w.beat = sane (w.beat, -1e5, 1e5, 0.0);
                w.seconds = sane (w.seconds, -1e5, 1e5, 0.0);
            }
            std::sort (a.markers.begin(), a.markers.end(), [] (auto& x, auto& y) { return x.beat < y.beat; });
            for (size_t i = 1; i < a.markers.size();)
                if (a.markers[i].beat - a.markers[i - 1].beat < 0.01 || a.markers[i].seconds <= a.markers[i - 1].seconds)
                    a.markers.erase (a.markers.begin() + (std::ptrdiff_t) i);
                else
                    ++i;
            if (a.markers.size() < 2) a.warp = false;
        }
        if (c.type == ClipType::automation)
        {
            fixTarget (c.target);
            if (c.target.kind == Target::Kind::clipGain) c.target = {};      // belongs to an audio clip of its own
            cut (c.points, 10000, "automation points");
            for (auto& pt : c.points)
            {
                pt.at = sane (pt.at, 0, kMaxTick);
                pt.value = sane (pt.value, 0.0f, 1.0f, 0.5f);
                pt.bend = sane (pt.bend, -1.0f, 1.0f, 0.0f);
            }
            std::stable_sort (c.points.begin(), c.points.end(), [] (auto& a, auto& b) { return a.at < b.at; });
        }
        return true;
    };
    for (auto& l : p.lanes)
    {
        text (l.name);
        if (p.track (l.track) == nullptr) l.track = 1;
        l.input = juce::jlimit (-64, 64, l.input);
        l.monitor = juce::jlimit (0, 2, l.monitor);
        l.role = juce::jlimit (0, 2, l.role);
        l.inputGain = sane (l.inputGain, -24.0f, 24.0f, 0.0f);
        cut (l.clips, 20000, "clips");
        std::erase_if (l.clips, [&] (auto& c) { return ! fixClip (c); });
        std::stable_sort (l.clips.begin(), l.clips.end(), [] (auto& a, auto& b) { return a.start < b.start; });
        l.slots.resize (p.scenes.size());
        for (auto& s : l.slots)
            if (s && (! fixClip (*s) || s->type == ClipType::automation)) s.reset();
    }
    for (auto& b : p.bindings)
    {
        b.cc = juce::jlimit (0, 127, b.cc);
        fixTarget (b.target);
    }
    std::erase_if (p.bindings, [] (auto& b) { return b.target.kind == Target::Kind::none; });
    // window places only for plug-ins still in the song
    std::erase_if (p.editors, [&p] (auto& e) { return p.device (e.first) == nullptr; });
    p.nextId = top;
    return log;
}

// ------------------------------------------------------------ templates
Project Project::blank()
{
    Project p;
    MixTrack master;
    master.id = 1;
    master.name = "Master";
    master.colour = 0xffc8ccd0;
    master.output = 0;
    p.tracks.push_back (master);
    p.tracks[0].fx.push_back (p.makeDevice (DeviceKind::limiter));
    for (int i = 0; i < 6; ++i) p.addScene();
    for (int i = 0; i < 6; ++i) p.addLane ("Lane " + juce::String (i + 1));
    p.addPattern ("Pattern 1");
    return p;
}

Project Project::houseTemplate()
{
    Project p = blank();
    p.title = "House starter";
    p.bpm = 126;
    const Id drums = p.addTrack ("Drums").id, bass = p.addTrack ("Bass").id, chords = p.addTrack ("Chords").id;
    const Id space = p.addTrack ("Space", true).id;
    p.track (space)->fx.push_back (p.makeDevice (DeviceKind::reverb));
    p.track (space)->fx.back().params[6] = 1;
    p.track (chords)->sends.push_back ({ space, 0.35f });
    auto comp = p.makeDevice (DeviceKind::compressor);
    comp.sidechain = drums;
    comp.params[0] = -30;
    comp.params[2] = 1;
    p.track (bass)->fx.push_back (comp);
    comp.id = p.newId();
    p.track (chords)->fx.push_back (comp);

    auto drum = [&] (const char* name, int type, float gain)
    {
        auto& c = p.addChannel (DeviceKind::drums, name);
        c.inst.params[0] = (float) type;
        c.track = drums;
        c.gain = gain;
        return c.id;
    };
    const Id kick = drum ("Kick", 0, 0.8f), clap = drum ("Clap", 2, 0.5f), hat = drum ("Closed hat", 3, 0.35f), open = drum ("Open hat", 4, 0.35f),
             shake = drum ("Shaker", 7, 0.25f);
    auto& b = p.addChannel (DeviceKind::synth, "Bass");
    b.track = bass;
    b.gain = 0.6f;
    b.rootKey = 36;
    const Id bassId = b.id;
    b.inst.params = { 1, 3, 0.4f, 0, 4, 1, 0.5f, 0, 500, 0.2f, 0.35f, 180, 1, 250, 0.4f, 60, 0, 1, 0.8f };
    auto& s = p.addChannel (DeviceKind::synth, "Chords");
    s.track = chords;
    s.gain = 0.45f;
    const Id chordId = s.id;
    s.inst.params = { 0, 0, 0.5f, 0, 14, 3, 0, 0, 1800, 0.15f, 0.35f, 250, 2, 300, 0.25f, 250, 0, 0, 0.5f };

    auto* beat = p.editPattern (p.patterns[0]->id);
    beat->name = "Beat";
    beat->swing = 0.15f;
    addFour (*beat, kick, { 0, 4, 8, 12 }, 60, 0.95f);
    addFour (*beat, clap, { 4, 12 }, 60);
    addFour (*beat, hat, { 0, 3, 6, 7, 10, 14 }, 60, 0.6f);
    addFour (*beat, open, { 2, 6, 10, 14 }, 60, 0.7f);
    addFour (*beat, shake, { 1, 3, 5, 7, 9, 11, 13, 15 }, 60, 0.5f);
    auto& bassline = p.addPattern ("Bassline");
    bassline.length = kPpq * 8;
    for (auto [st, key] : { std::pair (2, 45), { 5, 45 }, { 7, 48 }, { 10, 45 }, { 14, 43 }, { 18, 41 }, { 21, 41 }, { 23, 45 }, { 26, 43 }, { 30, 43 } })
        bassline.notes[bassId].push_back ({ st * kStep, kStep, key - 12, 0.85f });
    auto& pads = p.addPattern ("Stabs");
    pads.length = kPpq * 8;
    for (auto [st, root] : { std::pair (0, 57), { 3, 57 }, { 6, 57 }, { 11, 57 }, { 16, 53 }, { 19, 53 }, { 22, 55 }, { 27, 55 } })
        for (int iv : { 0, root == 57 ? 3 : 4, 7, root == 57 ? 10 : 11 }) pads.notes[chordId].push_back ({ st * kStep, kStep + kStep / 2, root + iv, 0.7f });
    for (auto& pt : p.patterns)
        for (auto& [id, notes] : p.editPattern (pt->id)->notes) sortNotes (notes);
    const Id beatId = p.patterns[0]->id, bassPat = p.patterns[1]->id, stabPat = p.patterns[2]->id;
    const char* names[] = { "Beat", "Bass", "Chords" };
    const Id pats[] = { beatId, bassPat, stabPat };
    for (size_t i = 0; i < 3; ++i)
    {
        p.lanes[i].name = names[i];
        auto c = p.makePatternClip (pats[i], (Tick) i * kPpq * 16);
        c.length = kPpq * 64 - c.start;
        p.lanes[i].clips.push_back (c);
        for (size_t sc = i; sc < 3; ++sc) p.lanes[i].slots[sc] = p.makePatternClip (pats[i], 0);
    }
    p.scenes[0] = "Beat";
    p.scenes[1] = "+ Bass";
    p.scenes[2] = "Full";
    p.loopEnd = kPpq * 64;
    validate (p);
    return p;
}

Project Project::bassTemplate()
{
    Project p = blank();
    p.title = "Bass 140 starter";
    p.bpm = 140;
    const Id drums = p.addTrack ("Drums").id, bass = p.addTrack ("Bass").id;
    auto fl = p.makeDevice (DeviceKind::filter);
    fl.params[1] = 6000;
    fl.params[3] = 9;
    p.track (bass)->fx.push_back (fl);
    auto comp = p.makeDevice (DeviceKind::compressor);
    comp.sidechain = drums;
    comp.params[0] = -28;
    p.track (bass)->fx.push_back (comp);
    auto drum = [&] (const char* name, int type, float gain)
    {
        auto& c = p.addChannel (DeviceKind::drums, name);
        c.inst.params[0] = (float) type;
        c.track = drums;
        c.gain = gain;
        return c.id;
    };
    const Id kick = drum ("Kick", 0, 0.8f), snare = drum ("Snare", 1, 0.65f), hat = drum ("Hat", 3, 0.3f);
    auto& b = p.addChannel (DeviceKind::synth, "Wobble");
    b.track = bass;
    b.gain = 0.55f;
    b.rootKey = 31;
    b.inst.params = { 0, 1, 0.5f, 0, 18, 3, 0.8f, 0, 900, 0.45f, 0.5f, 400, 2, 600, 0.8f, 80, 0.2f, 1, 0.7f };
    const Id bassId = b.id;
    auto* beat = p.editPattern (p.patterns[0]->id);
    beat->name = "Half-time";
    addFour (*beat, kick, { 0, 10 }, 60, 0.95f);
    addFour (*beat, snare, { 8 }, 60, 0.95f);
    addFour (*beat, hat, { 0, 2, 4, 6, 8, 10, 12, 13, 14, 15 }, 60, 0.5f);
    auto& line = p.addPattern ("Wobble");
    line.length = kPpq * 8;
    for (const auto& [st, len, key] : { std::tuple (0, 6, 31), { 6, 2, 34 }, { 8, 8, 31 }, { 16, 4, 29 }, { 20, 4, 31 }, { 24, 8, 26 } })
        line.notes[bassId].push_back ({ st * kStep, len * kStep - 10, key, 0.9f });
    const Id ids[] = { p.patterns[0]->id, p.patterns[1]->id };
    for (size_t i = 0; i < 2; ++i)
    {
        auto c = p.makePatternClip (ids[i], 0);
        c.length = kPpq * 32;
        p.lanes[i].clips.push_back (c);
        p.lanes[i].slots[0] = p.makePatternClip (ids[i], 0);
        p.lanes[i].name = p.patterns[i]->name;
    }
    p.loopEnd = kPpq * 32;
    validate (p);
    return p;
}
}
