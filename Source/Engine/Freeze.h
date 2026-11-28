// Freezing a mixer track, and bouncing tracks, clips and patterns to audio.
#pragma once
#include "Engine/Render.h"

namespace lb
{
// The song as it is played: what is frozen is replaced by its recording.
bool anyFrozen (const Project&);
Tick soundingLength (const Project&);      // the song, and what rings on in frozen tracks
Project asPlayed (const Project&);
std::set<Id> frozenDevices (const Project&);      // not played, but kept

juce::String cannotFreeze (const Project&, Id track);      // why, or empty

// What to render for each; none of it is heard or kept.
Project onlyTrack (Project, Id track);                      // before its fader
Project onlyClip (Project, Id clip);                        // as it sounds, without the master's effects
Project onlyPattern (Project, Id pattern, Id channel);      // channel 0: all of them

struct Bounced
{
    juce::AudioBuffer<float> audio;
    std::vector<WarpMarker> markers;      // beats from where it began
    Tick length = 0;                      // as long as the sound, tail and all
    juce::Result result { juce::Result::ok() };
};
// The engine must have been given the song to render. track 0: the mix.
Bounced bounce (Engine&, const Project&, Id track, double from, double to, const std::function<bool (float)>& progress);
juce::Result writeBounce (const Bounced&, double rate, const juce::File&);
Clip clipOf (Project&, const Bounced&, const juce::File&, const juce::String& name, Tick start);
}
