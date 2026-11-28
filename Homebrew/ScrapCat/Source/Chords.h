#pragma once
#include <cstdint>

// Chord and scale tables. Chord roots are relative to the key, so changing the key transposes everything.
struct ChordType
{
    const char* name;
    int size;
    int intervals[6];
    int rarity;
};

constexpr int kNumTypes = 20, kNumScales = 12, kNumRarities = 5;
extern const ChordType kTypes[kNumTypes];
extern const char* const kRarityNames[kNumRarities];
extern const char* const kNoteNames[12];
extern const char* const kScaleNames[kNumScales];
extern const int kScaleDegrees[kNumScales][7];      // the seven-note parent used to deal chords
bool scaleIsMinor (int scale);
bool noteInScale (int scale, int semitonesAboveKey);

struct Chord
{
    int root = 0, type = 0, inversion = 0;

    uint32_t pack() const { return (uint32_t) (root | (type << 4) | (inversion << 10)); }
    static Chord unpack (uint32_t);
    bool operator== (const Chord& o) const { return root == o.root && type == o.type && inversion == o.inversion; }

    int noteMask() const;      // bit per semitone above the key
    bool inScale (int scale) const;
    int rarity (int scale) const;      // out-of-scale chords are one step rarer
    int rootNote (int key) const;      // MIDI note of the bass end of the chord
    int note (int index, int key) const;
};

// Running direction: the order in which a page's sixteen cells play.
int stepCell (int direction, int index);

constexpr int kNumDecks = 5;
extern const char* const kDeckNames[kNumDecks];
Chord deckChord (int deck, int pad, int scale);
