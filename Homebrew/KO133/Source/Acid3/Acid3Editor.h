#pragma once
#include "Acid3Processor.h"

class Acid3Editor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit Acid3Editor (Acid3Processor&);
    void paint (juce::Graphics&) override;
    void resized() override { background = {}; }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray&, int, int) override;
    static constexpr int W = 1060, H = 690;

    void setPage (int p) { page = p; repaint(); }      // also used by the offline screenshot
    void setHelp (bool b) { help = b; repaint(); }

    struct Knob { const char* id; const char* label; float x, y, r; int page; };
    enum Btn { bTabSynth, bTabSampler, bPlay, bUndo, bRedo, bRndSound, bSeqOn, bHelp,
               bWave, bLoad, bRndSample, bClrSample, bSource, bMode, bFilter, bReverse, bGate,
               bBankDn, bBankUp, bPat1, bPat8 = bPat1 + 7, bLenDn, bLenUp, bRndSeq, bClrSeq, bMidi, bTriplet,
               bPhOn, bHyOn, bCvOn, bCvType, bCvLoad, bNum };

private:
    enum Row { rNone = -1, rNote, rOct, rGate, rAcc, rSlide };
    void timerCallback() override { repaint(); }
    void drawBackground (juce::Graphics&);
    void drawHelp (juce::Graphics&);
    void drawSequencer (juce::Graphics&);
    void drawWave (juce::Graphics&);
    juce::Point<float> logical (const juce::MouseEvent& e) const { return e.position / scale(); }
    float scale() const { return getWidth() / (float) W; }
    int hitKnob (juce::Point<float>) const;
    int hitBtn (juce::Point<float>) const;
    bool hitCell (juce::Point<float>, int& step, int& row) const;
    juce::Rectangle<float> btnRect (int) const;
    juce::Rectangle<float> cellRect (int step, int row) const;
    juce::String btnLabel (int) const;
    bool btnLit (int) const;
    bool btnVisible (int) const;
    void pressBtn (int);
    void toggle (const char* id) { proc.setParam (id, proc.param (id) > 0.5f ? 0.0f : 1.0f); }
    void stepMenu (int step);
    void patternMenu (int num);
    void chooseFile (bool ir);
    void shiftPitch (int step, int semis);
    a3::Pattern& pat() { return proc.patterns[(size_t) proc.curPat.load()]; }
    void flash (const juce::String& s) { flashText = s.toUpperCase(); flashUntil = juce::Time::getMillisecondCounter() + 1400; }

    Acid3Processor& proc;
    std::vector<Knob> knobs;
    juce::Image background;
    int page = 0, bank = 0, copySrc = -1;
    bool help = false, knobMoved = false, midiDragging = false;
    int dragKnob = -1, downBtn = -1, dragRow = rNone, dragStep = -1, dragStartPitch = 0, paintVal = 0, audition = -1, dragWave = 0;
    float dragY = 0, dragVal = 0;
    juce::uint32 lastWheel = 0, flashUntil = 0;
    juce::String flashText;
    std::unique_ptr<juce::FileChooser> chooser;
};
