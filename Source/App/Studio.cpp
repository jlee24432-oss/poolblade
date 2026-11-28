#include "App/LivePilot.h"
#include "App/Studio.h"
#include "App/Osc.h"
#include "App/AiChat.h"
#include "App/McpServer.h"
#include "App/DeckBooth.h"
#include "Engine/FxCore.h"
#include "Engine/Freeze.h"
#include "Core/Groove.h"
#include "Core/Modulation.h"
#include "Engine/Loopers.h"
#include "App/EditorPanel.h"
#include <set>

namespace lb
{
// ================================================================ sound card
namespace
{
// ASIO without the drivers that are known never to return from being closed. Realtek ASIO leaves its own threads waiting for
// ever and then waits for them, and has a longer delay than Windows Audio on the same hardware.
class SafeAsio final : public juce::AudioIODeviceType
{
public:
    explicit SafeAsio (std::unique_ptr<juce::AudioIODeviceType> t) : AudioIODeviceType (t->getTypeName()), inner (std::move (t)) {}
    static bool isBad (const juce::String& n) { return n.containsIgnoreCase ("Realtek ASIO"); }
    void scanForDevices() override { inner->scanForDevices(); }
    juce::StringArray getDeviceNames (bool in) const override
    {
        auto n = inner->getDeviceNames (in);
        for (int i = n.size(); --i >= 0;)
            if (isBad (n[i])) n.remove (i);
        return n;
    }
    int getDefaultDeviceIndex (bool) const override { return getDeviceNames (false).isEmpty() ? -1 : 0; }
    int getIndexOfDevice (juce::AudioIODevice* d, bool in) const override { return d == nullptr ? -1 : getDeviceNames (in).indexOf (d->getName()); }
    bool hasSeparateInputsAndOutputs() const override { return false; }
    juce::AudioIODevice* createDevice (const juce::String& out, const juce::String& in) override { return isBad (out) || isBad (in) ? nullptr : inner->createDevice (out, in); }

private:
    std::unique_ptr<juce::AudioIODeviceType> inner;
};
}

void AudioHost::Devices::createAudioDeviceTypes (juce::OwnedArray<juce::AudioIODeviceType>& types)
{
    if (testType)
    {
        types.add (testType());
        return;
    }
    AudioDeviceManager::createAudioDeviceTypes (types);
    for (int i = 0; i < types.size(); ++i)
        if (types[i]->getTypeName() == "ASIO")
        {
            std::unique_ptr<juce::AudioIODeviceType> t (types.removeAndReturn (i));
            types.insert (i, new SafeAsio (std::move (t)));
        }
}

AudioHost::AudioHost (Engine& e) : engine (e) {}

AudioHost::~AudioHost()
{
    stop();
}

juce::String AudioHost::start (const juce::XmlElement* saved)
{
    auto error = devices.initialise (Engine::kMostIns, 2, saved, true);
    // a microphone that cannot be opened must not cost the speakers
    if (devices.getCurrentAudioDevice() == nullptr) error = devices.initialise (0, 2, saved, true);
    // the card asked for may not be plugged in: what opened instead only stands in until it is
    wanted.reset();
    standIn.clear();
    failedTries = 0;
    nextTry = 0;
    if (saved != nullptr)
    {
        const auto name = saved->getStringAttribute ("audioOutputDeviceName");
        auto* d = devices.getCurrentAudioDevice();
        if (name.isNotEmpty() && (d == nullptr || d->getName() != name))
        {
            wanted = std::make_unique<juce::XmlElement> (*saved);
            standIn = d != nullptr ? d->getName() : juce::String();
        }
    }
    if (wanted == nullptr) lastGood = devices.createStateXml();
    devices.addChangeListener (this);
    if (! attached) devices.addAudioCallback (this);
    attached = true;
    openMidi();
    return devices.getCurrentAudioDevice() != nullptr ? juce::String() : error;
}

juce::String AudioHost::waitedForName() const
{
    return wanted != nullptr ? wanted->getStringAttribute ("audioOutputDeviceName") : juce::String();
}

bool AudioHost::isFallback() const
{
    return wanted != nullptr;
}

// Looks for the wanted card now and then (every two seconds; less often after it fails to open), and opens it when it is there.
bool AudioHost::tryWantedDevice()
{
    if (wanted == nullptr) return false;
    const auto now = juce::Time::getMillisecondCounter();
    if (now < nextTry) return false;
    nextTry = now + (juce::uint32) std::min (60000, 2000 << std::min (5, failedTries));
    const auto type = wanted->getStringAttribute ("deviceType"), name = waitedForName();
    bool there = false;
    for (auto* t : devices.getAvailableDeviceTypes())
        if (t->getTypeName() == type)
        {
            t->scanForDevices();
            there = t->getDeviceNames (false).contains (name);
        }
    if (! there) return false;
    auto keep = std::move (wanted);
    trying = true;
    devices.initialise (Engine::kMostIns, 2, keep.get(), true);
    trying = false;
    if (auto* d = devices.getCurrentAudioDevice(); d != nullptr && d->getName() == name)
    {
        failedTries = 0;
        standIn.clear();
        lastGood = devices.createStateXml();
        if (onChanged) onChanged();
        return true;
    }
    wanted = std::move (keep);      // listed but not ready: try again, later each time
    if (auto* d = devices.getCurrentAudioDevice()) standIn = d->getName();
    ++failedTries;
    return false;
}

void AudioHost::stop()
{
    devices.removeChangeListener (this);
    if (attached) devices.removeAudioCallback (this);
    attached = false;
    for (auto& d : juce::MidiInput::getAvailableDevices())
        if (devices.isMidiInputDeviceEnabled (d.identifier)) devices.removeMidiInputDeviceCallback (d.identifier, this);
    devices.closeAudioDevice();
}

void AudioHost::pause()
{
    if (attached) devices.removeAudioCallback (this);
    paused = true;
}

void AudioHost::resume()
{
    paused = false;
    if (attached) devices.addAudioCallback (this);
}

// Every MIDI input is listened to, so a keyboard works the moment it is plugged in.
void AudioHost::openMidi()
{
    for (auto& d : juce::MidiInput::getAvailableDevices())
        if (! devices.isMidiInputDeviceEnabled (d.identifier))
        {
            devices.setMidiInputDeviceEnabled (d.identifier, true);
            devices.removeMidiInputDeviceCallback (d.identifier, this);
            devices.addMidiInputDeviceCallback (d.identifier, this);
        }
}

// Tries every driver, keeps the one that is really quickest, and goes back to what there was when none is better.
// Exclusive mode silences other programs, so it has to be clearly quicker to be chosen.
juce::String AudioHost::useLowestLatency()
{
    const auto delay = [this]
    {
        auto* d = devices.getCurrentAudioDevice();
        return d != nullptr && d->isOpen() ? (d->getCurrentBufferSizeSamples() + d->getOutputLatencyInSamples()) * 1000.0 / d->getCurrentSampleRate() : 1e9;
    };
    auto best = devices.createStateXml();
    const double before = delay();
    double bestMs = before, bestScore = before;
    juce::String bestType;
    for (auto* type : { "Windows Audio (Low Latency Mode)", "ASIO", "Windows Audio (Exclusive Mode)" })
    {
        bool there = false;
        for (auto* t : devices.getAvailableDeviceTypes()) there = there || t->getTypeName() == type;
        if (! there) continue;
        devices.setCurrentAudioDeviceType (type, true);
        // every ASIO driver is a device of its own, and some belong to hardware that is not plugged in
        juce::StringArray names { juce::String() };
        if (juce::String (type) == "ASIO")
            if (auto* t = devices.getCurrentDeviceTypeObject()) names = t->getDeviceNames (false);
        for (auto& name : names)
        {
            if (name.isNotEmpty())
            {
                auto setup = devices.getAudioDeviceSetup();
                setup.inputDeviceName = setup.outputDeviceName = name;
                setup.sampleRate = 0;
                setup.bufferSize = 0;
                setup.useDefaultInputChannels = setup.useDefaultOutputChannels = true;
                if (devices.setAudioDeviceSetup (setup, true).isNotEmpty()) continue;
            }
            auto* d = devices.getCurrentAudioDevice();
            if (d == nullptr || ! d->isOpen()) continue;
            // under 128 samples gains nothing that can be felt and costs a great deal
            int smallest = 0;
            for (int s : d->getAvailableBufferSizes())
                if (s >= 128 && (smallest == 0 || s < smallest)) smallest = s;
            if (smallest == 0) continue;
            auto setup = devices.getAudioDeviceSetup();
            setup.bufferSize = smallest;
            if (devices.setAudioDeviceSetup (setup, true).isNotEmpty()) continue;
            const double ms = delay(), score = ms * (juce::String (type).contains ("Exclusive") ? 1.6 : 1.0);
            if (score < bestScore - 1)
            {
                bestScore = score;
                bestMs = ms;
                bestType = name.isEmpty() ? juce::String (type) : name;
                best = devices.createStateXml();
            }
        }
    }
    devices.initialise (Engine::kMostIns, 2, best.get(), true);
    if (bestType.isEmpty()) return "What you have is already the quickest: about " + juce::String (before, 1) + " ms";
    return bestType + ": about " + juce::String (bestMs, 1) + " ms, down from " + juce::String (before, 1) +
           (bestType.contains ("Exclusive") ? ". Other programs are silent while Loopblade is open" : "");
}
void AudioHost::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (trying) return;      // tryWantedDevice says what happened itself
    auto* d = devices.getCurrentAudioDevice();
    const bool open = d != nullptr && d->isOpen();
    if (! open)
    {
        // the card went away while in use: wait for it as for one missing at launch
        if (wanted == nullptr && lastGood != nullptr)
        {
            wanted = std::make_unique<juce::XmlElement> (*lastGood);
            standIn.clear();
            failedTries = 0;
            nextTry = 0;
        }
    }
    else if (wanted != nullptr && d->getName() == waitedForName())
        wanted.reset();      // it came back by itself
    else if (wanted != nullptr && d->getName() != standIn)
        wanted.reset();      // another card chosen by hand: that one is wanted now
    if (open && wanted == nullptr) lastGood = devices.createStateXml();
    if (onChanged) onChanged();
}

void AudioHost::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    inputLatency = d->getInputLatencyInSamples() + d->getOutputLatencyInSamples();
    const double rate = d->getCurrentSampleRate();
    if (rate != engine.getRate() && onRateChanged) onRateChanged (rate);
}

void AudioHost::audioDeviceIOCallbackWithContext (const float* const* in, int ins, float* const* out, int outs, int n, const juce::AudioIODeviceCallbackContext&)
{
    // engine wants dense channel lists; unused channels arrive as null
    const float* dense[Engine::kMostIns] {};
    int count = 0;
    for (int c = 0; c < ins && count < Engine::kMostIns; ++c)
        if (in[c] != nullptr) dense[count++] = in[c];
    float* outDense[8] {};
    int outCount = 0;
    for (int c = 0; c < outs && outCount < 8; ++c)
        if (out[c] != nullptr) outDense[outCount++] = out[c];
    if (outCount == 0) return;
    engine.process (dense, count, outDense, outCount, n);
    songTap.write (outDense, std::min (2, outCount), n);
    mixTap.write (outDense, std::min (2, outCount), n);
    captureTap.write (outDense, std::min (2, outCount), n);
    if (count > 0) inputTap.write (dense, std::min (2, count), n);
    if (auto* d = decks.load (std::memory_order_acquire)) d->process (outDense, outCount, n);
    if (const auto* w = previewWanted.load (std::memory_order_acquire); w != previewNow)
    {
        previewNow = w;
        previewAt = 0;
    }
    if (previewNow != nullptr)
    {
        const int m = std::min (n, previewNow->audio.getNumSamples() - previewAt);
        for (int c = 0; c < std::min (2, outCount) && m > 0; ++c)
            juce::FloatVectorOperations::addWithMultiply (outDense[c], previewNow->audio.getReadPointer (c, previewAt), previewGain.load (std::memory_order_relaxed), m);
        previewAt += std::max (0, m);
    }
    float peak = 0;
    inputsOpen.store (count, std::memory_order_relaxed);
    for (int c = 0; c < count; ++c)
    {
        const auto range = juce::FloatVectorOperations::findMinAndMax (dense[c], n);
        const float p = std::max (-range.getStart(), range.getEnd());
        peak = std::max (peak, p);
        // falls gradually, so that a window looking thirty times a second misses nothing
        const float old = peaks[c].load (std::memory_order_relaxed) * (1 - std::min (0.5f, (float) n / 4800));
        peaks[c].store (std::max (p, old), std::memory_order_relaxed);
    }
    for (int c = count; c < Engine::kMostIns; ++c) peaks[c].store (0, std::memory_order_relaxed);
    if (const int t = tunerChannel.load (std::memory_order_relaxed); t < count)
    {
        int at = tunerAt.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
        {
            tunerRing[(size_t) at].store (dense[t][i], std::memory_order_relaxed);
            at = (at + 1) % (kTunerSize * 2);
        }
        tunerAt.store (at, std::memory_order_release);
    }
    if (peak > inputPeak.load (std::memory_order_relaxed)) inputPeak.store (peak, std::memory_order_relaxed);
    if (auto* e = extra.load (std::memory_order_acquire)) e->extra (dense, count, outDense, outCount, n, engine.getRate());
}

void AudioHost::tunerSamples (int channel, float* out) const
{
    tunerChannel.store (channel, std::memory_order_relaxed);
    const int size = kTunerSize * 2, at = tunerAt.load (std::memory_order_acquire);
    for (int i = 0; i < kTunerSize; ++i) out[i] = tunerRing[(size_t) ((at + size - kTunerSize + i) % size)].load (std::memory_order_relaxed);
}

// Each once: through its own driver if it has one, otherwise the quickest way Windows offers.
std::vector<AudioHost::Input> AudioHost::everyInput()
{
    std::vector<Input> out;
    for (auto* type : { "ASIO", "Windows Audio (Low Latency Mode)", "Windows Audio", "DirectSound" })
        for (auto* t : devices.getAvailableDeviceTypes())
        {
            if (t->getTypeName() != type) continue;
            t->scanForDevices();
            for (auto& n : t->getDeviceNames (true))
                if (std::none_of (out.begin(), out.end(), [&n] (auto& x) { return x.name == n; }) && ! n.startsWith ("Primary Sound")) out.push_back ({ type, n });
        }
    return out;
}

juce::String AudioHost::useInput (const Input& i)
{
    const auto before = devices.createStateXml();
    if (devices.getCurrentAudioDeviceType() != i.type) devices.setCurrentAudioDeviceType (i.type, true);
    const auto e = useInput (i.name);
    if (e.isNotEmpty()) devices.initialise (Engine::kMostIns, 2, before.get(), true);
    return e;
}

