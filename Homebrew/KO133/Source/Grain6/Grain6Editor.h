#pragma once
#include "Grain6Processor.h"

class Grain6Editor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit Grain6Editor (Grain6Processor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    static constexpr float W = 1000.0f, H = 440.0f;

private:
    enum Btn { bShift, bPattern, bPlay, bRec, bLooper, bPitch, bDelay, bFilter, bScatter, bMfx, bLofi, bGate, bBankA, bBankB,
               bSampling, bDelete, bLoop, bBankC, bBankD, bGranular, bKybd, kNumBtns };
    enum Page { pgTop, pgPEnv, pgVoice, pgFilter, pgMixer, pgDlyRev };
    enum ValueMode { vNone, vShuffle, vLast, vMfxSelect, vPattern };

    void timerCallback() override;
    juce::Point<float> toLogical (juce::Point<float> p) const { return p / (getWidth() / W); }
    juce::Rectangle<float> btnRect (int b) const;
    juce::Rectangle<float> padRect (int i) const { return { 232.0f + i * 112.0f, 196.0f, 100.0f, 74.0f }; }
    juce::Rectangle<float> keyRect (int i) const { return { 30.0f + i * 60.0f, 300.0f, 52.0f, 54.0f }; }
    juce::Point<float> knobPos (int k) const;          // 0..2 CTRL, 3..6 PITCH START END LEVEL, 7 tempo
    juce::String knobLabel (int k) const;
    float getKnob (int k);
    void setKnob (int k, float v);
    int curSlot() const { return proc.slotOf (proc.selPad.load()); }
    void pressButton (int b);
    void pressKey (int i, bool right);
    void shiftKey (int i);
    void padMenu (int pad);
    void stepMenu (int step);
    void settingsMenu();
    void turnValue (float d);
    juce::String displayText();
    int keyState (int i);
    void flash (const juce::String& s) { flashText = s; flashUntil = juce::Time::getMillisecondCounter() + 1200; }

    Grain6Processor& proc;
    bool shift = false, kybd = false, hold = false, patternMode = false, stepLoopMode = false, deleteMode = false;
    Page page = pgTop;
    ValueMode vmode = vNone;
    int stepPage = 0, octave = 0, patBank = 0;
    int dragKnob = -1, downBtn = -1, downKey = -1, downPad = -1, heldKybd = -1;
    float dragStart = 0, dragY = 0, accum = 0;
    unsigned lastTrig[g6::kSlots + 1] {};
    float glow[g6::kSlots + 1] {};
    juce::String flashText;
    juce::uint32 flashUntil = 0;
    std::unique_ptr<juce::FileChooser> chooser;
};
