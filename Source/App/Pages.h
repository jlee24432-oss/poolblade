// One blade each.
#pragma once
#include "App/Gamepad.h"
#include "App/Help.h"
#include "App/Nav.h"
#include "App/PadScripts.h"
#include "App/Palette.h"
#include "App/Shortcuts.h"
#include "App/Studio.h"
#include "App/Theme.h"

namespace lb
{
class SocialHub;

// What pages may ask of the window around them.
struct Shell
{
    virtual ~Shell() = default;
    virtual void showPage (const juce::String& name) = 0;
    virtual void confirm (const juce::String& question, const juce::String& yes, std::function<void()>) = 0;
    virtual void askText (const juce::String& title, const juce::String& start, std::function<void (juce::String)>) = 0;
    virtual void startTour() = 0;
    virtual void openDialog() = 0;
    virtual void saveDialog (bool asNew) = 0;
    virtual void exportDialog() = 0;
    virtual void showBrowser (bool) = 0;
    virtual void setUiScale (float) = 0;
    virtual void newProject (Project) = 0;
    virtual Gamepads& gamepads() = 0;
    virtual void themeChanged() = 0;
    virtual void setInfoBar (bool) = 0;
    virtual bool hasInfoBar() const = 0;
    virtual void showHelper (bool) = 0;
    virtual void pairController() = 0;
    virtual juce::String pairingText() const = 0;
    virtual void shareDialog() = 0;
    // Renders with the engine, with a bar and a Cancel button over everything; done comes afterwards, on the message thread.
    virtual void work (const juce::String& title, const Project& render, std::function<juce::Result (const std::function<bool (float)>&)>,
                       std::function<void (juce::Result)> done) = 0;
    virtual void openSong (const juce::File&) = 0;      // asks first when the current one is not saved
    virtual void openSampleSong() {}      // the song that shows the FL and Ableton sides together (Core/Demo.h)
    virtual SocialHub& social() = 0;
    // controller buttons and scripts
    virtual std::vector<FoundThing> things() = 0;                       // everything Find anything knows
    virtual juce::String knownThing (const juce::String& name) = 0;      // its name there, or nothing
    virtual PadSetup& padSetup() = 0;
    virtual void padSetupChanged() = 0;      // saves it
    virtual void runScript (const juce::String& name) = 0;
    // a section in a window of its own, for another screen ("Mixer", "Rack", "Browser"...), or back in the main window
    virtual void detachSection (const juce::String&) {}
    virtual void dockSection (const juce::String&) {}
    virtual bool isDetached (const juce::String&) const { return false; }
    virtual ShortcutMap* shortcuts() { return nullptr; }      // the keyboard's, to change
    virtual void useTheme (const juce::String&) {}            // a theme file, by its name
    virtual void previewTheme() {}      // skin() was changed: shown at once, without making the sections again
};

class Page : public juce::Component
{
public:
    // its colour is one of its own, brought into the theme; 0 is the theme's accent
    Page (Studio& s, Shell& sh, const juce::String& title, Icon i, juce::uint32 colour) : studio (s), shell (sh), icon (i), accentSource (colour)
    {
        setName (title);
        setTitle (title);
        retheme();
    }
    void retheme() { accent = accentSource == 0 ? col::green : col::themed (accentSource); }      // after a theme change
    virtual void refresh() {}      // the project or selection changed
    virtual void tick() {}         // thirty times a second while showing
    virtual void libraryChanged() {}
    virtual juce::String help() const { return {}; }
    virtual bool wantsRoom() const { return false; }      // the blades become thin
    Studio& studio;
    Shell& shell;
    const Icon icon;
    const juce::uint32 accentSource;
    juce::Colour accent;
};

// A large glossy tile.
class Tile final : public juce::Button
{
public:
    Tile (const juce::String& title, const juce::String& sub, Icon i, juce::Colour c) : juce::Button (title), subtitle (sub), icon (i), colour (c) { setTitle (title); }
    void paintButton (juce::Graphics&, bool over, bool down) override;
    juce::String subtitle;
    Icon icon;
    juce::Colour colour;
};

std::unique_ptr<Page> makeHomePage (Studio&, Shell&);
std::unique_ptr<Page> makeArsenalPage (Studio&, Shell&);
std::unique_ptr<Page> makeRackPage (Studio&, Shell&);
std::unique_ptr<Page> makePlaylistPage (Studio&, Shell&);
std::unique_ptr<Page> makeSessionPage (Studio&, Shell&);
std::unique_ptr<Page> makeMixerPage (Studio&, Shell&);
std::unique_ptr<Page> makeSamplerPage (Studio&, Shell&);
std::unique_ptr<Page> makeDubstepPage (Studio&, Shell&);
std::unique_ptr<Page> makeSerratedPage (Studio&, Shell&);
std::unique_ptr<Page> makeHousePage (Studio&, Shell&);
std::unique_ptr<Page> makeRecordPage (Studio&, Shell&);
std::unique_ptr<Page> makeVocalsPage (Studio&, Shell&);
std::unique_ptr<juce::Component> makeTunePanel (Studio&, Shell&);
void tunePanelLane (juce::Component&, Id lane);
void tunePanelHear (juce::Component&, const juce::File&);
int tunePanelKey (juce::Component&);      // key * 2 + minor, or -1
std::unique_ptr<Page> makeVocalDetails (Studio&, Shell&);      // every lane, take and wire of it
std::unique_ptr<Page> makeCdPage (Studio&, Shell&);
std::unique_ptr<Page> makeSocialPage (Studio&, Shell&);
std::unique_ptr<Page> makeHelpPage (Studio&, Shell&);
std::unique_ptr<Page> makeSettingsPage (Studio&, Shell&);
std::unique_ptr<juce::Component> makeThemeEditor (Studio&, Shell&);      // Settings > Look (ThemeEditor.cpp)
void recolourFromPalette (Studio&);      // every track, channel, pattern and lane in the theme's palette, as one step to undo

// The strip of knobs and buttons for one device, used by the rack and the mixer.
std::unique_ptr<juce::Component> makeDevicePanel (Studio&, Shell&, Id device);
std::unique_ptr<juce::Component> makeCorePanel (Studio&, Id device);      // FxCorePanel.cpp
constexpr int kCoreWidth = 1010;

// The effects of a track in a menu, with the means to remove them (FxCorePanel.cpp). The entries do their own work.
void addEffectsMenu (juce::PopupMenu&, Studio&, Shell&, Id track, juce::Component& near_, bool removals = true);
void effectMenu (juce::PopupMenu&, Studio&, Shell&, Id track, Id device);
void removeEffect (Studio&, Id device);

// The sample browser; its rows can be dragged to the playlist, session and rack.
std::unique_ptr<juce::Component> makeBrowser (Studio&, Shell&);

// Menus of plug-ins and built-in devices. The callback gets one or the other.
void showDeviceMenu (Studio&, juce::Component& near, bool instruments, std::function<void (const PluginRef&)>, std::function<void (DeviceKind)>);

// Hears what other programs play (PanelCapture.cpp).
std::unique_ptr<juce::Component> makeCapturePanel (Studio&, std::function<void (juce::File)>);

// The groove section of the rack.
std::unique_ptr<juce::Component> makeGroovePanel (Studio&, Shell&);

// The modulation section of the mixer, and the menu entries that lead to it.
std::unique_ptr<juce::Component> makeModulationPanel (Studio&, Shell&);
void addModulateMenu (juce::PopupMenu&, const Studio&, int firstId);
bool chooseModulate (Studio&, const Target&, int id, int firstId);

// The Motion section of the mixer (PanelMotion.cpp): automation made for you on the selected track. And its gestures in
// a menu, for one track; the entries do their own work.
std::unique_ptr<juce::Component> makeMotionPanel (Studio&, Shell&);
void addMotionMenu (juce::PopupMenu&, Studio&, Id track);
// A track ducking under another: a compressor on it listening to that one (PageMixer.cpp).
void sidechainDuck (Studio&, Id track, Id under);
// The Copilot: a chat with an AI that can change the song (PanelCopilot.cpp).
std::unique_ptr<juce::Component> makeCopilotPanel (Studio&, Shell&);

// The velocity section of the rack; chosen gives a test for the notes it works on.
std::unique_ptr<juce::Component> makeVelocityPanel (Studio&, std::function<std::function<bool (const Note&)>()> chosen);

// The clip section at the foot of a page, and the button that opens it.
struct ClipDock
{
    ClipDock (Studio&, Shell&);
    bool isOpen() const;
    void setOpen (bool);
    juce::Rectangle<int> place (juce::Rectangle<int>& area);      // takes its part of it
    void tick();
    juce::TextButton button { "Clip" };
    std::unique_ptr<juce::Component> panel;
    std::function<void()> onLayout, show;

private:
    Studio& studio;
    std::function<void()> follow;
    bool tall = false;
};
void openClip (Studio&, Shell&, Id);

// Freezing and bouncing (Bounce.cpp)
void freezeTrack (Studio&, Shell&, Id);
void unfreezeTrack (Studio&, Id);
void flattenTrack (Studio&, Id);
void bounceTrack (Studio&, Shell&, Id);
void bounceClip (Studio&, Shell&, Id, bool toSampler);
void bouncePattern (Studio&, Shell&, Id pattern, Id channel, bool toSampler);      // channel 0: all
void addFreezeMenu (juce::PopupMenu&, const Studio&, Id track, int firstId);       // four ids
bool chooseFreeze (Studio&, Shell&, Id track, int chosen, int firstId);

// Dragging and dropping (Drops.cpp). What is dragged: file:path, plugin:identifier, clip:id, slot:id, pattern:id
struct Dropped
{
    juce::StringArray files;
    std::optional<PluginRef> plugin;
    DeviceKind kind = DeviceKind::none;
    std::optional<Clip> clip;
    Id pattern = 0;
    bool instrument() const;
    bool any() const { return ! files.isEmpty() || plugin || kind != DeviceKind::none || clip || pattern != 0; }
};
Dropped readDrop (const Studio&, const juce::var&);
bool isDrop (const juce::var&, const char* kinds);      // with spaces between
bool startDrag (Studio&, juce::Component& from, const juce::String& what);      // only what is held is shown, not its surroundings
juce::String dragLabel (const Studio&, const juce::String& what);
juce::ScaledImage dragChip (const juce::String& label, const juce::String& hint, bool can);
// What letting go there would do; empty where it does not belong.
struct DropHints
{
    virtual ~DropHints() = default;
    virtual juce::String dropHint (const juce::String& what, juce::Point<int>) = 0;
};
juce::String dropWords (const Dropped&, const juce::String& page);
void moveEffect (Studio&, Id device, Id track, int index, bool copy);
bool isSoundFile (const juce::String&);
bool isDropFile (const juce::String&);      // a sound or a MIDI file
// Files let go somewhere: sounds as they are, MIDI files as a new pattern (on that instrument, when there is one).
Dropped droppedFiles (Studio&, const juce::StringArray&, Id channel = 0);
juce::File midiOf (Studio&, Id pattern);      // written for dragging out
Tick playheadBar (const Studio&);
void dropOnLane (Studio&, const Dropped&, Id lane, Tick);
void dropInSlot (Studio&, const Dropped&, Id lane, int scene);
void dropOnTrack (Studio&, const Dropped&, Id track);
void dropOnChannel (Studio&, const Dropped&, Id channel);
extern std::function<void (const juce::File&)> onFindKey;       // Vocals: the key of a file, or just the key finder
bool keyOfNotes (const Studio&, int& key, bool& minor);
// The same choices wherever there is a sound.
// Laying a song out from patterns.
void addShapes (juce::PopupMenu&, const Studio&, int firstId);
void buildFrom (Studio&, Shell&, Id pattern, int choice);      // pattern 0: all
std::unique_ptr<juce::Component> makeCheckPanel (Studio&);
extern std::function<void (const juce::File&)> onReference;      // the Mixer's Check: compare with this
extern std::function<void()> onShowCheck;
constexpr int kSendTo = 9000;
void addSendTo (juce::PopupMenu&, const Studio&);
bool sendTo (Studio&, Shell&, const juce::File&, int choice);      // true: it was one of them
extern std::function<void (const juce::File&)> onDeckDrop;      // CD Blade: on the deck that is free
void dropOnPage (Studio&, Shell&, const Dropped&, const juce::String& page);

juce::String clipLabel (const Studio&, const Clip&);
void drawClip (juce::Graphics&, const Studio&, const Clip&, juce::Rectangle<float>, juce::Colour laneColour, bool selected, double pixelsPerTick);
}
