#include "App/Perf.h"
#include <vector>

namespace lb::perf
{
namespace
{
struct Start
{
    std::vector<std::pair<juce::String, double>> steps;
    double total = 0;
};
Start& start()
{
    static Start s;
    return s;
}
}

void startStep (const juce::String& name)
{
    start().steps.push_back ({ name, sinceProcessStart() });
}

void startFinished()
{
    if (start().total > 0) return;
    startStep ("free to use");
    start().total = start().steps.back().second;
}

bool hasStarted()
{
    return start().total > 0;
}

double startSeconds()
{
    return start().total;
}

juce::String startText()
{
    const auto& s = start();
    if (s.steps.empty()) return {};
    juce::String t;
    t << juce::String (s.total > 0 ? s.total : s.steps.back().second, 2) << " s:";
    double before = 0;
    for (size_t i = 0; i < s.steps.size(); ++i)
    {
        t << (i == 0 ? " " : ", ") << s.steps[i].first << " " << juce::String (s.steps[i].second - before, 2);
        before = s.steps[i].second;
    }
    return t;
}

void Monitor::frame (double now, bool shown)
{
    if (! shown)
    {
        // a hidden window gets no frames: that is not a wait
        lastFrame = 0;
        return;
    }
    if (lastFrame > 0)
    {
        const double gap = now - lastFrame;
        slowest = std::max (slowest, gap);
        if (gap > 0.1)
        {
            ++last.stalls;
            last.longestStallMs = std::max (last.longestStallMs, gap * 1000);
        }
    }
    lastFrame = now;
    ++frames;
}

void Monitor::second (double now, float audioLoad, float audioWorst, int dropouts, int deviceDropouts, double memoryMb, double pluginMb)
{
    const double took = since > 0 ? now - since : 1.0;
    since = now;
    last.fps = took > 0 ? frames / took : 0;
    last.slowestFrameMs = slowest * 1000;
    last.paints = (int) std::lround (paints / std::max (0.001, took));
    frames = paints = 0;
    slowest = 0;
    last.audioLoad = audioLoad;
    last.audioWorst = audioWorst;
    last.dropouts = dropouts;
    last.deviceDropouts = deviceDropouts;
    last.memoryMb = memoryMb;
    last.pluginMb = pluginMb;
}

juce::StringArray Monitor::lines() const
{
    const auto& n = last;
    juce::StringArray l;
    l.add ("Windows: " + juce::String (juce::roundToInt (n.fps)) + " frames a second, slowest " + juce::String (juce::roundToInt (n.slowestFrameMs)) + " ms, " +
           juce::String (n.stalls) + (n.stalls == 1 ? " freeze" : " freezes") + (n.stalls > 0 ? " (longest " + juce::String (juce::roundToInt (n.longestStallMs)) + " ms)" : juce::String()));
    l.add ("Sound: " + juce::String (juce::roundToInt (n.audioLoad * 100)) + "% of its time, slowest block " + juce::String (juce::roundToInt (n.audioWorst * 100)) + "%, " +
           juce::String (n.dropouts) + (n.dropouts == 1 ? " dropout" : " dropouts") +
           (n.deviceDropouts > 0 ? " (the card counts " + juce::String (n.deviceDropouts) + ")" : juce::String()));
    l.add ("Memory: " + juce::String (juce::roundToInt (n.memoryMb)) + " MB" + (n.pluginMb > 0 ? ", plug-in processes " + juce::String (juce::roundToInt (n.pluginMb)) + " MB" : juce::String()));
    if (hasStarted()) l.add ("Started in " + juce::String (startSeconds(), 1) + " s");
    return l;
}
}
