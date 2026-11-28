// How hard notes are played: what is done to it on its way to an instrument, and tools for many notes at once.
#pragma once
#include "Core/Model.h"
#include <functional>

namespace lb
{
float chanceOf (juce::uint32 seed, juce::uint32 salt);      // 0..1, always the same for the same two

// Audio thread too. False: the note is not played at all.
bool shapeVelocity (const VelocityShape&, float& velocity, juce::uint32 seed);
float shapedVelocity (const VelocityShape&, float velocity);      // without chance; below 0: not played

// On the notes for which chosen says so.
using NoteFilter = std::function<bool (const Note&)>;
void velocitySet (std::vector<Note>&, const NoteFilter& chosen, float value);
void velocityAdd (std::vector<Note>&, const NoteFilter& chosen, float by);
void velocityScale (std::vector<Note>&, const NoteFilter& chosen, float by);      // about the middle one: below 1 evens out
void velocityRandom (std::vector<Note>&, const NoteFilter& chosen, float amount, juce::uint32 seed);
void velocityRamp (std::vector<Note>&, const NoteFilter& chosen, float from, float to);      // along time
}
