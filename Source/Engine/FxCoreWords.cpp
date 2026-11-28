#include "Engine/FxCore.h"
#include "Engine/FxRack.h"

namespace lb
{
namespace
{
struct Words
{
    const char *about, *amount, *a, *b;
};
// in the order of rackfx::Type
const Words words[kCoreEffects] = {
    { "Nothing here yet. Click Add to choose an effect.", "", "", "" },
    { "Crunchy digital damage, like an old game console.", "Fewer bits: more crunch and noise.", "Slows the sample rate: more ringing, gritty edges.",
      "Brighter to the right, darker to the left." },
    { "Dusty twelve-bit sampler sound.", "From barely worn to clearly lo-fi.", "Lowers the sample rate: duller and grainier.", "Pushes the sound in harder: thicker and dirtier." },
    { "Warm tube-style drive.", "How hard it is driven, from warm to growling.", "Brighter to the right, darker to the left.",
      "Leans the drive to one side for extra harmonics. The middle is even." },
    { "Heavy, ripping fuzz.", "How much it rips.", "Brighter to the right, darker to the left.", "Cuts the quiet parts off, so notes stop dead instead of hissing." },
    { "Folds the wave back on itself: metallic, hollow drive.", "How many folds: from mild to harsh.", "Bends the folding for a more twisted tone.",
      "Brighter to the right, darker to the left." },
    { "Low-pass filter: takes the highs away.", "How far the filter closes. All the way leaves only bass.", "A whistling peak where it closes.",
      "Opens by itself when the music gets louder, like an auto-wah." },
    { "High-pass filter: takes the lows away.", "How far up the lows are cut.", "A peak where it cuts.", "Drives what is left harder." },
    { "Makes the sound speak vowels.", "How much of the talking sound you hear.", "Which vowel: AH, EH, EE, OH, OO.", "Sharper to the right: the vowel stands out more." },
    { "Phaser: a slow, swirling sweep.", "How deep the swirl is.", "How fast it sweeps.", "Makes the sweep sharper and more vocal." },
    { "Flanger: a jet-plane whoosh.", "How strong the whoosh is.", "How fast it sweeps.", "Makes it ring and howl more." },
    { "Chorus: several copies, thick and wide.", "How much of the copies you hear.", "How fast the copies drift.", "Spreads the copies to left and right." },
    { "Ring modulator: robotic, bell-like tones.", "How much of it you hear.", "How high the added tone is.", "Harder edge to the right." },
    { "Chops the sound on and off in time.", "How deep the gaps are. All the way is silence between chops.", "How often it chops.",
      "Soft chops to the left, hard ones to the right." },
    { "Pumping, as if a kick drum ducked the sound.", "How far it ducks.", "How often it ducks.", "How late it comes back: right is slower and more obvious." },
    { "Compressor: squeezes loud and quiet together.", "How hard it squeezes.", "How fast it grabs. Slower lets the hits through.", "How fast it lets go. Faster pumps more." },
    { "Makes the sound wider.", "How wide.", "Where the widening works, from deep to bright.", "Keeps the bass in the middle up to here." },
    { "Echoes in time with the song.", "How loud the echoes are.", "Time between the echoes.", "How many echoes: further right they last longer." },
    { "Echoes that jump from left to right.", "How loud the echoes are.", "Time between the echoes.", "How many echoes: further right they last longer." },
    { "Small room reverb.", "How loud the room is.", "Size of the room.", "Softer walls to the right: the reverb gets darker." },
    { "Big, long reverb.", "How loud the reverb is.", "Size and length.", "Softer walls to the right: the reverb gets darker." },
    { "Reverb that glows upwards in octaves.", "How loud the reverb is.", "Size and length.", "How much of the high glow is added." },
    { "Grabs a slice and repeats it while held.", "How much of the repeats you hear.", "Length of the slice.", "Each repeat gets quieter: right fades faster." },
    { "Power pulled: the music slows to a stop while held.", "How much of the stop you hear.", "How fast it stops: right is quicker.", "Gets darker as it slows." },
    { "Plays at half speed, an octave down.", "How much of it you hear.", "How long a piece it slows before starting again.", "Rounds the joins off." },
    { "Plays the music backwards in pieces.", "How much of it you hear.", "How long each backwards piece is.", "Rounds the joins off." },
    { "Old record: worn, wobbly and dusty.", "How worn the record is: less highs and lows.", "How much the pitch wobbles.", "Crackle and dust." },
};
const char* const groups[] = { "None", "Grit", "Filter", "Movement", "Dynamics", "Space", "Time" };
const char* const stripHelp[7] = { "CORE. The big one: moves the amounts of all six slots together. Middle: as set. Left: less. Right: more.",
                                   "In. How loud the sound goes into the effects. Drive and crush effects bite harder when it is up. Middle is no change.",
                                   "Filter. One filter over everything. Left takes the highs away, right takes the lows away, middle is off.",
                                   "Width. Stereo width of the result. Left is mono, middle is as it came, right is twice as wide.",
                                   "Tone. Left is warmer and darker, right is brighter and thinner, middle is off.",
                                   "Mix. How much effect against the untouched sound. Left is all untouched, right is all effect.",
                                   "Out. How loud the effect sound comes out. Middle is no change." };
int kind (int type)
{
    return juce::jlimit (0, kCoreEffects - 1, type);
}
juce::String proper (const char* s)
{
    const auto t = juce::String (s).toLowerCase();
    return t.substring (0, 1).toUpperCase() + t.substring (1);
}
float expo (float a, float b, float x)
{
    return a * std::pow (b / a, x);
}
juce::String hz (float v)
{
    return v >= 1000 ? juce::String (v / 1000, 1) + " kHz" : v >= 15 ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v, 2) + " Hz";
}
juce::String ms (float v)
{
    return v < 10 ? juce::String (v, 1) + " ms" : juce::String (juce::roundToInt (v)) + " ms";
}
template <size_t N>
juce::String one (const char* const (&list)[N], float v)
{
    return list[(size_t) juce::jlimit (0, (int) N - 1, (int) (v * (float) N))];
}
int typeOf (const DeviceModel& d, int slot)
{
    return kind ((int) d.params[(size_t) (slot * kCorePerSlot)]);
}
}

