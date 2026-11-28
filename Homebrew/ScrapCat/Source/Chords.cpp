#include "Chords.h"
#include <algorithm>

const ChordType kTypes[kNumTypes] = { { "", 3, { 0, 4, 7 }, 0 },
                                      { "m", 3, { 0, 3, 7 }, 0 },
                                      { "sus2", 3, { 0, 2, 7 }, 1 },
                                      { "sus4", 3, { 0, 5, 7 }, 1 },
                                      { "7", 4, { 0, 4, 7, 10 }, 1 },
                                      { "maj7", 4, { 0, 4, 7, 11 }, 1 },
                                      { "m7", 4, { 0, 3, 7, 10 }, 1 },
                                      { "dim", 3, { 0, 3, 6 }, 1 },
                                      { "add9", 4, { 0, 4, 7, 14 }, 2 },
                                      { "m add9", 4, { 0, 3, 7, 14 }, 2 },
                                      { "6", 4, { 0, 4, 7, 9 }, 2 },
                                      { "m6", 4, { 0, 3, 7, 9 }, 2 },
                                      { "m7b5", 4, { 0, 3, 6, 10 }, 2 },
                                      { "maj9", 5, { 0, 4, 7, 11, 14 }, 3 },
                                      { "m9", 5, { 0, 3, 7, 10, 14 }, 3 },
                                      { "9", 5, { 0, 4, 7, 10, 14 }, 3 },
                                      { "7sus4", 4, { 0, 5, 7, 10 }, 2 },
                                      { "m11", 6, { 0, 3, 7, 10, 14, 17 }, 4 },
                                      { "maj9#11", 6, { 0, 4, 7, 11, 14, 18 }, 4 },
                                      { "aug", 3, { 0, 4, 8 }, 3 } };
const char* const kRarityNames[kNumRarities] = { "COMMON", "UNCOMMON", "RARE", "EPIC", "LEGENDARY" };
const char* const kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
const char* const kScaleNames[kNumScales] = { "MAJOR",      "MINOR",     "DORIAN",    "PHRYGIAN",  "LYDIAN",      "MIXOLYDIAN",
                                              "HARM MINOR", "CHROMATIC", "MIN PENTA", "MAJ PENTA", "MINOR BLUES", "RYUKYU" };
const int kScaleDegrees[kNumScales][7] = { { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 8, 10 }, { 0, 2, 3, 5, 7, 9, 10 }, { 0, 1, 3, 5, 7, 8, 10 },
                                           { 0, 2, 4, 6, 7, 9, 11 }, { 0, 2, 4, 5, 7, 9, 10 }, { 0, 2, 3, 5, 7, 8, 11 }, { 0, 2, 4, 5, 7, 9, 11 },
                                           { 0, 2, 3, 5, 7, 8, 10 }, { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 8, 10 }, { 0, 2, 4, 5, 7, 9, 11 } };

namespace
{
// bit n set = n semitones above the key is playable on the keys
const int kScaleMasks[kNumScales] = { 0xAB5, 0x5AD, 0x6AD, 0x5AB, 0xAD5, 0x6B5, 0x9AD, 0xFFF, 0x4A9, 0x295, 0x4E9, 0x8B1 };

const int kDecks[kNumDecks - 1][16][2] = {
    { { 0, 14 }, { 5, 15 }, { 10, 13 }, { 3, 13 }, { 8, 13 }, { 2, 12 }, { 7, 4 }, { 0, 17 }, { 0, 6 }, { 5, 6 }, { 10, 5 }, { 3, 18 }, { 8, 5 }, { 2, 16 }, { 7, 15 }, { 1, 18 } },
    { { 0, 1 }, { 1, 0 }, { 5, 1 }, { 8, 0 }, { 10, 1 }, { 0, 6 }, { 1, 5 }, { 3, 0 }, { 0, 9 }, { 6, 7 }, { 7, 1 }, { 8, 5 }, { 11, 7 }, { 0, 14 }, { 1, 18 }, { 0, 17 } },
    { { 0, 5 }, { 9, 6 }, { 2, 14 }, { 7, 15 }, { 4, 6 }, { 5, 13 }, { 2, 6 }, { 7, 16 }, { 0, 13 }, { 5, 11 }, { 9, 14 }, { 8, 5 }, { 10, 15 }, { 3, 13 }, { 5, 6 }, { 0, 10 } },
    { { 0, 0 }, { 7, 0 }, { 9, 1 }, { 5, 0 }, { 4, 1 }, { 2, 1 }, { 7, 3 }, { 0, 8 }, { 5, 8 }, { 9, 9 }, { 7, 8 }, { 10, 0 }, { 8, 0 }, { 3, 0 }, { 5, 2 }, { 0, 18 } }
};
}

