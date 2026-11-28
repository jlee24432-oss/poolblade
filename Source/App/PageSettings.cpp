// Settings.
#include "App/Secrets.h"
#include "Core/Os.h"
#include "App/McpServer.h"
#include "App/AiChat.h"
#include "App/Osc.h"
#include "App/Bluetooth.h"
#include "App/Form.h"
#include "App/Pages.h"

namespace lb
{
std::unique_ptr<Form> makeButtonsForm (Studio&, Shell&);      // PanelButtons.cpp
namespace
{
// ================================================================ sound
class SoundForm final : public Form
{
public:
    explicit SoundForm (Studio& s) : Form ("Sound", "Choose where you listen and record. A smaller buffer feels quicker to play; a larger one avoids crackles."), studio (s)
    {
        add (std::make_unique<juce::AudioDeviceSelectorComponent> (s.audio.devices, 0, 2, 2, 2, false, false, true, false), {},
             "The sound card, its sample rate and its buffer size.", 330);
        button ("Use the lowest latency", "Finds the fastest way to your speakers that works on this computer, and the smallest buffer it accepts.",
                [this] { studio.toast (studio.audio.useLowestLatency()); });
        if (Workers::mostHelpers() > 0)
            slider ("Extra processor cores", "How many more cores may help with heavy songs. 0 keeps everything on one.", 0, Workers::mostHelpers(), 1,
                    s.engine.workers.getHelpers(),
                    [this] (double v)
                    {
                        studio.engine.workers.setHelpers ((int) v);
                        studio.settings.setValue ("helpers", (int) v);
                    });
        button ("Play a test tone", "A quiet tone from the chosen output.", [this] { studio.audio.devices.playTestSound(); });
        button ("Silence everything", "Stops every note and tail at once. Use it for a stuck note.", [this] { studio.engine.panic(); });

        load = add (std::make_unique<juce::Label>(), "Load", "How much of the time available for each block is used. Above about 70% expect crackles.", 34);
    }
    void tick() override
    {
        juce::String t = juce::String ((int) std::lround (studio.engine.getCpu() * 100)) + "%   latency compensation " + juce::String (studio.engine.getLatency()) + " samples";
        float most = 0;
        juce::String who;
        studio.engine.builder.forEachDevice (
            [&] (Id, Device& d)
            {
                if (auto* p = dynamic_cast<PluginDevice*> (&d); p != nullptr && p->load > most)
                {
                    most = p->load;
                    who = p->plugin().getName();
                }
            });
        if (who.isNotEmpty()) t << "   heaviest plug-in " << who << " " << juce::String (most * 100, 1) << "%";
        load->setText (t, juce::dontSendNotification);
    }

private:
    Studio& studio;
    juce::Label* load = nullptr;
};

// ================================================================ MIDI
class MidiPorts final : public juce::Component
{
public:
    explicit MidiPorts (Studio& s) : studio (s)
    {
        for (auto& d : juce::MidiInput::getAvailableDevices())
        {
            auto p = std::make_unique<Port>();
            p->name = d.name;
            for (int i = 0; i < 5; ++i) p->role.addItem (portRoleName ((PortRole) i), i + 1);
            p->role.setTitle (d.name);
            p->role.setSelectedId ((int) s.surfaces.role (d.name) + 1, juce::dontSendNotification);
            auto* raw = p.get();
            p->role.onChange = [this, raw] { studio.surfaces.setRole (raw->name, (PortRole) (raw->role.getSelectedId() - 1)); };
            setInfo (p->role, "What this MIDI device does. A MiniLab 3 is found by itself: its pads play the channel rack, its knobs move macros, its faders the first four tracks, and its MCU/HUI port is a mixer surface (Shift and the pads: play, stop, record, loop). Mixer surface suits Mackie Control devices.");
            addAndMakeVisible (p->role);
            ports.push_back (std::move (p));
        }
    }
    int height() const { return std::max (1, (int) ports.size()) * 40 + 30; }
    void resized() override
    {
        int y = 0;
        for (auto& p : ports)
        {
            p->role.setBounds (std::max (200, getWidth() / 2), y + 4, std::min (300, getWidth() / 2 - 4), 30);
            y += 40;
        }
    }
    void paint (juce::Graphics& g) override
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        int y = 0;
        g.setFont (uiFont (15, true));
        for (auto& p : ports)
        {
            const double at = studio.surfaces.lastActivity (p->name);
            g.setColour (at > 0 && now - at < 250 ? col::green : col::silverDark);
            g.fillEllipse (2, (float) y + 12, 14, 14);
            g.setColour (col::ink);
            g.drawFittedText (p->name, 24, y, std::max (200, getWidth() / 2) - 30, 38, juce::Justification::centredLeft, 1);
            y += 40;
        }
        g.setColour (col::inkSoft);
        g.setFont (uiFont (14));
        if (ports.empty()) g.drawText ("No MIDI device is connected. Plug one in, then open this section again.", 0, 0, getWidth(), 36, juce::Justification::centredLeft);
        g.drawText (studio.surfaces.lastMessage(), 0, std::max (40, y), getWidth(), 22, juce::Justification::centredLeft);
    }

private:
    struct Port
    {
        juce::String name;
        juce::ComboBox role;
    };
    Studio& studio;
    std::vector<std::unique_ptr<Port>> ports;
};

class MidiForm final : public Form
{
public:
    explicit MidiForm (Studio& s)
        : Form ("MIDI controllers and surfaces", "Keyboards work as soon as they are plugged in. A MiniLab 3's pads play the channel rack, one channel each, and its eight knobs move the macros of a rack on the track, else the selected instrument. To bind any knob to "
                                                 "anything, right-click a control on screen and choose Learn."),
          studio (s)
    {
        auto p = std::make_unique<MidiPorts> (s);
        const int h = p->height() + 6;
        ports = add (std::move (p), {}, "Every MIDI input. The light flashes when it sends something.", h);
        juce::StringArray names;
        for (int i = 1; i < (int) Command::count; ++i) names.add (commandName ((Command) i));
        choice ("Give a pad or button a command", "Choose a command, then press the pad, key or button that should do it.", names, -1,
                [this] (int i)
                {
                    studio.surfaces.learn ((Command) (i + 1));
                    studio.toast ("Press a pad or button for: " + juce::String (commandName ((Command) (i + 1))));
                });
        button ("Forget this song's knob bindings", "Removes every knob you taught with Learn in this song.",
                [this] { studio.doc.edit ("Forget knobs", [] (Project& q) { q.bindings.clear(); }); });
        // OSC: other programs, phones and tablets
        const auto restart = [this]
        {
            const auto e = studio.startOsc();
            if (e.isEmpty() && studio.osc() != nullptr) studio.toast ("OSC listens on port " + juce::String (studio.osc()->port()));
        };
        toggle ("OSC: let other programs, phones and tablets play Loopblade", "TouchOSC, Open Stage Control, a Max or Pure Data patch... The addresses are listed below.",
                s.settings.getBoolValue ("oscOn", false),
                [this, restart] (bool on)
                {
                    studio.settings.setValue ("oscOn", on);
                    restart();
                });
        slider ("OSC port", "Where Loopblade listens for OSC.", 1024, 65535, 1, s.settings.getIntValue ("oscPort", 9000),
                [this, restart] (double v)
                {
                    studio.settings.setValue ("oscPort", (int) v);
                    if (studio.osc() != nullptr) restart();
                });
        toggle ("OSC from other devices on the network", "Off: only programs on this computer. On: phones and tablets too (Windows may ask to let Loopblade through its firewall).",
                s.settings.getBoolValue ("oscNetwork", false),
                [this, restart] (bool on)
                {
                    studio.settings.setValue ("oscNetwork", on);
                    if (studio.osc() != nullptr) restart();
                });
        slider ("OSC answers to port", "Loopblade tells this port what changes: playing, tempo, where the song is. 0: no answers.", 0, 65535, 1,
                s.settings.getIntValue ("oscReplyPort", 0),
                [this, restart] (double v)
                {
                    studio.settings.setValue ("oscReplyPort", (int) v);
                    if (studio.osc() != nullptr) restart();
                });
        {
            auto list = std::make_unique<juce::TextEditor>();
            list->setMultiLine (true);
            list->setReadOnly (true);
            list->setText (OscControl::addresses().joinIntoString ("\n"), false);
            list->setTitle ("What OSC understands");
            add (std::move (list), "What OSC understands", "Every address Loopblade understands, and what it answers.", 250);
        }
        rebuildList();
        s.surfaces.onChanged = [safe = juce::Component::SafePointer<MidiForm> (this)]
        {
            if (safe != nullptr) safe->rebuildList();
        };
    }
    ~MidiForm() override { studio.surfaces.onChanged = nullptr; }
    void tick() override { ports->repaint(); }

private:
    void rebuildList()
    {
        for (auto* b : bound)
        {
            removeChildComponent (b);
            std::erase_if (rows, [b] (auto& r) { return r.component.get() == b; });
        }
        bound.clear();
        for (int i = 0; i < (int) studio.surfaces.bindings().size(); ++i)
        {
            const auto& b = studio.surfaces.bindings()[(size_t) i];
            bound.push_back (button (b.text() + ": " + commandName (b.command) + "   (remove)", "Press to remove this binding.",
                                     [this, i]
                                     {
                                         // after this button's own click has finished
                                         juce::MessageManager::callAsync ([s = &studio, i] { s->surfaces.unbind (i); });
                                     }));
        }
        if (relayout) relayout();
    }
    Studio& studio;
    juce::Component* ports = nullptr;
    std::vector<juce::Component*> bound;
};

// ================================================================ game controller
class ControllerForm final : public Form
{
public:
    ControllerForm (Studio& s, Shell& sh)
        : Form ("Controller remote", "Xbox 360, Xbox One, Xbox Series X|S, PlayStation, Switch Pro and most other pads. USB pads and the Xbox 360 wireless receiver work at once. "
                                     "For Bluetooth pads press Bluetooth, then the pairing button on the controller."),
          studio (s),
          shell (sh)
    {
        pair = button ("Bluetooth: pair a controller", "Searches for a controller in pairing mode and pairs it. Nothing but game controllers is ever paired.",
                       [this] { shell.pairController(); });
        setThemedColour (*pair, juce::TextButton::buttonColourId, 0xff2f7bff);
        status = add (std::make_unique<juce::Label>(), {}, {}, 48);
        button ("Open Windows Bluetooth settings", "For anything the button above cannot pair.", [] { BluetoothPairing::openWindowsSettings(); });
        toggle ("Keep working while another program is in front", "The controller stays a remote control even when you are in another window.",
                s.settings.getBoolValue ("padRemote"), [this] (bool on) { studio.settings.setValue ("padRemote", on); });
        toggle ("Act as a mouse inside plug-in windows", "In a plug-in's own window the left stick moves the pointer, A clicks and B closes the window.",
                s.settings.getBoolValue ("padPointer", true), [this] (bool on) { studio.settings.setValue ("padPointer", on); });
        slider ("Pointer speed", "How fast the left stick moves the pointer.", 200, 2500, 50, s.settings.getDoubleValue ("padSpeed", 900),
                [this] (double v) { studio.settings.setValue ("padSpeed", v); });
        button ("Teach the buttons of another pad", "For pads whose buttons do the wrong thing: press each one when asked.", [this] { teach (0); });
        button ("Reset buttons", "Back to the usual layout.",
                [this]
                {
                    shell.gamepads().setMap (defaultPadMap (0));
                    studio.settings.removeValue ("padMap");
                    teaching = -1;
                });
        test = add (std::make_unique<juce::Label>(), "Pressed now", "Shows which buttons the controller is sending.", 34);
        delay = add (std::make_unique<juce::Label>(), "Answer time", "How long from a press being read to Loopblade acting on it.", 34);
    }
    void tick() override
    {
        const auto& p = shell.gamepads().state();
        juce::String t = p.connected ? "Connected: " + p.name : juce::String ("No controller connected.");
        if (const auto b = shell.pairingText(); b.isNotEmpty()) t = b + (p.connected ? "  (" + p.name + " connected)" : juce::String());
        if (teaching >= 0) t = "Press the button to use as " + juce::String (padButtonName ((PadButton) teaching));
        status->setText (t, juce::dontSendNotification);
        juce::StringArray down;
        for (int i = 0; i < kPadButtons; ++i)
            if (p.is ((PadButton) i)) down.add (padButtonName ((PadButton) i));
        const auto stick = [] (float x, float y) { return juce::String (x, 2) + ", " + juce::String (y, 2); };
        if (p.lx != 0 || p.ly != 0) down.add ("left stick " + stick (p.lx, p.ly));
        if (p.rx != 0 || p.ry != 0) down.add ("right stick " + stick (p.rx, p.ry));
        test->setText (down.joinIntoString ("  "), juce::dontSendNotification);
        delay->setText (p.connected ? shell.gamepads().report() : juce::String(), juce::dontSendNotification);
    }

private:
    void teach (int k)
    {
        teaching = k < 12 ? k : -1;
        if (teaching < 0)
        {
            studio.settings.setValue ("padMap", toString (shell.gamepads().getMap()));
            studio.toast ("Controller buttons learned");
            return;
        }
        shell.gamepads().listenRaw (
            [safe = juce::Component::SafePointer<ControllerForm> (this), k] (int raw)
            {
                if (safe == nullptr) return;
                auto m = safe->shell.gamepads().getMap();
                m[(size_t) k] = raw;
                safe->shell.gamepads().setMap (m);
                safe->teach (k + 1);
            });
    }
    Studio& studio;
    Shell& shell;
    juce::TextButton* pair = nullptr;
    juce::Label *status = nullptr, *test = nullptr, *delay = nullptr;
    int teaching = -1;
};

// ================================================================ look and accessibility
void saveTheme (Studio& s)
{
    const auto& t = theme();
    s.settings.setValue ("accent", t.accent);
    s.settings.setValue ("textScale", t.textScale);
    s.settings.setValue ("highContrast", t.highContrast);
    s.settings.setValue ("reduceMotion", t.reduceMotion);
    s.settings.setValue ("dark2", t.darkMode);
    s.settings.setValue ("boldText", t.boldText);
    s.settings.setValue ("focusWidth", t.focusWidth);
    s.settings.setValue ("glossiness", t.glossiness);
}

class LookForm final : public Form
{
public:
    LookForm (Studio& s, Shell& sh) : Form ("Look", "Make it yours. Changes show at once.")
    {
        juce::StringArray names;
        for (auto& a : accents()) names.add (a.name);
        auto apply = [&s, &sh]
        {
            saveTheme (s);
            sh.themeChanged();
        };
        // the whole look at once: a theme file
        const auto themes = themeNames();
        choice ("Theme", "Colours, letters, knobs, faders, panels, meters and a texture, all at once. It changes at once, everywhere. Each theme is a "
                "file in the Themes folder; the editor at the foot of this section changes the one in use.",
                themes, std::max (0, themes.indexOf (skin().name)), [&sh, themes] (int i) { sh.useTheme (themes[i]); });
        choice ("Accent colour", "The main colour of lit buttons, knobs and the selection. A theme with an accent of its own keeps it.", names, theme().accent,
                [apply] (int i)
                {
                    theme().accent = i;
                    apply();
                });
        toggle ("Dark background", "Night instead of daylight.", theme().darkMode,
                [apply] (bool on)
                {
                    theme().darkMode = on;
                    apply();
                });
        auto* gloss = slider ("Glow", "How much light comes off the edges.", 0, 1, 0.05, theme().glossiness, [] (double) {});
        gloss->onValueChange = [gloss, apply]
        {
            theme().glossiness = (float) gloss->getValue();
            apply();
        };
        auto* size = slider ("Size of everything", "Scales the whole window. Takes effect when you let go.", 0.7, 2.0, 0.05, juce::Desktop::getInstance().getGlobalScaleFactor(),
                             [] (double) {});
        size->onValueChange = nullptr;
        size->onDragEnd = [size, &sh] { sh.setUiScale ((float) size->getValue()); };
        juce::StringArray pages { "Home", "Arsenal", "Rack", "Playlist", "Session", "Mixer", "Social" };
        choice ("Open on", "The blade shown when Loopblade starts.", pages, std::max (0, pages.indexOf (s.settings.getValue ("startPage", "Home"))),
                [&s, pages] (int i) { s.settings.setValue ("startPage", pages[i]); });
        toggle ("Show every blade at once", "Off: only two at the right edge, the next one and a see-through one with how many more; they go round in a loop, "
                "and the wheel over them turns them. More room for the section you are in.",
                s.settings.getBoolValue ("allBlades"),
                [&s, &sh] (bool on)
                {
                    s.settings.setValue ("allBlades", on);
                    sh.themeChanged();
                });
        for (auto* name : { "Arsenal", "Rack", "Playlist", "Session", "Mixer", "Social" })
            toggle ("Show the " + juce::String (name) + " blade", "Hidden blades can be shown again here.", ! s.settings.getBoolValue ("hide" + juce::String (name)),
                    [&s, &sh, name] (bool on)
                    {
                        s.settings.setValue ("hide" + juce::String (name), ! on);
                        sh.themeChanged();
                    });
        button ("Back to the standard look", "Resets everything in this section and in Accessibility, and goes back to the Blade theme.",
                [apply, &sh]
                {
                    theme() = ThemeSettings {};
                    apply();
                    sh.useTheme ("Blade");
                });
        add (makeThemeEditor (s, sh), {}, "The theme in use, to change. What you change shows at once; Save keeps it.", 600);
    }
};

class AccessForm final : public Form
{
public:
    AccessForm (Studio& s, Shell& sh) : Form ("Accessibility", "Controls have names for screen readers, and the blades can be used with the keyboard or a controller.")
    {
        auto apply = [&s, &sh]
        {
            saveTheme (s);
            sh.themeChanged();
        };
        slider ("Text size", "Makes the lettering larger without changing the size of controls.", 0.8, 1.6, 0.05, theme().textScale,
                [apply] (double v)
                {
                    theme().textScale = (float) v;
                    apply();
                });
        toggle ("Bold text", "Heavier lettering everywhere.", theme().boldText,
                [apply] (bool on)
                {
                    theme().boldText = on;
                    apply();
                });
        toggle ("High contrast", "Black, white and yellow outlines; no reflections or shadows.", theme().highContrast,
                [apply] (bool on)
                {
                    theme().highContrast = on;
                    apply();
                });
        toggle ("Reduce motion", "Blades change at once instead of sliding.", theme().reduceMotion,
                [apply] (bool on)
                {
                    theme().reduceMotion = on;
                    apply();
                });
        slider ("Focus outline", "The thickness of the ring around what the keyboard or controller has selected.", 1.5, 8, 0.5, theme().focusWidth,
                [apply] (double v)
                {
                    theme().focusWidth = (float) v;
                    apply();
                });
        toggle ("Always show the focus outline", "Even when using the mouse.", s.settings.getBoolValue ("alwaysFocus"),
                [&s] (bool on) { s.settings.setValue ("alwaysFocus", on); });
        toggle ("Info bar", "Explains whatever you point at, at the bottom of the window. F2 switches it too.", sh.hasInfoBar(), [&sh] (bool on) { sh.setInfoBar (on); });
        toggle ("Read the info bar aloud", "Uses your screen reader if one is running, otherwise the Windows voice.", s.settings.getBoolValue ("speakInfo"),
                [&s] (bool on) { s.settings.setValue ("speakInfo", on); });
        slider ("Messages stay for", "Seconds before a message at the top disappears.", 2, 20, 1, s.settings.getDoubleValue ("toastSeconds", 4),
                [&s] (double v) { s.settings.setValue ("toastSeconds", v); });
        toggle ("Typing plays notes", "The bottom two rows of letters on your computer keyboard play the selected instrument.", s.settings.getBoolValue ("typingKeyboard"),
                [&s] (bool on) { s.settings.setValue ("typingKeyboard", on); });
    }
};

class RecordForm final : public Form
{
public:
    explicit RecordForm (Studio& s) : Form ("Recording and saving", {})
    {
        const double q = s.settings.getDoubleValue ("recordQuantise", 0.25);
        choice ("Round recorded notes to", "Notes you play are moved to the nearest grid line when recording stops.", { "Off", "1/8", "1/16", "1/32" },
                q <= 0      ? 0
                : q >= 0.5  ? 1
                : q >= 0.25 ? 2
                            : 3,
                [&s] (int i)
                {
                    s.settings.setValue ("recordQuantise", i == 0 ? 0.0 : i == 1 ? 0.5 : i == 2 ? 0.25 : 0.125);
                });
        choice ("Count-in", "Bars counted aloud before recording starts. The song stands still until they are over.", { "None", "1 bar", "2 bars", "4 bars" },
                s.getCountIn() == 4 ? 3 : s.getCountIn(), [&s] (int i) { s.setCountIn (Studio::kCounts[juce::jlimit (0, 3, i)]); });
        toggle ("Count in every time, not only when recording", "Play always counts first.", s.countsAlways(), [&s] (bool on) { s.settings.setValue ("countAlways", on); });
        toggle ("Metronome", "A click on every beat. It is never exported.", s.engine.getMetronome(), [&s] (bool on) { s.setMetronome (on); });
        const auto click = [&s] (auto change)
        {
            auto c = s.engine.getClick();
            change (c);
            s.setClick (c);
        };
        toggle ("Metronome only while recording", "Silent when you only listen.", s.engine.getClick().onlyRecording,
                [click] (bool on) { click ([on] (Engine::Click& c) { c.onlyRecording = on; }); });
        toggle ("Accent the first beat", "The first beat of each bar has a higher click.", s.engine.getClick().accent,
                [click] (bool on) { click ([on] (Engine::Click& c) { c.accent = on; }); });
        slider ("Click loudness", "How loud the metronome and the count-in are, in percent.", 0, 100, 1, s.engine.getClick().level * 100,
                [click] (double v) { click ([v] (Engine::Click& c) { c.level = (float) v / 100; }); });
        choice ("Click on every", "Smaller divisions are quieter.", { "Beat", "Half beat", "Third of a beat", "Quarter beat" }, s.engine.getClick().division - 1,
                [click] (int i) { click ([i] (Engine::Click& c) { c.division = i + 1; }); });
        choice ("Click sound", "What the metronome sounds like.", { "Beep", "Wood", "Tick" }, s.engine.getClick().sound,
                [click] (int i) { click ([i] (Engine::Click& c) { c.sound = i; }); });
        slider ("Keep a recovery copy every", "Seconds between automatic copies of unsaved work.", 10, 300, 10, s.settings.getDoubleValue ("autosave", 30),
                [&s] (double v) { s.settings.setValue ("autosave", v); });
        button ("Show the recovery folder", "Where automatic copies are kept.", [&s] { s.dataFolder.getChildFile ("Recovery").revealToUser(); });
    }
};

// ================================================================ plug-ins
class PluginForm final : public Form
{
public:
    PluginForm (Studio& s, Shell& sh) : Form ("Plug-ins", "Loopblade looks in the standard VST3 and CLAP folders, and in any you add, and notices changes by itself."), studio (s)
    {
        where = add (std::make_unique<juce::Label>(), "Folders", {}, 110);
        where->setJustificationType (juce::Justification::topLeft);
        button ("Add a folder", "A folder that contains .vst3 or .clap plug-ins.",
                [this]
                {
                    chooser = std::make_unique<juce::FileChooser> ("A folder with VST3 or CLAP plug-ins");
                    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                          [this] (const juce::FileChooser& c)
                                          {
                                              if (c.getResult() == juce::File()) return;
                                              auto f = extra();
                                              f.addIfNotAlreadyThere (c.getResult().getFullPathName());
                                              set (f);
                                          });
                });
        button ("What about my VST2 plug-ins?", "Lists the old .dll plug-ins on this computer and which of them you already have as VST3.",
                [this, &sh] { sh.confirm (vst2Report(), "OK", [] {}); });
        button ("Forget added folders", "Only the standard folders are searched.", [this] { set ({}); });
        choice ("Keep plug-ins apart",
                "A plug-in in a process of its own cannot close Loopblade when it crashes; it is started again by itself. Each one takes a little more memory. Applies to plug-ins "
                "opened from now on.",
                { "None", "All but Homebrew", "Every plug-in" }, (int) s.library.apart,
                [this] (int i)
                {
                    studio.library.apart = (PluginLibrary::Apart) juce::jlimit (0, 2, i);
                    studio.settings.setValue ("apart", i);
                });
        button ("Scan everything again", "Checks every plug-in from scratch, each in its own process.", [this] { studio.library.rescan (true); });
        own = add (std::make_unique<juce::TextEditor>(), "Makers I am",
                   "Names of plug-in makers that are you, separated by commas. Their plug-ins may travel inside song packs; nobody else's ever do.", 38);
        own->setText (s.settings.getValue ("ownVendors", "Homebrew"), juce::dontSendNotification);
        own->onTextChange = [this] { studio.settings.setValue ("ownVendors", own->getText()); };
        show();
    }

private:
    juce::String vst2Report() const
    {
        juce::StringArray have, lack;
        for (auto& dir : os::oldVst2Folders())
            for (auto& f : juce::File (dir).findChildFiles (juce::File::findFiles, true, "*.dll"))
            {
                const auto name = f.getFileNameWithoutExtension();
                if (f.getFullPathName().containsIgnoreCase ("Runtime")) continue;
                bool found = false;
                for (auto& e : studio.library.entries()) found = found || e.desc.name.equalsIgnoreCase (name) || e.desc.name.startsWithIgnoreCase (name);
                (found ? have : lack).addIfNotAlreadyThere (name);
            }
        have.removeDuplicates (true);
        lack.removeDuplicates (true);
        juce::String t = "VST2 is discontinued and its licence is no longer given out, so Loopblade uses VST3.";
        if (! have.isEmpty()) t << "\n\nAlready in your Arsenal as VST3:\n" << have.joinIntoString (", ");
        if (! lack.isEmpty()) t << "\n\nOnly as VST2 so far (get its VST3 from the maker, or load it through a VST3 that hosts VST2):\n" << lack.joinIntoString (", ");
        if (have.isEmpty() && lack.isEmpty()) t << "\n\nThere are none on this computer.";
        return t;
    }
    juce::StringArray extra() const
    {
        auto f = juce::StringArray::fromLines (studio.settings.getValue ("pluginFolders"));
        f.removeEmptyStrings();
        return f;
    }
    void set (const juce::StringArray& f)
    {
        studio.settings.setValue ("pluginFolders", f.joinIntoString ("\n"));
        auto all = PluginLibrary::defaultFolders();
        all.addArray (f);
        studio.library.setFolders (all);
        show();
    }
    void show()
    {
        auto all = PluginLibrary::defaultFolders();
        all.addArray (extra());
        where->setText (all.joinIntoString ("\n"), juce::dontSendNotification);
    }
    Studio& studio;
    juce::Label* where = nullptr;
    juce::TextEditor* own = nullptr;
    std::unique_ptr<juce::FileChooser> chooser;
};