static_assert ((int) rackfx::kNumEffects == kCoreEffects && rackfx::kSlots == kCoreSlots && rackfx::kNumRigs == kCoreRigs);
static_assert ((int) rackfx::stutter == kCoreStutter && (int) rackfx::tapeStop == kCorePowerCut);

juce::String coreEffect (int t)
{
    return proper (rackfx::kInfo[kind (t)].name);
}
juce::String coreAbout (int t)
{
    return words[kind (t)].about;
}
int coreGroupIndex (int t)
{
    return rackfx::kInfo[kind (t)].category;
}
const char* coreGroup (int t)
{
    return groups[coreGroupIndex (t)];
}

juce::String coreKnob (int t, int which)
{
    if (which == 1 || kind (t) == 0) return which == 1 ? "Amount" : which == 2 ? "A" : "B";
    const auto& i = rackfx::kInfo[kind (t)];
    const juce::String raw (which == 2 ? i.paramA : i.paramB);
    if (raw == "RES") return "Resonance";
    if (raw == "DAMP") return "Darkness";
    return proper (raw.toRawUTF8());
}

juce::String coreKnobHelp (int t, int which)
{
    const auto& w = words[kind (t)];
    return kind (t) == 0 ? juce::String (w.about) : juce::String (which == 1 ? w.amount : which == 2 ? w.a : w.b);
}

juce::String coreValue (int t, int which, float v)
{
    static const char* const echoes[] = { "1/16", "1/8 trip", "1/8", "1/8 dot", "1/4", "1/4 dot", "1/2" };
    static const char* const gates[] = { "1/4", "1/8", "1/8 trip", "1/16", "1/16 trip", "1/32" };
    static const char* const slices[] = { "1/4", "1/8", "1/8 trip", "1/16", "1/32", "1/64" };
    static const char* const cycles[] = { "1/8", "1/4", "1/2", "1/1" };
    using namespace rackfx;
    if (t == none) return {};
    if (which == 1)
    {
        if (v <= 0.005f) return "Off";
        if (t == ladder) return hz (expo (19000, 70, v));
        if (t == highpass) return hz (expo (18, 5000, v));
    }
    if (which == 2)
    {
        static const char* const vowels[] = { "AH", "EH", "EE", "OH", "OO" };
        if (t == echo || t == pingPong) return one (echoes, v);
        if (t == chopper || t == pump) return one (gates, v);
        if (t == stutter) return one (slices, v);
        if (t == halfTime || t == reverse) return one (cycles, v);
        if (t == vowel) return vowels[juce::jlimit (0, 4, juce::roundToInt (v * 4))];
        if (t == phaser) return hz (expo (0.04f, 5, v));
        if (t == flanger) return hz (expo (0.05f, 4, v));
        if (t == chorus) return hz (expo (0.05f, 2.5f, v));
        if (t == ring) return hz (expo (18, 2400, v));
        if (t == squash) return ms (expo (0.3f, 60, v));
        if (t == widen) return hz (expo (120, 1200, v));
    }
    if (which == 3 && t == squash) return ms (expo (25, 600, v));
    if (which == 3 && t == widen) return hz (expo (40, 350, v));
    return juce::String (juce::roundToInt (v * 100)) + "%";
}