// Every input of it, whatever was chosen before.
juce::String AudioHost::useInput (const juce::String& name)
{
    auto setup = devices.getAudioDeviceSetup();
    setup.inputDeviceName = name;
    if (auto* t = devices.getCurrentDeviceTypeObject(); t != nullptr && ! t->hasSeparateInputsAndOutputs()) setup.outputDeviceName = name;
    setup.useDefaultInputChannels = false;
    setup.inputChannels.clear();
    setup.inputChannels.setRange (0, Engine::kMostIns, true);
    const auto before = devices.createStateXml();
    const auto e = devices.setAudioDeviceSetup (setup, true);
    if (e.isNotEmpty() || devices.getCurrentAudioDevice() == nullptr)
    {
        devices.initialise (Engine::kMostIns, 2, before.get(), true);
        return e.isNotEmpty() ? e : "That input could not be opened";
    }
    return {};
}

void AudioHost::preview (AssetPtr a, float gain)
{
    previewGain = gain;
    if (a) previews.push_back (a);
    if (previews.size() > 8) previews.erase (previews.begin());
    previewWanted = a.get();
}

void AudioHost::handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& m)
{
    if (onMidi && onMidi (source != nullptr ? source->getName() : juce::String(), m)) return;
    engine.midiIn (m);
}

// ================================================================ studio
namespace
{
juce::PropertiesFile::Options settingsOptions()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "Loopblade";
    o.filenameSuffix = ".settings";
    o.millisecondsBeforeSaving = 1500;
    return o;
}

}

// ---- opening a song: read at once, its plug-ins one at a time, the song before kept until the end
struct Studio::Opening
{
    LoadResult r;
    juce::File file;
    std::vector<DeviceModel> plugins;
    size_t next = 0;
};

Studio::Studio (juce::File data, juce::File scanner, bool openAudio)
    : library (data, std::move (scanner)),
      recovery (data.getChildFile ("Recovery")),
      settings (data.getChildFile ("Loopblade.settings"), settingsOptions()),
      dataFolder (data),
      surfaces (*this),
      samples (data.getChildFile ("Cache").getChildFile ("samples.index"))
{
    // Until 2026-11-27 the LivePilot bridge was on unless turned off; now it is off unless turned on. Settings from before
    // then that never said either way keep it on, as their owner had it. Settings that are new have nothing in them yet.
    if (! settings.containsKey ("livePilot") && settings.getAllProperties().size() > 0)
    {
        settings.setValue ("livePilot", true);
        settings.saveIfNeeded();
    }
    samples.load();
    if (openAudio) rescanSamples();      // not in tests
    engine.builder.makePlugin = [this] (const DeviceModel& m) -> DevicePtr
    {
        // opened already, while the song was being opened
        if (auto it = preopened.find (m.id); it != preopened.end() && it->second != nullptr)
        {
            auto d = it->second;
            preopened.erase (it);
            missing.erase (m.id);
            return d;
        }
        Blob state = m.state;
        if (auto it = keptStates.find (m.id); it != keptStates.end()) state = it->second;
        juce::String error;
        crash::note ("Opening the plug-in " + m.plugin.name);
        auto d = library.open (m.plugin, state, error);
        if (! d)
        {
            if (missing[m.id] != error) toast (error, true);
            missing[m.id] = error;
        }
        else
            missing.erase (m.id);
        return d;
    };
    engine.builder.onDeviceRemoved = [this] (Id id, Device& d)
    {
        closeEditor (id);
        if (auto* p = dynamic_cast<PluginDevice*> (&d))
            if (auto s = p->state()) keptStates[id] = s;
        touches.erase (id);
    };
    engine.assets.onLoaded = [this] { syncWanted = true; };
    engine.setMetronome (settings.getBoolValue ("metronome", false));
    engine.setClick ({ (float) settings.getDoubleValue ("clickLevel", 0.35), settings.getIntValue ("clickDivision", 1), settings.getIntValue ("clickSound", 0),
                       settings.getBoolValue ("clickAccent", true), settings.getBoolValue ("clickOnlyRecording", false) });
    engine.assets.setCacheFolder (data.getChildFile ("Cache"));
    booth = std::make_unique<DeckBooth> (*this);
    booth->watchDrives = openAudio;
    if (openAudio) booth->importRekordbox (juce::File());      // what rekordbox knows already need not be found again
    audio.setDecks (&booth->decks);
    audio.onRateChanged = [this] (double r)
    {
        // called while the device is starting, before any callback
        engine.prepare (r);
        booth->rateChanged (r);
        syncEngine();
    };
    audio.onMidi = [this] (const juce::String& port, const juce::MidiMessage& m) { return booth->midiIn (port, m) || surfaces.incoming (port, m); };
    audio.onChanged = [this]
    {
        // a card only standing in for a missing one is not kept as the choice
        if (audio.isFallback()) return;
        if (auto xml = audio.devices.createStateXml()) settings.setValue ("audio", xml.get());
    };
    engine.workers.setHelpers (juce::jlimit (0, Workers::mostHelpers(), settings.getIntValue ("helpers", Workers::mostHelpers())));
    doc.addListener (this);
    library.addListener (this);
    library.apart = (PluginLibrary::Apart) juce::jlimit (0, 2, settings.getIntValue ("apart", (int) PluginLibrary::Apart::all));
    engine.prepare (48000);
    doc.replace (Project::houseTemplate(), {});
    if (openAudio)
    {
        const auto xml = settings.getXmlValue ("audio");
        const auto error = audio.start (xml.get());
        if (error.isNotEmpty()) juce::Timer::callAfterDelay (800, [this, error] { toast ("No sound: " + error, true); });
        if (audio.isWaitingForDevice())
            juce::Timer::callAfterDelay (900, [this] { toast (audio.waitedForName() + " is not plugged in. Loopblade uses it again as soon as it is", true); });
    }
    startOsc();
    aiHub = std::make_unique<AiHub> (*this);
    aiChat = std::make_unique<AiChat> (*this, *aiHub);
    startMcp();
    startTimerHz (30);
}

juce::String Studio::startMcp()
{
    if (! settings.getBoolValue ("mcpOn", false))
    {
        mcp.reset();
        return {};
    }
    if (! mcp) mcp = std::make_unique<McpServer> (*aiHub);
    const auto e = mcp->start (settings.getIntValue ("mcpPort", McpServer::kPort));
    if (e.isNotEmpty()) toast ("MCP server: " + e, true);
    return e;
}

juce::String Studio::startOsc()
{
    if (! settings.getBoolValue ("oscOn", false))
    {
        oscControl.reset();
        return {};
    }
    if (! oscControl) oscControl = std::make_unique<OscControl> (*this);
    const auto e = oscControl->start (settings.getIntValue ("oscPort", 9000), settings.getBoolValue ("oscNetwork", false), settings.getValue ("oscReplyHost", "127.0.0.1"),
                                      settings.getIntValue ("oscReplyPort", 0));
    if (e.isNotEmpty()) toast ("OSC: " + e, true);
    return e;
}

Studio::~Studio()
{
    mcp.reset();
    aiChat.reset();
    aiHub.reset();
    oscControl.reset();
    livePilot.reset();
    stopTimer();
    if (listening)
    {
        listening->stop = true;
        if (listening->thread.joinable()) listening->thread.join();
    }
    audio.stop();
    audio.setDecks (nullptr);
    engine.setInputSink (nullptr);
    closeAllEditors();
    doc.removeListener (this);
    library.removeListener (this);
    engine.assets.onLoaded = nullptr;
    engine.builder.onDeviceRemoved = nullptr;
}

Target Studio::touchedTarget (Id device) const
{
    if (lastTouch.device == device && lastTouch.param >= 0) return { Target::Kind::device, device, lastTouch.param };
    return {};
}

Studio::AutomateStatus Studio::automateStatus (Id device) const
{
    AutomateStatus s;
    s.possible = touchedTarget (device).kind != Target::Kind::none;
    s.text = s.possible ? "Automate " + lastTouch.name : juce::String ("Move a control, then automate it here");
    if (auto* m = doc.get().device (device)) s.bypassed = m->bypass;
    return s;
}

void Studio::restartPlugin (Id id)
{
    closeEditor (id);
    // the song's own copy of the settings is the newest there is, unless the plug-in never got that far
    if (const auto* m = doc.get().device (id); m != nullptr && m->state) keptStates.erase (id);
    reportedCrash.erase (id);
    restarted[id] = juce::Time::getMillisecondCounter();
    touches.erase (id);
    engine.builder.retryPlugin (id);
    syncEngine();
    changed();
}

void Studio::syncEngine()
{
    if (exporting) return;
    engine.sync (doc.get());
    for (Id id : armed)
        if (auto* rt = engine.builder.lane (id)) rt->armed = true;
    engine.setFocus (channel);
}

void Studio::projectChanged()
{
    const auto& p = doc.get();
    if (p.channel (channel) == nullptr) channel = p.channels.empty() ? 0 : p.channels[0].id;
    if (! p.pattern (pattern)) pattern = p.patterns.empty() ? 0 : p.patterns[0]->id;
    if (p.track (track) == nullptr) track = 1;
    if (p.lane (lane) == nullptr) lane = p.lanes.empty() ? 0 : p.lanes[0].id;
    std::erase_if (armed, [&p] (Id l) { return p.lane (l) == nullptr; });
    for (auto it = missing.begin(); it != missing.end();)
        if (p.device (it->first) == nullptr)
            it = missing.erase (it);
        else
            ++it;
    syncEngine();
    if (engine.getPatternMode() != 0 && engine.getPatternMode() != pattern) engine.setPatternMode (pattern);
    changed();
}

void Studio::timerCallback()
{
    RemoteInstance::tickAll();
    booth->tick();
    if (exporting) return;
    if (opening != nullptr) stepOpen();
    if (audio.isWaitingForDevice())
    {
        const auto name = audio.waitedForName();
        if (audio.tryWantedDevice()) toast (name + " is back: Loopblade plays through it again");
    }
    engine.pump();
    Notice n;
    while (engine.nextNotice (n)) handleNotice (n);
    for (PlayedNote x; engine.nextPlayed (x);)
    {
        justPlayed.push_back (x);
        // two minutes are enough to remember
        while (justPlayed.size() > 8000 || (justPlayed.size() > 1 && (double) (x.sample - justPlayed.front().sample) > engine.getRate() * 120)) justPlayed.pop_front();
    }
    if (sectionNow.on && engine.isPlaying())
    {
        // a little longer than the section: what was sung arrives late
        const double late = audio.getInputLatency() / engine.getRate() + settings.getDoubleValue ("recordOffsetMs", 0) * 0.001;
        if (engine.getBeat() >= (double) sectionNow.to / kPpq + std::max (0.0, late) * engine.getBpm() / 60 + 0.1)
        {
            stop();
            setRecording (false);
            if (onSectionDone) onSectionDone();
        }
    }
    else if (hearUntil >= 0 && engine.isPlaying() && engine.getBeat() >= hearUntil)
        stop();
    if (listening && listening->done)
    {
        listening->thread.join();
        const auto l = std::move (listening);
        if (! l->stop) writeHeard (*l);
        changed();
    }

    if (syncWanted)
    {
        syncWanted = false;
        syncEngine();
        changed();
    }
    std::vector<Id> toRestart;
    const bool statusDue = ++ticks % 4 == 0;
    engine.builder.forEachDevice (
        [&] (Id id, Device& d)
        {
            auto* p = dynamic_cast<PluginDevice*> (&d);
            if (p == nullptr) return;
            p->serviceReset();
            if (auto* r = p->remote())
            {
                if (r->isDead() && ! p->crashed)
                {
                    p->crashed = true;
                    p->latencyChanged = true;
                }
                if (statusDue && r->isEditorShown())
                {
                    const auto s = automateStatus (id);
                    r->setStatus (s.text, s.possible, s.bypassed);
                }
                if (p->crashed && ! reportedCrash.contains (id))
                {
                    reportedCrash.insert (id);
                    const auto again = restarted.find (id);
                    const bool soon = again != restarted.end() && juce::Time::getMillisecondCounter() - again->second < 60000;
                    // in the shared process the others there went too; Loopblade itself never does
                    const juce::String after = r->isTogether() ? ". The other plug-ins in the shared process went with it, Loopblade did not;"
                                                               : ". Nothing else was affected;";
                    toast (p->plugin().getName() + " " + r->whyDead() + (soon ? " again, so it is switched off. Open it to start it once more" : after + " it is being started again"),
                           true);
                    if (! soon) toRestart.push_back (id);
                }
            }
            if (p->latencyChanged.exchange (false)) syncWanted = true;
            if (p->crashed && reportedCrash.insert (id).second) toast (p->plugin().getName() + " crashed and has been bypassed. Save your work, then replace it.", true);
            const auto t = p->touchCount.load();
            if (touches[id] != t)
            {
                touches[id] = t;
                const int k = p->lastTouched;
                if (auto* par = p->plugin().getParameters()[k]) lastTouch = { id, k, par->getName (40) };
            }
        });
    for (Id id : toRestart) restartPlugin (id);
    const auto ms = juce::Time::getMillisecondCounter();
    if (ms - lastAutosave > (juce::uint32) (juce::jlimit (10.0, 600.0, settings.getDoubleValue ("autosave", 30)) * 1000))
    {
        lastAutosave = ms;
        if (doc.isDirty() && autosavedRevision != doc.getRevision())
        {
            autosavedRevision = doc.getRevision();
            gatherStates (engine.isPlaying());
            recovery.save (doc.get(), doc.getFile());
            recovery.saveHistory (doc);      // so undo still works after a crash
        }
    }
    if (gatherDue && ! engine.isPlaying())
    {
        gatherStates();
        if (doc.isDirty()) recovery.save (doc.get(), doc.getFile());
    }
    surfaces.tick();
    if (ticks % 30 == 0) measure();
    listeners.call (&Watcher::studioTick);
}

