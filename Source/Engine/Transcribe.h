// Listens to audio and writes down the notes. Not real time: call it from a background thread.
#pragma once
#include <atomic>
#include <functional>
#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

namespace lb
{
enum class Listen
{
    automatic,
    drums,
    melody,      // one note at a time
    chords
};

struct HeardNote
{
    double start = 0, length = 0;      // seconds
    int key = 60;                      // drums: a HeardDrum
    float velocity = 0.8f;
};

enum HeardDrum
{
    heardKick = 36,
    heardSnare = 38,
    heardClosedHat = 42,
    heardOpenHat = 46
};

struct Heard
{
    Listen as = Listen::melody;      // what automatic settled on
    std::vector<HeardNote> notes;
};

struct ListenOptions
{
    Listen as = Listen::automatic;
    float sensitivity = 0.5f;      // higher finds more, and more that is not there
    int lowest = 24, highest = 100;
    bool notDrums = false;      // for automatic, when the name says otherwise
    std::function<bool (float)> progress;      // false stops it
};

struct PitchNow
{
    float key = 0;      // 0: nothing clear
    float level = 0;
};
PitchNow detectPitch (const float* samples, int n, double rate);      // of one note, for a tuner

Heard transcribe (const juce::AudioBuffer<float>&, double rate, const ListenOptions&);
}
