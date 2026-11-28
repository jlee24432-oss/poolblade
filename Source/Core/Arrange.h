// From a loop to a song: what is playing is laid out in parts, each with what belongs in it.
#pragma once
#include "Core/Model.h"

namespace lb
{
enum class SongRole
{
    kick,
    snare,
    hats,
    drums,      // anything else that keeps time
    bass,
    chords,
    lead,
    count
};
SongRole roleOf (const Project&, Id channel);      // from its name, its instrument and its notes
const char* songRoleName (SongRole);

struct SongPart
{
    juce::String name;
    int bars = 8;
    int roles = 0;      // bits of SongRole
};
enum class SongShape
{
    club,
    drops,
    pop,
    brief,
    count
};
const char* songShapeName (SongShape);
std::vector<SongPart> songShape (SongShape);
// Parts of another song: where they begin in seconds, and how loud each is.
std::vector<SongPart> shapeLike (const std::vector<double>& starts, const std::vector<double>& loudness, double seconds, double bpm, int beatsPerBar);

struct SongBuilt
{
    Tick from = 0, to = 0;
    int parts = 0, patterns = 0;
    juce::String problem;
};
SongBuilt buildSong (Project&, Id pattern, const std::vector<SongPart>&);      // after what is there; pattern 0: all of them
}