void Studio::measure()
{
    // the plug-ins in processes of their own: their memory counts too
    std::set<juce::uint32> pids;
    engine.builder.forEachDevice (
        [&pids] (Id, Device& d)
        {
            if (auto* p = dynamic_cast<PluginDevice*> (&d))
                if (auto* r = p->remote(); r != nullptr && ! r->isDead() && r->processId() != 0) pids.insert (r->processId());
        });
    double plugins = 0;
    for (auto pid : pids) plugins += (double) perf::memoryOf (pid) / (1024.0 * 1024.0);
    int cardDropouts = -1;
    if (auto* d = audio.devices.getCurrentAudioDevice(); d != nullptr && d->isOpen()) cardDropouts = d->getXRunCount();
    const int dropped = engine.getLateBlocks();
    perfMonitor.second (juce::Time::getMillisecondCounterHiRes() * 0.001, engine.getCpu(), engine.takeWorstLoad(), dropped, cardDropouts,
                        (double) perf::memoryOf() / (1024.0 * 1024.0), plugins);
    // into the log: when the sound broke up (once a minute at most), and when the windows froze
    const auto now = juce::Time::getMillisecondCounter();
    if (dropped > droppedBefore && now - lastDropNote > 60000)
    {
        crash::note ("The sound dropped out " + juce::String (dropped - droppedBefore) + (dropped - droppedBefore == 1 ? " time" : " times") + " (CPU " +
                     juce::String (juce::roundToInt (engine.getCpu() * 100)) + "%)");
        droppedBefore = dropped;
        lastDropNote = now;
    }
    const auto& n = perfMonitor.numbers();
    if (n.longestStallMs > 1000 && n.longestStallMs > longestNoted)
    {
        crash::note ("The windows froze for " + juce::String (n.longestStallMs / 1000, 1) + " s");
        longestNoted = n.longestStallMs;
    }
    if (! libraryChecked && ! library.isScanning())
    {
        libraryChecked = true;
        if (perf::hasStarted()) crash::note ("Plug-ins checked " + juce::String (perf::sinceProcessStart(), 1) + " s after starting");
    }
    crash::keepWatching();
}

void Studio::handleNotice (const Notice& n)
{
    sessionCapture.notice (n);
    if (n.kind == Notice::Kind::noteOn || n.kind == Notice::Kind::noteOff) noteCapture.notice (n);
    if (n.kind == Notice::Kind::controller) controllerMoved (n.a, n.value);
    if (n.kind == Notice::Kind::songStopped)
    {
        if (sessionCapture.isActive()) recordSession (false);
        // the end of what played before may be told only after a new recording has begun
        if (recording && ! sectionNow.on && ! engine.isPlaying() && ! engine.isCountingIn()) setRecording (false);
    }
}

bool Studio::hasBinding (int cc) const
{
    const auto& b = doc.get().bindings;
    return std::any_of (b.begin(), b.end(), [cc] (auto& x) { return x.cc == cc; });
}

// A knob of any keyboard: the control being learned, a knob taught before, or else the first eight knobs as macros
void Studio::controllerMoved (int cc, float value)
{
    if (isLearning())
    {
        const auto t = learning;
        learning = {};
        doc.edit ("Learn knob",
                  [&] (Project& p)
                  {
                      std::erase_if (p.bindings, [&] (auto& b) { return b.cc == cc || b.target == t; });
                      p.bindings.push_back ({ cc, t });
                  });
        toast ("Knob " + juce::String (cc) + " now moves " + targetName (t));
        return;
    }
    for (auto& b : doc.get().bindings)
        if (b.cc == cc)
        {
            setTarget (b.target, value, true);
            return;
        }
    for (int i = 0; i < 8; ++i)
        if (kMiniLabKnobs[i] == cc)
        {
            macroKnob (i, value);
            return;
        }
}

void Studio::macroKnob (int i, float value)
{
    if (i < 0 || i >= 8) return;
    const auto& p = doc.get();
    // a rack on the selected channel's track, or on the selected track: its eight macros
    for (const Id tid : { selectedChannel() != nullptr ? selectedChannel()->track : Id (0), track })
        if (const auto* t = p.track (tid))
            for (auto& d : t->fx)
                if (d.kind == DeviceKind::rack)
                {
                    setTarget ({ Target::Kind::device, d.id, i }, value, true);
                    return;
                }
    // otherwise the main controls of the selected instrument
    if (auto* c = selectedChannel())
    {
        if (c->inst.kind == DeviceKind::plugin)
        {
            const auto useful = usefulParams (c->inst.id);
            if (i < (int) useful.size()) setTarget ({ Target::Kind::device, c->inst.id, useful[(size_t) i].first }, value, true);
        }
        else if (i < (int) c->inst.params.size())
            setTarget ({ Target::Kind::device, c->inst.id, i }, value, true);
    }
}

// ================================================================ selection
void Studio::selectChannel (Id id)
{
    if (doc.get().channel (id) == nullptr) return;
    channel = id;
    engine.setFocus (id);
    changed();
}

void Studio::selectPattern (Id id)
{
    if (! doc.get().pattern (id)) return;
    pattern = id;
    if (! isSongMode()) engine.setPatternMode (id);
    changed();
}

void Studio::selectTrack (Id id)
{
    if (doc.get().track (id) == nullptr) return;
    track = id;
    changed();
}

// ================================================================ plug-ins
Id Studio::addPlugin (const PluginRef& r)
{
    if (! r.instrument) return addEffect (track, r);
    Id dev = 0, ch = 0;
    doc.edit ("Add " + r.name,
              [&] (Project& p)
              {
                  auto& c = p.addPluginChannel (r);
                  ch = c.id;
                  dev = c.inst.id;
              });
    selectChannel (ch);
    if (auto* c = selectedChannel()) selectTrack (c->track);
    if (missing.contains (dev)) return dev;
    toast (r.name + " is ready: play your keyboard, or click steps");
    openEditor (dev);
    return dev;
}

Id Studio::addEffect (Id t, const PluginRef& r)
{
    Id dev = 0;
    doc.edit ("Add " + r.name,
              [&] (Project& p)
              {
                  auto* tr = p.track (t);
                  if (tr == nullptr || tr->fx.size() >= (size_t) kMaxFx) return;
                  auto d = p.makeDevice (DeviceKind::plugin);
                  d.plugin = r;
                  dev = d.id;
                  tr->fx.push_back (d);
              });
    if (dev != 0 && ! missing.contains (dev))
    {
        toast (r.name + " added to " + doc.get().track (t)->name);
        openEditor (dev);
    }
    return dev;
}

Id Studio::addEffect (Id t, DeviceKind k)
{
    Id dev = 0;
    doc.edit (juce::String ("Add ") + kindInfo (k).name,
              [&] (Project& p)
              {
                  auto* tr = p.track (t);
                  if (tr == nullptr || tr->fx.size() >= (size_t) kMaxFx) return;
                  const auto d = p.makeDevice (k);
                  dev = d.id;
                  tr->fx.push_back (d);
              });
    return dev;
}

Project Studio::homebrewSong() const
{
    Project p = Project::blank();
    p.title = "Homebrew starter";
    p.bpm = 128;
    const auto ref = [this] (const char* name) -> PluginRef
    {
        for (auto& e : library.entries())
            if (! e.hidden && e.desc.name.equalsIgnoreCase (name)) return e.ref();
        return {};
    };
    // one pattern for each instrument, so they can be launched apart
    const Id first = p.patterns[0]->id;
    size_t row = 0;
    const auto add = [&] (const char* name, std::initializer_list<int> steps, int key, int length, float gain)
    {
        const auto r = ref (name);
        if (r.identifier.isEmpty() || ! r.instrument) return;
        auto& c = p.addPluginChannel (r);
        const Id id = c.id;
        c.rootKey = key;
        c.gain = gain;
        const Id pat = row == 0 ? first : p.addPattern (name).id;
        auto* q = p.editPattern (pat);
        q->name = name;
        for (int s : steps) q->notes[id].push_back ({ s * kStep, length * kStep, key, 0.85f });
        sortNotes (q->notes[id]);
        if (row >= p.lanes.size()) p.addLane (name);
        auto& l = p.lanes[row];
        l.name = name;
        auto clip = p.makePatternClip (pat, 0);
        clip.length = kPpq * 32;
        l.clips.push_back (clip);
        for (size_t s = row; s < l.slots.size(); ++s) l.slots[s] = p.makePatternClip (pat, 0);
        ++row;
    };
    add ("PUNCH-12", { 0, 4, 8, 12 }, 36, 1, 0.7f);
    add ("BEAT-8", { 2, 6, 10, 14 }, 36, 1, 0.5f);
    add ("AC3D", { 0, 3, 6, 10, 13 }, 36, 1, 0.5f);
    add ("SCRAPCAT", { 0, 8 }, 60, 6, 0.45f);
    add ("GRAIN-6", { 4, 12 }, 60, 3, 0.4f);
    if (const auto r = ref ("VOICE-4"); r.identifier.isNotEmpty())
    {
        // an effect for singing: record on this lane
        const Id voice = p.addTrack ("Voice").id;
        auto d = p.makeDevice (DeviceKind::plugin);
        d.plugin = r;
        p.track (voice)->fx.push_back (d);
        auto& l = p.lanes[std::min (row, p.lanes.size() - 1)];
        l.name = "Voice (R to sing)";
        l.track = voice;
    }
    if (const auto r = ref ("TRIVET"); r.identifier.isNotEmpty())
    {
        auto d = p.makeDevice (DeviceKind::plugin);
        d.plugin = r;
        p.tracks[0].fx.insert (p.tracks[0].fx.begin(), d);
    }
    p.loopEnd = kPpq * 32;
    validate (p);
    return p;
}

Id Studio::addInstrument (DeviceKind k)
{
    Id ch = 0;
    doc.edit (juce::String ("Add ") + kindInfo (k).name,
              [&] (Project& p)
              {
                  const Id t = p.addTrack (kindInfo (k).name).id;
                  auto& c = p.addChannel (k, kindInfo (k).name);
                  c.track = t;
                  ch = c.id;
              });
    selectChannel (ch);
    return ch;
}

void Studio::replaceInstrument (Id ch, const PluginRef& r)
{
    Id dev = 0;
    doc.edit ("Replace with " + r.name,
              [&] (Project& p)
              {
                  auto* c = p.channel (ch);
                  if (c == nullptr) return;
                  c->inst = p.makeDevice (DeviceKind::plugin);
                  c->inst.plugin = r;
                  c->name = r.name;
                  dev = c->inst.id;
              });
    if (dev != 0 && ! missing.contains (dev)) openEditor (dev);
}

void Studio::removeDevice (Id id)
{
    closeEditor (id);
    gatherStates();      // so that undo brings a plug-in back as it was
    doc.edit ("Remove device",
              [id] (Project& p)
              {
                  for (auto& t : p.tracks) std::erase_if (t.fx, [id] (auto& d) { return d.id == id; });
              });
}

PluginDevice* Studio::pluginDevice (Id id) const
{
    return dynamic_cast<PluginDevice*> (engine.builder.device (id));
}

juce::String Studio::missingReason (Id id) const
{
    auto it = missing.find (id);
    return it == missing.end() ? juce::String() : it->second;
}

void Studio::openEditor (Id id)
{
    if (frozenDevices (doc.get()).contains (id))
    {
        // it rests, and in a song that was opened frozen it is not even loaded
        const auto* m = doc.get().device (id);
        toast ((m != nullptr && m->plugin.name.isNotEmpty() ? m->plugin.name : juce::String ("This")) + " is frozen. Unfreeze its track to change it");
        return;
    }
    for (auto& w : windows)
        if (w->device == id)
        {
            w->toFront (true);
            return;
        }
    auto* d = pluginDevice (id);
    if (d != nullptr && d->crashed && d->remote() != nullptr)
    {
        restartPlugin (id);
        d = pluginDevice (id);
    }
    if (d == nullptr || d->crashed) return;
    if (auto* r = d->remote())
    {
        // its window belongs to its own process too
        r->onAutomate = [this, id] { automate (touchedTarget (id)); };
        r->onLearn = [this, id] { learn (touchedTarget (id)); };
        r->onBypass = [this, id] (bool on)
        {
            doc.edit ("Bypass",
                      [=] (Project& p)
                      {
                          if (auto* m = p.device (id)) m->bypass = on;
                      });
        };
        r->onEditorMoved = [this, id] (int x, int y) { rememberEditor (id, juce::Point<int> (x, y), std::nullopt); };
        r->onPinned = [this, id] (bool on) { rememberEditor (id, std::nullopt, on); };
        const auto place = editorPlace (id);
        r->showEditor (place.x, place.y, place.placed, place.pinned);
        return;
    }
    // an editor that takes the program down should be skipped next time
    const auto marker = dataFolder.getChildFile ("opening.txt");
    marker.replaceWithText (doc.get().device (id) != nullptr ? doc.get().device (id)->plugin.identifier : juce::String());
    windows.push_back (std::make_unique<PluginWindow> (*this, id, *d));
    marker.deleteFile();
}

float Studio::deviceLoad (Id id) const
{
    if (auto* d = engine.builder.device (id)) return d->load.load (std::memory_order_relaxed);
    return 0;
}

float Studio::trackLoad (Id which) const
{
    const auto& p = doc.get();
    float sum = 0;
    if (auto* t = p.track (which))
        for (auto& d : t->fx) sum += deviceLoad (d.id);
    for (auto& c : p.channels)
        if (c.track == which) sum += deviceLoad (c.inst.id);
    return sum;
}

EditorPlace Studio::editorPlace (Id id) const
{
    const auto& e = doc.get().editors;
    const auto it = e.find (id);
    return it != e.end() ? it->second : EditorPlace {};
}

void Studio::rememberEditor (Id id, std::optional<juce::Point<int>> at, std::optional<bool> pinned)
{
    if (doc.get().device (id) == nullptr) return;
    // not an edit: moving a window is not something to undo, but it is kept when the song is saved
    doc.amend (
        [&] (Project& p)
        {
            auto& e = p.editors[id];
            if (at)
            {
                e.x = at->x;
                e.y = at->y;
                e.placed = true;
            }
            if (pinned) e.pinned = *pinned;
        });
}

void Studio::closeEditor (Id id)
{
    std::erase_if (windows, [id] (auto& w) { return w->device == id; });
    if (auto* d = pluginDevice (id); d != nullptr && d->remote() != nullptr && d->remote()->isEditorShown()) d->remote()->hideEditor();
}

void Studio::closeAllEditors()
{
    windows.clear();
    engine.builder.forEachDevice (
        [] (Id, Device& d)
        {
            if (auto* p = dynamic_cast<PluginDevice*> (&d); p != nullptr && p->remote() != nullptr && p->remote()->isEditorShown()) p->remote()->hideEditor();
        });
}

void Studio::gatherStates (bool onlyTouched)
{
    gatherDue = onlyTouched;
    std::map<Id, Blob> states;
    engine.builder.forEachDevice (
        [&] (Id id, Device& d)
        {
            auto* p = dynamic_cast<PluginDevice*> (&d);
            if (p == nullptr) return;
            const auto now_ = p->touchCount.load();
            if (onlyTouched && p->gathered && p->gatheredAt == now_) return;
            if (auto s = p->state())
            {
                states[id] = s;
                p->gathered = true;
                p->gatheredAt = now_;
            }
        });
    doc.amend (
        [&] (Project& p)
        {
            p.forEachDevice (
                [&] (DeviceModel& d)
                {
                    if (auto it = states.find (d.id); it != states.end()) d.state = it->second;
                });
        });
}