const char* const kDeckNames[kNumDecks] = { "Straight from the key + scale", "Velvet (neo-soul)", "Warehouse (dark, techno / bass)", "Tape (lo-fi, jazzy)",
                                            "Anthem (big room, melodic)" };

bool scaleIsMinor (int scale)
{
    return (kScaleMasks[scale] >> 3 & 1) != 0 && (kScaleMasks[scale] >> 4 & 1) == 0;
}
bool noteInScale (int scale, int semitones)
{
    return (kScaleMasks[scale] >> (((semitones % 12) + 12) % 12)) & 1;
}

Chord Chord::unpack (uint32_t v)
{
    Chord c;
    c.root = std::min (11, (int) (v & 15));
    c.type = std::min (kNumTypes - 1, (int) ((v >> 4) & 63));
    c.inversion = std::min (2, (int) ((v >> 10) & 3));
    return c;
}

int Chord::noteMask() const
{
    int mask = 0;
    for (int i = 0; i < kTypes[type].size; ++i) mask |= 1 << ((root + kTypes[type].intervals[i]) % 12);
    return mask;
}

bool Chord::inScale (int scale) const
{
    return (noteMask() & ~kScaleMasks[scale]) == 0;
}
int Chord::rarity (int scale) const
{
    return std::min (kNumRarities - 1, kTypes[type].rarity + (inScale (scale) ? 0 : 1));
}
int Chord::rootNote (int key) const
{
    return 48 + key + root - (key + root > 14 ? 12 : 0);
}

int Chord::note (int index, int key) const
{
    const bool raised = index < inversion && index < kTypes[type].size - 1;
    return rootNote (key) + kTypes[type].intervals[index] + (raised ? 12 : 0);
}

int stepCell (int direction, int i)
{
    static const int clockwise[16] = { 0, 1, 2, 3, 7, 11, 15, 14, 13, 12, 8, 4, 5, 6, 10, 9 };
    static const int counter[16] = { 0, 4, 8, 12, 13, 14, 15, 11, 7, 3, 2, 1, 5, 9, 10, 6 };
    switch (direction)
    {
        case 1: return (i % 4) * 4 + i / 4;
        case 2: return clockwise[i];
        case 3: return counter[i];
        default: return i;
    }
}

Chord deckChord (int deck, int pad, int scale)
{
    Chord c;
    if (deck > 0)
    {
        c.root = kDecks[deck - 1][pad][0];
        c.type = kDecks[deck - 1][pad][1];
    }
    else
    {
        // stack thirds on each degree of the scale: triads on the first eight pads, sevenths on the rest
        const int* degrees = kScaleDegrees[scale];
        const int degree = (pad % 8) % 7, size = pad < 8 ? 3 : 4;
        int stack[4];
        for (int k = 0; k < 4; ++k)
        {
            const int x = degree + 2 * k;
            stack[k] = degrees[x % 7] + 12 * (x / 7) - degrees[degree];
        }
        c.root = degrees[degree];
        c.type = stack[1] == 3 ? 1 : 0;
        for (int t = 0; t < kNumTypes; ++t)
            if (kTypes[t].size == size && std::equal (stack, stack + size, kTypes[t].intervals))
            {
                c.type = t;
                break;
            }
    }
    c.inversion = c.root > 6 ? 1 : 0;
    return c;
}
