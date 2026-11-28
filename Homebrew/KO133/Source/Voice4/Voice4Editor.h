#pragma once
#include "Voice4Processor.h"

class Voice4Editor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit Voice4Editor (Voice4Processor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    static constexpr float W = 800.0f, H = 450.0f;

private:
    enum Ctl { cNone = -1, cSens, cVolume, cAuto, cHarm, cVoc, cStop, cPlay, cPitch, cFormant, cReverb, cScatter };
    void timerCallback() override { repaint(); }
    juce::Point<float> toLogical (juce::Point<float> p) const { return p / (getWidth() / W); }
    int hit (juce::Point<float> p) const;
    const char* paramFor (int c) const;
    void settingsMenu (int c);
    void flash (const juce::String& s) { flashText = s; flashUntil = juce::Time::getMillisecondCounter() + 1200; }
    juce::String displayText();

    Voice4Processor& proc;
    int drag = cNone, down = cNone;
    float dragStart = 0, dragY = 0;
    juce::uint32 downTime = 0;
    juce::String flashText;
    juce::uint32 flashUntil = 0;
};
