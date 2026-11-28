// The dashboard: blades, transport, overlays, controller and keyboard.
#pragma once
#include "App/Bluetooth.h"
#include "App/Pages.h"
#include "App/Popup.h"
#include "App/Slides.h"
#include "App/TempoBox.h"
#include "App/ToolWindow.h"
#include "Host/Pack.h"
#include "Social/Hub.h"

namespace lb
{
class MainComponent final : public juce::Component,
                            public juce::DragAndDropContainer,
                            public juce::FileDragAndDropTarget,
                            public juce::DragAndDropTarget,
                            public Shell,
                            private Studio::Watcher,
                            private juce::Timer
{
public:
    explicit MainComponent (Studio&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    // Two blades at a time, by the right edge: the next one solid, the one after it see-through with how many more there
    // are. They go round in a loop. Settings > Look can show every blade at once instead.
    bool compactBlades() const;
    int bladeSlot (int index) const;      // 0 the next blade, 1 the one after, -1 not shown
    void bladesMenu();      // every blade, to pick one
    void showHistory();      // the undo history: every step, to go back or forward to any
    struct RightClicks final : juce::MouseListener
    {
        std::function<void()> onRight;
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() && onRight) onRight();
        }
    } historyClicks;
    juce::uint32 lastWheelTurn = 0;
    void clickMenu();
    void focusMoved();
    juce::Rectangle<int> focusShown;
    bool mouseHeld[2] {};      // through the controller

    // Shell
    void showPage (const juce::String&) override;
    void confirm (const juce::String&, const juce::String&, std::function<void()>) override;
    void askText (const juce::String&, const juce::String&, std::function<void (juce::String)>) override;
    void startTour() override;
    void openDialog() override;
    void saveDialog (bool) override;
    void exportDialog() override;
    void showBrowser (bool) override;
    void setUiScale (float) override;
    void newProject (Project) override;
    Gamepads& gamepads() override { return pads; }
    void themeChanged() override;
    void setInfoBar (bool) override;
    bool hasInfoBar() const override { return infoOn; }
    void showHelper (bool) override;
    void pairController() override;
    juce::String pairingText() const override { return bluetooth.status().text; }
    void shareDialog() override;
    void openSong (const juce::File&) override;
    void openSampleSong() override;
    void work (const juce::String&, const Project&, std::function<juce::Result (const std::function<bool (float)>&)>, std::function<void (juce::Result)>) override;
    // anything dragged: over a blade it opens that section, anywhere else it goes where it makes sense
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override { dragOver ({ -1, -1 }); }
    void itemDropped (const SourceDetails&) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override { dragOver ({ x, y }); }
    void fileDragExit (const juce::StringArray&) override { dragOver ({ -1, -1 }); }
    bool shouldDropFilesWhenDraggedExternally (const SourceDetails&, juce::StringArray&, bool& canMoveFiles) override;
    void dragOver (juce::Point<int>);
    void dragOperationEnded (const juce::DragAndDropTarget::SourceDetails&) override { dragShown = {}; }
    juce::String dragHint (const juce::String& what, juce::Point<int>);      // what letting go there would do
    juce::String dragShown;
    int dragBlade = -1;
    juce::uint32 dragSince = 0;
    SocialHub& social() override { return *hub; }

    // ---- sections in windows of their own, on another screen; where they all are is kept with the song
    void detachSection (const juce::String& what) override { detach (what, {}); }
    void dockSection (const juce::String& what) override { dock (what); }
    bool isDetached (const juce::String& what) const override { return detached.contains (what); }
    ShortcutMap* shortcuts() override { return &shortcutKeys; }
    void useTheme (const juce::String& name) override;      // at once, everywhere
    void previewTheme() override;
    void detach (const juce::String& what, juce::Rectangle<int> bounds);
    void dock (const juce::String& what);
    juce::DocumentWindow* sectionWindow (const juce::String& what) const;
    std::vector<WindowPlace> currentLayout() const;
    void applyLayout (const std::vector<WindowPlace>&);

    void openAny (const juce::File&);      // a song or a pack
    void tryQuit (std::function<void()>);
    void offerRecovery();