std::vector<std::pair<int, juce::String>> Studio::usefulParams (Id device) const
{
    std::vector<std::pair<int, juce::String>> out;
    if (auto* d = pluginDevice (device))
    {
        const auto& ps = d->plugin().getParameters();
        for (int i = 0; i < ps.size(); ++i)
        {
            const auto name = ps[i]->getName (40);
            // the VST3 wrapper adds 128 controllers for each of 16 MIDI channels
            if (name.startsWith ("MIDI CC ") || ! ps[i]->isAutomatable()) continue;
            out.emplace_back (i, name);
            if (out.size() > 3000) break;
        }
    }
    else if (auto* m = doc.get().device (device))
    {
        const auto& info = kindInfo (m->kind).params;
        for (size_t i = 0; i < info.size(); ++i) out.emplace_back ((int) i, m->kind == DeviceKind::core ? coreParamName (*m, (int) i) : juce::String (info[i].name));
    }
    return out;
}

// ================================================================ targets
juce::String Studio::targetName (const Target& t) const
{
    const auto& p = doc.get();
    switch (t.kind)
    {
        case Target::Kind::tempo: return "Tempo";
        case Target::Kind::clipGain: return "Clip gain";
        case Target::Kind::trackGain: return (p.track (t.id) != nullptr ? p.track (t.id)->name : juce::String()) + " volume";
        case Target::Kind::trackPan: return (p.track (t.id) != nullptr ? p.track (t.id)->name : juce::String()) + " pan";
        case Target::Kind::channelGain: return (p.channel (t.id) != nullptr ? p.channel (t.id)->name : juce::String()) + " volume";
        case Target::Kind::channelPan: return (p.channel (t.id) != nullptr ? p.channel (t.id)->name : juce::String()) + " pan";
        case Target::Kind::device:
            if (auto* d = p.device (t.id))
            {
                juce::String name = "parameter " + juce::String (t.param);
                if (auto* pd = pluginDevice (t.id))
                {
                    if (auto* par = pd->plugin().getParameters()[t.param]) name = par->getName (40);
                }
                else if (d->kind == DeviceKind::core)
                    name = coreParamName (*d, t.param);
                else if (t.param < (int) kindInfo (d->kind).params.size())
                    name = kindInfo (d->kind).params[(size_t) t.param].name;
                return d->label() + ": " + name;
            }
            break;
        case Target::Kind::none: break;
    }
    return "Nothing";
}

float Studio::targetValue (const Target& t) const
{
    const auto& p = doc.get();
    switch (t.kind)
    {
        case Target::Kind::tempo: return bpmToNorm (p.bpm);
        case Target::Kind::clipGain: return gainToFader (1);      // as loud as it was recorded
        case Target::Kind::trackGain: return p.track (t.id) != nullptr ? gainToFader (p.track (t.id)->gain) : 0;
        case Target::Kind::trackPan: return p.track (t.id) != nullptr ? p.track (t.id)->pan * 0.5f + 0.5f : 0.5f;
        case Target::Kind::channelGain: return p.channel (t.id) != nullptr ? gainToFader (p.channel (t.id)->gain) : 0;
        case Target::Kind::channelPan: return p.channel (t.id) != nullptr ? p.channel (t.id)->pan * 0.5f + 0.5f : 0.5f;
        case Target::Kind::device:
            if (auto* d = pluginDevice (t.id))
            {
                if (auto* par = d->plugin().getParameters()[t.param]) return par->getValue();
            }
            else if (auto* m = p.device (t.id); m != nullptr && t.param < (int) m->params.size())
                return kindInfo (m->kind).params[(size_t) t.param].toNorm (m->params[(size_t) t.param]);
            break;
        case Target::Kind::none: break;
    }
    return 0.5f;
}

void Studio::setAutoWrite (bool on)
{
    autoWrite = on;
    lastWrite = {};
    changed();
}

bool Studio::writesNow() const
{
    return autoWrite && engine.isPlaying() && isSongMode() && ! juce::ModifierKeys::currentModifiers.isShiftDown();
}

// One moment of a control moved by hand, into its automation clip (made when there is none), replacing what the
// automation said between the last moment of this pass and now.
void Studio::writeInto (Project& p, const Target& t, float v, float before)
{
    if (t.kind == Target::Kind::none || t.kind == Target::Kind::tempo || t.kind == Target::Kind::clipGain) return;
    const Tick at = std::max<Tick> (0, (Tick) std::llround (engine.getBeat() * kPpq));
    Clip* c = nullptr;
    for (auto& l : p.lanes)
        for (auto& x : l.clips)
            if (x.type == ClipType::automation && ! x.mute && x.target == t && x.start <= at && x.start + x.length >= at) c = &x;
    if (c == nullptr)
    {
        const auto name = targetName (t);
        auto& l = p.addLane (name.substring (0, 40));
        Clip a;
        a.id = p.newId();
        a.type = ClipType::automation;
        a.name = name.substring (0, 60);
        a.length = std::max ({ p.songLength(), at + p.barLength() * 4, p.barLength() * 4 });
        a.target = t;
        a.points = { { 0, before, 0 } };      // as it was until now
        l.clips.push_back (a);
        c = &l.clips.back();
        lastWrite = {};
    }
    const Tick local = at - c->start + c->offset;
    const bool going = lastWrite.target == t && lastWrite.at >= 0 && local >= lastWrite.at && local - lastWrite.at < kPpq * 2;
    if (going && local - lastWrite.at < 8 && std::abs (v - lastWrite.value) < 0.002f) return;      // nothing worth a point
    const Tick from = going ? lastWrite.at : local;
    auto& pts = c->points;
    std::erase_if (pts, [&] (const Point& q) { return (q.at > from && q.at <= local) || q.at == local; });
    const auto it = std::upper_bound (pts.begin(), pts.end(), local, [] (Tick a, const Point& q) { return a < q.at; });
    pts.insert (it, { local, v, 0 });
    lastWrite = { t, local, v };
}

void Studio::setTarget (const Target& t, float v, bool undoable)
{
    const bool write = undoable && writesNow();
    if (t.kind == Target::Kind::device)
        if (auto* d = pluginDevice (t.id))
        {
            const float before = targetValue (t);
            if (auto* par = d->plugin().getParameters()[t.param]) par->setValueNotifyingHost (v);
            if (write) doc.edit ("Write " + targetName (t), [&] (Project& p) { writeInto (p, t, v, before); }, "write" + juce::String (t.id) + "/" + juce::String (t.param));
            return;
        }
    const float before = write ? targetValue (t) : 0.0f;
    const auto change = [&] (Project& p)
    {
        switch (t.kind)
        {
            case Target::Kind::tempo: p.bpm = std::round (normToBpm (v)); break;
            case Target::Kind::trackGain:
                if (auto* x = p.track (t.id)) x->gain = faderToGain (v);
                break;
            case Target::Kind::trackPan:
                if (auto* x = p.track (t.id)) x->pan = v * 2 - 1;
                break;
            case Target::Kind::channelGain:
                if (auto* x = p.channel (t.id)) x->gain = faderToGain (v);
                break;
            case Target::Kind::channelPan:
                if (auto* x = p.channel (t.id)) x->pan = v * 2 - 1;
                break;
            case Target::Kind::device:
                if (auto* m = p.device (t.id); m != nullptr && t.param >= 0 && t.param < (int) m->params.size())
                    m->params[(size_t) t.param] = kindInfo (m->kind).params[(size_t) t.param].fromNorm (v);
                break;
            case Target::Kind::clipGain:      // only drawn in its clip's envelope
            case Target::Kind::none: break;
        }
        if (write) writeInto (p, t, v, before);
    };
    if (undoable)
        doc.edit ("Adjust " + targetName (t), change, "target" + juce::String ((int) t.kind) + "/" + juce::String (t.id) + "/" + juce::String (t.param));
    else
        doc.amend (change);
}

// The last phrase: what was played since the last long silence.
int Studio::notesToCatch() const
{
    int n = 0;
    for (size_t i = justPlayed.size(); i-- > 0;)
    {
        n += justPlayed[i].velocity > 0;
        if (i > 0 && (double) (justPlayed[i].sample - justPlayed[i - 1].sample) > engine.getRate() * 4) break;
    }
    return n;
}

juce::String Studio::catchPlayed()
{
    size_t first = justPlayed.size();
    while (first > 0)
    {
        if (first < justPlayed.size() && (double) (justPlayed[first].sample - justPlayed[first - 1].sample) > engine.getRate() * 4) break;
        --first;
    }
    struct Caught
    {
        Id channel;
        int key;
        float velocity;
        double from, to, beat;      // seconds, and the beat it began on
    };
    std::vector<Caught> notes;
    std::map<std::pair<Id, int>, size_t> open;
    const double rate = engine.getRate();
    const auto& now = doc.get();
    for (size_t i = first; i < justPlayed.size(); ++i)
    {
        const auto& x = justPlayed[i];
        const auto k = std::pair (x.channel, x.key);
        const double at = (double) (x.sample - justPlayed[first].sample) / rate;
        if (x.velocity > 0)
        {
            if (now.channel (x.channel) == nullptr) continue;
            open[k] = notes.size();
            notes.push_back ({ x.channel, x.key, x.velocity, at, -1, x.beat });
        }
        else if (const auto it = open.find (k); it != open.end())
        {
            notes[it->second].to = at;
            open.erase (it);
        }
    }
    if (notes.empty()) return "Nothing was played yet. Play your keyboard, then press Catch";
    const double last = (double) (justPlayed.back().sample - justPlayed[first].sample) / rate;
    for (auto& n : notes)
        if (n.to < 0) n.to = std::max (last, n.from + 0.1);
    const double begin = notes.front().from;
    const bool withSong = notes.front().beat >= 0;
    double bpm = now.bpm;
    // an empty song has no tempo of its own yet: it takes that of what was played
    bool any = false;
    for (auto& p : now.patterns)
        for (auto& [c, l] : p->notes) any = any || ! l.empty();
    for (auto& l : now.lanes) any = any || ! l.clips.empty();
    bool found = false;
    if (! any && ! withSong && notes.size() >= 6)
    {
        double best = 0, bestScore = 1e9;
        for (double b = 70; b < 180; b += 0.5)
        {
            // how far the notes are from sixteenths, against how fine those are
            const double grid = 15 / b;
            double s = 0;
            for (auto& n : notes)
            {
                const double x = (n.from - begin) / grid, d = std::abs (x - std::round (x));
                s += d * d;
            }
            s = s / (double) notes.size() * (1 + 0.15 * std::abs (std::log2 (b / 118)));
            if (s < bestScore)
            {
                bestScore = s;
                best = b;
            }
        }
        if (bestScore < 0.035)
        {
            bpm = best;
            found = true;
        }
    }
    const double quantise = settings.getDoubleValue ("recordQuantise", 0.25);
    const double bar = now.beatsPerBar;
    const double shift = withSong ? std::fmod (notes.front().beat, bar) : 0;
    double end = 0;
    for (auto& n : notes) end = std::max (end, shift + (n.from - begin) * bpm / 60 + 0.25);
    int bars = 1;
    while (bars < 64 && bars * bar < end - 0.26) bars *= 2;
    const double length = bars * bar;
    Id id = 0;
    doc.edit ("Catch what was played",
              [&] (Project& p)
              {
                  if (found) p.bpm = bpm;
                  auto& x = p.addPattern ("Caught " + juce::Time::getCurrentTime().formatted ("%H.%M"));
                  id = x.id;
                  x.length = (Tick) std::llround (length * kPpq);
                  for (auto& n : notes)
                  {
                      double at = shift + (n.from - begin) * bpm / 60;
                      if (quantise > 0) at = std::round (at / quantise) * quantise;
                      if (at >= length) continue;
                      const double len = std::min (length - at, std::max (0.06, (n.to - n.from) * bpm / 60));
                      x.notes[n.channel].push_back (
                          { (Tick) std::llround (at * kPpq), std::max<Tick> (30, (Tick) std::llround (len * kPpq)), n.key, juce::jlimit (0.01f, 1.0f, n.velocity) });
                  }
                  for (auto& [c, l] : x.notes) sortNotes (l);
              });
    selectPattern (id);
    justPlayed.clear();
    toast (juce::String ((int) notes.size()) + (notes.size() == 1 ? " note" : " notes") + " caught, in a pattern of " + juce::String (bars) + (bars == 1 ? " bar" : " bars") +
           (found ? ". The song is at " + juce::String (bpm, 1) + " BPM now" : juce::String()));
    return {};
}

void Studio::setSongKey (int key, bool minor)
{
    key = key < 0 || key > 11 ? -1 : key;
    if (doc.get().key == key && (key < 0 || doc.get().minor == minor)) return;
    doc.edit ("Key of the song",
              [&] (Project& p)
              {
                  p.key = key;
                  p.minor = minor;
                  if (key < 0) return;
                  for (auto& t : p.tracks)
                      for (auto& d : t.fx)
                          if (d.kind == DeviceKind::tune && d.params.size() > kTuneScale)
                          {
                              d.params[kTuneKey] = (float) key;
                              // a scale that was chosen on purpose stays, when it is of the same kind
                              const int s = (int) d.params[kTuneScale];
                              const bool minorish = s == 1 || s == 4 || s == 5 || s == 6;
                              if (s == 2 || minorish != minor) d.params[kTuneScale] = minor ? 1.0f : 0.0f;
                          }
              });
    if (key < 0) return;
    // the plug-ins of the song: SCRAPCAT, VOICE-4 and any other that has a Key
    const auto& p = doc.get();
    for (auto& c : p.channels)
        if (auto* pd = pluginDevice (c.inst.id)) keyToPlugin (pd->plugin(), key, minor);
    for (auto& t : p.tracks)
        for (auto& d : t.fx)
            if (auto* pd = pluginDevice (d.id)) keyToPlugin (pd->plugin(), key, minor);
}

juce::String Studio::songKeyText() const
{
    const auto& p = doc.get();
    return p.key < 0 ? juce::String() : noteName (p.key) + (p.minor ? " minor" : " major");
}

void Studio::automate (const Target& t)
{
    if (t.kind == Target::Kind::none) return;
    const auto name = targetName (t);
    const float v = targetValue (t);
    Id made = 0;
    doc.edit ("Automate " + name,
              [&] (Project& p)
              {
                  auto& l = p.addLane (name.substring (0, 40));
                  Clip c;
                  c.id = p.newId();
                  c.type = ClipType::automation;
                  c.name = name.substring (0, 60);
                  c.length = std::max<Tick> (p.songLength(), p.barLength() * 4);
                  c.target = t;
                  c.points = { { 0, v, 0 }, { c.length, v, 0 } };
                  made = c.id;
                  l.clips.push_back (c);
              });
    toast ("Automation clip for " + name + " is at the bottom of the playlist");
}

