#pragma once
#include "Beat8Processor.h"

class Beat8Editor : public juce::AudioProcessorEditor, public juce::DragAndDropContainer, private juce::Timer
{
public:
    explicit Beat8Editor (Beat8Processor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    static constexpr float W = 1000.0f, H = 440.0f;

private:
    struct Knob { const char* id; juce::Point<float> c; float r; const char* label; juce::Colour ring; };
    enum Btn { bShift, bPattern, bPlay, bRec, bBdDecay, bSdDecay, bBD, bSD, bClap, bTom, bCH, bOH, bBass, bKybd, bAccent, kNumBtns };
    enum ValueMode { vNone, vShuffle, vLast, vDelay, vReverb, vRAcc, vBAcc, vMasterProb, vStep };

    void timerCallback() override { repaint(); }
    juce::Point<float> toLogical (juce::Point<float> p) const { return p / (getWidth() / W); }
    juce::Rectangle<float> btnRect (int b) const;
    juce::Rectangle<float> midiRect() const { return { 40.0f, 246.0f, 160.0f, 26.0f }; }
    bool midiDown = false, midiDragging = false;
    juce::Rectangle<float> keyRect (int i) const { return { 30.0f + i * 60.0f, 300.0f, 52.0f, 54.0f }; }
    const Knob* knobAt (juce::Point<float> p, int& idx) const;
    const char* knobParam (int idx) const;   // resolves DECAY-mode / shared knobs
    void pressButton (int b);
    void pressKey (int i, bool right);
    void releaseKey (int i);
    void shiftFunction (int i);
    void stepMenu (int step);
    void openMenu();
    void flash (const juce::String& s) { flashText = s; flashUntil = juce::Time::getMillisecondCounter() + 1200; }
    void turnValue (float delta);
    juce::String displayText();
    int keyState (int i);

    Beat8Processor& proc;
    std::vector<Knob> knobs;
    bool shift = false, kybd = false, patternMode = false, stepLoopMode = false, bdDecayMode = false, sdDecayMode = false;
    int selTrack = b8::tBD, page = 0, bassEdit = 0; // bassEdit: 0 notes, 1 accents, 2 slides
    int lastTomClap = b8::tTOM, lastHat = b8::tCH;
    ValueMode vmode = vNone;
    int dragKnob = -1, downBtn = -1, downKey = -1, bank = 0, editStep = -1;
    float dragStart = 0, dragY = 0, valueAccum = 0;
    juce::String flashText;
    juce::uint32 flashUntil = 0;
};
