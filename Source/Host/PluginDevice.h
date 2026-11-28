// A VST3 plug-in in the engine's clothes, with protection against its faults.
#pragma once
#include "Engine/Device.h"
#include "Host/Remote.h"

namespace lb
{
// Runs a call into foreign code. False when it raised a structured or C++ exception.
bool guardedCall (void (*fn) (void*), void* context) noexcept;
// Whether a fault (a bad pointer, not a C++ exception) in such a call is survived. Where it is not, only a plug-in in a
// process of its own is safe to have crash.
bool canContainFaults() noexcept;

template <typename F>
bool guarded (F&& f) noexcept
{
    using T = std::remove_reference_t<F>;
    return guardedCall ([] (void* c) { (*static_cast<T*> (c))(); }, const_cast<void*> (static_cast<const void*> (std::addressof (f))));
}

class PluginDevice final : public Device, private juce::AudioPlayHead, private juce::AudioProcessorListener
{
public:
    explicit PluginDevice (std::unique_ptr<juce::AudioPluginInstance>);
    ~PluginDevice() override;

    void prepare (double rate, int maxBlock) override;
    int latency() const override { return crashed ? 0 : reportedLatency.load (std::memory_order_relaxed); }
    void update (const DeviceModel&, AssetPool&) override;
    void reset() override;
    void process (juce::AudioBuffer<float>&, juce::MidiBuffer&, const juce::AudioBuffer<float>* side, const ProcessContext&) override;
    void automate (int param, float norm) override;
    void processMoving (juce::AudioBuffer<float>&, juce::MidiBuffer&, const juce::AudioBuffer<float>* side, const ProcessContext&, const AutoEvent*, int) override;
    void setOffline (bool) override;

    // plug-ins that end the program when they are closed: they are put aside instead
    static bool cannotClose (const juce::String& name) { return name == "Loopcloud Play"; }
    juce::AudioPluginInstance& plugin() { return *instance; }
    RemoteInstance* remote() const { return away; }      // when it lives in a process of its own
    bool hasSidechain() const { return sideBus; }
    void serviceReset();      // message thread, now and then
    Blob state();
    bool setState (const juce::MemoryBlock&);
    bool loadPreset (const juce::File& vstpreset);
    // A message for the plug-in itself, any length (Loopblade's own plug-ins take files this way); it goes with the next block.
    bool sendMidi (const juce::MidiMessage&);
    bool savePreset (const juce::File& vstpreset);

    bool keepOpen = false;      // put aside, never destroyed
    std::atomic<bool> crashed { false };
    std::atomic<bool> latencyChanged { false };
    std::atomic<int> lastTouched { -1 };
    std::atomic<juce::uint32> touchCount { 0 };
    juce::uint32 gatheredAt = 0;      // message thread: touchCount when its settings were last read
    bool gathered = false;
    std::atomic<float> load { 0 };
    std::atomic<float> lastMs { 0 };      // the last block

private:
    juce::Optional<PositionInfo> getPosition() const override;
    void audioProcessorParameterChanged (juce::AudioProcessor*, int index, float) override;
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override;
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int index) override;
    void arrangeBuses();

    std::unique_ptr<juce::AudioPluginInstance> instance;
    RemoteInstance* away = nullptr;
    juce::AudioBuffer<float> scratch;
    juce::MidiBuffer noMidi;
    juce::SpinLock outLock;
    juce::MidiBuffer outbox;      // under outLock; the audio thread only tries it
    ProcessContext context;
    std::atomic<int> reportedLatency { 0 };
    // Some plug-ins rebuild themselves when reset, which takes far longer than a block: they are silent while it is done elsewhere.
    enum Reset
    {
        none,
        wanted,
        quiet      // the audio thread keeps out
    };
    std::atomic<int> resetState { none };
    int quietBlocks = 0;
    bool sideBus = false, prepared = false;
    int sideStart = 0, sideChannels = 0, mainOut = 2, mainIn = 2;
    double preparedRate = 0;
};
}