// ================================================================ services
class ServicesForm final : public Form
{
public:
    ServicesForm (Studio& s, Shell& sh)
        : Form ("Music and sample services", "Sign in opens the service's own page in your web browser, or its own plug-in here. You type your password there: Loopblade never "
                                             "asks for it, sees it or stores it. Whatever you download appears in the sample browser.")
    {
        struct Service
        {
            const char *name, *site, *plugin, *folder;
        };
        static const Service list[] = { { "Splice", "https://splice.com/sounds", "Splice Sounds", "Splice" },
                                        { "Loopcloud", "https://www.loopcloud.com", "Loopcloud", "Loopcloud" },
                                        { "SoundCloud", "https://soundcloud.com/signin", "", "" },
                                        { "SoundCloud upload", "https://soundcloud.com/upload", "", "" },
                                        { "Serato", "https://serato.com", "Serato Sample", "" },
                                        { "Tracklib", "https://www.tracklib.com", "", "" },
                                        { "Bandcamp", "https://bandcamp.com/login", "", "" },
                                        { "Beatport", "https://www.beatport.com", "", "" },
                                        { "Freesound", "https://freesound.org", "", "" },
                                        { "LANDR", "https://www.landr.com", "", "" } };
        for (auto& v : list)
        {
            site (v.name, v.site);
            const juce::String plugin (v.plugin);
            for (auto& e : s.library.entries())
                if (plugin.isNotEmpty() && e.desc.name == plugin)
                {
                    button ("   Use the " + plugin + " plug-in here", "Adds it to the song; sign in inside it.", [&s, ref = e.ref()] { s.addPlugin (ref); });
                    break;
                }
            if (*v.folder == 0) continue;
            using F = juce::File;
            const auto home = F::getSpecialLocation (F::userHomeDirectory);
            for (auto& root : { home.getChildFile ("Documents"), home, F::getSpecialLocation (F::userMusicDirectory) })
                if (const auto f = root.getChildFile (v.folder); f.isDirectory())
                {
                    button ("   Browse " + f.getFullPathName(), "Shows this folder in the sample browser.",
                            [&s, &sh, f]
                            {
                                s.settings.setValue ("browserFolder", f.getFullPathName());
                                sh.showPage ("Playlist");
                                sh.showBrowser (true);
                            });
                    break;
                }
        }
        for (auto& line : juce::StringArray::fromLines (s.settings.getValue ("services")))
            if (const auto url = line.fromFirstOccurrenceOf ("=", false, false); url.startsWith ("https://")) site (line.upToFirstOccurrenceOf ("=", false, false), url);
        toggle ("Let LivePilot work on this song",
                "LivePilot (the assistant tools you use with Live) can then read and change the song that is open, over port 9879 of this computer. Every change can be undone.",
                s.livePilotWanted(),
                [&s] (bool on)
                {
                    s.settings.setValue ("livePilot", on);
                    s.letLivePilotIn (on);
                    s.toast ("LivePilot: " + s.livePilotStatus(), on && ! s.livePilotStatus().startsWith ("Listening"));
                });
        button ("LivePilot: how is it connected?", "Says whether anything is connected.", [&s] { s.toast ("LivePilot: " + s.livePilotStatus()); });
        button ("Add another service...", "Any service with a web site.",
                [&s, &sh]
                {
                    sh.askText ("Web address of the service", "https://",
                                [&s, &sh] (juce::String url)
                                {
                                    url = url.trim();
                                    if (! url.startsWithIgnoreCase ("https://") || url.containsAnyOf (" \n\r\"<>=") || url.length() > 200)
                                    {
                                        s.toast ("That needs to be an address beginning with https://", true);
                                        return;
                                    }
                                    s.settings.setValue ("services", s.settings.getValue ("services") + "\n" + juce::URL (url).getDomain().replace ("www.", "") + "=" + url);
                                    sh.themeChanged();
                                });
                });
    }

private:
    void site (const juce::String& name, const juce::String& url)
    {
        button (name + ": open and sign in", "Opens " + url + " in your web browser.", [url] { juce::URL (url).launchInDefaultBrowser(); });
    }
};

