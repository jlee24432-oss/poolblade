// What slides in at the foot of the window when someone joins or leaves the party.
#pragma once
#include "App/Theme.h"
#include <deque>
#include <functional>
#include <juce_audio_basics/juce_audio_basics.h>

namespace lb
{
// A short synth laser, made here: two detuned saws falling quickly.
juce::AudioBuffer<float> laserSound (double rate);

class Popup final : public juce::Component, private juce::Timer
{
public:
    Popup();
    std::function<void()> onClick, onSound;
    void show (const juce::String& title, const juce::String& text, juce::Colour, bool sound);
    bool isBusy() const { return ! queue.empty(); }
    void clear();
    juce::String showing() const { return queue.empty() ? juce::String() : queue.front().title; }
    int waiting() const { return (int) queue.size(); }
    void place (juce::Rectangle<int> area);      // the whole window
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool hitTest (int x, int y) override;

private:
    void timerCallback() override;
    float openness() const;      // 0 only the ring .. 1 all of it
    struct Item
    {
        juce::String title, text;
        juce::Colour colour;
        bool sound = false;
    };
    std::deque<Item> queue;
    double began = 0;
    static constexpr int kW = 380, kH = 76;
    static constexpr double kGrow = 0.22, kOpen = 0.35, kHold = 3.2;      // seconds
};
}
