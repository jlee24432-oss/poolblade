// Ideas for dubstep and house: the same seed always gives the same idea. Only notes; it knows nothing of sounds or windows.
#pragma once
#include "Core/Model.h"
#include <array>

namespace lb::gen
{
// ---------------------------------------------------------------- scales and chords
enum class Scale
{
    minor,
    major,
    dorian,
    phrygian,
    harmonicMinor,
    mixolydian,
    count
};
juce::String scaleName (Scale);
const std::vector<int>& scaleSteps (Scale);
int inScale (int key, int root, Scale);      // the nearest key of the scale
juce::String keyName (int root);

struct Chord
{
    int root = 0;                 // 0 = C
    std::vector<int> above;      // semitones over the root, 0 first
    juce::String name() const;
    bool operator== (const Chord&) const = default;
};
Chord chordOn (int degree, int root, Scale, int size);      // size 3 triad .. 6 eleventh

struct KeyFound
{
    int root = -1;
    Scale scale = Scale::minor;
    float sure = 0;
};
KeyFound findKey (const std::vector<std::pair<int, double>>& keysAndLengths);

// ---------------------------------------------------------------- house
enum class HouseStyle
{
    deep,
    soulful,
    classic,
    tech,
    progressive,
    french,
    garage,
    count
};
juce::String houseStyleName (HouseStyle);
enum class Rhythm
{
    style,      // whatever goes with it
    stabs,
    offbeat,
    held,
    piano,
    skip,
    count
};
juce::String rhythmName (Rhythm);
enum class Voicing
{
    close,
    open,
    rootless,
    wide,
    count
};
juce::String voicingName (Voicing);

struct HouseWish
{
    juce::uint32 seed = 1;
    int root = 9;
    Scale scale = Scale::minor;
    HouseStyle style = HouseStyle::deep;
    Rhythm rhythm = Rhythm::style;
    Voicing voicing = Voicing::open;
    int bars = 4, size = 5, beatsPerBar = 4;
    float busy = 0.5f, surprise = 0.3f;
    std::vector<std::optional<Chord>> kept;      // by bar: chords to leave as they are
    // what is already in the song, by bar: keys and how long they sound. Chords are chosen to go with it.
    std::vector<std::vector<std::pair<int, double>>> around;
};
struct HouseIdea
{
    std::vector<Chord> chords;      // one to a bar
    std::vector<Note> chordNotes, bass, melody, arp, kick, clap, hat, open;
};
std::vector<Chord> houseChords (const HouseWish&);
HouseIdea house (const HouseWish&);
std::vector<std::vector<int>> voice (const std::vector<Chord>&, Voicing);      // keys, moving as little as they can

// ---------------------------------------------------------------- dubstep
enum class DubStyle
{
    brostep,
    riddim,
    deep,
    melodic,
    tearout,
    hybrid,
    count
};
juce::String dubStyleName (DubStyle);

enum class DubPart
{
    kick,
    snare,
    hat,
    sub,
    bassA,      // the one that speaks
    bassB,      // the one that answers
    bassC,      // fills and shouts
    lead,
    chords,
    riser,
    count
};
juce::String dubPartName (DubPart);

struct DubWish
{
    std::array<juce::uint32, (size_t) DubPart::count> seeds {};      // each part has its own, so that one can be thrown again alone
    int root = 5;
    Scale scale = Scale::minor;
    DubStyle style = DubStyle::brostep;
    int bars = 4, beatsPerBar = 4;
    float busy = 0.5f, wild = 0.4f;
};
using DubIdea = std::array<std::vector<Note>, (size_t) DubPart::count>;
DubIdea dubstep (const DubWish&);

// Settings for the growl synth, as parameter values by name: rolls within what goes with the part and the style.
std::vector<std::pair<juce::String, float>> growlSound (DubPart, DubStyle, juce::uint32 seed, float wild);
}