class AboutForm final : public Form
{
public:
    AboutForm()
        : Form ("About Loopblade", "Version 1.0.0\n\nA plug-in-first studio. It uses JUCE 8 (AGPLv3 or JUCE licence) and the VST3 SDK (GPLv3 or Steinberg licence). Private use "
                                   "needs nothing more; read docs/ARCHITECTURE.md before giving the program itself to anyone.\n\n"
                                   "VST is a trademark of Steinberg Media Technologies GmbH. Loopblade is not connected with Microsoft, Image-Line, Ableton, Splice, Loopcloud or "
                                   "SoundCloud; their names are used only to say what it works with.")
    {
    }
};

// ================================================================ keyboard
// Every shortcut with its key: click one, then press the key it should have. Kept, and can go to a file and back.
class KeyboardForm final : public Form
{
public:
    KeyboardForm (Studio& s, Shell& sh)
        : Form ("Keyboard", "Every keyboard shortcut. Click one, then press the key it should have (Escape leaves it as it was). Right-click for no key, "
                            "or its own again. A key taken from another action leaves that one with none."),
          studio (s), map (sh.shortcuts())
    {
        setWantsKeyboardFocus (true);
        if (map == nullptr) return;
        for (auto& e : map->all())
        {
            auto* b = add (std::make_unique<juce::TextButton>(), e.name, "Click, then press the key for " + e.name + ". Right-click: no key, or its own again", 36);
            b->setTitle (e.name);
            b->onClick = [this, b, id = e.id]
            {
                waiting = id;
                show();
                b->setButtonText ("Press a key...");
                grabKeyboardFocus();
            };
            b->addMouseListener (this, false);
            keys[e.id] = b;
        }
        button ("Export...", "Writes every shortcut to a file, to keep or to take to another computer", [this] { exportKeys(); });
        button ("Import...", "Reads shortcuts from a file that Export wrote", [this] { importKeys(); });
        button ("All back to their own keys", "Every shortcut as Loopblade came", [this]
                {
                    map->resetAll();
                    show();
                });
        show();
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (waiting.isEmpty() || map == nullptr) return false;
        const auto id = std::exchange (waiting, {});
        if (k == juce::KeyPress (juce::KeyPress::escapeKey))
        {
            show();
            return true;
        }
        if (const auto took = map->set (id, k); took.isNotEmpty()) studio.toast (ShortcutMap::describe (k) + " was for " + took + ", which has no key now");
        show();
        return true;
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu() || map == nullptr) return;
        for (auto& [id, b] : keys)
            if (e.eventComponent == b)
            {
                const auto* entry = map->find (id);
                juce::PopupMenu m;
                m.addItem (1, "No key");
                m.addItem (2, "Its own again" + (entry != nullptr && entry->standard.isValid() ? " (" + ShortcutMap::describe (entry->standard) + ")" : juce::String()));
                m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (b).withDeletionCheck (*this),
                                 [this, id_ = id] (int r)
                                 {
                                     if (r == 1) map->clear (id_);
                                     if (r == 2) map->reset (id_);
                                     show();
                                 });
            }
    }
    void show()
    {
        if (map == nullptr) return;
        for (auto& e : map->all())
            if (auto it = keys.find (e.id); it != keys.end()) it->second->setButtonText (e.key.isValid() ? ShortcutMap::describe (e.key) : juce::String ("(none)"));
    }

