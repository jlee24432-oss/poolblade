#pragma once
#include "Processor.h"
#include "Skin.h"

// A running hash of whatever a widget shows; when it changes, the widget is redrawn.
struct Hash
{
    uint64_t h = 1469598103934665603ull;
    Hash& add (int64_t v)
    {
        h = (h ^ (uint64_t) v) * 1099511628211ull;
        return *this;
    }
    Hash& addF (float v) { return add (juce::roundToInt (v * 1000)); }
};

struct Widget
{
    juce::Rectangle<float> r;
    int tab = -1;         // -1 shows on every page
    int target = -1;      // what a MIDI controller can be assigned to
    juce::String tip;
    float margin = 8;      // how far its glow reaches
    std::function<bool()> visible;
    std::function<void (juce::Graphics&, juce::Rectangle<float>, bool down)> paint;
    std::function<uint64_t()> key;
    std::function<void (juce::Point<float>)> press;
    std::function<void (juce::Point<float> position, juce::Point<float> moved, bool fine)> drag;
    std::function<void()> release, context;
    std::function<void (float)> wheel;
    uint64_t lastKey = 0;
};

class ScrapCatEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, public juce::TooltipClient, private juce::Timer
{
public:
    explicit ScrapCatEditor (ScrapCatProcessor&);
    ~ScrapCatEditor() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::String getTooltip() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override
    {
        dropHover = true;
        repaint();
    }
    void fileDragExit (const juce::StringArray&) override
    {
        dropHover = false;
        repaint();
    }

    enum Tab
    {
        deck,
        effects,
        ripper,
        kTabs
    };
    void showTab (int);
    void showSong (bool s) { songView = s; }

private:
    // ---- building blocks
    using Colour = juce::Colour;
    using Rect = juce::Rectangle<float>;
    Widget& add (Rect, int tab = -1, int target = -1);
    void addKnob (int tab, juce::Point<float> centre, float radius, int param, Colour, const std::function<juce::String()>& label,
                  const std::function<juce::String (float)>& value = {}, bool bipolar = false);
    void addValueKnob (int tab, juce::Point<float> centre, float radius, Colour, const std::function<float()>& get, const std::function<void (float)>& set,
                       const std::function<juce::String()>& label, const std::function<juce::String (float)>& value, int target = -1, bool bipolar = false, float labelGap = 6,
                       float labelSize = 13, float defaultValue = 0.5f);
    Widget& addButton (Rect, int tab, const juce::String& label, Colour, const std::function<void()>& action, const std::function<bool()>& lit = {}, int target = -1,
                       const std::function<juce::String()>& dynamicLabel = {});
    Widget& addToggle (Rect, int tab, const juce::String& label, Colour, int param);
    Widget& addList (Rect, int tab, const juce::String& label, int param);
    void addStepGrid (int tab, bool samples);
    void addPatternTiles (Rect area, int columns, int tab, const std::function<bool()>& visible);

    void buildHeader();
    void buildPads();
    void buildDeck();
    void buildEffects();
    void buildRipper();

    void paintCat (juce::Graphics&, Rect);
    void paintInfo (juce::Graphics&, Rect);
    void paintXy (juce::Graphics&, Rect);
    void paintVisual (juce::Graphics&, Rect, int slot);
    void paintRig (juce::Graphics&, Rect);
    void paintSong (juce::Graphics&, Rect);
    void paintClip (juce::Graphics&, Rect);

    // ---- menus
    juce::PopupMenu::Options menuOptions();
    void listMenu (int param);
    void learnMenu (int target);
    void addLearnItems (juce::PopupMenu&, int target);
    void learnPicked (int result, int target);
    void mapMenu();
    void deckMenu();
    void padMenu (int pad);
    void samplePadMenu (int pad);
    void patternMenu (int pattern);
    void blockMenu (int block);
    void effectMenu (int slot);
    void rigMenu();
    void chooseSong();

    // ---- state
    void timerCallback() override;
    bool isVisible (const Widget& w) const { return (w.tab < 0 || w.tab == tab) && (! w.visible || w.visible()); }
    Widget* widgetAt (juce::Point<float>);
    juce::Point<float> toLogical (juce::Point<float> p) const { return p / scale(); }
    float scale() const { return (float) getWidth() / (float) skin::W; }
    void dirty (Rect);
    bool showsSamples() const { return tab == ripper || (tab == effects && proc.ival (pPadTarget) == 1); }
    Colour chordColour (Chord c) const { return skin::rarity[proc.rarity (c)]; }

    ScrapCatProcessor& proc;
    juce::SharedResourcePointer<skin::Art> art;
    juce::TooltipWindow tooltips { this, 700 };
    std::vector<std::unique_ptr<Widget>> widgets;
    Widget* active = nullptr;
    Widget* hovered = nullptr;
    juce::Point<float> lastDrag;
    int tab = deck, page = 0, frame = 0, fxSlot = 0;
    bool songView = false, mapMode = false, hold = true, dropHover = false;
    juce::Image background, songImage;
    juce::String songImageKey;
    int backgroundTab = -1;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<float> scope;

    // ---- animation
    float bounce = 0, glitch = 0, tear = 0, yaw = 0, yawTarget = 0, mouth = 0, blink = 0, masterShown[2] {};
    int lastHits = 0, lastMidi = 0, midiLight = 0, flashPad = -1, lastCell = -1, copied = 0;
    struct Drop
    {
        float x, y, speed, length;
    };
    std::vector<Drop> rain;
    struct Spark
    {
        float x, y, life;
        juce::String text;
        Colour colour;
    };
    std::vector<Spark> sparks;
    uint64_t globalKey = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScrapCatEditor)
};
