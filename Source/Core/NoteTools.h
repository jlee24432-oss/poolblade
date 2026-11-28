// What the piano roll does to notes, apart from the window: scales, chord names, chord and arpeggio stamps, and the tools
// that change notes (quantize, humanize, strum, legato, split). Plain functions on a pattern's notes, so they can be tested.
#pragma once
#include "Core/Model.h"
#include <functional>

namespace lb::notes
{
using Chosen = std::function<bool (const Note&)>;      // which notes a tool works on

// ---- the song's key
std::vector<int> scaleOf (int key, bool minor);      // pitch classes 0..11; empty when the key is not known (key < 0)
bool inScale (int note, int key, bool minor);           // every note is when the key is not known
int snapToScale (int note, int key, bool minor);        // the nearest note in the scale; upward on a tie

// ---- chords
// The name of the chord these keys make ("C", "Am", "G7", "Fmaj7", "Dsus4", "C/E"), or empty when they make none.
juce::String chordName (std::vector<int> keys);
struct ChordAt
{
    Tick start = 0, end = 0;
    juce::String name;
};
// Where two or more notes sound together and make a chord, in order; the same chord held is one.
std::vector<ChordAt> chordsOf (const std::vector<Note>&);

struct ChordKind
{
    const char* name;      // as shown: "Major", "Minor 7"...
    const char* suffix;    // as in a chord name: "", "m7"...
    std::vector<int> steps;
};
const std::vector<ChordKind>& chordKinds();
// The notes of a chord of that kind on that root, starting together.
std::vector<Note> stamp (Tick start, Tick length, int root, int kind, float velocity);
// A chord of the key: thirds stacked from the scale on that root (3 notes a triad, 4 a seventh, 5 a ninth), so in C minor
// D gives D F Ab. Without a key, a major chord (with its seventh and ninth).
std::vector<Note> stampInKey (Tick start, Tick length, int root, int notes, int key, bool minor, float velocity);
// The notes of a chord played one after another: up, down, or up and down, each a step long, over the whole length.
enum class ArpOrder
{
    up,
    down,
    upDown
};
std::vector<Note> arpeggiate (const std::vector<int>& keys, Tick start, Tick length, Tick step, ArpOrder, float velocity);

// ---- tools on the chosen notes (all of them when none are chosen). Each returns how many notes it changed.
// Starts moved toward the grid by strength (1: onto it); lengths kept.
int quantize (std::vector<Note>&, Tick grid, float strength, const Chosen&);
// Small changes of timing (up to that many ticks either way) and velocity, the same for the same seed.
int humanize (std::vector<Note>&, Tick timing, float velocity, juce::uint32 seed, const Chosen&);
// Notes that start together are spread out like a strummed guitar, lowest first (or highest first), a step apart.
int strum (std::vector<Note>&, Tick step, bool downward, const Chosen&);
// Each note lasts until the next one starts (in that pitch's line, or the next anywhere).
int legato (std::vector<Note>&, const Chosen&);
// Cuts the note at that place into two (sliding and pan go with both). False when it is not inside it.
bool split (std::vector<Note>&, size_t index, Tick at);
// Moves the chosen notes into the song's key. Returns how many moved.
int toScale (std::vector<Note>&, int key, bool minor, const Chosen&);

// ---- the step sequencer's pan: a step's notes are those starting in it
float stepPan (const std::vector<Note>&, int step);      // 0 when it has none
bool setStepPan (std::vector<Note>&, int step, float pan);
enum class PanShape
{
    centre,
    alternate,      // left, right, left...
    spread,         // from left to right across the pattern
    random
};
int panSteps (std::vector<Note>&, int steps, PanShape, float width, juce::uint32 seed);
}
