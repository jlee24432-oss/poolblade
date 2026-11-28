// DJ controllers for CD Blade: the DDJ-FLX4 as it comes, and any other by being taught.
#pragma once
#include "Engine/Decks.h"
#include <functional>
#include <map>

namespace lb
{
enum class DeckControl
{
    play,
    cue,
    sync,
    loopIn,
    loopOut,
    reloop,
    loopHalf,
    loopDouble,
    headphones,
    load,
    tempo,
    trim,
    high,
    mid,
    low,
    filter,
    fader,
    touch,
    turn,
    hotCue1,
    hotCue2,
    hotCue3,
    hotCue4,
    crossfader,
    phonesMix,
    fxOn,
    fxAmount,
    browse,
    jumpBack,
    jumpForward,
    padMode,
    pad1,
    pad2,
    pad3,
    pad4,
    pad5,
    pad6,
    pad7,
    pad8,
    fxNext,
    fxShorter,
    fxLonger,
    count
};
const char* deckControlName (DeckControl);
bool deckControlIsButton (DeckControl);

// What the eight pads are for. In the order of the notes a DDJ sends for them.
enum class PadMode
{
    hotCue,
    padFx1,
    beatJump,
    sampler,
    keyboard,
    padFx2,
    beatLoop,
    keyShift,
    count
};
const char* padModeName (PadMode);
juce::String padName (PadMode, int pad);      // "+4", "1/2"; empty for hot cues

class DeckMidi
{
public:
    explicit DeckMidi (Decks& d) : decks (d) {}
    bool incoming (const juce::MidiMessage&);      // MIDI thread; true: it was for the decks
    void setFlx (bool on) { flx = on; }            // the DDJ-FLX4's own messages
    void learn (int deck, DeckControl);
    bool isLearning() const { return learning; }
    void stopLearning() { learning = false; }
    juce::String taught() const;
    void teach (const juce::String&);
    void lights();      // message thread, often
    void forgetLights() { sent.clear(); }

    // ---- the pads, also for the ones on screen
    PadMode padMode (int d) const { return (PadMode) mode[d].load(); }
    void setPadMode (int d, PadMode);
    void pad (int d, int index, bool down, bool shift = false);
    bool padLit (int d, PadMode, int index) const;      // message thread
    std::atomic<int> jumpSize[kDecks] { 2, 2 };         // index into kJumps
    static constexpr double kJumps[] { 1, 2, 4, 8, 16, 32, 64 };
    static constexpr int kJumpCount = 7;
    juce::String lastMessage() const;      // what came last, for whoever wants to know why nothing happens

    // called on the MIDI thread
    std::function<void (int deck)> onLoad;
    std::function<void (int by)> onBrowse;
    std::function<void()> onSecond, onTaught;
    std::function<void (const juce::MidiMessage&)> sendOut;      // message thread

private:
    struct Taught
    {
        int deck = 0;
        DeckControl control = DeckControl::play;
    };
    bool flxMessage (int status, int a, int b);
    void act (int deck, DeckControl, float value, bool down, int relative);
    void light (int status, int note, bool on);
    void level (int status, int number, int value);
    bool handle (const juce::MidiMessage&);
    Decks& decks;
    std::atomic<bool> flx { true }, learning { false };
    std::atomic<int> learnDeck { 0 }, learnControl { 0 };
    mutable juce::CriticalSection lock;      // MIDI and message threads only
    std::map<int, Taught> map;               // status and number
    std::map<int, int> coarse, finePart;
    std::atomic<int> mode[kDecks] { 0, 0 }, bank[kDecks] { 0, 0 }, lastCue[kDecks] { 0, 0 };
    std::atomic<juce::uint32> loopHeld[kDecks] { 0, 0 };      // since when Loop in is held down
    std::atomic<juce::uint32> last { 0 };
    bool onlyOne[2] {};      // the effect's switch
    std::map<int, int> sent;
    bool touching[kDecks] {};
};
}