    // for tests
    void showPalette();
    std::vector<FoundThing> things() override;
    juce::String knownThing (const juce::String&) override;
    bool doThing (const juce::String&);
    PadSetup& padSetup() override { return setup; }
    void padSetupChanged() override;
    void runScript (const juce::String& n) override { scripts->start (n); }
    ScriptRunner& scriptRunner() { return *scripts; }
    bool isLit() const { return lit != nullptr; }      // the tour points at something
    juce::StringArray pageNames() const;
    juce::String currentPage() const;
    void openTool (const juce::String&);      // House or Dubstep, in a window of its own
    ToolWindow* toolInFront() const { return frontTool != nullptr && frontTool->isVisible() ? frontTool : nullptr; }
    ToolWindow* activeTool() const;      // the one the controller and keys are working in, if any
    juce::Rectangle<int> bladeOf (const juce::String& page) const;
    Navigator& navigator() { return nav; }
    bool hasOverlay() const { return overlay != nullptr; }
    void finishAnimation();
    void padButton (PadButton, bool down, bool repeated);
    SlideCover& slideCover() { return cover; }
    SlideName& slideNameShown() { return slideName; }
    Popup& partyPopup() { return popup; }
    juce::String infoText() const { return infoShown; }
    void clearToasts()
    {
        toasts.clear();
        repaint();
    }
    void closeOverlay();
    void showCopilot (bool);      // the chat with an AI, at the right, or in a window of its own
    bool hasCopilot() const { return copilot != nullptr; }
    // Frames, sound, memory and start-up time, in a box at the bottom right (Ctrl+Shift+P, or click the CPU figure)
    void showPerformance (bool);
    bool isPerformanceShown() const { return perfShown; }
    juce::Rectangle<int> performanceArea() const;
    crash::Report unseenCrash();      // the newest crash report not mentioned yet; from then on it counts as mentioned

private:
    void studioChanged() override;
    void studioToast (const juce::String&, bool) override;
    void studioTick() override;
    void libraryChanged() override;
    void timerCallback() override;
    void buildPages();
    void step (int by);
    void setOverlay (std::unique_ptr<juce::Component>, int w, int h);
    void padAnalog (const PadState&, float seconds);
    bool pointerActive() const;
    void layoutPages();
    juce::Rectangle<int> bladeTab (int index) const;
    void paintStill (juce::Graphics&);
    void lightUp (const juce::String&);
    void placeOverlay();
    juce::Component::SafePointer<juce::Component> lit;
    juce::TextButton keyButton { "Key" };
    void keyMenu();
    std::vector<std::pair<juce::String, juce::Image>> stills;
    juce::String barKey, clockKey;
    juce::Rectangle<int> pageArea() const;
    int tabWidth() const;
    void updateInfo();
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void openPack (const juce::File&);
    void showPackResult (const PackInfo&);

    Studio& studio;
    std::unique_ptr<SocialHub> hub;      // outlives the pages
    Look look;
    juce::TooltipWindow tips { this, 900 };
    std::vector<std::unique_ptr<Page>> pages;
    std::map<juce::String, std::unique_ptr<ToolWindow>> tools;      // after the pages: they go first
    std::map<juce::String, std::unique_ptr<juce::DocumentWindow>> detached;      // so do these; the sections stay the pages'
    Page* pageNamed (const juce::String&) const;
    ShortcutMap shortcutKeys;
    void buildShortcuts();
    int themeCheck = 0;
    std::vector<juce::Colour> tokensShown;      // the theme's colours as the windows have them
    ToolWindow* frontTool = nullptr;
    int current = 0;
    SlideCover cover;
    SlideName slideName;
    juce::Image picture (float scale);
    void advanceSlide();
    std::unique_ptr<juce::VBlankAttachment> frames;
    bool rebuildWanted = false;
    bool perfShown = false;
    void paintPerformance (juce::Graphics&);

    IconButton playButton { "Play or stop (Space)", Icon::play }, stopButton { "Stop; again for the start", Icon::stop },
        recordButton { "Record notes, and audio on armed lanes", Icon::record, 0xffd9534f }, loopButton { "Loop the playlist", Icon::loop },
        bluetoothButton { "Bluetooth: pair a game controller", Icon::pad, 0xff2f7bff };
    juce::TextButton undoButton { "Undo" }, redoButton { "Redo" }, clickButton { "Click" }, countButton { "Count 1" }, autoButton { "Auto" }, infoButton { "Info" }, helpButton { "Help" }, shareButton { "Share" }, exportButton { "Export" };
    juce::TextButton aiButton { "AI" };
    IconButton settingsButton { "Settings", Icon::gear }, fullButton { "Full screen (F11)", Icon::expand };
    void toggleFullScreen();
    TempoBox tempo;
    juce::Rectangle<int> clockArea, meterArea, barArea;
    float masterLevel = 0;

    std::unique_ptr<juce::Component> browser, overlay, helper, copilot;
    int overlayW = 0, overlayH = 0;
    Navigator nav;
    Gamepads pads;
    PadSetup setup;
    std::unique_ptr<ScriptRunner> scripts;
    bool shiftHeld = false, keysFromScript = false;
    BluetoothPairing bluetooth;
    BluetoothPairing::State lastBluetooth = BluetoothPairing::State::idle;
    bool pointerMode = false;

    struct Toast
    {
        juce::String text;
        bool warning;
        juce::uint32 until;
    };
    std::vector<Toast> toasts;
    Popup popup;
    std::map<juce::String, juce::String> partyWas;      // code -> name
    void watchParty();
    void laser();
    bool infoOn = true;
    juce::String infoShown, spoken;
    juce::uint32 infoSince = 0;
    std::map<int, int> typed;      // key code -> note
    std::unique_ptr<juce::FileChooser> chooser;
};
}
