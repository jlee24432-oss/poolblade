// What each controller button does, and scripts: a few lines that do several things in a row, from a button or a key.
#pragma once
#include "App/Gamepad.h"
#include <array>
#include <functional>
#include <vector>

namespace lb
{
// A script, one step a line:
//   Mixer                   anything Find anything (Ctrl+K) knows, by its name
//   wait 2 beats            also ms, s, bars; "wait next bar" waits for the next bar to begin
//   key ctrl+s              as if typed in Loopblade
//   tempo 128   tempo +2    tempo -2
//   say Drop!               shows the words
//   run Other script        another script, then carries on
//   # anything after # is a note
struct PadScript
{
    juce::String name, shortcut, text;      // shortcut: as juce::KeyPress describes it, e.g. "ctrl + 1"
};

struct PadSetup
{
    int shift = -1;      // a button held to reach the second layer, or -1
    // "" the usual, "do:<name>" a thing Find anything knows, "script:<name>"
    std::array<juce::String, kPadButtons> press, shifted;
    std::vector<PadScript> scripts;

    juce::String toText() const;
    static PadSetup fromText (const juce::String&);
    const PadScript* script (const juce::String& name) const;
    bool anyMapped() const;
};

const char* usualPadAction (PadButton);      // what a button does when nothing else is chosen

struct ScriptStep
{
    enum Kind
    {
        act,
        waitMs,
        waitBeats,
        waitNextBar,
        key,
        tempoSet,
        tempoBy,
        say,
        run
    } kind = act;
    juce::String what;
    double amount = 0;
};
struct ReadScript
{
    std::vector<ScriptStep> steps;
    juce::StringArray problems;      // "line 3: ..." ; the steps that make sense still run
};
// known: whether Loopblade has a thing of that name; it returns the name as written there
ReadScript readScript (const juce::String& text, const std::function<juce::String (const juce::String&)>& known);

// Runs scripts one step after another, waiting where they say, without stopping the window.
class ScriptRunner final : private juce::Timer
{
public:
    struct Hands
    {
        std::function<bool (const juce::String&)> act;      // false: no such thing
        std::function<void (const juce::KeyPress&)> key;
        std::function<double()> bpm;
        std::function<void (double)> setBpm;
        std::function<double()> beat;      // where the song is, in beats; < 0 while stopped
        std::function<int()> beatsPerBar;
        std::function<void (const juce::String&)> say;
        std::function<const PadScript*(const juce::String&)> script;
        std::function<juce::String (const juce::String&)> known;
    };
    explicit ScriptRunner (Hands h) : hands (std::move (h)) {}
    ~ScriptRunner() override { stopTimer(); }
    void start (const juce::String& scriptName);
    void stopAll();
    bool busy() const { return ! queue.empty(); }
    int stepsDone() const { return done; }

private:
    void timerCallback() override;
    void advance();
    struct Waiting
    {
        ScriptStep step;
        int depth = 0;
    };
    Hands hands;
    std::vector<Waiting> queue;
    double until = 0, untilBeat = -1;
    int done = 0;
};
}
