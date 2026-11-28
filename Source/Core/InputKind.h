// What something to record with is, told from its name, and what that means for a guitar or a voice.
#pragma once
#include <juce_core/juce_core.h>

namespace lb
{
enum class InputKind
{
    interface_,      // an audio interface with proper inputs
    guitarCable,     // plugs straight into a guitar, or an amplifier with USB
    usbMic,
    headset,
    webcam,
    builtIn,         // the computer's own sockets and microphones
    bluetooth,
    virtual_,        // another program, not something that is plugged in
    unknown
};
InputKind inputKind (const juce::String& deviceName);
juce::String inputKindName (InputKind);

// 0 no .. 3 made for it
int suitsGuitar (InputKind);
int suitsVoice (InputKind);
juce::String adviceFor (InputKind, bool voice);

enum class LevelVerdict
{
    nothing,
    tooQuiet,
    good,
    hot,
    clipped
};
LevelVerdict judgeLevel (float peak);      // the loudest of a few seconds, 0..1
juce::String levelWords (LevelVerdict, InputKind);
float gainFor (float peak, float now);      // dB: puts the loudest moment, heard at the gain there is now, at -9 dB
// The part of the words under a line "[name]", or everything when there is none.
juce::String lyricsFor (const juce::String& lyrics, const juce::String& part);
}
