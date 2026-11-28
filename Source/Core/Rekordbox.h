// What a rekordbox collection (its XML export) says about songs. Only ever read.
#pragma once
#include <juce_core/juce_core.h>
#include <vector>

namespace lb
{
struct RekordboxSong
{
    juce::String path;
    double bpm = 0, first = 0;      // first: seconds, the first beat of a bar
    bool steady = false;            // one tempo all through, so that its grid can be used as it is
    int key = -1, energy = 0;
    bool minor = false;
    double cues[8] { -1, -1, -1, -1, -1, -1, -1, -1 };
};
std::vector<RekordboxSong> readRekordbox (const juce::File&);      // empty: not one
juce::String rekordboxPath (const juce::String& location);         // from its file://localhost/...
bool readKeyName (juce::String, int& key, bool& minor);            // "F#m", "0Dm", "Eb"
juce::File newestRekordbox (const juce::Array<juce::File>& folders);
}