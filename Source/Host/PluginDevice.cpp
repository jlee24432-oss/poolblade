#include "Host/PluginDevice.h"

namespace lb
{
PluginDevice::PluginDevice (std::unique_ptr<juce::AudioPluginInstance> p) : instance (std::move (p))
{
    noMidi.ensureSize (16384);
    away = dynamic_cast<RemoteInstance*> (instance.get());
    instance->setPlayHead (this);
    arrangeBuses();
    instance->addListener (this);
}

PluginDevice::~PluginDevice()
{
    instance->removeListener (this);
    instance->setPlayHead (nullptr);
    if (keepOpen)
    {
        juce::ignoreUnused (instance.release());
        return;
    }
    auto* raw = instance.release();
    // a plug-in that has already crashed may not survive being destroyed, and then it is better leaked
    if (! guarded (
            [raw]
            {
                raw->releaseResources();
                delete raw;
            }))
        juce::Logger::writeToLog ("A plug-in failed while closing");
}

// Stereo in, stereo out, a stereo side-chain if there is one, everything else off.
void PluginDevice::arrangeBuses()
{
    auto& p = *instance;
    const bool effect = p.getMainBusNumInputChannels() > 0;
    const auto stereo = juce::AudioChannelSet::stereo();
    auto layout = p.getBusesLayout();
    for (int i = 0; i < layout.inputBuses.size(); ++i) layout.inputBuses.getReference (i) = i == 0 && effect ? stereo : juce::AudioChannelSet::disabled();
    for (int i = 0; i < layout.outputBuses.size(); ++i) layout.outputBuses.getReference (i) = i == 0 ? stereo : juce::AudioChannelSet::disabled();
    bool done = false;
    if (effect && layout.inputBuses.size() > 1)
    {
        auto withSide = layout;
        withSide.inputBuses.getReference (1) = stereo;
        done = p.setBusesLayout (withSide);
        if (! done)
        {
            withSide.inputBuses.getReference (1) = juce::AudioChannelSet::mono();
            done = p.setBusesLayout (withSide);
        }
        sideBus = done;
    }
    if (! done) done = p.setBusesLayout (layout);
    if (! done) p.disableNonMainBuses();
    mainIn = p.getMainBusNumInputChannels();
    mainOut = p.getMainBusNumOutputChannels();
    if (sideBus)
    {
        sideStart = p.getChannelIndexInProcessBlockBuffer (true, 1, 0);
        sideChannels = p.getChannelCountOfBus (true, 1);
    }
}

void PluginDevice::prepare (double rate, int maxBlock)
{
    if (crashed) return;
    const bool ok = guarded (
        [&]
        {
            if (prepared) instance->releaseResources();
            instance->setRateAndBufferSizeDetails (rate, maxBlock);
            instance->prepareToPlay (rate, maxBlock);
        });
    prepared = ok;
    if (! ok || (away != nullptr && away->isDead()))
    {
        crashed = true;
        return;
    }
    preparedRate = rate;
    reportedLatency = juce::jlimit (0, 1 << 20, instance->getLatencySamples());
    scratch.setSize (std::max ({ 2, instance->getTotalNumInputChannels(), instance->getTotalNumOutputChannels() }), maxBlock);
    scratch.clear();
}

void PluginDevice::update (const DeviceModel& m, AssetPool&)
{
    bypass.store (m.bypass, std::memory_order_relaxed);
}
void PluginDevice::reset()
{
    if (away != nullptr)
        away->reset();      // its own process sees to it
    else
        resetState = wanted;
}

void PluginDevice::serviceReset()
{
    if (crashed || resetState.load (std::memory_order_acquire) != quiet) return;
    guarded ([&] { instance->reset(); });
    resetState.store (none, std::memory_order_release);
}

void PluginDevice::setOffline (bool o)
{
    guarded ([&] { instance->setNonRealtime (o); });
}

void PluginDevice::process (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, const juce::AudioBuffer<float>* side, const ProcessContext& ctx)
{
    if (crashed.load (std::memory_order_relaxed) || ! prepared) return;
    if (resetState.load (std::memory_order_acquire) != none)
    {
        if (ctx.offline || ++quietBlocks > 400)      // there is time, or nobody is there to do it
        {
            guarded ([&] { instance->reset(); });
            resetState = none;
            quietBlocks = 0;
        }
        else
        {
            resetState.store (quiet, std::memory_order_release);
            audio.clear();
            midi.clear();
            return;
        }
    }
    quietBlocks = 0;
    const auto began = juce::Time::getHighResolutionTicks();
    const int n = audio.getNumSamples();
    context = ctx;
    for (int c = 0; c < scratch.getNumChannels(); ++c) scratch.clear (c, 0, n);
    for (int c = 0; c < std::min (2, mainIn); ++c) scratch.copyFrom (c, 0, audio, c, 0, n);
    if (mainIn == 1) scratch.addFrom (0, 0, audio, 1, 0, n);
    if (sideBus && side != nullptr)
        for (int c = 0; c < sideChannels && sideStart + c < scratch.getNumChannels(); ++c) scratch.copyFrom (sideStart + c, 0, *side, std::min (c, 1), 0, n);
    juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers(), scratch.getNumChannels(), n);
    if (! outbox.isEmpty())
        if (const juce::SpinLock::ScopedTryLockType l (outLock); l.isLocked())
        {
            for (const auto m : outbox) midi.addEvent (m.data, m.numBytes, 0);
            outbox.clear();
        }
    const bool ok = guarded ([&] { instance->processBlock (view, midi); });
    if (! ok || (away != nullptr && away->isDead()))
    {
        crashed = true;
        latencyChanged = true;
        if (mainIn == 0) audio.clear();
        return;
    }
    if (mainOut >= 2)
        for (int c = 0; c < 2; ++c) audio.copyFrom (c, 0, view, c, 0, n);
    else if (mainOut == 1)
        for (int c = 0; c < 2; ++c) audio.copyFrom (c, 0, view, 0, 0, n);
    const float peak = audio.getMagnitude (0, n);
    if (! std::isfinite (peak) || peak > 1000) audio.clear();
    const float spent = (float) (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - began) * ctx.rate / std::max (1, n));
    lastMs.store (spent * (float) std::max (1, n) / (float) ctx.rate * 1000, std::memory_order_relaxed);
    load.store (load.load (std::memory_order_relaxed) * 0.97f + 0.03f * spent, std::memory_order_relaxed);
}

