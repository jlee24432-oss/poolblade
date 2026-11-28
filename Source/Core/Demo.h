// The sample song: one short track that uses both halves of Loopblade at once. The FL side is step patterns with swing,
// chance and pan per step, a sliding bassline, and a playlist that arranges them with an automation clip. The Ableton
// side is scenes to launch with follow actions, a breakbeat warped from 96 to 124 bpm, a clip envelope, and a rack
// with chains and macros. Everything in it is built in, so it plays on any computer.
#pragma once
#include "Core/Model.h"

namespace lb
{
// Writes the breakbeat it uses into folder (once; it is made by code, so the same every time) and returns the song.
Project sampleSong (const juce::File& folder);
// What to try in it, in a few lines.
juce::String sampleSongWords();
}