juce::String coreParamName (const DeviceModel& d, int i)
{
    const auto& info = kindInfo (DeviceKind::core).params;
    if (i < 0 || i >= (int) info.size()) return {};
    if (i >= kCoreDial || i % kCorePerSlot == 0 || typeOf (d, i / kCorePerSlot) == 0) return info[(size_t) i].name;
    const int slot = i / kCorePerSlot, t = typeOf (d, slot);
    return coreEffect (t) + " " + coreKnob (t, i % kCorePerSlot).toLowerCase() + " (slot " + juce::String (slot + 1) + ")";
}

juce::String coreParamHelp (const DeviceModel& d, int i)
{
    if (i >= kCoreDial) return stripHelp[std::min (6, i - kCoreDial)];
    const int t = typeOf (d, i / kCorePerSlot), which = i % kCorePerSlot;
    if (t == 0) return coreAbout (0);
    if (which == 0) return coreEffect (t) + ". " + coreAbout (t);
    return coreEffect (t) + " " + coreKnob (t, which).toLowerCase() + ". " + coreKnobHelp (t, which);
}

juce::String coreParamValue (const DeviceModel& d, int i)
{
    const float v = d.params[(size_t) i];
    if (i < kCoreDial)
    {
        const int t = typeOf (d, i / kCorePerSlot), which = i % kCorePerSlot;
        return which == 0 ? coreEffect (t) : coreValue (t, which, v);
    }
    const int k = i - kCoreDial;
    const bool middle = std::abs (v - 0.5f) <= 0.005f;
    if (k == 1 || k == 6) return v <= 0.001f ? juce::String ("Silent") : juce::String ((v - 0.5f) * 36, 1) + " dB";
    if (k == 2) return v < 0.49f ? "< " + hz (expo (60, 19000, v * 2)) : v > 0.51f ? "> " + hz (expo (20, 9000, v * 2 - 1)) : juce::String ("Off");
    if (k == 3) return juce::String (juce::roundToInt (v * 200)) + "%";
    if (k == 4) return middle ? "Off" : v < 0.5f ? "Darker" : "Brighter";
    if (k == 0) return middle ? "As set" : v < 0.5f ? "Less" : "More";
    return juce::String (juce::roundToInt (v * 100)) + "%";
}

juce::String coreRigName (int r)
{
    return proper (rackfx::kRigNames[juce::jlimit (0, kCoreRigs - 1, r)]);
}

void setCoreRig (DeviceModel& d, int r)
{
    const auto s = rackfx::factoryRig (r);
    for (int q = 0; q < kCoreSlots; ++q)
    {
        const auto& t = s.slot[(size_t) q];
        auto* p = d.params.data() + q * kCorePerSlot;
        p[0] = (float) t.type;
        p[1] = t.on && t.type != 0 ? t.amount : 0.0f;      // the ones that are held down begin at nothing
        p[2] = t.a;
        p[3] = t.b;
    }
    d.params[kCoreDial] = 0.5f;
}

int findCoreRig (const DeviceModel& d)
{
    for (int r = 0; r < kCoreRigs; ++r)
    {
        DeviceModel x;
        x.params = d.params;
        setCoreRig (x, r);
        bool same = true;
        for (size_t i = 0; i < (size_t) kCoreDial; ++i)
            if (i % kCorePerSlot == 0 || x.params[i / kCorePerSlot * kCorePerSlot] != 0) same = same && std::abs (x.params[i] - d.params[i]) < 1e-4f;
        if (same) return r;
    }
    return -1;
}
}
