#pragma once
#include "PluginProcessor.h"

class Punch12Editor : public juce::AudioProcessorEditor,
                      public juce::FileDragAndDropTarget,
                      private juce::Timer
{
public:
    explicit Punch12Editor (Punch12Processor&);
    ~Punch12Editor() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    static constexpr float W = 480.0f, H = 650.0f;

private:
    enum Ctl
    {
        cNone = -1, cVolume = 0, cKnobX, cKnobY, cFader, cKeys, cFaderBtn, cShift,
        cSound, cMain, cTempo, cSample, cTiming, cFx, cErase, cMinus, cPlus, cRecord, cPlay,
        cFxLabel, cQ, cWave, cRandom, cUndo, cRedo, cHelp, cClear,
        cGroup0 = 30, cPad0 = 40, cStep0 = 60, cTile0 = 80, cSwap0 = 100
    };
    enum Mode { mMain, mScene, mSong, mEdit, mTempo, mLoop, mTiming, mFx, mOutput, mSample, mSystem, mFaderAssign };

    struct Hit { int id = cNone; bool lower = false; };
    Hit hitTest (juce::Point<float> p) const;
    juce::Point<float> toLogical (juce::Point<float> p) const { return p / (getWidth() / W); }

    void setMode (Mode m);
    void press (const Hit& h, juce::Point<float> p);
    void padDown (int pad, float vel);
    void padUp();
    void adjust (int knob, float delta);
    float knobNorm (int knob);
    void setKnobNorm (int knob, float v);
    void flash (const juce::String& s) { flashText = s; flashUntil = juce::Time::getMillisecondCounter() + 1100; }
    void loadInto (int g, int p, const juce::File& f);
    void openSampleChooser();
    void exportProject();
    void importProject();
    void showLearnMenu (int ctl);
    void timerCallback() override;

    // drawing
    void drawBody (juce::Graphics&);
    void drawDisplay (juce::Graphics&);
    void drawControls (juce::Graphics&);
    void drawPad (juce::Graphics&, juce::Rectangle<float>, const juce::String&, bool light, bool pressed,
                  juce::Colour face = {}, juce::Colour text = {});
    void drawPair (juce::Graphics&, float x, float y, const juce::String& top, const juce::String& bottom,
                   juce::Colour topC, juce::Colour topT, juce::Colour botC, juce::Colour botT, int id);
    void drawCap (juce::Graphics&, juce::Rectangle<float>, const juce::String&, juce::Colour c, juce::Colour t, bool pressed);
    void drawKnob (juce::Graphics&, juce::Point<float> c, float r, juce::Colour body, juce::Colour ring, float norm);
    void drawLed (juce::Graphics&, float x, float y, bool lit);
    void draw7Seg (juce::Graphics&, const juce::String& text, float x, float y, float w, float h, float pitch);

    Punch12Processor& proc;
    Mode mode = mMain;
    bool shift = false, erase = false, chopEqual = false, showHelp = false;
    void drawHelp (juce::Graphics&);
    void buildWear();
    void openClearPanel();
    void showPadMenu (int pad);
    juce::Image wearImg;
    int editPage = 0, selParam = 0, page = 0, songCursor = 0;
    Hit pressed;
    int pressedPad = -1, pressedSemis = 0;
    int dragKnob = -1;
    float dragStartNorm = 0, dragStartY = 0;
    juce::String flashText;
    juce::uint32 flashUntil = 0;
    unsigned lastTrig[p12::kGroups][p12::kPads] {};
    float glow[p12::kGroups][p12::kPads] {};
    unsigned lastMidi = 0;
    float midiGlow = 0;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Punch12Editor)
};