private:
    void exportKeys()
    {
        chooser = std::make_unique<juce::FileChooser> ("Export shortcuts", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Loopblade shortcuts.json"), "*.json");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& c)
                              {
                                  if (c.getResult() == juce::File() || map == nullptr) return;
                                  const auto f = c.getResult().withFileExtension ("json");
                                  studio.toast (f.replaceWithText (map->toText (true)) ? "Shortcuts saved in " + f.getFileName() : juce::String ("They could not be saved there"));
                              });
    }
    void importKeys()
    {
        chooser = std::make_unique<juce::FileChooser> ("Import shortcuts", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.json");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& c)
                              {
                                  if (c.getResult() == juce::File() || map == nullptr) return;
                                  const bool ok = map->fromText (c.getResult().loadFileAsString());
                                  studio.toast (ok ? "Shortcuts read from " + c.getResult().getFileName() : juce::String ("That file has no shortcuts Loopblade can read"), ! ok);
                                  show();
                              });
    }
    Studio& studio;
    ShortcutMap* map;
    std::map<juce::String, juce::TextButton*> keys;
    juce::String waiting;
    std::unique_ptr<juce::FileChooser> chooser;
};

// ================================================================ AI
class AiForm final : public Form
{
public:
    AiForm (Studio& s, Shell&)
        : Form ("AI", "Claude, or a model on this computer, can make and change things in your songs: in the Copilot (F4), or from another AI program "
                      "through the MCP server. Each request's changes are one step to undo, and everything an AI did is listed in the Copilot's Actions."),
          studio (s)
    {
        juce::StringArray perms;
        for (int i = 0; i < 3; ++i) perms.add (AiHub::permissionName ((AiHub::Permission) i));
        choice ("What AI may do", "Read only: it can look but not change. Ask: Loopblade asks before each change, and you can allow the rest of a request. Full control: no questions.",
                perms, (int) s.ai().permission(), [&s] (int i) { s.ai().setPermission ((AiHub::Permission) i); });
        // Claude
        auto k = std::make_unique<juce::TextEditor>();
        k->setPasswordCharacter ((juce::juce_wchar) 0x2022);
        k->setTextToShowWhenEmpty (secrets::has (secrets::kAnthropicKey) ? "A key is kept: type a new one to replace it" : "sk-ant-...", col::inkSoft);
        key = add (std::move (k), "Claude API key", "From console.anthropic.com. It is kept in Windows Credential Manager for this Windows user, never in a song, the settings or a log.");
        button ("Keep this key", "Keeps the key typed above in Windows Credential Manager.",
                [this]
                {
                    const auto v = key->getText().trim();
                    if (v.isEmpty()) return;
                    const bool ok = secrets::store (secrets::kAnthropicKey, v);
                    key->clear();
                    key->setTextToShowWhenEmpty (ok ? "A key is kept: type a new one to replace it" : "sk-ant-...", col::inkSoft);
                    studio.toast (ok ? "The Claude API key is kept in Windows Credential Manager" : "Windows did not keep the key", ! ok);
                });
        button ("Forget the key", "Removes the Claude API key from Windows Credential Manager.",
                [this]
                {
                    secrets::forget (secrets::kAnthropicKey);
                    key->setTextToShowWhenEmpty ("sk-ant-...", col::inkSoft);
                    key->repaint();
                    studio.toast ("The Claude API key is gone");
                });
        const juce::StringArray models { "claude-opus-5-5", "claude-sonnet-5-5", "claude-haiku-5-5" };
        choice ("Claude model", "Opus is the most capable; Sonnet is faster and costs less; Haiku is the fastest and costs least.",
                { "Claude Opus 5.5 (most capable)", "Claude Sonnet 5.5 (faster)", "Claude Haiku 5.5 (fastest)" },
                std::max (0, models.indexOf (s.settings.getValue ("aiModel", AiChat::kDefaultModel))), [&s, models] (int i) { s.settings.setValue ("aiModel", models[i]); });
        // a model on this computer
        text ("Local model address", "LM Studio's server (Developer > Start server), or anything with an OpenAI-style endpoint. Fully offline.", "aiLocalUrl", "http://localhost:1234/v1");
        text ("Local model name", "Empty: the model that is loaded.", "aiLocalModel", {});
        slider ("Wait while the CPU is above", "Low-CPU mode: nothing is asked while the audio works harder than this, so it never glitches.", 30, 100, 1,
                s.settings.getDoubleValue ("aiCpuLimit", 0.75) * 100, [&s] (double v) { s.settings.setValue ("aiCpuLimit", v / 100); });
        // the MCP server
        toggle ("MCP server: let AI programs on this computer use Loopblade", "Claude Code, Claude Desktop and others. Only this computer can reach it, and never a web page.",
                s.settings.getBoolValue ("mcpOn", false),
                [this] (bool on)
                {
                    studio.settings.setValue ("mcpOn", on);
                    if (studio.startMcp().isEmpty() && on) studio.toast ("The MCP server listens on port " + juce::String (studio.settings.getIntValue ("mcpPort", McpServer::kPort)));
                    showHow();
                });
        slider ("MCP port", "Where the MCP server listens.", 1024, 65535, 1, s.settings.getIntValue ("mcpPort", McpServer::kPort),
                [this] (double v)
                {
                    studio.settings.setValue ("mcpPort", (int) v);
                    if (studio.mcpServer() != nullptr) studio.startMcp();
                    showHow();
                });
        auto h = std::make_unique<juce::TextEditor>();
        h->setMultiLine (true);
        h->setReadOnly (true);
        how = add (std::move (h), "How to connect", "For Claude Code, run this once in a terminal.", 90);
        showHow();
    }

private:
    void text (const juce::String& label, const juce::String& info, const juce::String& setting, const juce::String& start)
    {
        auto t = std::make_unique<juce::TextEditor>();
        t->setText (studio.settings.getValue (setting, start), false);
        auto* raw = t.get();
        t->onTextChange = [this, raw, setting] { studio.settings.setValue (setting, raw->getText().trim()); };
        add (std::move (t), label, info);
    }
    void showHow()
    {
        const auto port = studio.settings.getIntValue ("mcpPort", McpServer::kPort);
        how->setText ((studio.settings.getBoolValue ("mcpOn", false) ? juce::String() : "Turn the MCP server on first. Then:\n") + "claude mcp add --transport http loopblade http://127.0.0.1:"
                          + juce::String (port) + "/mcp",
                      false);
    }
    Studio& studio;
    juce::TextEditor* key = nullptr;
    juce::TextEditor* how = nullptr;
};