// ---------------------------------------------------------------- Motion
std::vector<motion::Control> Studio::deviceControls (Id device) const
{
    std::vector<motion::Control> out;
    const auto& p = doc.get();
    const auto* d = p.device (device);
    if (d == nullptr) return out;
    const auto label = d->label();
    const Target base { Target::Kind::device, device, 0 };
    if (auto* pd = pluginDevice (device))
    {
        const auto& params = pd->plugin().getParameters();
        // switches and lists are left alone; a plug-in with thousands of controls offers its first six hundred
        for (int i = 0; i < std::min (params.size(), 600); ++i)
        {
            auto* par = params[i];
            if (par == nullptr || ! par->isAutomatable() || par->isBoolean() || (par->isDiscrete() && par->getNumSteps() <= 12)) continue;
            const auto name = par->getName (40);
            if (motion::unsafe (name)) continue;
            auto t = base;
            t.param = i;
            out.push_back (motion::control (t, name, label, par->getValue()));
        }
        return out;
    }
    const auto& info = kindInfo (d->kind).params;
    for (size_t i = 0; i < std::min (info.size(), d->params.size()); ++i)
    {
        const auto& pi = info[i];
        if (pi.curve == ParamInfo::Curve::choice || pi.curve == ParamInfo::Curve::toggle || motion::unsafe (pi.name)) continue;
        auto t = base;
        t.param = (int) i;
        out.push_back (motion::control (t, pi.name, label, pi.toNorm (d->params[i])));
    }
    return out;
}

std::vector<motion::Control> Studio::motionControls (Id trackId) const
{
    std::vector<motion::Control> out;
    const auto& p = doc.get();
    const auto* t = p.track (trackId);
    if (t == nullptr) return out;
    out.push_back (motion::control ({ Target::Kind::trackGain, trackId, 0 }, "Volume", t->name, gainToFader (t->gain)));
    out.push_back (motion::control ({ Target::Kind::trackPan, trackId, 0 }, "Pan", t->name, t->pan * 0.5f + 0.5f));
    for (auto& c : p.channels)
        if (c.track == trackId)
            for (auto& x : deviceControls (c.inst.id)) out.push_back (x);
    for (auto& d : t->fx)
        for (auto& x : deviceControls (d.id)) out.push_back (x);
    return out;
}

std::pair<Tick, Tick> Studio::motionSpan (int bars) const
{
    const auto& p = doc.get();
    const Tick bar = p.barLength();
    if (bars == 0 || (bars < 0 && p.loop)) return { p.loopStart, std::max (p.loopStart + bar, p.loopEnd) };
    const Tick at = (Tick) std::floor (std::max (0.0, engine.getBeat()) * kPpq / (double) bar) * bar;
    return { at, at + bar * (bars < 0 ? 8 : bars) };
}

void Studio::applyMotion (const juce::String& what, std::vector<motion::Move> moves, Tick from, Tick to)
{
    if (moves.empty())
    {
        toast ("There is nothing on this track for " + what + " to move", true);
        return;
    }
    for (auto& m : moves) m.name = targetName (m.target);
    doc.edit ("Motion: " + what,
              [&] (Project& p)
              {
                  for (auto& m : moves) motion::place (p, m, from, to);
              });
    const Tick bar = std::max<Tick> (1, doc.get().barLength());
    toast (what + ": " + juce::String ((int) moves.size()) + (moves.size() == 1 ? " control moves" : " controls move") + ", bars " + juce::String (from / bar + 1)
           + " to " + juce::String ((to - 1) / bar + 1) + ". One undo takes it back");
}

Id Studio::addModulator (Modulator::Kind k)
{
    Id id = 0;
    doc.edit ("New modulator",
              [&] (Project& p)
              {
                  auto m = newModulator (k, modKindName (k) + " " + juce::String ((int) p.modulators.size() + 1));
                  m.id = id = p.newId();
                  p.modulators.push_back (std::move (m));
              });
    return id;
}

void Studio::modulate (Id modulator, const Target& t)
{
    if (t.kind == Target::Kind::none || t.kind == Target::Kind::tempo) return;
    const float at = targetValue (t);
    juce::String name;
    doc.edit ("Modulate " + targetName (t),
              [&] (Project& p)
              {
                  for (auto& m : p.modulators)
                      if (m.id == modulator && std::none_of (m.routes.begin(), m.routes.end(), [&] (auto& r) { return r.target == t; }))
                      {
                          m.routes.push_back ({ t, 0.3f, at });
                          name = m.name;
                      }
              });
    if (name.isNotEmpty()) toast (name + " moves " + targetName (t) + ". How far: Mixer, Modulation");
}

void Studio::unmodulate (Id modulator, const Target& t)
{
    float base = -1;
    doc.edit ("Stop modulating",
              [&] (Project& p)
              {
                  for (auto& m : p.modulators)
                      if (m.id == modulator)
                          std::erase_if (m.routes,
                                         [&] (auto& r)
                                         {
                                             if (! (r.target == t)) return false;
                                             base = r.base;
                                             return true;
                                         });
              });
    // a plug-in's own control goes back by hand; the built-in ones do so themselves
    if (base >= 0 && t.kind == Target::Kind::device && pluginDevice (t.id) != nullptr) setTarget (t, base, false);
}

void Studio::learn (const Target& t)
{
    learning = t;
    if (isLearning()) toast ("Move a knob on your controller for " + targetName (t));
}

void Studio::letLivePilotIn (bool on)
{
    livePilotError.clear();
    livePilot.reset();
    if (! on) return;
    livePilot = std::make_unique<LivePilotBridge> (*this);
    livePilotError = livePilot->start();
    if (livePilotError.isNotEmpty()) livePilot.reset();
}

juce::String Studio::livePilotStatus() const
{
    if (! livePilot) return livePilotError.isEmpty() ? juce::String ("Off") : livePilotError;
    const int n = livePilot->clients();
    return "Listening on port " + juce::String (LivePilotBridge::kPort) + ", this computer only. " +
           (n == 0 ? juce::String ("Nobody is connected") : juce::String (n) + " connected") + ", " + juce::String (livePilot->answered()) + " commands answered";
}

// ================================================================ transport
void Studio::togglePlay()
{
    if (exporting) return;
    if (engine.isPlaying() || engine.isCountingIn())
        stop();
    else
    {
        if (recording && ! armed.empty()) startAudioTakes();
        const int bars = recording || countsAlways() ? getCountIn() : 0;
        engine.play (bars * doc.get().beatsPerBar);
    }
}

void Studio::setMetronome (bool on)
{
    engine.setMetronome (on);
    settings.setValue ("metronome", on);
    changed();
}

void Studio::setClick (const Engine::Click& c)
{
    engine.setClick (c);
    const auto now = engine.getClick();
    settings.setValue ("clickLevel", (double) now.level);
    settings.setValue ("clickDivision", now.division);
    settings.setValue ("clickSound", now.sound);
    settings.setValue ("clickAccent", now.accent);
    settings.setValue ("clickOnlyRecording", now.onlyRecording);
}

int Studio::getCountIn() const
{
    const int bars = settings.getIntValue ("countIn", 1);
    for (int b : kCounts)
        if (b == bars) return b;
    return 1;
}

void Studio::setCountIn (int bars)
{
    settings.setValue ("countIn", bars);
    changed();
}

void Studio::looperToClip (Id device)
{
    auto* l = dynamic_cast<Looper*> (engine.builder.device (device));
    const auto sound = l != nullptr ? l->copy() : juce::AudioBuffer<float>();
    if (sound.getNumSamples() == 0)
    {
        toast (l != nullptr && l->getSeconds() > 0 ? "Press Play or Stop on the looper first" : "The looper is empty", true);
        return;
    }
    const auto file = projectFolder().getChildFile ("Audio").getNonexistentChildFile ("Loop " + juce::Time::getCurrentTime().formatted ("%H%M%S"), ".wav");
    file.getParentDirectory().createDirectory();
    auto stream = std::make_unique<juce::FileOutputStream> (file);
    std::unique_ptr<juce::AudioFormatWriter> w (stream->openedOk() ? juce::WavAudioFormat().createWriterFor (stream.get(), engine.getRate(), 2, 24, {}, 0) : nullptr);
    if (w == nullptr)
    {
        toast ("The loop could not be written to " + file.getFullPathName(), true);
        return;
    }
    juce::ignoreUnused (stream.release());      // the writer owns it now
    const bool good = w->writeFromAudioSampleBuffer (sound, 0, sound.getNumSamples());
    w.reset();
    if (! good)
    {
        toast ("The disk is full or not writable", true);
        return;
    }
    const double seconds = sound.getNumSamples() / engine.getRate();
    doc.edit ("Loop to playlist",
              [&] (Project& p)
              {
                  const double beats = seconds * p.bpm / 60;
                  Clip c;
                  c.id = p.newId();
                  c.type = ClipType::audio;
                  c.name = file.getFileNameWithoutExtension();
                  c.start = (Tick) std::llround (std::floor (engine.getBeat() / p.beatsPerBar) * (double) p.barLength());
                  c.length = std::max<Tick> (kStep, (Tick) std::llround (beats * kPpq));
                  c.audio.file = file.getFullPathName();
                  c.audio.warp = true;
                  c.audio.markers = { { 0, 0 }, { beats, seconds } };
                  clip = c.id;
                  // the first lane with room
                  for (auto& x : p.lanes)
                  {
                      bool room = true;
                      for (auto& o : x.clips) room = room && (o.start >= c.start + c.length || o.start + o.length <= c.start);
                      if (! room) continue;
                      x.clips.push_back (c);
                      return;
                  }
                  p.addLane ("Loops").clips.push_back (c);
              });
    toast ("The loop is in the playlist");
}

// ================================================================ the sample library
void Studio::rescanSamples()
{
    auto own = juce::StringArray::fromLines (settings.getValue ("sampleFolders"));
    own.removeEmptyStrings();
    samples.rescan (
        [own, out = leftOutSampleFolders()]
        {
            auto v = usualSampleFolders();
            for (auto& p : own)
                if (juce::File::isAbsolutePath (p)) v.push_back ({ juce::File (p).getFileName(), juce::File (p) });
            std::erase_if (v, [&] (auto& f) { return out.contains (f.folder.getFullPathName(), true); });
            return v;
        });
}

void Studio::addSampleFolder (const juce::File& f)
{
    auto own = juce::StringArray::fromLines (settings.getValue ("sampleFolders"));
    own.removeEmptyStrings();
    own.addIfNotAlreadyThere (f.getFullPathName());
    settings.setValue ("sampleFolders", own.joinIntoString ("\n"));
    rescanSamples();
}

juce::StringArray Studio::leftOutSampleFolders() const
{
    auto a = juce::StringArray::fromLines (settings.getValue ("leftOutSampleFolders"));
    a.removeEmptyStrings();
    return a;
}

void Studio::setLeftOutSampleFolders (const juce::StringArray& a)
{
    settings.setValue ("leftOutSampleFolders", a.joinIntoString ("\n"));
    rescanSamples();
}

// ================================================================ audio to notes
namespace
{
AudioPlan mapOf (const Clip& c, double rate)
{
    // times only: frames are at the given rate
    AudioPlan m;
    auto a = std::make_shared<AudioAsset>();
    a->rate = rate;
    m.asset = a;
    m.warp = c.audio.warp && c.audio.markers.size() >= 2;
    m.pitch = m.warp ? 1 : std::exp2 (c.audio.semitones / 12.0);
    for (auto& k : c.audio.markers) m.markers.push_back ({ k.beat, k.seconds * rate });
    return m;
}

// The clip beat where a moment of the file is heard.
double beatOf (const AudioPlan& m, double seconds, double bpm)
{
    double lo = -20000, hi = 60000;
    for (int i = 0; i < 80; ++i)
    {
        const double mid = (lo + hi) / 2;
        (m.frameAt (mid, bpm) < seconds ? lo : hi) = mid;
    }
    return (lo + hi) / 2;
}
}

void Studio::stopListening()
{
    if (! listening) return;
    listening->stop = true;
    if (listening->thread.joinable()) listening->thread.join();
    listening = nullptr;
    changed();
}

void Studio::toNotes (Id clipId, Listen as, float sensitivity)
{
    const auto* c = doc.get().clip (clipId);
    if (c == nullptr || c->type != ClipType::audio) return;
    if (listening)
    {
        toast ("Still listening to " + listening->name, true);
        return;
    }
    const juce::File file (juce::File::createFileWithoutCheckingPath (c->audio.file));
    if (! file.existsAsFile())
    {
        toast ("That recording is missing", true);
        return;
    }
    // only what the clip plays
    const double bpm = doc.get().bpm;
    const auto map = mapOf (*c, 1);
    const double b0 = (double) c->offset / kPpq, beats = (double) (c->loopLength > 0 ? std::min (c->loopLength, c->length) : c->length) / kPpq;
    const double whole = engine.assets.facts (c->audio.file).seconds;
    const double a = juce::jlimit (0.0, whole, map.frameAt (b0, bpm)), b = juce::jlimit (0.0, whole, map.frameAt (b0 + beats, bpm));
    constexpr double most = 600;
    listening = std::make_unique<Listening>();
    auto& l = *listening;
    l.name = (c->name.isEmpty() ? file.getFileNameWithoutExtension() : c->name).substring (0, 40);
    l.clip = clipId;
    l.from = std::min (a, b);
    const double to = std::min (std::max (a, b), l.from + most);
    if (std::max (a, b) > to) toast ("Only the first ten minutes are listened to");
    const bool reverse = c->audio.reverse;
    auto format = std::shared_ptr<juce::AudioFormatReader> (engine.assets.formats().createReaderFor (file));
    if (! format || to - l.from < 0.02)
    {
        listening = nullptr;
        toast (format ? "There is too little of it to listen to" : "That recording could not be read", true);
        return;
    }
    Sample said;
    describeSample (said, file.getFileName());
    const auto named = said.hay.find ("chord") != std::string::npos ? SampleKind::keys : said.kind;
    l.thread = std::thread (
        [&l, format, reverse, as, sensitivity, to, whole, named]
        {
            try
            {
                const double rate = format->sampleRate;
                const double first = reverse ? whole - to : l.from;
                const auto start = (juce::int64) (std::max (0.0, first) * rate);
                const int n = (int) std::min<juce::int64> ((juce::int64) ((to - l.from) * rate), format->lengthInSamples - start);
                juce::AudioBuffer<float> audio (2, std::max (0, n));
                audio.clear();
                for (int at = 0; at < n && ! l.stop; at += 1 << 18) format->read (&audio, at, std::min (n - at, 1 << 18), start + at, true, true);
                if (format->numChannels == 1) audio.copyFrom (1, 0, audio, 0, 0, audio.getNumSamples());
                if (reverse) audio.reverse (0, audio.getNumSamples());
                ListenOptions o;
                o.as = as;
                o.sensitivity = sensitivity;
                if (as == Listen::automatic && named != SampleKind::other)
                {
                    // what it is called is worth more than a guess
                    const bool isDrums = named >= SampleKind::kick && named <= SampleKind::drumLoop;
                    const bool one = named == SampleKind::bass || named == SampleKind::vocal;
                    o.as = isDrums ? Listen::drums : one ? Listen::melody : named == SampleKind::keys ? Listen::chords : Listen::automatic;
                    o.notDrums = named != SampleKind::effect;
                }
                o.progress = [&l] (float p)
                {
                    l.progress = p;
                    return ! l.stop;
                };
                if (! l.stop) l.heard = transcribe (audio, rate, o);
            }
            catch (const std::exception& e)
            {
                l.error = e.what();
            }
            l.done = true;
        });
    changed();
}

