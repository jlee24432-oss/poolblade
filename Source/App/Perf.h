// How Loopblade is doing, measured while it runs: how smoothly its windows move, whether the sound keeps up, how much
// memory it and its plug-in processes take, and how long it took to start. The audio thread only counts
// (Engine::getLateBlocks, takeWorstLoad); everything here runs on the message thread.
#pragma once
#include <juce_core/juce_core.h>

namespace lb::perf
{
// ---- starting
double sinceProcessStart();      // seconds since Windows made this process, so loading the program counts too
void startStep (const juce::String& name);      // a step of starting is done
void startFinished();      // the window is drawn and the program is free to use
bool hasStarted();
double startSeconds();      // 0 until started
juce::String startText();      // "2.1 s: loading the program 0.2, Studio 0.6, ..."

// Bytes of memory in use by a process (0: this one), as Task Manager's "memory" column counts it.
juce::int64 memoryOf (juce::uint32 processId = 0);

struct Numbers
{
    double fps = 0;               // screen frames the windows were free for, over the last second
    double slowestFrameMs = 0;    // the longest wait between two of them, over the last second
    int stalls = 0;               // waits of more than a tenth of a second since starting
    double longestStallMs = 0;
    int paints = 0;               // times the main window was drawn, over the last second
    float audioLoad = 0, audioWorst = 0;      // of the time a block lasts: on average, and the slowest block of the last second
    int dropouts = 0;             // blocks made too late since starting
    int deviceDropouts = -1;      // as the sound card counts them; -1 when it does not say
    double memoryMb = 0, pluginMb = 0;
};

class Monitor
{
public:
    // every screen refresh the main window gets to; shown false while it is hidden or minimised
    void vblank (double now, bool shown)
    {
        lastVblank = now;
        frame (now, shown);
    }
    // the window's own timer, sixty times a second: counts instead when the screen gives no refreshes (a window on no screen)
    void timer (double now, bool shown)
    {
        if (now - lastVblank > 0.5) frame (now, shown);
    }
    void painted() { ++paints; }
    // once a second: how the sound and the memory are, with what the frames came to
    void second (double now, float audioLoad, float audioWorst, int dropouts, int deviceDropouts, double memoryMb, double pluginMb);
    const Numbers& numbers() const { return last; }
    juce::StringArray lines() const;      // the numbers in words, a line each

private:
    void frame (double now, bool shown);
    Numbers last;
    double lastFrame = 0, lastVblank = 0, since = 0, slowest = 0;
    int frames = 0, paints = 0;
};
}
