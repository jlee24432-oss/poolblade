// Patterns as standard MIDI files, both ways: what other programs and plug-ins can drag in, and take out.
#pragma once
#include "Core/Model.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace lb
{
// One track for each instrument that plays, named after it; channel 10 for drums.
juce::MidiFile patternToMidi (const Project&, const Pattern&);
bool writePatternMidi (const Project&, const Pattern&, const juce::File&);

struct MidiTrackNotes
{
    juce::String name;
    bool drums = false;
    std::vector<Note> notes;      // sorted
};
struct MidiRead
{
    std::vector<MidiTrackNotes> tracks;      // only those with notes
    Tick length = 0;                         // whole bars
    double bpm = 0;                          // when the file says
    juce::String problem;
};
MidiRead readMidi (const juce::File&, int beatsPerBar);
// Into a new pattern. channel: every note goes to it; 0: each track to the instrument of its name, or a new one.
Id importMidi (Project&, const MidiRead&, const juce::String& name, Id channel);
bool isMidiFile (const juce::String&);

// Patterns that play at the same time, as one: notes stay where they sound.
struct Layer
{
    Id pattern = 0;
    Tick offset = 0;      // where in it the clip begins
    Tick start = 0, length = 0;
};
Id combinePatterns (Project&, const std::vector<Layer>&, const juce::String& name);
}