void Studio::writeHeard (const Listening& l)
{
    const auto* found = doc.get().clip (l.clip);
    if (found == nullptr)
    {
        toast ("The clip was deleted meanwhile, so its notes were dropped", true);
        return;
    }
    const Clip source = *found;
    if (l.error.isNotEmpty() || l.heard.notes.empty())
    {
        toast (l.error.isNotEmpty() ? "Listening failed: " + l.error : "No notes were heard in " + l.name, true);
        return;
    }
    const double bpm = doc.get().bpm, b0 = (double) source.offset / kPpq;
    const auto map = mapOf (source, 1);
    const Tick wanted = source.loopLength > 0 ? std::min (source.loopLength, source.length) : source.length;
    const bool isDrums = l.heard.as == Listen::drums;
    const int shift = isDrums ? 0 : (int) std::lround (source.audio.semitones);
    Id madePattern = 0, madeChannel = 0, madeClip = 0;
    int written = 0;
    doc.edit ("Audio to notes",
              [&] (Project& p)
              {
                  std::map<int, Id> drumChannels;
                  auto& made = p.addPattern (l.name + " notes");
                  madePattern = made.id;
                  // a pattern can be no longer than 256 beats-of-four
                  const Tick length = juce::jlimit<Tick> (kStep, kPpq * 4 * 256, wanted);
                  const auto channelFor = [&] (int key)
                  {
                      const int which = isDrums ? key : 0;
                      if (auto it = drumChannels.find (which); it != drumChannels.end()) return it->second;
                      Channel* c = nullptr;
                      if (isDrums)
                      {
                          const int type = key == heardKick ? 0 : key == heardSnare ? 1 : key == heardClosedHat ? 3 : 4;
                          c = &p.addChannel (DeviceKind::drums, l.name + (type == 0 ? " kick" : type == 1 ? " snare" : type == 3 ? " hat" : " open hat"));
                          c->inst.params[0] = (float) type;
                          c->gain = type < 2 ? 0.7f : 0.4f;
                      }
                      else
                          c = &p.addChannel (DeviceKind::synth, l.name);
                      if (c->inst.kind == DeviceKind::synth) c->gain = 0.45f;
                      drumChannels[which] = c->id;
                      if (madeChannel == 0) madeChannel = c->id;
                      return c->id;
                  };
                  std::map<Id, std::vector<Note>> notes;
                  for (auto& n : l.heard.notes)
                  {
                      const double at = beatOf (map, l.from + n.start, bpm) - b0, end = beatOf (map, l.from + n.start + n.length, bpm) - b0;
                      const auto start = (Tick) std::llround (std::max (0.0, at) * kPpq);
                      if (at < -0.1 || start >= length || p.channels.size() >= (size_t) kMaxChannels) continue;
                      notes[channelFor (n.key)].push_back ({ start, std::max<Tick> (30, (Tick) std::llround ((end - at) * kPpq)),
                                                             isDrums ? 60 : juce::jlimit (0, 127, n.key + shift), juce::jlimit (0.01f, 1.0f, n.velocity) });
                      ++written;
                  }
                  for (auto& [ch, list] : notes) sortNotes (list);
                  if (auto* pat = p.editPattern (madePattern))
                  {
                      pat->length = length;
                      pat->notes = std::move (notes);
                  }
                  // beside the recording: on the next lane, where there is room for it
                  auto clip = p.makePatternClip (madePattern, source.start);
                  clip.length = source.length;
                  madeClip = clip.id;
                  for (size_t i = 0; i < p.lanes.size(); ++i)
                  {
                      for (size_t k = 0; k < p.lanes[i].slots.size(); ++k)
                          if (p.lanes[i].slots[k] && p.lanes[i].slots[k]->id == source.id)
                          {
                              clip.start = 0;
                              auto& to = p.addLane (l.name + " notes");
                              to.slots[k] = clip;
                              return;
                          }
                      for (auto& c : p.lanes[i].clips)
                          if (c.id == source.id)
                          {
                              if (i + 1 < p.lanes.size())
                              {
                                  bool free = true;
                                  for (auto& other : p.lanes[i + 1].clips) free = free && (other.start >= clip.start + clip.length || other.start + other.length <= clip.start);
                                  if (free)
                                  {
                                      p.lanes[i + 1].clips.push_back (clip);
                                      return;
                                  }
                              }
                              Lane fresh = p.addLane (l.name + " notes");
                              p.lanes.pop_back();
                              fresh.clips.push_back (clip);
                              p.lanes.insert (p.lanes.begin() + (std::ptrdiff_t) i + 1, std::move (fresh));
                              return;
                          }
                  }
              });
    if (madeChannel != 0) selectChannel (madeChannel);
    if (madePattern != 0) selectPattern (madePattern);
    clip = madeClip;
    toast (juce::String (written) + " notes written from " + l.name +
           (isDrums                        ? ", as drums"
            : l.heard.as == Listen::melody ? ", as a melody"
                                           : ", as chords") +
           ". Check them in the piano roll");
    changed();
}

Groove Studio::grooveFromClip (Id id)
{
    const auto* c = doc.get().clip (id);
    if (c == nullptr) return {};
    if (c->type == ClipType::pattern)
    {
        const auto p = doc.get().pattern (c->pattern);
        return p ? grooveOf (*p) : Groove();
    }
    if (c->type != ClipType::audio) return {};
    const auto a = engine.assets.find (c->audio.file);
    if (! a) return {};
    const auto map = mapOf (*c, a->rate);
    const double bpm = doc.get().bpm, b0 = (double) c->offset / kPpq;
    const double beats = std::min (32.0, (double) (c->loopLength > 0 ? std::min (c->loopLength, c->length) : c->length) / kPpq);
    std::vector<Hit> hits;
    for (int o : a->onsets)
    {
        const double beat = beatOf (map, c->audio.reverse ? a->length() - 1 - o : o, bpm) - b0;
        if (beat < -0.1 || beat > beats) continue;
        float loud = 0;
        for (size_t k = (size_t) (o / AudioAsset::kPeakSize); k < std::min (a->peaks.size() / 2, (size_t) (o / AudioAsset::kPeakSize) + 8); ++k)
            loud = std::max ({ loud, -a->peaks[k * 2], a->peaks[k * 2 + 1] });
        hits.push_back ({ beat, loud });
    }
    auto g = grooveOf (hits, beats);
    g.name = c->name.isEmpty() ? juce::String ("From audio") : c->name;
    return g;
}

void Studio::keepGroove (Groove g)
{
    if (g.steps.empty())
    {
        toast ("There is too little in it to take a groove from", true);
        return;
    }
    doc.edit ("Keep groove",
              [&] (Project& p)
              {
                  g.id = p.newId();
                  p.grooves.push_back (g);
              });
    toast ("The groove of " + g.name + " is in the Groove section of the Rack");
}

juce::String Studio::recordSection (Tick from, Tick to)
{
    if (armed.empty()) return "Nothing is armed";
    if (to - from < kPpq) return "That section is too short";
    if (engine.isPlaying() || engine.isCountingIn()) stop();
    if (! isSongMode()) setSongMode (true);
    if (! recording) setRecording (true);
    const Tick lead = std::max (1, getCountIn()) * doc.get().barLength();
    const bool room = from >= doc.get().barLength();
    sectionNow = { true, from, to };
    engine.setLoopOff (true);
    startAudioTakes();
    around = {};
    if (takes.all.empty())
    {
        sectionNow = {};
        engine.setLoopOff (false);
        return "The recording could not be started";
    }
    // the music before it is the count-in, where there is any
    engine.seek (room ? (double) std::max<Tick> (0, from - lead) / kPpq : (double) from / kPpq);
    engine.play (room ? 0 : std::max (1, getCountIn()) * doc.get().beatsPerBar);
    changed();
    return {};
}

void Studio::hearFrom (Tick from, Tick to)
{
    if (engine.isPlaying() || engine.isCountingIn()) stop();
    if (recording) setRecording (false);
    if (! isSongMode()) setSongMode (true);
    engine.setLoopOff (true);
    engine.seek ((double) from / kPpq);
    engine.play (0);
    hearUntil = (double) to / kPpq;
}

void Studio::stop()
{
    const double beat = engine.getBeat();
    engine.stop();
    finishAudioTake();
    sectionNow = {};
    hearUntil = -1;
    engine.setLoopOff (false);
    if (noteCapture.isActive())
    {
        noteCapture.finish (doc, beat);
        if (recording) setRecording (true);
    }
    if (sessionCapture.isActive()) recordSession (false);
}

void Studio::Takes::push (const float* const* in, int channels, int n, double beat)
{
    ++busy;
    if (open.load())
        for (auto& o : all)
        {
            const int first = o->input > 0 ? o->input - 1 : o->input < 0 ? -o->input - 1 : 0, second = o->input > 0 ? first : first + 1;
            if (first >= channels || in[first] == nullptr) continue;
            const float* from[2] = { in[first], second < channels && in[second] != nullptr ? in[second] : in[first] };
            const float* to[2] = { from[0], from[1] };
            if (o->gain != 1 && n <= (int) o->scratch[0].size())
                for (int c = 0; c < 2; ++c)
                {
                    juce::FloatVectorOperations::copyWithMultiply (o->scratch[c].data(), from[c], o->gain, n);
                    to[c] = o->scratch[c].data();
                }
            o->recorder.push (to, 2, n, beat);
        }
    --busy;
}

void Studio::startAudioTakes()
{
    const auto& p = doc.get();
    finishAudioTake();
    juce::String problem;
    for (Id id : armed)
    {
        const auto* l = p.lane (id);
        if (l == nullptr || takes.all.size() >= (size_t) Takes::kMost) continue;
        auto o = std::make_unique<Takes::One>();
        o->lane = id;
        o->input = l->input;
        o->gain = juce::Decibels::decibelsToGain (l->inputGain);
        for (auto& s : o->scratch) s.assign ((size_t) kMaxBlock, 0.0f);
        const auto file = projectFolder().getChildFile ("Audio").getNonexistentChildFile (
            juce::File::createLegalFileName (l->name).substring (0, 40) + " " + juce::Time::getCurrentTime().formatted ("%Y%m%d %H%M%S"), ".wav");
        if (const auto r = o->recorder.start (file, engine.getRate(), l->input > 0 ? 1 : 2); r.failed())
            problem = r.getErrorMessage();
        else
            takes.all.push_back (std::move (o));
    }
    if (problem.isNotEmpty()) toast (problem, true);
    // what goes round and round: the loop, or the pattern when only that plays
    around = {};
    if (isSongMode())
        around = { p.loop, (double) p.loopStart / kPpq, (double) p.loopEnd / kPpq };
    else if (const auto pat = p.pattern (engine.getPatternMode()))
        around = { true, 0, (double) pat->length / kPpq };
    if (takes.all.empty()) return;
    takes.open = true;
    engine.setInputSink (&takes);
}

bool Studio::isTake (const Clip& c)
{
    return c.type == ClipType::audio && c.name.contains (" take ");
}

namespace
{
// Out of the way and silent, but not lost: on a lane of its own under the one it was recorded on.
void keepTake (Project& p, Id homeLane, Clip c)
{
    const auto* home = p.lane (homeLane);
    if (home == nullptr) return;
    const auto name = home->name + " takes";
    const Id track = home->track;
    c.mute = true;
    size_t after = 0;
    for (size_t i = 0; i < p.lanes.size(); ++i)
    {
        if (p.lanes[i].id == homeLane) after = std::max (after, i);
        if (! p.lanes[i].name.startsWith (name) || p.lanes[i].track != track) continue;
        after = std::max (after, i);
        bool room = true;
        for (auto& o : p.lanes[i].clips) room = room && (o.start >= c.start + c.length || o.start + o.length <= c.start);
        if (! room) continue;
        p.lanes[i].clips.push_back (c);
        return;
    }
    Lane fresh = p.addLane (name);
    p.lanes.pop_back();
    fresh.track = track;
    fresh.clips.push_back (c);
    p.lanes.insert (p.lanes.begin() + (std::ptrdiff_t) after + 1, std::move (fresh));
}

// Puts a take where it belongs. Other takes under it are kept, anything else gives way.
void placeTake (Project& p, Id homeLane, Clip c)
{
    auto* l = p.lane (homeLane);
    if (l == nullptr) return;
    std::vector<Clip> aside;
    std::erase_if (l->clips,
                   [&] (const Clip& o)
                   {
                       if (! Studio::isTake (o) || o.start >= c.start + c.length || o.start + o.length <= c.start) return false;
                       aside.push_back (o);
                       return true;
                   });
    carve (*l, c.start, c.start + c.length, [&] { return p.newId(); });
    c.mute = false;
    l->clips.push_back (c);
    for (auto& o : aside) keepTake (p, homeLane, o);
}
}

