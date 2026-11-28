// MIDI controllers and control surfaces: which port does what, and which pad or knob runs which command.
#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_events/juce_events.h>
#include <functional>
#include <map>
#include <memory>

namespace lb
{
class Studio;

enum class PortRole
{
    play,          // notes to the selected instrument, knobs to its controls
    mackie,        // a Mackie Control style mixer surface
    commands,      // only pads and knobs that have been given a command
    off,
    miniLab        // an Arturia MiniLab 3: keys play, pads play the channel rack, knobs move macros, faders the first four tracks
};
// The MiniLab 3, as its own programs send (checked on the user's own, 2026-11-22): eight knobs, four faders, the big
// encoder (turned, turned with Shift, pressed, pressed with Shift), and sixteen pads on channel 10 from note 36. Its
// MCU/HUI port speaks Mackie Control: Shift and the pads give play, stop, record and loop.
constexpr int kMiniLabKnobs[8] = { 74, 71, 76, 77, 93, 18, 19, 16 };
constexpr int kMiniLabFaders[4] = { 82, 83, 85, 17 };
constexpr int kMiniLabTurn = 114, kMiniLabShiftTurn = 112, kMiniLabPress = 115, kMiniLabShiftPress = 113, kMiniLabFirstPad = 36, kMiniLabPads = 16;
bool isMiniLab (const juce::String& port);
PortRole defaultRole (const juce::String& port);      // a MiniLab's ports know what they are
const char* portRoleName (PortRole);

enum class Command
{
    none,
    play,
    stop,
    record,
    loop,
    metronome,
    undo,
    redo,
    save,
    nextBlade,
    previousBlade,
    nextPattern,
    previousPattern,
    nextChannel,
    previousChannel,
    openPlugin,
    tapTempo,
    songMode,
    stopClips,
    backToArrangement,
    panic,
    scene1,
    scene2,
    scene3,
    scene4,
    scene5,
    scene6,
    scene7,
    scene8,
    count
};
const char* commandName (Command);

struct CommandBinding
{
    bool note = true;      // otherwise a controller
    int channel = 1, number = 0;
    Command command = Command::none;
    juce::String text() const;
};

class Surfaces final : private juce::AsyncUpdater
{
public:
    explicit Surfaces (Studio&);
    ~Surfaces() override;

    // Any MIDI thread. True when the message must not reach the instrument.
    bool incoming (const juce::String& port, const juce::MidiMessage&);

    PortRole role (const juce::String& port) const;
    void setRole (const juce::String& port, PortRole);
    const std::vector<CommandBinding>& bindings() const { return list; }
    void bind (const CommandBinding&);
    void unbind (int index);
    void learn (Command);      // the next pad or knob
    Command learning() const { return learnFor; }
    double lastActivity (const juce::String& port) const;      // milliseconds, or 0
    juce::String lastMessage() const;

    void run (Command);
    std::function<void (Command)> onWindowCommand;      // the ones that need the window
    std::function<void()> onChanged;
    void tick();      // motor faders and lights

    // Replaced in tests.
    std::function<void (const juce::String& port, const juce::MidiMessage&)> sendOut;
    int bank() const { return bankStart; }

private:
    void handleAsyncUpdate() override;
    void handle (const juce::String& port, const juce::MidiMessage&);
    void handleMackie (const juce::MidiMessage&);
    void handleMiniLab (const juce::MidiMessage&);
    void load();
    void store();
    Studio& studio;
    mutable juce::CriticalSection lock;
    std::map<juce::String, PortRole> roles;
    std::map<juce::String, double> activity;
    std::vector<std::pair<juce::String, juce::MidiMessage>> queue;
    std::vector<CommandBinding> list;
    juce::String last;
    Command learnFor = Command::none;
    std::map<juce::String, std::unique_ptr<juce::MidiOutput>> outs;
    std::map<int, int> sent;      // what each light and fader was last told
    std::map<int, double> touched;
    int bankStart = 0;
    std::vector<double> taps;
};
}
