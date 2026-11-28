#include "Controls.h"
using namespace juce;

const char* const kParamIds[kNumParams] = { "cutoff",  "res",     "attack", "release", "color", "bass",   "swing",    "volume",      "sound",     "key",    "scale",   "dir",
                                            "pages",   "arpOn",   "arpX",   "arpY",    "dlyOn", "dlyX",   "dlyY",     "dckOn",       "dckX",      "dckY",   "sync",    "keyPads",
                                            "synthOn", "pattern", "chain",  "master",  "fxOn",  "fxCore", "fxShared", "sampleLevel", "padTarget", "unfold", "keyMatch" };
const char* const kParamNames[kNumParams] = { "Cutoff",
                                              "Resonance",
                                              "Attack",
                                              "Release",
                                              "Color",
                                              "Bass",
                                              "Swing",
                                              "Volume",
                                              "Sound",
                                              "Key",
                                              "Scale",
                                              "Direction",
                                              "Pages",
                                              "Arp On",
                                              "Arp Rate",
                                              "Arp Pattern",
                                              "Delay On",
                                              "Delay Time",
                                              "Delay Amount",
                                              "Ducker On",
                                              "Ducker Length",
                                              "Ducker Depth",
                                              "DAW Sync",
                                              "Low Keys Play Pads",
                                              "Internal Synth",
                                              "Pattern",
                                              "Chain On",
                                              "Master",
                                              "FX On",
                                              "FX Core",
                                              "Same FX For All Patterns",
                                              "Sample Level",
                                              "Pads Play",
                                              "Unfold",
                                              "Match Key" };

String targetName (int t)
{
    if (t < 0) return {};
    if (t < kNumParams) return kParamNames[t];
    if (isSamplePad (t)) return "Sample pad " + String (t - tSample0 + 1);
    if (t == tRigPrev) return "Previous FX rig";
    if (t == tRigNext) return "Next FX rig";
    if (isFxAmount (t)) return "FX slot " + String (t - tFxAmount0 + 1) + " amount";
    if (isFxTrigger (t)) return "FX slot " + String (t - tFxTrigger0 + 1) + " trigger";
    if (t >= tPatPrev)
    {
        static const char* const names[] = { "Previous pattern", "Next pattern", "Add pattern to chain", "Undo", "Redo" };
        return names[t - tPatPrev];
    }
    if (t >= tPat0) return "Pattern " + String (t - tPat0 + 1);
    if (t >= tPad0) return "Pad " + String (t - tPad0 + 1);
    if (t >= tLoot0) return "Loot card " + String (t - tLoot0 + 1);
    static const char* const names[] = { "XY pad X", "XY pad Y", "Pad select (encoder)", "Play", "Record", "Roll", "Equip", "Next XY effect" };
    return names[t - tXyX];
}

// ------------------------------------------------------------------ MidiMap
namespace
{
String toText (const std::atomic<int> (&m)[128])
{
    StringArray a;
    for (auto& x : m) a.add (String (x.load()));
    return a.joinIntoString (",");
}

File defaultFile()
{
    return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Homebrew/ScrapCat-map.json");
}
}

void MidiMap::clear()
{
    for (auto& x : cc) x = -1;
    for (auto& x : note) x = -1;
}

void MidiMap::loadMiniLab()
{
    clear();
    const int knobs[8] = { 74, 71, 76, 77, 93, 18, 19, 16 };
    for (int i = 0; i < 8; ++i) cc[knobs[i]] = i;      // knobs 1-8 = the eight on-screen knobs
    cc[83] = tXyX;                                     // faders 2-4; fader 1 (CC82) is left for tempo
    cc[85] = tXyY;
    cc[17] = pSound;
    cc[1] = tXyY;           // mod strip
    cc[114] = tEncPad;      // encoder: turn = pad, click = equip
    cc[115] = tEquip;
    cc[112] = pKey;      // shift + turn = key, shift + click = roll
    cc[113] = tRoll;
}

void MidiMap::forget (int t)
{
    for (auto& x : cc)
        if (x == t) x = -1;
    for (auto& x : note)
        if (x == t) x = -1;
}

bool MidiMap::learn (std::atomic<int>& slot)
{
    const int t = learning.exchange (-1);
    if (t < 0) return false;
    forget (t);
    slot = t;
    ++learnedCount;
    return true;
}

bool MidiMap::learnCc (int n)
{
    return learning >= 0 && learn (cc[n]);
}
bool MidiMap::learnNote (int n)
{
    return learning >= 0 && learn (note[n]);
}

String MidiMap::label (int t, bool lowKeys, bool samples) const
{
    for (int i = 0; i < 128; ++i)
        if (cc[i] == t) return "CC" + String (i);
    for (int i = 0; i < 128; ++i)
        if (note[i] == t) return "N" + String (i);
    if (lowKeys && ! samples && isChordPad (t)) return "N" + String (36 + t - tPad0);
    if (lowKeys && samples && isSamplePad (t)) return "N" + String (36 + t - tSample0);
    return {};
}

String MidiMap::ccText() const
{
    return toText (cc);
}
String MidiMap::noteText() const
{
    return toText (note);
}

void MidiMap::fromText (const String& ccs, const String& notes, int version)
{
    // each release that added parameters moved every later target up
    const int oldParams = version <= 1 ? kParamsV1 : version == 2 ? kParamsV2 : kNumParams;
    const auto read = [oldParams] (const String& text, std::atomic<int> (&m)[128])
    {
        const auto a = StringArray::fromTokens (text, ",", "");
        for (int i = 0; i < 128; ++i)
        {
            int v = i < a.size() ? a[i].getIntValue() : -1;
            if (v >= oldParams) v += kNumParams - oldParams;
            m[i] = v >= -1 && v < kNumTargets ? v : -1;
        }
    };
    read (ccs, cc);
    read (notes, note);
}

void MidiMap::saveDefault() const
{
    const auto f = defaultFile();
    f.getParentDirectory().createDirectory();
    f.replaceWithText (ccText() + "\n" + noteText() + "\n" + String (kVersion));
}

bool MidiMap::loadDefault()
{
    const auto f = defaultFile();
    if (! f.existsAsFile()) return false;
    StringArray lines;
    f.readLines (lines);
    if (lines.size() < 2) return false;
    fromText (lines[0], lines[1], lines.size() > 2 && lines[2].isNotEmpty() ? lines[2].getIntValue() : 1);
    return true;
}