void PluginDevice::processMoving (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, const juce::AudioBuffer<float>* side, const ProcessContext& ctx, const AutoEvent* e,
                                  int n)
{
    // one trip there and back, however much moves
    if (away == nullptr) return Device::processMoving (audio, midi, side, ctx, e, n);
    away->setMoves (e, n);
    process (audio, midi, side, ctx);
}

bool PluginDevice::sendMidi (const juce::MidiMessage& m)
{
    if (crashed || m.getRawDataSize() <= 0 || m.getRawDataSize() > 8192) return false;
    const juce::SpinLock::ScopedLockType l (outLock);
    if (outbox.getNumEvents() > 64) return false;
    outbox.addEvent (m, 0);
    return true;
}

void PluginDevice::automate (int param, float norm)
{
    if (crashed) return;
    auto& ps = instance->getParameters();
    if (param >= 0 && param < ps.size()) ps.getUnchecked (param)->setValue (juce::jlimit (0.0f, 1.0f, norm));
}

Blob PluginDevice::state()
{
    if (crashed) return {};
    auto b = std::make_shared<juce::MemoryBlock>();
    if (! guarded ([&] { instance->getStateInformation (*b); })) return {};
    if (away != nullptr && (away->isDead() || b->isEmpty())) return {};      // keep what was there
    return b;
}

bool PluginDevice::setState (const juce::MemoryBlock& b)
{
    if (b.isEmpty()) return true;
    return guarded ([&] { instance->setStateInformation (b.getData(), (int) b.getSize()); }) && (away == nullptr || ! away->isDead());
}

namespace
{
struct PresetVisitor final : juce::ExtensionsVisitor
{
    juce::MemoryBlock data;
    bool store = false, ok = false, seen = false;
    void visitVST3Client (const VST3Client& c) override
    {
        seen = true;
        if (store)
        {
            data = c.getPreset();
            ok = ! data.isEmpty();
        }
        else
            ok = c.setPreset (data);
    }
};
}

bool PluginDevice::loadPreset (const juce::File& f)
{
    PresetVisitor v;
    if (f.getSize() > 64 * 1024 * 1024 || ! f.loadFileAsData (v.data)) return false;
    if (! guarded ([&] { instance->getExtensions (v); })) return false;
    return v.seen ? v.ok : setState (v.data);      // a kind without preset files of its own: its settings as they are
}

bool PluginDevice::savePreset (const juce::File& f)
{
    PresetVisitor v;
    v.store = true;
    if (! guarded ([&] { instance->getExtensions (v); })) return false;
    if (! v.seen)
        if (const auto s = state(); s && ! s->isEmpty())
        {
            v.data = *s;
            v.ok = true;
        }
    return v.ok && f.getParentDirectory().createDirectory().wasOk() && f.replaceWithData (v.data.getData(), v.data.getSize());
}

juce::Optional<juce::AudioPlayHead::PositionInfo> PluginDevice::getPosition() const
{
    PositionInfo i;
    const auto& c = context;
    i.setBpm (c.bpm);
    i.setTimeSignature (TimeSignature { c.beatsPerBar, 4 });
    i.setPpqPosition (c.beat);
    i.setPpqPositionOfLastBarStart (std::floor (c.beat / c.beatsPerBar) * c.beatsPerBar);
    i.setBarCount ((juce::int64) std::floor (c.beat / c.beatsPerBar));
    i.setTimeInSamples (c.sample);
    i.setTimeInSeconds ((double) c.sample / c.rate);
    i.setIsPlaying (c.playing);
    i.setIsRecording (c.recording);
    i.setIsLooping (c.loop);
    i.setLoopPoints (LoopPoints { c.loopStart, c.loopEnd });
    return i;
}

void PluginDevice::audioProcessorParameterChanged (juce::AudioProcessor*, int index, float)
{
    lastTouched.store (index, std::memory_order_relaxed);
    touchCount.fetch_add (1, std::memory_order_relaxed);
}

void PluginDevice::audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int index)
{
    lastTouched.store (index, std::memory_order_relaxed);
    touchCount.fetch_add (1, std::memory_order_relaxed);
}

void PluginDevice::audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d)
{
    if (! d.latencyChanged) return;
    reportedLatency = juce::jlimit (0, 1 << 20, instance->getLatencySamples());
    latencyChanged = true;
}
}
