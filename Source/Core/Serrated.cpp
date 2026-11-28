#include "Core/Serrated.h"
#include <deque>
#include <string>

namespace lb::ser
{
const char* const kTableNames = "Basic shapes|Pulse width|Saw stack|Harmonics|Vowels|Hoover|Rave stab|Reese|FM bell|Digital|Organ|Fold|Sync sweep|Growl|Your file";
const char* const kWarpNames = "Off|Sync|Bend|Pulse width|Mirror|Flip|Quantize|FM from next|AM from next|Phase distort|Fold";
const char* const kFilterNames = "Low 12|Low 24|High 12|High 24|Band|Notch|Peak|Ladder|Comb +|Comb -|Vowel|Phase";
const char* const kLfoShapes = "Sine|Triangle|Saw up|Saw down|Square|Random steps|Smooth random|Bounce|Stairs|Drawn";
const char* const kOscModeNames = "Wavetable|Granular|Spectral|Multisample";
const char* const kFxOrderNames = "Rack, EQ, Multiband|EQ, Rack, Multiband|EQ, Multiband, Rack|Multiband, EQ, Rack";
const char* const kSyncNames = "Free|8 bars|4 bars|2 bars|1 bar|1/2|1/4|1/8|1/16|1/32|1/4 dotted|1/8 dotted|1/4 triplet|1/8 triplet|1/16 triplet";
const double kSyncBeats[] = { 0, 32, 16, 8, 4, 2, 1, 0.5, 0.25, 0.125, 1.5, 0.75, 2.0 / 3, 1.0 / 3, 1.0 / 6 };
const char* const kDelayBeatNames = "1/1|1/2|1/4|1/8|1/16|1/4 dotted|1/8 dotted|1/4 triplet|1/8 triplet";
const double kDelayBeats[] = { 4, 2, 1, 0.5, 0.25, 1.5, 0.75, 2.0 / 3, 1.0 / 3 };

namespace
{
using C = ParamInfo::Curve;
const char* keep (const juce::String& s)
{
    static std::deque<std::string> pool;      // names made up here live as long as the program
    pool.push_back (s.toStdString());
    return pool.back().c_str();
}

juce::String sourceList()
{
    juce::StringArray a;
    for (int i = 0; i < kNumSources; ++i) a.add (sourceName (i));
    return a.joinIntoString ("|");
}
}

juce::String sourceName (int s)
{
    if (s <= srcOff || s >= kNumSources) return "Off";
    if (s < srcLfo1) return "Env " + juce::String (s - srcEnv1 + 1);
    if (s < srcMacro1) return "LFO " + juce::String (s - srcLfo1 + 1);
    if (s < srcVelocity) return "Macro " + juce::String (s - srcMacro1 + 1);
    switch (s)
    {
        case srcVelocity: return "Velocity";
        case srcNote: return "Note";
        case srcModWheel: return "Mod wheel";
        case srcAftertouch: return "Pressure";
        case srcBend: return "Pitch bend";
        case srcSlide: return "Slide";
        case srcNotePressure: return "Note pressure";
        default: return "Random";
    }
}

std::vector<ParamInfo> makeParams()
{
    std::vector<ParamInfo> v;
    v.reserve ((size_t) kNumParams);
    auto add = [&] (const juce::String& id, const juce::String& name, float lo, float hi, float def, C curve, const char* unit = "", const char* choices = "")
    { v.push_back ({ keep (id), keep (name), lo, hi, def, curve, unit, choices }); };
    const char* routes = "Filter 1|Filter 2|Both filters|Straight out";
    for (int i = 0; i < kOscs; ++i)
    {
        const juce::String o = juce::String::charToString ((juce::juce_wchar) ('A' + i)), id = "osc" + o;
        add (id + "On", "Osc " + o + " on", 0, 1, i == 0 ? 1.0f : 0.0f, C::toggle);
        add (id + "Level", "Osc " + o + " level", 0, 1, 0.75f, C::linear, "%");
        add (id + "Pan", "Osc " + o + " pan", -1, 1, 0, C::linear);
        add (id + "Oct", "Osc " + o + " octave", -4, 4, 0, C::linear, "oct");
        add (id + "Semi", "Osc " + o + " semitones", -24, 24, 0, C::linear, "st");
        add (id + "Fine", "Osc " + o + " fine", -100, 100, 0, C::linear, "ct");
        add (id + "Table", "Osc " + o + " table", 0, (float) kNumTables, i == 0 ? 0.0f : (float) i, C::choice, "", kTableNames);
        add (id + "Pos", "Osc " + o + " position", 0, 1, i == 0 ? 0.66f : 0.0f, C::linear, "%");
        add (id + "Warp", "Osc " + o + " warp", 0, kNumWarps - 1, 0, C::choice, "", kWarpNames);
        add (id + "WarpAmt", "Osc " + o + " warp amount", 0, 1, 0, C::linear, "%");
        add (id + "Unison", "Osc " + o + " unison", 1, 16, 1, C::linear, "voices");
        add (id + "Detune", "Osc " + o + " detune", 0, 1, 0.2f, C::linear, "%");
        add (id + "Blend", "Osc " + o + " blend", 0, 1, 0.75f, C::linear, "%");
        add (id + "Width", "Osc " + o + " width", 0, 1, 1, C::linear, "%");
        add (id + "Phase", "Osc " + o + " phase", 0, 1, 0, C::linear, "%");
        add (id + "Rand", "Osc " + o + " random phase", 0, 1, 1, C::linear, "%");
        add (id + "Route", "Osc " + o + " goes to", 0, 3, 0, C::choice, "", routes);
    }
    add ("subOn", "Sub on", 0, 1, 0, C::toggle);
    add ("subShape", "Sub shape", 0, 3, 0, C::choice, "", "Sine|Triangle|Saw|Square");
    add ("subOct", "Sub octave", 0, 2, 0, C::choice, "", "One down|Two down|Three down");
    add ("subLevel", "Sub level", 0, 1, 0.6f, C::linear, "%");
    add ("subPan", "Sub pan", -1, 1, 0, C::linear);
    add ("subRoute", "Sub goes to", 0, 3, 3, C::choice, "", routes);
    add ("noiseOn", "Noise on", 0, 1, 0, C::toggle);
    add ("noiseType", "Noise type", 0, 4, 0, C::choice, "", "White|Pink|Crackle|Digital|Vinyl");
    add ("noiseLevel", "Noise level", 0, 1, 0.3f, C::linear, "%");
    add ("noisePan", "Noise pan", -1, 1, 0, C::linear);
    add ("noiseColour", "Noise colour", 0, 1, 0.5f, C::linear, "%");
    add ("noiseRoute", "Noise goes to", 0, 3, 0, C::choice, "", routes);
    for (int i = 0; i < kLayers; ++i)
    {
        const juce::String n (i + 1), id = "layer" + n, L = "Layer " + n + " ";
        add (id + "On", L + "on", 0, 1, 0, C::toggle);
        add (id + "Level", L + "level", 0, 1, 0.8f, C::linear, "%");
        add (id + "Pan", L + "pan", -1, 1, 0, C::linear);
        add (id + "Semi", L + "tune", -48, 48, 0, C::linear, "st");
        add (id + "Fine", L + "fine", -100, 100, 0, C::linear, "ct");
        add (id + "Channel", L + "MIDI channel", 0, 16, 0, C::choice, "", "Omni|1|2|3|4|5|6|7|8|9|10|11|12|13|14|15|16");
        add (id + "Low", L + "lowest key", 0, 127, 0, C::linear);
        add (id + "High", L + "highest key", 0, 127, 127, C::linear);
        add (id + "Start", L + "start", 0, 1, 0, C::linear, "%");
        add (id + "Loop", L + "loop", 0, 1, 0, C::toggle);
        add (id + "LoopStart", L + "loop start", 0, 1, 0.25f, C::linear, "%");
        add (id + "LoopEnd", L + "loop end", 0, 1, 1, C::linear, "%");
        add (id + "Reverse", L + "reverse", 0, 1, 0, C::toggle);
        add (id + "Dirty", L + "dirt", 0, 1, 0.35f, C::linear, "%");
        add (id + "Bits", L + "bits", 4, 16, 12, C::linear, "bits");
        add (id + "Expand", L + "stretch voice", 0, 1, 0, C::toggle);
        add (id + "ExpandAmt", L + "stretch", 0, 1, 0.5f, C::linear, "%");
        add (id + "A", L + "attack", 0.5f, 5000, 1, C::logarithmic, "ms");
        add (id + "D", L + "decay", 5, 10000, 800, C::logarithmic, "ms");
        add (id + "S", L + "sustain", 0, 1, 1, C::linear, "%");
        add (id + "R", L + "release", 5, 10000, 120, C::logarithmic, "ms");
        add (id + "PitchEnv", L + "pitch envelope", -48, 48, 0, C::linear, "st");
        add (id + "PA", L + "pitch attack", 0.5f, 5000, 1, C::logarithmic, "ms");
        add (id + "PD", L + "pitch decay", 5, 10000, 300, C::logarithmic, "ms");
        add (id + "PS", L + "pitch sustain", 0, 1, 0, C::linear, "%");
        add (id + "PR", L + "pitch release", 5, 10000, 200, C::logarithmic, "ms");
        add (id + "Route", L + "goes to", 0, 3, 3, C::choice, "", routes);
    }
    add ("delayOn", "Rave delay on", 0, 1, 0, C::toggle);
    add ("delaySync", "Rave delay in time", 0, 1, 1, C::toggle);
    add ("delayTime", "Rave delay time", 10, 2000, 375, C::logarithmic, "ms");
    add ("delayBeats", "Rave delay beats", 0, 8, 6, C::choice, "", kDelayBeatNames);
    add ("delayFeedback", "Rave delay feedback", 0, 0.95f, 0.45f, C::linear, "%");
    add ("delayVolume", "Rave delay volume", 0, 1, 0.4f, C::linear, "%");
    add ("delayPong", "Rave delay ping pong", 0, 1, 1, C::toggle);
    add ("delaySpread", "Rave delay spread", 0, 1, 0.5f, C::linear, "%");
    for (int i = 0; i < kFilters; ++i)
    {
        const juce::String n (i + 1), id = "filter" + n, F = "Filter " + n + " ";
        add (id + "On", F + "on", 0, 1, i == 0 ? 1.0f : 0.0f, C::toggle);
        add (id + "Type", F + "type", 0, kNumFilterTypes - 1, i == 0 ? (float) ftLow24 : (float) ftHigh12, C::choice, "", kFilterNames);
        add (id + "Cutoff", F + "cutoff", 20, 20000, i == 0 ? 9000.0f : 120.0f, C::logarithmic, "Hz");
        add (id + "Res", F + "resonance", 0, 1, 0.15f, C::linear, "%");
        add (id + "Drive", F + "drive", 0, 1, 0, C::linear, "%");
        add (id + "Key", F + "key follow", 0, 1, 0, C::linear, "%");
        add (id + "Mix", F + "mix", 0, 1, 1, C::linear, "%");
    }
    add ("filterMode", "Filters", 0, 1, 0, C::choice, "", "One after the other|Side by side");
    for (int i = 0; i < kEnvs; ++i)
    {
        const juce::String n (i + 1), id = "env" + n, E = "Env " + n + " ";
        add (id + "A", E + "attack", 0.5f, 10000, i == 0 ? 2.0f : 5.0f, C::logarithmic, "ms");
        add (id + "H", E + "hold", 0, 5000, 0, C::linear, "ms");
        add (id + "D", E + "decay", 5, 15000, i == 0 ? 400.0f : 600.0f, C::logarithmic, "ms");
        add (id + "S", E + "sustain", 0, 1, i == 0 ? 0.8f : 0.0f, C::linear, "%");
        add (id + "R", E + "release", 5, 15000, i == 0 ? 220.0f : 300.0f, C::logarithmic, "ms");
        add (id + "Curve", E + "curve", -1, 1, 0.3f, C::linear);
    }
    for (int i = 0; i < kLfos; ++i)
    {
        const juce::String n (i + 1), id = "lfo" + n, L = "LFO " + n + " ";
        add (id + "Shape", L + "shape", 0, kLfoDrawn, 0, C::choice, "", kLfoShapes);
        add (id + "Rate", L + "rate", 0.01f, 40, 2, C::logarithmic, "Hz");
        add (id + "Sync", L + "in time", 0, 14, 7, C::choice, "", kSyncNames);
        add (id + "Mode", L + "mode", 0, 2, 1, C::choice, "", "Free running|Restart each note|Once");
        add (id + "Phase", L + "phase", 0, 1, 0, C::linear, "%");
        add (id + "Smooth", L + "smooth", 0, 1, 0, C::linear, "%");
        add (id + "Rise", L + "rise", 0, 5000, 0, C::linear, "ms");
    }
    for (int i = 0; i < kMacros; ++i) add ("macro" + juce::String (i + 1), "Macro " + juce::String (i + 1), 0, 1, 0, C::linear, "%");
    add ("poly", "Voices", 1, 32, 12, C::linear);
    add ("mono", "Mono", 0, 1, 0, C::toggle);
    add ("legato", "Legato", 0, 1, 0, C::toggle);
    add ("glide", "Glide", 0, 2000, 0, C::linear, "ms");
    add ("bend", "Bend range", 0, 24, 2, C::linear, "st");
    add ("velSens", "Velocity", 0, 1, 0.6f, C::linear, "%");
    add ("level", "Level", 0, 1.5f, 0.7f, C::linear, "%");
    add ("tune", "Tune", -12, 12, 0, C::linear, "st");
    add ("arpOn", "Arp on", 0, 1, 0, C::toggle);
    add ("arpMode", "Arp order", 0, 5, 0, C::choice, "", "Up|Down|Up and down|As played|Random|Chord");
    add ("arpRate", "Arp rate", 1, 14, 8, C::choice, "", kSyncNames);
    add ("arpOct", "Arp octaves", 1, 4, 1, C::linear, "oct");
    add ("arpGate", "Arp length", 0.05f, 1, 0.6f, C::linear, "%");
    add ("arpSwing", "Arp swing", 0, 0.5f, 0, C::linear, "%");
    add ("arpLatch", "Arp hold", 0, 1, 0, C::toggle);
    add ("fxOn", "Effects on", 0, 1, 0, C::toggle);
    add ("fxMix", "Effects mix", 0, 1, 1, C::linear, "%");
    {
        static constexpr const char* effects =
            "Empty|Crusher|Low res|Vacuum|Shred|Wavefold|Sewer pipe|Airlock|Mouthpiece|Phase|Jet wash|Swarm|Ringer|Chopper|Piston|Crush comp|Spread|Echo|"
            "Ricochet|Bunker|Cathedral|Aurora|Stutter|Power cut|Half speed|Rewind|Old wax";
        for (int q = 0; q < 6; ++q)
        {
            const juce::String n (q + 1), id = "fx" + n, X = "FX " + n + " ";
            add (id + "Type", X + "effect", 0, 26, 0, C::choice, "", effects);
            add (id + "Amount", X + "amount", 0, 1, 0.5f, C::linear, "%");
            add (id + "A", X + "A", 0, 1, 0.5f, C::linear, "%");
            add (id + "B", X + "B", 0, 1, 0.5f, C::linear, "%");
            add (id + "On", X + "on", 0, 1, 1, C::toggle);
            add (id + "Linked", X + "linked", 0, 1, 1, C::toggle);
            add (id + "Steps", X + "steps", 0, 65535, 0, C::linear);
        }
        for (auto* s : { "In", "Filter", "Width", "Tone" }) add ("fx" + juce::String (s), "FX " + juce::String (s).toLowerCase(), 0, 1, 0.5f, C::linear, "%");
        add ("fxRackMix", "FX rack mix", 0, 1, 1, C::linear, "%");
        add ("fxOut", "FX out", 0, 1, 0.5f, C::linear, "%");
    }
    static const juce::String sources = sourceList();
    for (int i = 0; i < kSlots; ++i)
    {
        const juce::String n (i + 1), id = "mod" + n, M = "Mod " + n + " ";
        add (id + "Source", M + "from", 0, kNumSources - 1, 0, C::choice, "", sources.toRawUTF8());
        add (id + "Dest", M + "to", 0, (float) destinations().size(), 0, C::choice, "", "");      // named below, once every control is
        add (id + "Amount", M + "amount", -1, 1, 0, C::linear);
        add (id + "Aux", M + "times", 0, kNumSources - 1, 0, C::choice, "", sources.toRawUTF8());
    }
    // ---- added later
    for (int i = 0; i < kOscs; ++i)
    {
        const juce::String o = juce::String::charToString ((juce::juce_wchar) ('A' + i)), id = "osc" + o, O = "Osc " + o + " ";
        add (id + "Mode", O + "mode", 0, kNumOscModes - 1, 0, C::choice, "", kOscModeNames);
        add (id + "GrainSize", O + "grain size", 5, 500, 80, C::logarithmic, "ms");
        add (id + "GrainDensity", O + "grains", 1, 12, 4, C::linear, "voices");
        add (id + "GrainSpray", O + "grain spray", 0, 1, 0.1f, C::linear, "%");
        add (id + "GrainPitch", O + "grain pitch spread", 0, 12, 0, C::linear, "st");
        add (id + "GrainShape", O + "grain shape", 0, 1, 0, C::linear, "%");
        add (id + "GrainSpeed", O + "grain scan speed", -2, 2, 0, C::linear);
        add (id + "GrainSpread", O + "grain stereo", 0, 1, 0.5f, C::linear, "%");
        add (id + "SpecShift", O + "spectral shift", -48, 48, 0, C::linear, "harm");
        add (id + "SpecStretch", O + "spectral stretch", 0.25f, 4, 1, C::logarithmic, "x");
        add (id + "SpecLow", O + "spectral low cut", 1, 1024, 1, C::logarithmic, "harm");
        add (id + "SpecHigh", O + "spectral high cut", 1, 1024, 1024, C::logarithmic, "harm");
        add (id + "SpecOddEven", O + "odd and even", -1, 1, 0, C::linear);
        add (id + "SpecSmear", O + "spectral smear", 0, 1, 0, C::linear, "%");
        add (id + "SpecTilt", O + "spectral tilt", -12, 12, 0, C::linear, "dB");
        add (id + "SpecPhase", O + "phase scatter", 0, 1, 0, C::linear, "%");
        add (id + "MultiLoop", O + "loop samples", 0, 1, 0, C::toggle);
    }
    for (int i = 0; i < kEnvs; ++i) add ("env" + juce::String (i + 1) + "Mode", "Env " + juce::String (i + 1) + " shape", 0, 1, 0, C::choice, "", "Knobs|Drawn");
    add ("seqOn", "Clips on", 0, 1, 0, C::toggle);
    add ("seqMode", "Clips play", 0, 1, 0, C::choice, "", "With the song|While a key is held");
    add ("seqClip", "Clip playing", 0, kClips - 1, 0, C::choice, "", "Clip 1|Clip 2|Clip 3|Clip 4|Clip 5|Clip 6|Clip 7|Clip 8");
    add ("seqTranspose", "Keys move the clip", 0, 1, 1, C::toggle);
    add ("eqOn", "EQ on", 0, 1, 0, C::toggle);
    add ("eqLowCut", "EQ low cut", 20, 2000, 20, C::logarithmic, "Hz");
    add ("eqLowFreq", "EQ low shelf", 30, 1000, 120, C::logarithmic, "Hz");
    add ("eqLowGain", "EQ low gain", -18, 18, 0, C::linear, "dB");
    add ("eqMid1Freq", "EQ bell 1", 60, 8000, 500, C::logarithmic, "Hz");
    add ("eqMid1Gain", "EQ bell 1 gain", -18, 18, 0, C::linear, "dB");
    add ("eqMid1Q", "EQ bell 1 width", 0.2f, 12, 1, C::logarithmic, "Q");
    add ("eqMid2Freq", "EQ bell 2", 200, 16000, 3000, C::logarithmic, "Hz");
    add ("eqMid2Gain", "EQ bell 2 gain", -18, 18, 0, C::linear, "dB");
    add ("eqMid2Q", "EQ bell 2 width", 0.2f, 12, 1, C::logarithmic, "Q");
    add ("eqHighFreq", "EQ high shelf", 1000, 18000, 8000, C::logarithmic, "Hz");
    add ("eqHighGain", "EQ high gain", -18, 18, 0, C::linear, "dB");
    add ("eqHighCut", "EQ high cut", 1000, 20000, 20000, C::logarithmic, "Hz");
    add ("mbOn", "Multiband on", 0, 1, 0, C::toggle);
    add ("mbLowX", "Multiband low split", 40, 1000, 120, C::logarithmic, "Hz");
    add ("mbHighX", "Multiband high split", 1000, 12000, 2500, C::logarithmic, "Hz");
    add ("mbDepth", "Multiband depth", 0, 1, 1, C::linear, "%");
    add ("mbTime", "Multiband time", 5, 1000, 120, C::logarithmic, "ms");
    for (auto* band : { "Low", "Mid", "High" })
    {
        const juce::String b (band), id = "mb" + b, B = "Multiband " + b.toLowerCase() + " ";
        add (id + "Down", B + "down", 0, 1, 0.5f, C::linear, "%");
        add (id + "Up", B + "up", 0, 1, 0.3f, C::linear, "%");
        add (id + "Gain", B + "gain", -12, 12, 0, C::linear, "dB");
    }
    add ("mbOut", "Multiband out", -12, 12, 0, C::linear, "dB");
    add ("fxOrder", "Effects order", 0, 3, 0, C::choice, "", kFxOrderNames);
    add ("mpeOn", "MPE", 0, 1, 0, C::toggle);
    add ("mpeBend", "MPE bend range", 1, 96, 48, C::linear, "st");
    jassert ((int) v.size() == kNumParams);
    static juce::String dests;
    if (dests.isEmpty())
    {
        juce::StringArray d { "Off" };
        for (int i : destinations()) d.add (v[(size_t) i].name);
        dests = d.joinIntoString ("|");
    }
    for (int i = 0; i < kSlots; ++i) v[(size_t) slot (i, mDest)].choices = dests.toRawUTF8();
    return v;
}

const std::vector<int>& destinations()
{
    // continuous controls before the matrix itself; the rack's on, linked and steps are left out
    static const std::vector<int> d = []
    {
        std::vector<int> out;
        auto skip = [] (int i)
        {
            if (i >= kRack0 && i < kSlot0)
            {
                const int f = (i - kRack0) % 7;
                if (i - kRack0 < 42 && (f == 0 || f >= 4)) return true;
            }
            return false;
        };
        // the same list as makeParams, without making it: kinds of control by position
        for (int i = 0; i < kSlot0; ++i)
        {
            if (skip (i)) continue;
            const bool onOff = (i < kSub && (i % kOscFields == oOn || i % kOscFields == oTable || i % kOscFields == oWarp || i % kOscFields == oRoute))
                               || (i >= kSub && i < kNoise && (i - kSub == sOn || i - kSub == sShape || i - kSub == sOct || i - kSub == sRoute))
                               || (i >= kNoise && i < kLayer0 && (i - kNoise == nOn || i - kNoise == nType || i - kNoise == nRoute))
                               || (i >= kLayer0 && i < kDelay0
                                   && [] (int f) { return f == yOn || f == yChannel || f == yLow || f == yHigh || f == yLoop || f == yReverse || f == yExpand || f == yRoute; }((i - kLayer0) % kLayerFields))
                               || (i >= kDelay0 && i < kFilter0 && (i - kDelay0 == dOn || i - kDelay0 == dSync || i - kDelay0 == dBeats || i - kDelay0 == dPong))
                               || (i >= kFilter0 && i < kFilterMode && ((i - kFilter0) % kFilterFields == fOn || (i - kFilter0) % kFilterFields == fType)) || i == kFilterMode
                               || (i >= kLfo0 && i < kMacro0 && ((i - kLfo0) % kLfoFields == lShape || (i - kLfo0) % kLfoFields == lSync || (i - kLfo0) % kLfoFields == lMode))
                               || (i >= kMacro0 && i < kVoice0)      // macros are sources
                               || (i >= kVoice0 && i < kFxOn && i != kVoice0 + vLevel && i != kVoice0 + vTune && i != kArp0 + aGate && i != kArp0 + aSwing) || i == kFxOn;
            if (! onOff) out.push_back (i);
        }
        // added later, after the first ones so saved matrix choices keep pointing at the same controls
        for (int o = 0; o < kOscs; ++o)
            for (int f = 0; f < kOscXFields; ++f)
                if (f != xMode && f != xMultiLoop) out.push_back (oscX (o, f));
        return out;
    }();
    return d;
}

// ---------------------------------------------------------------- drawn shapes and clips, as text
DrawnShape parseShape (const juce::String& text)
{
    DrawnShape s;
    for (auto& part : juce::StringArray::fromTokens (text, ";", ""))
    {
        if (part.startsWith ("sus="))
        {
            s.sustain = part.substring (4).getIntValue();
            continue;
        }
        const auto f = juce::StringArray::fromTokens (part, ":", "");
        if (f.size() < 2) continue;
        s.points.push_back ({ f[0].getFloatValue(), juce::jlimit (0.0f, 1.0f, f[1].getFloatValue()), f.size() > 2 ? juce::jlimit (-1.0f, 1.0f, f[2].getFloatValue()) : 0.0f });
    }
    std::stable_sort (s.points.begin(), s.points.end(), [] (const DrawPoint& a, const DrawPoint& b) { return a.x < b.x; });
    if (s.points.size() > 64) s.points.resize (64);
    if (s.sustain >= (int) s.points.size()) s.sustain = -1;
    return s;
}
juce::String shapeText (const DrawnShape& s)
{
    juce::StringArray parts;
    for (auto& p : s.points) parts.add (juce::String (p.x, 4) + ":" + juce::String (p.y, 4) + ":" + juce::String (p.curve, 3));
    if (s.sustain >= 0) parts.add ("sus=" + juce::String (s.sustain));
    return parts.joinIntoString (";");
}
float shapeAt (const DrawnShape& s, float x)
{
    const auto& p = s.points;
    if (p.empty()) return 0;
    if (x <= p.front().x) return p.front().y;
    for (size_t i = 1; i < p.size(); ++i)
        if (x <= p[i].x)
        {
            const float span = p[i].x - p[i - 1].x, t = span > 1e-6f ? (x - p[i - 1].x) / span : 1.0f;
            // the curve of a stretch belongs to the point it starts at: above 0 it bows up, below it sags
            const float c = p[i - 1].curve, bent = c >= 0 ? 1 - std::pow (1 - t, 1 + 4 * c) : std::pow (t, 1 - 4 * c);
            return p[i - 1].y + (p[i].y - p[i - 1].y) * bent;
        }
    return p.back().y;
}
DrawnShape defaultLfoShape()
{
    return parseShape ("0:0:0.6;0.25:1:-0.6;0.5:0.5:0.6;0.75:0:0;1:0:0");
}
DrawnShape defaultEnvShape()
{
    // a quick hit, a dip, a swell held while the key is down, then away
    return parseShape ("0:0:0;5:1:0.5;180:0.35:-0.4;600:0.8:0;1200:0:0.5;sus=3");
}
SeqClip parseClip (const juce::String& text)
{
    SeqClip c;
    c.beats = juce::jlimit (1.0, 32.0, text.upToFirstOccurrenceOf (";", false, false).getDoubleValue());
    if (text.isEmpty()) c.beats = 4;
    for (auto& n : juce::StringArray::fromTokens (text.fromFirstOccurrenceOf (";", false, false), ",", ""))
    {
        const auto f = juce::StringArray::fromTokens (n, ":", "");
        if (f.size() < 3) continue;
        ClipNote x;
        x.start = juce::jlimit (0.0, c.beats, f[0].getDoubleValue());
        x.length = juce::jlimit (1.0 / 64, 32.0, f[1].getDoubleValue());
        x.key = juce::jlimit (0, 127, f[2].getIntValue());
        x.velocity = f.size() > 3 ? juce::jlimit (0.01f, 1.0f, f[3].getFloatValue()) : 0.8f;
        if (x.start < c.beats) c.notes.push_back (x);
    }
    std::stable_sort (c.notes.begin(), c.notes.end(), [] (const ClipNote& a, const ClipNote& b) { return a.start < b.start; });
    if (c.notes.size() > 256) c.notes.resize (256);
    return c;
}
juce::String clipText (const SeqClip& c)
{
    juce::StringArray n;
    for (auto& x : c.notes) n.add (juce::String (x.start, 4) + ":" + juce::String (x.length, 4) + ":" + juce::String (x.key) + ":" + juce::String (x.velocity, 3));
    return juce::String (c.beats, 2) + ";" + n.joinIntoString (",");
}
int noteInName (const juce::String& fileName)
{
    // the last thing that reads as a note: a letter, maybe a sharp or flat, then an octave; or a number on its own
    const auto s = fileName.toUpperCase();
    static const int base[7] = { 9, 11, 0, 2, 4, 5, 7 };      // A B C D E F G
    int found = -1;
    for (int i = 0; i < s.length(); ++i)
    {
        const auto ch = s[i];
        if (ch < 'A' || ch > 'G') continue;
        if (i > 0 && juce::CharacterFunctions::isLetter (s[i - 1])) continue;
        int j = i + 1, n = base[ch - 'A'];
        if (j < s.length() && (s[j] == '#' || (s[j] == 'S' && j + 1 < s.length() && juce::CharacterFunctions::isDigit (s[j + 1])))) ++n, ++j;
        else if (j < s.length() && fileName[j] == 'b') --n, ++j;
        bool minus = false;
        if (j < s.length() && s[j] == '-') minus = true, ++j;
        if (j >= s.length() || ! juce::CharacterFunctions::isDigit (s[j])) continue;
        const int oct = s[j] - '0';
        if (j + 1 < s.length() && juce::CharacterFunctions::isDigit (s[j + 1])) continue;      // C10 and the like are not notes
        const int key = (minus ? -oct : oct) * 12 + n + 24;      // C3 is 60, as most sample makers name it
        if (key >= 0 && key <= 127) found = key;
    }
    if (found >= 0) return found;
    // a plain number 21..108 standing alone: a key number
    juce::String digits;
    for (int i = 0; i <= s.length(); ++i)
    {
        const auto ch = i < s.length() ? s[i] : (juce::juce_wchar) ' ';
        if (juce::CharacterFunctions::isDigit (ch))
            digits += juce::String::charToString (ch);
        else
        {
            if (digits.length() >= 2 && digits.length() <= 3 && digits.getIntValue() >= 21 && digits.getIntValue() <= 108) found = digits.getIntValue();
            digits.clear();
        }
    }
    return found;
}

// ---------------------------------------------------------------- shared sounds
namespace
{
bool isPathKey (const juce::String& k)
{
    return k.startsWith ("layer") || k.startsWith ("table") || k.startsWith ("sample") || k.startsWith ("multi");
}
}
bool packShared (const Sound& s, const juce::File& target)
{
    juce::ZipFile::Builder zip;
    juce::String text;
    int n = 0;
    for (auto& line : juce::StringArray::fromLines (s.files))
    {
        if (! line.contains ("=")) continue;
        const auto k = line.upToFirstOccurrenceOf ("=", false, false), v = line.fromFirstOccurrenceOf ("=", false, false);
        const juce::File file (juce::File::isAbsolutePath (v) ? v : juce::String());
        if (! isPathKey (k))
            text << k << "=" << v << "\n";
        else if (k.startsWith ("multi") && file.isDirectory())
        {
            // a whole folder of samples, under its own name
            const auto dir = "files/" + juce::String (++n) + "-" + file.getFileName();
            for (auto& f : file.findChildFiles (juce::File::findFiles, false, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3")) zip.addFile (f, 0, dir + "/" + f.getFileName());
            text << k << "=@" << dir << "\n";
        }
        else if (file.existsAsFile())
        {
            const auto inside = "files/" + juce::String (++n) + "-" + file.getFileName();
            zip.addFile (file, 0, inside);
            text << k << "=@" << inside << "\n";
        }
    }
    juce::XmlElement x ("SERRATED");
    juce::StringArray values;
    for (auto p : s.params) values.add (juce::String (p, 6));
    x.setAttribute ("params", values.joinIntoString (","));
    x.setAttribute ("files", text);
    x.setAttribute ("name", s.name);
    const auto xml = x.toString();
    zip.addEntry (new juce::MemoryInputStream (juce::MemoryBlock (xml.toRawUTF8(), xml.getNumBytesAsUTF8()), true), 0, "sound.serrated", juce::Time::getCurrentTime());
    target.deleteFile();
    juce::FileOutputStream out (target);
    return out.openedOk() && zip.writeToStream (out, nullptr);
}
bool unpackShared (const juce::File& file, const juce::File& into, Sound& out)
{
    juce::ZipFile zip (file);
    const int at = zip.getIndexOfFileName ("sound.serrated");
    if (at < 0) return false;
    std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (at));
    const auto xml = in != nullptr ? juce::XmlDocument::parse (in->readEntireStreamAsString()) : nullptr;
    if (xml == nullptr || ! xml->hasTagName ("SERRATED")) return false;
    out.name = juce::File::createLegalFileName (xml->getStringAttribute ("name", file.getFileNameWithoutExtension())).trim();
    if (out.name.isEmpty()) out.name = "Shared sound";
    const auto home = into.getNonexistentChildFile (out.name, {}, false);
    if (! home.createDirectory() || zip.uncompressTo (home).failed()) return false;
    out.files.clear();
    for (auto& line : juce::StringArray::fromLines (xml->getStringAttribute ("files")))
    {
        const auto k = line.upToFirstOccurrenceOf ("=", false, false), v = line.fromFirstOccurrenceOf ("=", false, false);
        // only inside its own folder: a name like ../../ in someone else's file goes nowhere
        if (v.startsWith ("@"))
        {
            const auto f = home.getChildFile (v.substring (1));
            if (f.isAChildOf (home)) out.files << k << "=" << f.getFullPathName() << "\n";
        }
        else if (line.isNotEmpty() && ! isPathKey (k))
            out.files << line << "\n";
    }
    out.params.clear();
    for (auto& t : juce::StringArray::fromTokens (xml->getStringAttribute ("params"), ",", "")) out.params.push_back (t.getFloatValue());
    out.kind = "Shared";
    return true;
}

std::vector<float> defaults()
{
    const auto& info = kindInfo (DeviceKind::serrated);
    std::vector<float> v;
    for (auto& p : info.params) v.push_back (p.def);
    return v;
}

namespace
{
int destOf (int param)
{
    const auto& d = destinations();
    for (int i = 0; i < (int) d.size(); ++i)
        if (d[(size_t) i] == param) return i + 1;
    return 0;
}

struct Maker
{
    Sound s;
    Maker (const char* name, const char* kind) : s { name, kind, defaults(), {} } {}
    Maker& text (const juce::String& key, const juce::String& value)
    {
        s.files << key << "=" << value << "\n";
        return *this;
    }
    Maker& set (int i, float v)
    {
        s.params[(size_t) i] = v;
        return *this;
    }
    Maker& route (int slotIndex, int source, int param, float amount, int aux = srcOff)
    {
        set (slot (slotIndex, mSource), (float) source).set (slot (slotIndex, mDest), (float) destOf (param)).set (slot (slotIndex, mAmount), amount);
        return set (slot (slotIndex, mAux), (float) aux);
    }
    Maker& fx (int q, int type, float amount)
    {
        set (kFxOn, 1).set (kRack0 + q * 7, (float) type);
        return set (kRack0 + q * 7 + 1, amount);
    }
};
}

const std::vector<Sound>& factorySounds()
{
    static const std::vector<Sound> all = []
    {
        std::vector<Sound> v;
        v.push_back (Maker ("Init", "Start").s);
        {
            Maker m ("Serrated Lead", "Lead");
            m.set (osc (0, oTable), 2).set (osc (0, oPos), 0.5f).set (osc (0, oUnison), 7).set (osc (0, oDetune), 0.28f);
            m.set (osc (1, oOn), 1).set (osc (1, oTable), 0).set (osc (1, oPos), 1).set (osc (1, oOct), 1).set (osc (1, oLevel), 0.35f);
            m.set (filter (0, fCutoff), 6500).set (filter (0, fRes), 0.25f).set (kVoice0 + vGlide, 40);
            m.route (0, srcEnv1 + 1, filter (0, fCutoff), 0.25f).route (1, srcModWheel, osc (0, oPos), 0.4f).fx (0, 17, 0.3f).fx (1, 20, 0.25f);
            v.push_back (m.s);
        }
        {
            Maker m ("Hoover Rave", "Rave");
            m.set (osc (0, oTable), 5).set (osc (0, oPos), 0.4f).set (osc (0, oUnison), 5).set (osc (0, oDetune), 0.45f).set (osc (0, oWidth), 1);
            m.set (osc (1, oOn), 1).set (osc (1, oTable), 5).set (osc (1, oOct), -1).set (osc (1, oPos), 0.7f).set (osc (1, oUnison), 3).set (osc (1, oLevel), 0.55f);
            m.set (kVoice0 + vGlide, 160).set (kVoice0 + vMono, 1).set (filter (0, fCutoff), 4200).set (filter (0, fRes), 0.2f);
            m.set (env (1, eAttack), 1).set (env (1, eDecay), 380).set (env (1, eSustain), 0);
            m.route (0, srcEnv1 + 1, osc (0, oSemi), -0.12f).route (1, srcLfo1, osc (0, oPos), 0.3f).route (2, srcModWheel, filter (0, fCutoff), 0.4f);
            m.set (lfo (0, lSync), 0).set (lfo (0, lRate), 0.4f).set (lfo (0, lMode), 0).fx (0, 11, 0.4f).fx (1, 19, 0.3f);
            v.push_back (m.s);
        }
        {
            Maker m ("Reese Bass", "Bass");
            m.set (osc (0, oTable), 7).set (osc (0, oPos), 0.5f).set (osc (0, oUnison), 2).set (osc (0, oDetune), 0.18f).set (osc (0, oOct), -1);
            m.set (kSub + sOn, 1).set (kSub + sLevel, 0.5f).set (filter (0, fCutoff), 900).set (filter (0, fRes), 0.3f).set (filter (0, fDrive), 0.4f);
            m.set (lfo (0, lSync), 2).set (lfo (0, lMode), 0).route (0, srcLfo1, filter (0, fCutoff), 0.18f).route (1, srcLfo1, osc (0, oPos), 0.4f);
            m.set (kVoice0 + vMono, 1).set (kVoice0 + vLegato, 1).set (kVoice0 + vGlide, 60);
            v.push_back (m.s);
        }
        {
            Maker m ("Wobble Bass", "Bass");
            m.set (osc (0, oTable), 0).set (osc (0, oPos), 0.66f).set (osc (0, oOct), -1).set (osc (0, oUnison), 3).set (osc (0, oDetune), 0.12f);
            m.set (osc (1, oOn), 1).set (osc (1, oTable), 13).set (osc (1, oOct), -1).set (osc (1, oLevel), 0.5f);
            m.set (kSub + sOn, 1).set (kSub + sLevel, 0.55f).set (filter (0, fType), ftLadder).set (filter (0, fCutoff), 300).set (filter (0, fRes), 0.45f).set (filter (0, fDrive), 0.5f);
            m.set (lfo (0, lSync), 7).set (lfo (0, lMode), 1).route (0, srcLfo1, filter (0, fCutoff), 0.55f).route (1, srcLfo1, osc (1, oPos), 0.6f);
            m.route (2, srcMacro1, lfo (0, lRate), 0.6f).set (kVoice0 + vMono, 1).fx (0, 4, 0.35f).fx (1, 15, 0.4f);
            v.push_back (m.s);
        }
        {
            Maker m ("Organ Stab", "Rave");
            m.set (osc (0, oTable), 10).set (osc (0, oPos), 0.55f).set (osc (1, oOn), 1).set (osc (1, oTable), 6).set (osc (1, oPos), 0.3f).set (osc (1, oLevel), 0.5f);
            m.set (env (0, eDecay), 320).set (env (0, eSustain), 0).set (env (0, eRelease), 120).set (filter (0, fCutoff), 7000);
            m.set (kDelay0 + dOn, 1).set (kDelay0 + dBeats, 6).set (kDelay0 + dFeedback, 0.4f);
            v.push_back (m.s);
        }
        {
            Maker m ("Rave Piano", "Rave");
            m.set (osc (0, oTable), 8).set (osc (0, oPos), 0.35f).set (osc (1, oOn), 1).set (osc (1, oTable), 3).set (osc (1, oPos), 0.6f).set (osc (1, oLevel), 0.45f);
            m.set (env (0, eAttack), 1).set (env (0, eDecay), 1200).set (env (0, eSustain), 0.15f).set (env (0, eRelease), 400);
            m.route (0, srcEnv1 + 1, osc (0, oPos), -0.3f).route (1, srcVelocity, filter (0, fCutoff), 0.3f);
            m.set (env (1, eDecay), 500).set (kDelay0 + dOn, 1).set (kDelay0 + dBeats, 3);
            v.push_back (m.s);
        }
        {
            Maker m ("Vowel Pad", "Pad");
            m.set (osc (0, oTable), 4).set (osc (0, oPos), 0.2f).set (osc (0, oUnison), 6).set (osc (0, oDetune), 0.22f);
            m.set (osc (1, oOn), 1).set (osc (1, oTable), 4).set (osc (1, oPos), 0.7f).set (osc (1, oOct), 1).set (osc (1, oLevel), 0.4f);
            m.set (env (0, eAttack), 900).set (env (0, eSustain), 1).set (env (0, eRelease), 2500).set (filter (0, fCutoff), 5000);
            m.set (lfo (0, lSync), 3).set (lfo (0, lMode), 0).route (0, srcLfo1, osc (0, oPos), 0.5f).route (1, srcLfo1 + 1, osc (1, oPos), 0.4f);
            m.set (lfo (1, lSync), 0).set (lfo (1, lRate), 0.13f).set (lfo (1, lMode), 0).fx (0, 11, 0.35f).fx (1, 21, 0.45f);
            v.push_back (m.s);
        }
        {
            Maker m ("Growler", "Bass");
            m.set (osc (0, oTable), 13).set (osc (0, oOct), -1).set (osc (0, oWarp), wFold).set (osc (0, oWarpAmt), 0.3f).set (osc (0, oUnison), 2).set (osc (0, oDetune), 0.1f);
            m.set (kSub + sOn, 1).set (filter (0, fType), ftVowel).set (filter (0, fCutoff), 1200).set (filter (0, fRes), 0.6f);
            m.set (lfo (0, lSync), 8).set (lfo (0, lShape), 7).route (0, srcLfo1, osc (0, oPos), 0.8f).route (1, srcLfo1, filter (0, fCutoff), 0.35f);
            m.route (2, srcMacro1, osc (0, oWarpAmt), 0.7f).set (kVoice0 + vMono, 1).fx (0, 4, 0.5f).fx (1, 15, 0.5f);
            v.push_back (m.s);
        }
        {
            Maker m ("Glass Pluck", "Pluck");
            m.set (osc (0, oTable), 3).set (osc (0, oPos), 0.8f).set (env (0, eDecay), 450).set (env (0, eSustain), 0).set (env (0, eRelease), 300);
            m.set (filter (0, fCutoff), 2500).set (filter (0, fRes), 0.35f).set (filter (0, fKey), 0.6f).route (0, srcEnv1 + 1, filter (0, fCutoff), 0.45f);
            m.set (env (1, eDecay), 250).fx (0, 18, 0.3f).fx (1, 20, 0.3f);
            v.push_back (m.s);
        }
        {
            Maker m ("Digital Arp", "Arp");
            m.set (osc (0, oTable), 9).set (osc (0, oPos), 0.4f).set (osc (0, oWarp), wQuantize).set (osc (0, oWarpAmt), 0.3f);
            m.set (env (0, eDecay), 220).set (env (0, eSustain), 0.2f).set (kArp0 + aOn, 1).set (kArp0 + aOct, 2).set (kArp0 + aMode, 2);
            m.set (lfo (0, lSync), 5).set (lfo (0, lMode), 0).route (0, srcLfo1, osc (0, oPos), 0.5f).set (kDelay0 + dOn, 1).set (kDelay0 + dBeats, 6);
            v.push_back (m.s);
        }
        {
            Maker m ("Sub Bass", "Bass");
            m.set (osc (0, oTable), 0).set (osc (0, oPos), 0).set (osc (0, oOct), -1).set (filter (0, fOn), 0).set (kVoice0 + vMono, 1).set (kVoice0 + vLegato, 1);
            m.set (env (0, eRelease), 80);
            v.push_back (m.s);
        }
        {
            Maker m ("Supersaw Chords", "Chords");
            m.set (osc (0, oTable), 2).set (osc (0, oPos), 0.8f).set (osc (0, oUnison), 9).set (osc (0, oDetune), 0.35f);
            m.set (osc (1, oOn), 1).set (osc (1, oTable), 2).set (osc (1, oOct), 1).set (osc (1, oUnison), 5).set (osc (1, oLevel), 0.35f);
            m.set (env (0, eAttack), 10).set (env (0, eRelease), 500).set (filter (0, fCutoff), 7000).fx (0, 20, 0.35f);
            v.push_back (m.s);
        }
        // ---- added later: the new oscillator modes, drawn shapes, clips, MPE, EQ and multiband
        {
            Maker m ("Grain Cloud", "Pad");
            m.set (oscX (0, xMode), modeGranular).set (osc (0, oTable), 4).set (osc (0, oPos), 0.3f).set (oscX (0, xGrainSize), 180).set (oscX (0, xGrainDensity), 8);
            m.set (oscX (0, xGrainSpray), 0.5f).set (oscX (0, xGrainSpeed), 0.1f).set (oscX (0, xGrainPitch), 0.3f).set (oscX (0, xGrainSpread), 0.9f);
            m.set (env (0, eAttack), 600).set (env (0, eSustain), 1).set (env (0, eRelease), 2500).set (filter (0, fCutoff), 6000);
            m.set (lfo (0, lSync), 2).set (lfo (0, lMode), 0).route (0, srcLfo1, osc (0, oPos), 0.4f).route (1, srcMacro1, oscX (0, xGrainSize), -0.5f).fx (0, 21, 0.5f);
            v.push_back (m.s);
        }
        {
            Maker m ("Frozen Glass", "Pad");
            m.set (oscX (0, xMode), modeGranular).set (osc (0, oTable), 8).set (osc (0, oPos), 0.6f).set (oscX (0, xGrainSize), 60).set (oscX (0, xGrainDensity), 10);
            m.set (oscX (0, xGrainSpray), 0.2f).set (oscX (0, xGrainShape), 0.2f).set (oscX (0, xGrainPitch), 0.15f);
            m.set (osc (1, oOn), 1).set (oscX (1, xMode), modeGranular).set (osc (1, oTable), 3).set (osc (1, oOct), 1).set (osc (1, oLevel), 0.35f).set (oscX (1, xGrainSize), 30);
            m.set (env (0, eAttack), 300).set (env (0, eSustain), 1).set (env (0, eRelease), 3000).set (filter (0, fType), ftHigh12).set (filter (0, fCutoff), 300).fx (0, 20, 0.5f);
            m.set (kVoice0 + vLevel, 0.4f);      // dense grains add up: as loud as the others
            v.push_back (m.s);
        }
        {
            Maker m ("Spectral Bell", "Bell");
            m.set (oscX (0, xMode), modeSpectral).set (osc (0, oTable), 8).set (osc (0, oPos), 0.4f).set (oscX (0, xSpecStretch), 1.41f).set (oscX (0, xSpecTilt), -3);
            m.set (env (0, eAttack), 1).set (env (0, eDecay), 1800).set (env (0, eSustain), 0).set (env (0, eRelease), 1200).set (filter (0, fOn), 0);
            m.route (0, srcEnv1 + 1, oscX (0, xSpecStretch), -0.15f).set (env (1, eDecay), 900).route (1, srcVelocity, oscX (0, xSpecTilt), 0.3f).fx (0, 18, 0.25f);
            v.push_back (m.s);
        }
        {
            Maker m ("Hollow Reese", "Bass");
            m.set (oscX (0, xMode), modeSpectral).set (osc (0, oTable), 7).set (osc (0, oPos), 0.5f).set (osc (0, oOct), -1).set (oscX (0, xSpecOddEven), 0.85f);
            m.set (kSub + sOn, 1).set (kVoice0 + vMono, 1).set (kVoice0 + vLegato, 1).set (kVoice0 + vGlide, 50).set (filter (0, fCutoff), 1400).set (filter (0, fDrive), 0.3f);
            m.set (lfo (0, lSync), 4).set (lfo (0, lMode), 0).route (0, srcLfo1, osc (0, oPos), 0.5f).route (1, srcMacro1, oscX (0, xSpecOddEven), -0.8f);
            v.push_back (m.s);
        }
        {
            Maker m ("Shifted Metal", "Lead");
            m.set (oscX (0, xMode), modeSpectral).set (osc (0, oTable), 2).set (osc (0, oPos), 0.7f).set (osc (0, oUnison), 3).set (osc (0, oDetune), 0.15f);
            m.set (lfo (0, lSync), 6).set (lfo (0, lMode), 1).set (lfo (0, lShape), 1).route (0, srcLfo1, oscX (0, xSpecShift), 0.08f).route (1, srcModWheel, oscX (0, xSpecSmear), 0.7f);
            m.set (filter (0, fCutoff), 8000).set (kVoice0 + vGlide, 30).fx (0, 17, 0.3f);
            v.push_back (m.s);
        }
        {
            // an LFO drawn as the duck of a side-chain: down on the beat, back up after
            Maker m ("Drawn Pump", "Pad");
            m.set (osc (0, oTable), 2).set (osc (0, oPos), 0.8f).set (osc (0, oUnison), 7).set (osc (0, oDetune), 0.3f).set (env (0, eAttack), 20).set (env (0, eRelease), 400);
            m.set (lfo (0, lShape), kLfoDrawn).set (lfo (0, lSync), 6).set (lfo (0, lMode), 0).route (0, srcLfo1, osc (0, oLevel), -0.75f);
            m.text ("lfoDraw1", "0:1:0;0.03:1:-0.6;0.45:0:0;1:0:0");
            v.push_back (m.s);
        }
        {
            // a drawn volume: a hit, a dip, a swell held while the key is down
            Maker m ("Swell Hit", "Pluck");
            m.set (osc (0, oTable), 6).set (osc (0, oPos), 0.5f).set (osc (1, oOn), 1).set (osc (1, oTable), 3).set (osc (1, oOct), 1).set (osc (1, oLevel), 0.4f);
            m.set (kEnvMode0, 1).text ("envDraw1", "0:0:0;3:1:0.6;160:0.15:-0.5;900:0.9:0;1400:0:0.5;sus=3");
            m.set (filter (0, fCutoff), 4500).set (kDelay0 + dOn, 1).set (kDelay0 + dBeats, 6);
            v.push_back (m.s);
        }
        {
            Maker m ("Acid Clip", "Clips");
            m.set (osc (0, oTable), 0).set (osc (0, oPos), 0.66f).set (osc (0, oOct), -1).set (filter (0, fType), ftLadder).set (filter (0, fCutoff), 500).set (filter (0, fRes), 0.7f);
            m.set (filter (0, fDrive), 0.5f).set (env (0, eDecay), 180).set (env (0, eSustain), 0.3f).set (env (0, eRelease), 60).set (env (1, eDecay), 150);
            m.route (0, srcEnv1 + 1, filter (0, fCutoff), 0.45f).route (1, srcMacro1, filter (0, fCutoff), 0.4f).set (kVoice0 + vMono, 1).set (kVoice0 + vGlide, 40);
            m.set (kSeq0 + qOn, 1).set (kSeq0 + qMode, 1);
            m.text ("clip1", "4;0:0.25:48:0.9,0.5:0.25:48:0.6,0.75:0.25:60:0.8,1.25:0.25:51:0.7,1.5:0.5:48:0.9,2.25:0.25:55:0.7,2.5:0.25:58:0.8,3:0.25:48:0.9,3.5:0.25:63:0.7");
            v.push_back (m.s);
        }
        {
            Maker m ("Rave Riff Clip", "Clips");
            m.set (osc (0, oTable), 5).set (osc (0, oPos), 0.4f).set (osc (0, oUnison), 5).set (osc (0, oDetune), 0.4f).set (filter (0, fCutoff), 5000);
            m.set (env (0, eDecay), 260).set (env (0, eSustain), 0.2f).set (env (0, eRelease), 120).set (kDelay0 + dOn, 1).set (kDelay0 + dBeats, 6).set (kDelay0 + dFeedback, 0.35f);
            m.set (kSeq0 + qOn, 1).set (kSeq0 + qMode, 1);
            m.text ("clip1", "4;0:0.5:60:0.9,0.75:0.25:60:0.7,1.5:0.5:67:0.9,2:0.5:63:0.8,3:0.25:60:0.7,3.5:0.5:58:0.8");
            v.push_back (m.s);
        }
        {
            // for MPE keyboards: slide opens the filter, pressure brings the brightness and level up
            Maker m ("Touch Pad", "MPE");
            m.set (kMpeOn, 1).set (osc (0, oTable), 4).set (osc (0, oPos), 0.4f).set (osc (0, oUnison), 4).set (osc (0, oDetune), 0.2f).set (env (0, eAttack), 200).set (env (0, eRelease), 1500);
            m.set (filter (0, fCutoff), 900).set (filter (0, fRes), 0.3f).route (0, srcSlide, filter (0, fCutoff), 0.6f).route (1, srcNotePressure, osc (0, oPos), 0.5f);
            m.route (2, srcNotePressure, osc (0, oLevel), 0.25f).fx (0, 21, 0.4f);
            v.push_back (m.s);
        }
        {
            Maker m ("Mastered Lead", "Lead");
            m.set (osc (0, oTable), 2).set (osc (0, oPos), 0.6f).set (osc (0, oUnison), 5).set (osc (0, oDetune), 0.25f).set (filter (0, fCutoff), 9000).set (kVoice0 + vGlide, 25);
            m.set (kEq0 + eqOn, 1).set (kEq0 + eqLowCut, 120).set (kEq0 + eqMid1Freq, 400).set (kEq0 + eqMid1Gain, -3).set (kEq0 + eqHighFreq, 6000).set (kEq0 + eqHighGain, 3);
            m.set (kMb0 + mbOn, 1).set (kMb0 + mbDepth, 0.6f).fx (0, 17, 0.25f);
            v.push_back (m.s);
        }
        return v;
    }();
    return all;
}
}