bool Studio::compTake (Id id, Tick from, Tick to)
{
    bool done = false;
    doc.edit ("Use part of a take",
              [&] (Project& p)
              {
                  Clip take;
                  Id kept = 0;
                  for (auto& l : p.lanes)
                      for (auto& x : l.clips)
                          if (x.id == id)
                          {
                              take = x;
                              kept = l.id;
                          }
                  if (kept == 0 || ! isTake (take)) return;
                  from = std::max (from, take.start);
                  to = std::min (to, take.start + take.length);
                  if (to - from < kStep / 4) return;
                  // the lane these takes belong to; a take on its own lane already is comped there
                  const auto* takesLane = p.lane (kept);
                  Id home = kept;
                  for (auto& l : p.lanes)
                      if (l.id != kept && takesLane->name.startsWith (l.name + " takes")) home = l.id;
                  auto* lane = p.lane (home);
                  const auto takesName = lane->name + " takes";
                  const auto keptSomewhere = [&] (const Clip& o)
                  {
                      for (auto& l : p.lanes)
                          if (l.name.startsWith (takesName))
                              for (auto& x : l.clips)
                                  if (x.audio.file == o.audio.file && x.start - x.offset == o.start - o.offset) return true;
                      return false;
                  };
                  // a whole take about to be cut into is kept whole among the takes first, so nothing is ever lost
                  std::vector<Clip> whole;
                  for (auto& o : lane->clips)
                      if (o.id != id && isTake (o) && o.start < to && o.start + o.length > from && ! keptSomewhere (o)) whole.push_back (o);
                  for (auto o : whole)
                  {
                      o.id = p.newId();
                      keepTake (p, home, o);
                  }
                  lane = p.lane (home);
                  carve (*lane, from, to, [&] { return p.newId(); });
                  Clip piece = take;
                  piece.id = p.newId();
                  piece.offset = take.offset + (from - take.start);
                  piece.start = from;
                  piece.length = to - from;
                  piece.mute = false;
                  // a short crossfade at each joint, so no cut clicks
                  piece.fadeIn = piece.fadeOut = std::min<Tick> (kPpq / 32, piece.length / 4);
                  lane->clips.push_back (piece);
                  std::stable_sort (lane->clips.begin(), lane->clips.end(), [] (auto& a, auto& b) { return a.start < b.start; });
                  done = true;
              });
    return done;
}

void Studio::useTake (Id id)
{
    doc.edit ("Use take",
              [&] (Project& p)
              {
                  Clip c;
                  Id from = 0;
                  for (auto& l : p.lanes)
                      for (auto& x : l.clips)
                          if (x.id == id)
                          {
                              c = x;
                              from = l.id;
                          }
                  if (from == 0 || ! c.mute) return;
                  // the lane whose takes these are
                  const auto* kept = p.lane (from);
                  Id home = 0;
                  for (auto& l : p.lanes)
                      if (l.id != from && kept->name.startsWith (l.name + " takes")) home = l.id;
                  auto* lane = p.lane (from);
                  std::erase_if (lane->clips, [id] (auto& x) { return x.id == id; });
                  placeTake (p, home != 0 ? home : from, c);
              });
}

void Studio::finishAudioTake()
{
    if (takes.all.empty()) return;
    engine.setInputSink (nullptr);
    takes.open = false;
    while (takes.busy.load() > 0) juce::Thread::sleep (1);
    const auto done = std::move (takes.all);
    takes.all.clear();
    const double rate = engine.getRate(), late = audio.getInputLatency() / rate + settings.getDoubleValue ("recordOffsetMs", 0) * 0.001, bpm = doc.get().bpm;
    struct Got
    {
        Id lane;
        Recorder::Take take;
    };
    std::vector<Got> got;
    bool dropped = false;
    for (auto& o : done)
    {
        const auto t = o->recorder.finish();
        dropped = dropped || t.dropped;
        if (t.frames >= 1000) got.push_back ({ o->lane, t });
    }
    if (dropped) toast ("The disk could not keep up: the recording has gaps", true);
    if (got.empty()) return;
    int made = 0;
    doc.edit ("Record audio",
              [&] (Project& p)
              {
                  for (auto& g : got)
                  {
                      const auto* home = p.lane (g.lane);
                      if (home == nullptr) continue;
                      const auto laneName = home->name;
                      int number = 0;
                      for (auto& l : p.lanes)
                          for (auto& c : l.clips)
                              if (isTake (c) && c.name.startsWith (laneName + " take ")) number = std::max (number, c.name.fromLastOccurrenceOf (" ", false, false).getIntValue());
                      const double seconds = (double) g.take.frames / rate, beats = seconds * bpm / 60, heard = beats - late * bpm / 60;
                      // once round the loop is one take
                      struct Pass
                      {
                          double at, length, into;      // in the song; beats; into the recording
                      };
                      std::vector<Pass> passes;
                      const double first = g.take.startBeat, len = around.end - around.start;
                      if (around.on && len >= 0.25 && first < around.end - 0.01)
                      {
                          double into = 0, at = first;
                          while (into < heard - 0.05 && passes.size() < 200)
                          {
                              const double n = std::min (around.end - at, heard - into);
                              passes.push_back ({ at, n, into });
                              into += around.end - at;
                              at = around.start;
                          }
                          // a moment at the end, when Stop was pressed just after it went round, is not a take
                          if (passes.size() > 1 && passes.back().length < std::min (1.0, len / 4)) passes.pop_back();
                      }
                      else
                          passes.push_back ({ first, heard, 0 });
                      std::vector<Clip> clips;
                      for (auto& q : passes)
                      {
                          Clip c;
                          c.id = p.newId();
                          c.type = ClipType::audio;
                          c.name = laneName + " take " + juce::String (++number);
                          c.audio.file = g.take.file.getFullPathName();
                          c.audio.warp = true;
                          // what was heard left the computer, and came back, this much late
                          c.audio.markers = { { 0, late }, { beats, seconds + late } };
                          double from = q.at, to = q.at + q.length;
                          if (p.punchIn) from = std::max (from, (double) p.loopStart / kPpq);
                          if (p.punchOut) to = std::min (to, (double) p.loopEnd / kPpq);
                          if (sectionNow.on)
                          {
                              // a pick-up before the first bar is kept where nothing else is sung there
                              double a2 = (double) sectionNow.from / kPpq;
                              const auto* mine = p.lane (g.lane);
                              const Tick early = std::max<Tick> (0, sectionNow.from - kPpq);
                              bool free = mine != nullptr;
                              if (mine != nullptr)
                                  for (auto& o : mine->clips) free = free && (o.start >= sectionNow.from || o.start + o.length <= early);
                              if (free) a2 = (double) early / kPpq;
                              from = std::max (from, a2);
                              to = std::min (to, (double) sectionNow.to / kPpq);
                          }
                          if (to - from < 1.0 / 16) continue;
                          c.start = (Tick) std::llround (from * kPpq);
                          c.offset = (Tick) std::llround ((q.into + from - q.at) * kPpq);
                          c.length = std::max<Tick> (30, (Tick) std::llround ((to - from) * kPpq));
                          clips.push_back (c);
                      }
                      for (size_t i = 0; i < clips.size(); ++i)
                      {
                          if (i + 1 < clips.size())
                              keepTake (p, g.lane, clips[i]);
                          else
                              placeTake (p, g.lane, clips[i]);
                          ++made;
                      }
                  }
              });
    if (made > 0) toast (made == 1 ? juce::String ("The take is in the playlist") : juce::String (made) + " takes. The last one plays; the others are kept");
}

Id Studio::addInstrumentLane (Instrument kind)
{
    static const char* const names[] = { "Guitar", "Bass guitar", "Vocal", "Acoustic", "Instrument", "Lead vocal", "Double", "Harmony", "Ad-lib" };
    const bool voice = kind == Instrument::vocal || kind >= Instrument::lead;
    Id made = 0;
    doc.edit ("Add lane for an instrument",
              [&] (Project& p)
              {
                  juce::String name = names[(int) kind];
                  for (int n = 2; std::any_of (p.lanes.begin(), p.lanes.end(), [&] (auto& l) { return l.name == name; }); ++n)
                      name = juce::String (names[(int) kind]) + " " + juce::String (n);
                  const Id track = p.addTrack (name).id;
                  std::vector<DeviceModel> fx;
                  const auto add = [&] (DeviceKind k, std::initializer_list<std::pair<const char*, float>> values)
                  {
                      auto d = p.makeDevice (k);
                      const auto& info = kindInfo (k).params;
                      for (auto& [id, v] : values)
                          for (size_t i = 0; i < info.size(); ++i)
                              if (juce::String (info[i].id) == id) d.params[i] = v;
                      fx.push_back (d);
                  };
                  switch (kind)
                  {
                      case Instrument::guitar:
                          add (DeviceKind::amp, { { "model", 1.0f }, { "gain", 0.45f } });
                          add (DeviceKind::reverb, { { "mix", 0.12f } });
                          break;
                      case Instrument::bass:
                          add (DeviceKind::amp, { { "model", 3.0f }, { "gain", 0.25f } });
                          add (DeviceKind::compressor, {});
                          break;
                      case Instrument::vocal:
                          add (DeviceKind::eq, {});
                          add (DeviceKind::compressor, {});
                          add (DeviceKind::reverb, { { "mix", 0.15f } });
                          break;
                      case Instrument::acoustic:
                          add (DeviceKind::compressor, {});
                          add (DeviceKind::reverb, { { "mix", 0.1f } });
                          break;
                      case Instrument::other: break;
                      default: break;      // voices get their chain below
                  }
                  p.track (track)->fx = fx;
                  auto& l = p.addLane (name);
                  l.track = track;
                  l.input = kind == Instrument::other ? 0 : 1;
                  l.role = voice ? 2 : 1;
                  // doubles and harmonies out of the lead's way, by turns left and right
                  if (kind == Instrument::twin || kind == Instrument::harmony || kind == Instrument::adlib)
                  {
                      int others = 0;
                      for (auto& x : p.lanes) others += x.role == 2 && x.id != l.id;
                      if (auto* t = p.track (track))
                      {
                          t->pan = (others % 2 == 0 ? 1.0f : -1.0f) * (kind == Instrument::adlib ? 0.35f : 0.6f);
                          t->gain = kind == Instrument::twin ? 0.5f : 0.6f;
                      }
                  }
                  made = l.id;
              });
    if (voice) setVoiceChain (made, kind == Instrument::adlib ? VoiceChain::airy : VoiceChain::natural);
    toast (juce::String (names[(int) kind]) + " is ready. Choose its input and watch the meter");
    return made;
}

void Studio::setVoiceChain (Id laneId, VoiceChain chain)
{
    gatherStates();      // so that undo brings plug-ins back as they were
    doc.edit ("Vocal chain",
              [&] (Project& p)
              {
                  auto* l = p.lane (laneId);
                  auto* t = l != nullptr && l->track != 1 ? p.track (l->track) : nullptr;
                  if (t == nullptr) return;
                  std::vector<DeviceModel> fx;
                  const auto add = [&] (DeviceKind k, std::initializer_list<std::pair<const char*, float>> values)
                  {
                      auto d = p.makeDevice (k);
                      const auto& info = kindInfo (k).params;
                      for (auto& [id, v] : values)
                          for (size_t i = 0; i < info.size(); ++i)
                              if (juce::String (info[i].id) == id) d.params[i] = v;
                      fx.push_back (d);
                  };
                  const auto cut = [&] (float hz) { add (DeviceKind::filter, { { "mode", 2.0f }, { "cutoff", hz }, { "res", 0.0f } }); };      // the rumble
                  switch (chain)
                  {
                      case VoiceChain::natural:
                          cut (80);
                          add (DeviceKind::squeezer, { { "sustain", 0.2f }, { "attack", 12.0f }, { "blend", 0.7f } });
                          add (DeviceKind::deesser, {});
                          add (DeviceKind::reverb, { { "mix", 0.08f } });
                          break;
                      case VoiceChain::pop:
                          cut (100);
                          add (DeviceKind::squeezer, { { "sustain", 0.45f }, { "attack", 5.0f } });
                          add (DeviceKind::deesser, { { "amount", 0.6f } });
                          add (DeviceKind::delay, { { "mix", 0.1f } });
                          add (DeviceKind::reverb, { { "mix", 0.14f } });
                          break;
                      case VoiceChain::rap:
                          cut (90);
                          add (DeviceKind::squeezer, { { "sustain", 0.6f }, { "attack", 2.0f } });
                          add (DeviceKind::overdrive, { { "drive", 0.05f }, { "tone", 0.9f }, { "blend", 0.15f } });
                          add (DeviceKind::deesser, { { "amount", 0.6f } });
                          break;
                      case VoiceChain::airy:
                          cut (160);
                          add (DeviceKind::squeezer, { { "sustain", 0.4f } });
                          add (DeviceKind::deesser, {});
                          add (DeviceKind::chorus, { { "mix", 0.25f }, { "depth", 0.3f } });
                          add (DeviceKind::reverb, { { "mix", 0.3f } });
                          break;
                      case VoiceChain::warm:
                          cut (70);
                          add (DeviceKind::overdrive, { { "drive", 0.12f }, { "tone", 0.5f }, { "blend", 0.25f } });
                          add (DeviceKind::squeezer, { { "sustain", 0.3f }, { "attack", 15.0f } });
                          add (DeviceKind::deesser, {});
                          add (DeviceKind::reverb, { { "mix", 0.1f } });
                          break;
                      case VoiceChain::telephone:
                          cut (500);
                          add (DeviceKind::filter, { { "mode", 0.0f }, { "cutoff", 3200.0f }, { "res", 0.1f } });
                          add (DeviceKind::distortion, { { "drive", 0.15f }, { "blend", 0.6f } });
                          break;
                      case VoiceChain::none: break;
                  }
                  // tuning is not part of the sound: it stays
                  for (size_t i = t->fx.size(); i-- > 0;)
                      if (t->fx[i].kind == DeviceKind::tune) fx.insert (fx.begin(), t->fx[i]);
                  t->fx = std::move (fx);
              });
}
void Studio::setRecording (bool on)
{
    recording = on;
    engine.setRecordNotes (on);
    if (on)
    {
        if (auto p = selectedPattern()) noteCapture.begin (p->id, (double) p->length / kPpq, settings.getDoubleValue ("recordQuantise", 0.25));
    }
    else
    {
        noteCapture.finish (doc, engine.getBeat());
        finishAudioTake();
    }
    changed();
}

void Studio::setSongMode (bool song)
{
    engine.setPatternMode (song ? 0 : pattern);
    changed();
}

void Studio::recordSession (bool on)
{
    if (on == sessionCapture.isActive()) return;
    engine.setSessionRecord (on);
    if (on)
    {
        sessionCapture.begin (engine.getBeat());
        toast ("Session recording: launch clips, then stop");
    }
    else
    {
        sessionCapture.finish (doc, engine.getBeat());
        toast ("The performance is in the playlist");
        engine.backToArrangement();
    }
    changed();
}

void Studio::launchScene (int row)
{
    for (auto& l : doc.get().lanes)
    {
        if (row < 0 || row >= (int) l.slots.size()) continue;
        const auto& s = l.slots[(size_t) row];
        if (s)
            engine.launch (l.id, s->id);
        else if (auto* rt = engine.builder.lane (l.id); rt != nullptr && rt->uiPlaying != 0)
            engine.launch (l.id, 0);
    }
}

