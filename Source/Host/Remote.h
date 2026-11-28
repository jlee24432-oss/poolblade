// A plug-in that lives in a process of its own. To the rest of the program it looks like any other plug-in instance.
// Sound goes through shared memory, one block at a time: the audio thread hands over a block and waits for it, for a bounded
// time and never on a lock, so no delay is added. Everything else goes through a pipe.
#pragma once
#include "Engine/Device.h"
#include "Host/Wire.h"
#include <atomic>
#include <functional>
#include <map>
#include <mutex>

namespace lb::remote
{
constexpr int kMaxParams = 8192, kMidiBytes = 65536;
constexpr juce::uint32 kMagic = 0x4c425001;

// Both processes see this. Only plain data and lock-free atomics.
struct Shared
{
    std::atomic<juce::uint32> magic;
    std::atomic<juce::uint32> request, done;      // a block is being worked on while they differ
    std::atomic<juce::uint32> resetWanted, appActive, offline;
    int frames, hasSide;
    int midiInSize, midiOutSize, moves;
    AutoEvent moving[Device::kMostMoves];
    double rate, bpm, beat, loopStart, loopEnd;
    juce::int64 sample;
    int beatsPerBar, playing, recording, loop;
    juce::uint8 midiIn[kMidiBytes], midiOut[kMidiBytes];      // { int at, int size, bytes }...
    float in[4][kMaxBlock], out[2][kMaxBlock];

    std::atomic<int> latency, touched;
    std::atomic<juce::uint32> touchCount;
    std::atomic<juce::uint64> dirty[kMaxParams / 64];      // set by the program, taken by the plug-in's process
    std::atomic<juce::uint32> anyDirty;
    std::atomic<float> wanted[kMaxParams], current[kMaxParams];
};
static_assert (std::atomic<float>::is_always_lock_free && std::atomic<juce::uint64>::is_always_lock_free);

enum class Msg : int
{
    reply,
    open,
    prepare,
    getState,
    setState,
    getText,
    setProgram,
    getPreset,
    setPreset,
    showEditor,
    hideEditor,
    status,
    // from the plug-in's process
    editorClosed,
    automate,
    learn,
    bypass,
    // to a shared process: take one more plug-in, on the named objects that follow
    host,
    // from the plug-in's process: its window moved (x, y), or was pinned or unpinned
    editorMoved,
    pinned
};

void packMidi (const juce::MidiBuffer&, juce::uint8* to, int& size);
void unpackMidi (const juce::uint8* from, int size, int frames, juce::MidiBuffer&);

// Names of the things both sides open.
struct Names
{
    explicit Names (const juce::String& id)
        : pipe ("lb-" + id),
          memory ("Local\\lb-" + id + "-mem"),
          go ("Local\\lb-" + id + "-go"),
          done ("Local\\lb-" + id + "-done"),
          quit ("Local\\lb-" + id + "-quit"),
          ready ("Local\\lb-" + id + "-ready")
    {
    }
    juce::String pipe, memory, go, done, quit, ready;
};
}

namespace lb
{
class RemoteInstance final : public juce::AudioPluginInstance
{
public:
    // Message thread. Null with a reason when the plug-in could not be opened. together: in the one shared process with the
    // other plug-ins opened that way (less memory and fewer processes; a crash there takes all of them, never Loopblade).
    static std::unique_ptr<RemoteInstance> open (const juce::File& program, const juce::PluginDescription&, const juce::StringArray& presetFolders, double rate,
                                                 juce::String& error, bool together = false);
    // False where no system's own file can start such a process: every plug-in then runs inside Loopblade, whatever
    // Settings asks.
    static bool canRunApart();
    bool isTogether() const;
    static int togetherCount();      // plug-ins in the shared process now
    ~RemoteInstance() override;

    // Any thread: gone, or not answering and given up on.
    bool isDead() const { return dead; }
    juce::String whyDead() const;
    bool check();      // message thread, now and then: notices an exit while nothing plays, and gives up on one that hangs
    juce::uint32 processId() const { return pid; }

    void showEditor (int x = 0, int y = 0, bool placed = false, bool pinned = false);      // placed: at x, y on the screen; else centred
    void hideEditor();
    std::function<void (int, int)> onEditorMoved;      // message thread
    std::function<void (bool)> onPinned;
    bool isEditorShown() const { return editorShown; }
    void setStatus (const juce::String& automateText, bool canAutomate, bool bypassed);
    // message thread
    std::function<void()> onAutomate, onLearn, onEditorClosed;
    std::function<void (bool)> onBypass;
    bool getPreset (juce::MemoryBlock&);
    bool setPreset (const juce::MemoryBlock&);
    bool hasSide() const { return side; }

    static bool programIsInFront();        // this program, or one of its plug-ins
    static RemoteInstance* inFront();      // the plug-in whose window is in front
    static void tickAll();
    static void waitForAll (int ms);      // for those that are closing

    // AudioPluginInstance
    const juce::String getName() const override { return description.name; }
    void fillInPluginDescription (juce::PluginDescription& d) const override { d = description; }
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void reset() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void setMoves (const AutoEvent* e, int n)      // audio thread, before processBlock
    {
        moves = e;
        numMoves = n;
    }
    void setNonRealtime (bool) noexcept override;
    double getTailLengthSeconds() const override { return tail; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return std::max (1, programs.size()); }
    int getCurrentProgram() override { return program; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int i) override { return programs[i]; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    void getExtensions (juce::ExtensionsVisitor&) const override;

private:
    class Pipe;
    class Parameter;
    struct Process;
    RemoteInstance (const BusesProperties&, std::unique_ptr<Process>, const juce::PluginDescription&);
    bool call (remote::Msg, const juce::MemoryBlock&, juce::MemoryBlock& answer, int timeoutMs, bool killIfLate = true);
    void die (const char* why);

    std::unique_ptr<Process> process;
    juce::PluginDescription description;
    juce::StringArray programs;
    int program = 0;
    double tail = 0;
    bool side = false;
    juce::uint32 pid = 0;
    const AutoEvent* moves = nullptr;
    int numMoves = 0;
    std::atomic<bool> dead { false }, late { false }, editorShown { false };
    std::atomic<const char*> reason { "" };
    juce::uint32 lateSince = 0, seenTouches = 0;
    int seenLatency = 0;
    juce::String lastStatus;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};
}