// ================================================================ page
class SettingsPage final : public Page
{
public:
    SettingsPage (Studio& s, Shell& sh) : Page (s, sh, "Settings", Icon::gear, 0xff6f8399)
    {
        const char* names[] = { "Sound", "MIDI", "Controller", "Buttons", "Look", "Accessibility", "Recording", "Plug-ins", "Services", "About", "Keyboard", "AI" };
        for (int i = 0; i < 12; ++i)
        {
            auto b = std::make_unique<juce::TextButton> (names[i]);
            b->setClickingTogglesState (true);
            b->setRadioGroupId (21);
            b->onClick = [this, i] { open (i); };
            if (i == 0) b->getProperties().set ("navFirst", true);
            addAndMakeVisible (*b);
            tabs.push_back (std::move (b));
        }
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        const int start = juce::jlimit (0, 11, s.settings.getIntValue ("settingsTab"));
        tabs[(size_t) start]->setToggleState (true, juce::dontSendNotification);
        open (start);
    }
    ~SettingsPage() override
    {
        // made again after a theme change: back where it was
        keptScroll() = { studio.settings.getIntValue ("settingsTab"), view.getViewPositionY() };
        view.setViewedComponent (nullptr, false);
    }
    juce::String help() const override { return "Choose a section on the left. Point at anything to read what it does in the info bar."; }
    void resized() override
    {
        auto r = getLocalBounds().reduced (20, 12);
        auto side = r.removeFromLeft (170);
        const int h = std::min (52, side.getHeight() / 12);
        for (auto& t : tabs) t->setBounds (side.removeFromTop (h).reduced (0, 3));
        r.removeFromLeft (14);
        area = r;
        view.setBounds (r.reduced (6));
        layoutForm();
        if (auto& [tab, y] = keptScroll(); y > 0 && view.getHeight() > 0)
        {
            if (tab == studio.settings.getIntValue ("settingsTab")) view.setViewPosition (0, y);
            y = 0;
        }
    }
    static std::pair<int, int>& keptScroll()
    {
        static std::pair<int, int> p { -1, 0 };
        return p;
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (col::card);
        g.fillRoundedRectangle (area.toFloat(), 2);
    }
    void tick() override
    {
        if (form) form->tick();
    }

private:
    void open (int i)
    {
        studio.settings.setValue ("settingsTab", i);
        view.setViewedComponent (nullptr, false);
        switch (i)
        {
            case 0: form = std::make_unique<SoundForm> (studio); break;
            case 1:
                form.reset();      // the old one clears its callback as it goes
                form = std::make_unique<MidiForm> (studio);
                break;
            case 2: form = std::make_unique<ControllerForm> (studio, shell); break;
            case 3: form = makeButtonsForm (studio, shell); break;
            case 4: form = std::make_unique<LookForm> (studio, shell); break;
            case 5: form = std::make_unique<AccessForm> (studio, shell); break;
            case 6: form = std::make_unique<RecordForm> (studio); break;
            case 7: form = std::make_unique<PluginForm> (studio, shell); break;
            case 8: form = std::make_unique<ServicesForm> (studio, shell); break;
            case 10: form = std::make_unique<KeyboardForm> (studio, shell); break;
            case 11: form = std::make_unique<AiForm> (studio, shell); break;
            default: form = std::make_unique<AboutForm>();
        }
        form->relayout = [this] { layoutForm(); };
        view.setViewedComponent (form.get(), false);
        layoutForm();
    }
    void layoutForm()
    {
        if (! form) return;
        const int w = std::max (300, view.getWidth() - 14);
        form->setSize (w, std::max (view.getHeight() - 4, form->layout (w)));
        form->repaint();
    }
    std::vector<std::unique_ptr<juce::TextButton>> tabs;
    std::unique_ptr<Form> form;
    juce::Viewport view;
    juce::Rectangle<int> area;
};
}

std::unique_ptr<Page> makeSettingsPage (Studio& s, Shell& sh)
{
    return std::make_unique<SettingsPage> (s, sh);
}
}