void Studio::armLane (Id id)
{
    if (! armed.erase (id)) armed.insert (id);
    if (auto* rt = engine.builder.lane (id)) rt->armed = armed.contains (id);
    changed();
}

// ================================================================ files
juce::File Studio::projectFolder() const
{
    if (doc.getFile() != juce::File()) return doc.getFile().getParentDirectory();
    return dataFolder.getChildFile ("Unsaved");
}

void Studio::newProject (Project p)
{
    stopListening();
    ++songNumber;
    clip = 0;
    sectionNow = {};
    hearUntil = -1;
    engine.setLoopOff (false);
    engine.stop();
    engine.backToArrangement();
    closeAllEditors();
    // ids repeat from song to song, so every device of the old one goes before the new one is built:
    // otherwise a plug-in with the same id would carry on with the old song's settings
    Project nothing;
    validate (nothing);
    // twice, because the engine keeps one plan more than it uses; briefly, because there may be no sound card to take them
    for (int i = 0; i < 2; ++i)
    {
        engine.sync (nothing);
        for (int wait = 0; wait < 15 && engine.hasPlanWaiting(); ++wait) juce::Thread::sleep (2);
    }
    engine.pump();
    keptStates.clear();
    missing.clear();
    reportedCrash.clear();
    doc.replace (std::move (p), {});
    engine.setPatternMode (0);
    engine.seek (0);
}

bool Studio::open (const juce::File& f)
{
    if (! beginOpen (f)) return false;
    while (opening != nullptr) stepOpen();
    return true;
}

bool Studio::beginOpen (const juce::File& f)
{
    cancelOpen();
    crash::note ("Opening " + f.getFileName());
    auto r = loadProject (f);
    if (! r.ok)
    {
        toast (r.error, true);
        const auto bak = f.withFileExtension (".bak");
        if (! f.hasFileExtension ("bak") && bak.existsAsFile())
        {
            toast ("Opening the backup instead", true);
            r = loadProject (bak);
        }
        if (! r.ok) return false;
    }
    opening = std::make_unique<Opening>();
    opening->file = f;
    opening->r = std::move (r);
    opening->r.project.forEachDevice (
        [this] (const DeviceModel& m)
        {
            if (m.kind == DeviceKind::plugin) opening->plugins.push_back (m);
            if (m.sample.isNotEmpty()) engine.assets.find (m.sample, true);
        });
    // its sounds start loading now, in the background, while the plug-ins open
    for (auto& l : opening->r.project.lanes)
    {
        for (auto& c : l.clips)
            if (c.type == ClipType::audio && c.audio.file.isNotEmpty()) engine.assets.find (c.audio.file, true);
        for (auto& s : l.slots)
            if (s && s->type == ClipType::audio && s->audio.file.isNotEmpty()) engine.assets.find (s->audio.file, true);
    }
    if (opening->plugins.empty()) finishOpen();      // nothing slow in it
    return true;
}

float Studio::openingProgress() const
{
    if (opening == nullptr || opening->plugins.empty()) return 1;
    return (float) opening->next / (float) opening->plugins.size();
}

juce::String Studio::openingWhat() const
{
    if (opening == nullptr) return {};
    if (opening->next < opening->plugins.size()) return opening->plugins[opening->next].plugin.name;
    return opening->file.getFileNameWithoutExtension();
}

void Studio::stepOpen()
{
    if (opening == nullptr) return;
    if (opening->next < opening->plugins.size())
    {
        // one a tick, so the window draws and Cancel can be pressed between them
        const auto& m = opening->plugins[opening->next++];
        crash::note ("Opening the plug-in " + m.plugin.name);
        juce::String error;
        if (auto d = library.open (m.plugin, m.state, error)) preopened[m.id] = d;      // a failure is tried again, and said, as the song opens
        return;
    }
    finishOpen();
}

void Studio::finishOpen()
{
    auto o = std::move (opening);
    newProject (std::move (o->r.project));      // the engine takes the plug-ins opened ahead
    preopened.clear();                            // any it did not take are closed
    doc.markSaved (o->file);
    crash::note ("Opened " + o->file.getFileName());
    rememberRecent (o->file);
    for (auto& w : o->r.warnings) juce::Logger::writeToLog ("Project: " + w);
    if (! o->r.warnings.isEmpty()) toast ("Opened with repairs: " + o->r.warnings[0], true);
    for (auto& u : o->r.upgraded) juce::Logger::writeToLog ("Project: " + u);
    if (! o->r.upgraded.isEmpty()) toast ("Made by an older Loopblade: brought up to date. Saving keeps it that way");
    juce::StringArray lost;
    for (auto& [id, why] : missing)
        if (auto* d = doc.get().device (id)) lost.addIfNotAlreadyThere (d->plugin.name);
    if (! lost.isEmpty()) toast ("Missing plug-ins keep their settings: " + lost.joinIntoString (", "), true);
    // said once, to whoever asked for this opening
    if (auto done = std::exchange (onOpenDone, nullptr)) done (true);
    if (onSongOpened) onSongOpened();
}

void Studio::rememberLayout (const std::vector<WindowPlace>& l)
{
    if (l == doc.get().layout) return;
    doc.amend ([&] (Project& p) { p.layout = l; });
}

void Studio::cancelOpen()
{
    if (opening == nullptr) return;
    const auto name = opening->file.getFileNameWithoutExtension();
    opening.reset();
    preopened.clear();      // their processes close; the song before never stopped
    toast ("Did not open " + name + ": the song you had is still here");
    if (auto done = std::exchange (onOpenDone, nullptr)) done (false);
}

bool Studio::save (const juce::File& f)
{
    if (beforeSave) beforeSave();      // where the windows are now
    gatherStates();
    const auto r = saveProject (doc.get(), f);
    if (r.failed())
    {
        toast (r.getErrorMessage(), true);
        return false;
    }
    doc.markSaved (f);
    crash::note ("Saved " + f.getFileName());
    recovery.discard();
    rememberRecent (f);
    toast ("Saved " + f.getFileName());
    changed();
    return true;
}

void Studio::beginExport (const Project* instead)
{
    if (exporting) return;
    stop();
    gatherStates();
    audio.pause();
    exporting = true;
    modeBeforeExport = engine.getPatternMode();
    Project p = instead != nullptr ? *instead : doc.get();
    p.loop = false;
    engine.sync (p);
    engine.setOffline (true);
}

void Studio::endExport()
{
    if (! exporting) return;
    exporting = false;
    engine.setOffline (false);
    engine.setPatternMode (modeBeforeExport);
    syncEngine();
    audio.resume();
}
juce::StringArray Studio::favouriteSongs() const
{
    auto a = juce::StringArray::fromLines (settings.getValue ("favouriteSongs"));
    a.removeEmptyStrings();
    return a;
}

bool Studio::isFavouriteSong (const juce::File& f) const
{
    return favouriteSongs().contains (f.getFullPathName(), true);
}

void Studio::setFavouriteSong (const juce::File& f, bool on)
{
    auto a = favouriteSongs();
    a.removeString (f.getFullPathName(), true);
    if (on) a.insert (0, f.getFullPathName());
    settings.setValue ("favouriteSongs", a.joinIntoString ("\n"));
    changed();
}

std::vector<Studio::FriendSong> Studio::favouriteFriendSongs() const
{
    std::vector<FriendSong> out;
    for (auto& line : juce::StringArray::fromLines (settings.getValue ("favouriteFriendSongs")))
        if (const auto w = juce::StringArray::fromTokens (line, "\t", ""); w.size() == 4) out.push_back ({ w[0], w[1], w[2], w[3] });
    return out;
}

void Studio::setFavouriteFriendSong (const FriendSong& s, bool on)
{
    auto all = favouriteFriendSongs();
    std::erase_if (all, [&s] (auto& x) { return x.code == s.code && x.id == s.id; });
    const auto clean = [] (const juce::String& t) { return t.removeCharacters ("\t\r\n"); };
    if (on) all.insert (all.begin(), { clean (s.code), clean (s.id), clean (s.title), clean (s.from) });
    juce::StringArray lines;
    for (auto& x : all) lines.add (x.code + "\t" + x.id + "\t" + x.title + "\t" + x.from);
    settings.setValue ("favouriteFriendSongs", lines.joinIntoString ("\n"));
    changed();
}

juce::StringArray Studio::recentFiles() const
{
    juce::StringArray a;
    a.addLines (settings.getValue ("recent"));
    a.removeEmptyStrings();
    for (int i = a.size(); --i >= 0;)
        if (! juce::File::isAbsolutePath (a[i]) || ! juce::File (a[i]).existsAsFile()) a.remove (i);
    return a;
}

void Studio::rememberRecent (const juce::File& f)
{
    auto a = recentFiles();
    a.removeString (f.getFullPathName());
    a.insert (0, f.getFullPathName());
    a.removeRange (8, 1000);
    settings.setValue ("recent", a.joinIntoString ("\n"));
}

Clip Studio::makeAudioClip (Project& p, const juce::File& f, Tick start)
{
    Clip c;
    c.id = p.newId();
    c.type = ClipType::audio;
    c.name = f.getFileNameWithoutExtension();
    c.start = start;
    c.audio.file = f.getFullPathName();
    // a long file is looked at briefly now, and prepared in the background
    const auto a = engine.assets.facts (f.getFullPathName());
    if (a.seconds <= 0) return c;
    const double seconds = a.seconds;
    const bool loop = a.bpm > 0 && seconds > 1.2;
    const double bpm = loop ? a.bpm : p.bpm, beats = std::max (0.05, seconds * bpm / 60);
    c.audio.warp = loop;
    c.audio.markers = { { 0, 0 }, { beats, seconds } };
    const double whole = std::round (beats);
    c.length = (Tick) std::llround ((loop && std::abs (whole - beats) < 0.06 && whole >= 1 ? whole : beats) * kPpq);
    return c;
}

Id Studio::addAudioClip (Id laneId, Tick start, const juce::File& f)
{
    Id id = 0;
    doc.edit ("Add " + f.getFileName(),
              [&] (Project& p)
              {
                  auto* l = p.lane (laneId);
                  if (l == nullptr) return;
                  auto c = makeAudioClip (p, f, start);
                  id = c.id;
                  l->clips.push_back (c);
              });
    if (engine.assets.failed (f.getFullPathName())) toast (f.getFileName() + (lockedByAbleton (f) ? " is locked: Ableton packs play only in Live" : " could not be read"), true);
    return id;
}

void Studio::addSampler (const juce::File& f)
{
    Id ch = 0;
    doc.edit ("Add sampler",
              [&] (Project& p)
              {
                  auto& c = p.addChannel (DeviceKind::sampler, f.getFileNameWithoutExtension());
                  c.inst.sample = f.getFullPathName();
                  ch = c.id;
              });
    selectChannel (ch);
}

void Studio::loadMissingAudio()
{
    syncWanted = true;
}

void Studio::preview (const juce::File& f, double ownBpm)
{
    auto a = engine.assets.loadStart (f.getFullPathName(), 60);
    if (! a) toast (f.getFileName() + (lockedByAbleton (f) ? " is locked: Ableton packs play only in Live" : " could not be read"), true);
    // a loop at the song's tempo, so it can be heard as it would be in the song
    if (a && ownBpm > 0 && settings.getBoolValue ("previewAtTempo", true) && std::abs (ownBpm - doc.get().bpm) > 0.05)
        if (auto s = stretchedTo (a, ownBpm, doc.get().bpm)) a = s;
    lastPreview = a;
    audio.preview (a, 0.5f);
}

// ================================================================ library
void Studio::pluginsChanged()
{
    // a missing plug-in may have just been installed
    bool hope = false;
    for (auto& [id, why] : missing)
        if (auto* d = doc.get().device (id); d != nullptr && library.find (d->plugin) != nullptr && ! library.find (d->plugin)->quarantined) hope = true;
    if (hope) syncWanted = true;
    listeners.call (&Watcher::libraryChanged);
}

void Studio::pluginsArrived (const juce::StringArray& names)
{
    toast ("New plug-in" + juce::String (names.size() > 1 ? "s" : "") + " ready: " + names.joinIntoString (", "));
}

// ================================================================ plug-in window
PluginWindow::PluginWindow (Studio& s, Id d, PluginDevice& p)
    : juce::DocumentWindow (p.plugin().getName(), col::themed (0xff0a0e13), juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton), device (d), studio (s)
{
    setUsingNativeTitleBar (true);
    EditorActions a;
    a.automate = [&s, d] { s.automate (s.touchedTarget (d)); };
    a.learn = [&s, d] { s.learn (s.touchedTarget (d)); };
    a.bypass = [&s, d] (bool on)
    {
        s.doc.edit ("Bypass",
                    [=] (Project& pr)
                    {
                        if (auto* m = pr.device (d)) m->bypass = on;
                    });
    };
    a.presets = [&s, d]
    {
        const auto* m = s.doc.get().device (d);
        return m != nullptr ? s.library.presetsFor (m->plugin) : std::vector<juce::File>();
    };
    a.presetFolder = [&s, d]
    {
        const auto* m = s.doc.get().device (d);
        const auto f = s.library.presetFolders (m != nullptr ? m->plugin : PluginRef());
        return juce::File (f[f.size() - 1]);
    };
    a.say = [&s] (const juce::String& t) { s.toast (t, true); };
    const auto place = s.editorPlace (d);
    a.pinned = place.pinned;
    a.pin = [this, &s, d] (bool on)
    {
        setAlwaysOnTop (on);
        s.rememberEditor (d, std::nullopt, on);
    };
    setContentOwned (new EditorPanel (p, std::move (a)), true);
    startTimerHz (10);
    setResizable (false, false);
    centreWithSize (getWidth(), getHeight());
    // where it was last time in this song, if that is still on a screen
    if (place.placed && juce::Desktop::getInstance().getDisplays().getDisplayForPoint ({ place.x + 40, place.y + 20 }) != nullptr) setTopLeftPosition (place.x, place.y);
    setAlwaysOnTop (place.pinned);
    setVisible (true);
    ready = true;
}

void PluginWindow::moved()
{
    DocumentWindow::moved();
    if (ready) studio.rememberEditor (device, getScreenPosition(), std::nullopt);
}

PluginWindow::~PluginWindow()
{
    clearContentComponent();
}

void PluginWindow::timerCallback()
{
    const auto s = studio.automateStatus (device);
    if (auto* panel = dynamic_cast<EditorPanel*> (getContentComponent())) panel->setStatus (s.text, s.possible, s.bypassed);
}

void PluginWindow::closeButtonPressed()
{
    const Id id = device;
    auto& s = studio;
    juce::MessageManager::callAsync ([&s, id] { s.closeEditor (id); });
}
}
