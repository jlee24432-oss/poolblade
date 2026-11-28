#include "Host/Clap.h"
#include "Host/ClapAbi.h"
#include "Host/ClapWindow.h"
#include "Core/Os.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <atomic>
#include <map>
#include <mutex>
#include <optional>

namespace lb
{
namespace c = clap;

namespace
{
// ================================================================ the file
// One of each file, however many plug-ins of it there are.
class Module
{
public:
    static std::shared_ptr<Module> open (const juce::String& file)
    {
        static std::map<juce::String, std::weak_ptr<Module>> all;
        static std::mutex lock;
        const std::lock_guard<std::mutex> l (lock);
        auto& weak = all[file.toLowerCase()];
        if (auto m = weak.lock()) return m;
        auto m = std::shared_ptr<Module> (new Module (file));
        if (m->factory == nullptr) return {};
        weak = m;
        return m;
    }
    ~Module()
    {
        if (inited && entry->deinit != nullptr) entry->deinit();
    }
    const c::Factory* factory = nullptr;

private:
    explicit Module (const juce::String& file)
    {
        if (! library.open (file)) return;
        entry = static_cast<const c::Entry*> (library.getFunction ("clap_entry"));
        if (entry == nullptr || entry->version.major < 1 || entry->init == nullptr || entry->getFactory == nullptr) return;
        inited = entry->init (file.toRawUTF8());
        if (inited) factory = static_cast<const c::Factory*> (entry->getFactory ("clap.plugin-factory"));
    }
    juce::DynamicLibrary library;
    const c::Entry* entry = nullptr;
    bool inited = false;
};

juce::String textOf (const char* s, int most = 256)
{
    if (s == nullptr) return {};
    const auto n = (int) strnlen (s, (size_t) most);
    return juce::CharPointer_UTF8::isValidString (s, n) ? juce::String::fromUTF8 (s, n) : juce::String (s, (size_t) n);
}

juce::PluginDescription describe (const c::Descriptor& d, const juce::String& file)
{
    juce::PluginDescription p;
    p.name = textOf (d.name) + " CLAP";      // the same plug-in is often there as VST3 too
    p.descriptiveName = textOf (d.description);
    p.pluginFormatName = ClapFormat::kName;
    p.manufacturerName = textOf (d.vendor);
    p.version = textOf (d.pluginVersion);
    p.fileOrIdentifier = file;
    p.uniqueId = p.deprecatedUid = textOf (d.id).hashCode();
    p.lastFileModTime = juce::File (file).getLastModificationTime();
    juce::StringArray features;
    for (int i = 0; d.features != nullptr && d.features[i] != nullptr && i < 64; ++i) features.add (textOf (d.features[i]));
    p.isInstrument = features.contains ("instrument");
    p.category = features.joinIntoString ("|");
    p.numOutputChannels = 2;
    p.numInputChannels = p.isInstrument ? 0 : 2;
    return p;
}

thread_local bool onAudio = false;
struct AudioScope
{
    bool was = onAudio;
    AudioScope() { onAudio = true; }
    ~AudioScope() { onAudio = was; }
};

// ================================================================ one plug-in
class ClapInstance;

class ClapParameter final : public juce::AudioPluginInstance::HostedParameter
{
public:
    ClapParameter (ClapInstance& o, const c::ParamInfo& i) : owner (o), info (i), name (textOf (i.name)) {}
    juce::String getParameterID() const override { return juce::String (info.id); }
    float getValue() const override { return value.load (std::memory_order_relaxed); }
    void setValue (float v) override
    {
        value.store (v, std::memory_order_relaxed);
        dirty.store (true, std::memory_order_release);
        anyDirty->store (true, std::memory_order_release);
    }
    double plain (float v) const { return info.min + (info.flags & c::stepped ? std::round (v * (info.max - info.min)) : v * (info.max - info.min)); }
    float norm (double v) const { return info.max > info.min ? (float) juce::jlimit (0.0, 1.0, (v - info.min) / (info.max - info.min)) : 0.0f; }
    float getDefaultValue() const override { return norm (info.def); }
    juce::String getName (int n) const override { return name.substring (0, n); }
    juce::String getLabel() const override { return {}; }
    int getNumSteps() const override { return isDiscrete() ? juce::jlimit (2, 10000, (int) (info.max - info.min) + 1) : juce::AudioProcessor::getDefaultNumParameterSteps(); }
    bool isDiscrete() const override { return (info.flags & c::stepped) != 0; }
    bool isBoolean() const override { return isDiscrete() && info.max - info.min == 1; }
    bool isAutomatable() const override { return (info.flags & c::automatable) != 0 && (info.flags & (c::readOnly | c::hidden)) == 0; }
    juce::String getText (float v, int most) const override;
    float getValueForText (const juce::String& t) const override;

    ClapInstance& owner;
    const c::ParamInfo info;
    const juce::String name;
    std::atomic<float> value { 0 };
    std::atomic<bool> dirty { false };
    std::atomic<bool>* anyDirty = nullptr;
};

class ClapInstance final : public juce::AudioPluginInstance, private juce::Timer
{
public:
    static std::unique_ptr<ClapInstance> create (const juce::PluginDescription& d, juce::String& error)
    {
        auto module = Module::open (d.fileOrIdentifier);
        if (! module)
        {
            error = d.name + " could not be opened";
            return {};
        }
        const char* id = nullptr;
        for (std::uint32_t i = 0; i < std::min<std::uint32_t> (1000, module->factory->count (module->factory)); ++i)
            if (const auto* x = module->factory->descriptor (module->factory, i); x != nullptr && x->id != nullptr && textOf (x->id).hashCode() == d.uniqueId) id = x->id;
        if (id == nullptr)
        {
            error = d.name + " is not in its file any more";
            return {};
        }
        std::unique_ptr<HostSide> host (new HostSide());
        const auto* plugin = module->factory->create (module->factory, &host->host, id);
        if (plugin == nullptr || plugin->init == nullptr)
        {
            error = d.name + " could not be made";
            return {};
        }
        // a plug-in may ask about its host while it starts
        if (! plugin->init (plugin))
        {
            plugin->destroy (plugin);
            error = d.name + " did not start";
            return {};
        }
        const auto* ports = static_cast<const c::PluginAudioPorts*> (plugin->getExtension (plugin, "clap.audio-ports"));
        std::vector<Port> in, out;
        BusesProperties buses;
        for (const bool input : { true, false })
        {
            const auto n = ports != nullptr ? std::min<std::uint32_t> (32, ports->count (plugin, input)) : (input ? 0u : 1u);
            for (std::uint32_t i = 0; i < n; ++i)
            {
                c::AudioPortInfo pi {};
                pi.channels = 2;
                if (ports != nullptr && ! ports->get (plugin, i, input, &pi)) continue;
                const int ch = (int) std::min<std::uint32_t> (32, pi.channels);
                (input ? in : out).push_back ({ ch });
                const auto set = ch == 1 ? juce::AudioChannelSet::mono() : ch == 2 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::discreteChannels (ch);
                buses.addBus (input, textOf (pi.name), set, i == 0);
            }
        }
        return std::unique_ptr<ClapInstance> (new ClapInstance (buses, d, std::move (module), std::move (host), plugin, std::move (in), std::move (out)));
    }

    ~ClapInstance() override
    {
        stopTimer();
        deactivate();
        host->owner = nullptr;
        plugin->destroy (plugin);
    }

    // ---------------------------------------------------------------- sound
    void prepareToPlay (double rate, int block) override
    {
        deactivate();
        maxBlock = juce::jlimit (1, 8192, block);
        for (auto* list : { &inPorts, &outPorts })
            for (auto& p : *list)
            {
                p.audio.setSize (std::max (1, p.channels), maxBlock);
                p.audio.clear();
                p.pointers.resize ((size_t) std::max (1, p.channels));
            }
        inBuffers.assign (inPorts.size(), {});
        outBuffers.assign (outPorts.size(), {});
        active = plugin->activate (plugin, rate, 1, (std::uint32_t) maxBlock);
        processing = false;
        sampleRate = rate;
        steady = 0;
        if (const auto* l = extension<c::PluginLatency> ("clap.latency"); l != nullptr && active) setLatencySamples ((int) std::min<std::uint32_t> (1u << 20, l->get (plugin)));
    }
    void releaseResources() override { deactivate(); }
    void reset() override
    {
        if (! active) return;
        const AudioScope a;
        const Inside in_ (*this);
        if (in_.may) plugin->reset (plugin);
    }
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto fits = [] (const juce::Array<juce::AudioChannelSet>& sets, const std::vector<Port>& ports)
        {
            for (int i = 0; i < sets.size() && i < (int) ports.size(); ++i)
                if (! sets[i].isDisabled() && sets[i].size() != ports[(size_t) i].channels) return false;
            return true;
        };
        return fits (l.inputBuses, inPorts) && fits (l.outputBuses, outPorts);
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        const int n = buffer.getNumSamples();
        if (! active || n <= 0 || n > maxBlock)
        {
            buffer.clear();
            midi.clear();
            return;
        }
        const AudioScope scope;
        const Inside turn (*this);
        if (! turn.may)
        {
            buffer.clear();
            midi.clear();
            return;
        }
        if (! processing)
        {
            processing = plugin->startProcessing == nullptr || plugin->startProcessing (plugin);
            if (! processing)
            {
                buffer.clear();
                midi.clear();
                return;
            }
        }
        // ---- what goes in: every port gets its own room, so plug-ins may write where they like
        for (size_t i = 0; i < inPorts.size(); ++i)
        {
            auto& p = inPorts[i];
            auto* bus = getBus (true, (int) i);
            const bool on = bus != nullptr && bus->isEnabled();
            for (int ch = 0; ch < p.channels; ++ch)
            {
                if (on && ch < bus->getNumberOfChannels())
                    p.audio.copyFrom (ch, 0, buffer, getChannelIndexInProcessBlockBuffer (true, (int) i, ch), 0, n);
                else
                    p.audio.clear (ch, 0, n);
                p.pointers[(size_t) ch] = p.audio.getWritePointer (ch);
            }
            inBuffers[i] = { p.pointers.data(), nullptr, (std::uint32_t) p.channels, 0, 0 };
        }
        for (size_t i = 0; i < outPorts.size(); ++i)
        {
            auto& p = outPorts[i];
            for (int ch = 0; ch < p.channels; ++ch)
            {
                p.audio.clear (ch, 0, n);
                p.pointers[(size_t) ch] = p.audio.getWritePointer (ch);
            }
            outBuffers[i] = { p.pointers.data(), nullptr, (std::uint32_t) p.channels, 0, 0 };
        }
        // ---- events
        in.clear();
        gatherParameters (in);
        for (const auto m : midi) addMidi (m);
        midi.clear();
        out.midi = &midi;
        out.frames = n;
        c::EventTransport t {};
        fillTransport (t);
        const c::Process p { steady,   (std::uint32_t) n, &t, inBuffers.data(), outBuffers.data(), (std::uint32_t) inBuffers.size(), (std::uint32_t) outBuffers.size(),
                             &in.list, &out.list };
        plugin->process (plugin, &p);
        steady += n;
        out.midi = nullptr;
        // ---- what comes out
        buffer.clear();
        for (size_t i = 0; i < outPorts.size(); ++i)
        {
            auto* bus = getBus (false, (int) i);
            if (bus == nullptr || ! bus->isEnabled()) continue;
            for (int ch = 0; ch < std::min (outPorts[i].channels, bus->getNumberOfChannels()); ++ch)
                buffer.copyFrom (getChannelIndexInProcessBlockBuffer (false, (int) i, ch), 0, outPorts[i].audio, ch, 0, n);
        }
        lastProcess.store (juce::Time::getMillisecondCounter(), std::memory_order_relaxed);
    }

    // ---------------------------------------------------------------- the rest
    const juce::String getName() const override { return description.name; }
    void fillInPluginDescription (juce::PluginDescription& d) const override { d = description; }
    double getTailLengthSeconds() const override
    {
        if (const auto* t = extension<c::PluginTail> ("clap.tail"); t != nullptr && sampleRate > 0) return std::min (60.0, t->get (plugin) / sampleRate);
        return 2;
    }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& b) override
    {
        b.reset();
        const auto* s = extension<c::PluginState> ("clap.state");
        if (s == nullptr) return;
        flushIfIdle();
        juce::MemoryOutputStream stream;
        const c::OStream o { &stream, [] (const c::OStream* st, const void* d, std::uint64_t n) -> std::int64_t
                             {
                                 auto& m = *static_cast<juce::MemoryOutputStream*> (st->context);
                                 if (n > (512u << 20) || m.getDataSize() > (512u << 20)) return -1;
                                 return m.write (d, (size_t) n) ? (std::int64_t) n : -1;
                             } };
        if (s->save (plugin, &o)) b = stream.getMemoryBlock();
    }
    void setStateInformation (const void* d, int n) override
    {
        const auto* s = extension<c::PluginState> ("clap.state");
        if (s == nullptr || n <= 0) return;
        juce::MemoryInputStream stream (d, (size_t) n, false);
        const c::IStream i { &stream, [] (const c::IStream* st, void* to, std::uint64_t m) -> std::int64_t
                             { return static_cast<juce::MemoryInputStream*> (st->context)->read (to, (int) std::min<std::uint64_t> (m, 1u << 30)); } };
        if (s->load (plugin, &i)) readValues();
    }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override
    {
        const auto* g = extension<c::PluginGui> ("clap.gui");
        return g != nullptr && g->isApiSupported (plugin, "win32", false);
    }

    template <typename T>
    const T* extension (const char* id) const
    {
        return static_cast<const T*> (plugin->getExtension (plugin, id));
    }
    const c::Plugin* clapPlugin() const { return plugin; }
    juce::String textFor (const ClapParameter& p, double v) const
    {
        char t[256] {};
        const auto* e = extension<c::PluginParams> ("clap.params");
        if (e != nullptr && e->toText != nullptr && e->toText (plugin, p.info.id, v, t, sizeof (t) - 1)) return textOf (t, 255);
        return juce::String (v, 2);
    }
    bool valueFor (const ClapParameter& p, const juce::String& t, double& v) const
    {
        const auto* e = extension<c::PluginParams> ("clap.params");
        return e != nullptr && e->fromText != nullptr && e->fromText (plugin, p.info.id, t.toRawUTF8(), &v);
    }
    std::function<bool (int, int)> onResize;      // while a window is open

private:
    struct Port
    {
        int channels = 2;
        juce::AudioBuffer<float> audio {};
        std::vector<float*> pointers {};
    };

    // What the plug-in may ask of us.
    struct HostSide
    {
        c::Host host {};
        ClapInstance* owner = nullptr;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
        std::map<c::Id, std::unique_ptr<juce::Timer>> timers;
        c::Id nextTimer = 1;

        HostSide()
        {
            host.version = c::kVersion;
            host.data = this;
            host.name = "Loopblade";
            host.vendor = "Homebrew";
            host.url = "";
            host.hostVersion = "1.0.0";
            host.getExtension = [] (const c::Host*, const char* id) -> const void* { return extensionFor (id); };
            host.requestRestart = [] (const c::Host* h) { later (h, [] (ClapInstance& i) { i.restart(); }); };
            host.requestProcess = [] (const c::Host*) {};
            host.requestCallback = [] (const c::Host* h) { later (h, [] (ClapInstance& i) { i.plugin->onMainThread (i.plugin); }); };
        }
        ~HostSide() { alive->store (false); }
        static HostSide& of (const c::Host* h) { return *static_cast<HostSide*> (h->data); }
        static void later (const c::Host* h, void (*f) (ClapInstance&))
        {
            auto& s = of (h);
            juce::MessageManager::callAsync (
                [&s, ok = s.alive, f]
                {
                    if (ok->load() && s.owner != nullptr) f (*s.owner);
                });
        }
        struct Beat final : juce::Timer
        {
            HostSide& s;
            c::Id id;
            Beat (HostSide& h, c::Id i) : s (h), id (i) {}
            void timerCallback() override
            {
                if (s.owner == nullptr) return;
                if (const auto* t = s.owner->extension<c::PluginTimer> ("clap.timer-support")) t->onTimer (s.owner->plugin, id);
            }
        };
        static const void* extensionFor (const char* id)
        {
            static const c::HostLog log { [] (const c::Host*, std::int32_t, const char*) {} };
            static const c::HostThreads threads { [] (const c::Host*) { return juce::MessageManager::existsAndIsCurrentThread() && ! onAudio; },
                                                  [] (const c::Host*) { return onAudio; } };
            static const c::HostParams params { [] (const c::Host* h, std::uint32_t) { later (h, [] (ClapInstance& i) { i.readValues(); }); },
                                                [] (const c::Host*, c::Id, std::uint32_t) {},
                                                [] (const c::Host* h) { later (h, [] (ClapInstance& i) { i.flushIfIdle (true); }); } };
            static const c::HostLatency latency { [] (const c::Host* h) { later (h, [] (ClapInstance& i) { i.readLatency(); }); } };
            static const c::HostTail tail { [] (const c::Host*) {} };
            static const c::HostState state { [] (const c::Host*) {} };
            static const c::HostGui gui { [] (const c::Host*) {},
                                          [] (const c::Host* h, std::uint32_t w, std::uint32_t t)
                                          {
                                              auto& s = of (h);
                                              if (s.owner == nullptr || w > 10000 || t > 10000 || w == 0 || t == 0) return false;
                                              juce::MessageManager::callAsync (
                                                  [&s, ok = s.alive, w, t]
                                                  {
                                                      if (ok->load() && s.owner != nullptr && s.owner->onResize) s.owner->onResize ((int) w, (int) t);
                                                  });
                                              return true;
                                          },
                                          [] (const c::Host*) { return false; }, [] (const c::Host*) { return false; }, [] (const c::Host*, bool) {} };
            static const c::HostTimer timer { [] (const c::Host* h, std::uint32_t ms, c::Id* id)
                                              {
                                                  auto& s = of (h);
                                                  if (s.timers.size() > 100) return false;
                                                  *id = s.nextTimer++;
                                                  auto t = std::make_unique<Beat> (s, *id);
                                                  t->startTimer ((int) juce::jlimit (8u, 60000u, ms));
                                                  s.timers[*id] = std::move (t);
                                                  return true;
                                              },
                                              [] (const c::Host* h, c::Id id) { return of (h).timers.erase (id) > 0; } };
            static const c::HostAudioPorts audioPorts { [] (const c::Host*, std::uint32_t) { return false; }, [] (const c::Host*, std::uint32_t) {} };
            static const c::HostNotePorts notePorts { [] (const c::Host*) -> std::uint32_t { return 3; }, [] (const c::Host*, std::uint32_t) {} };
            const std::pair<const char*, const void*> all[] = { { "clap.log", &log },
                                                                { "clap.thread-check", &threads },
                                                                { "clap.params", &params },
                                                                { "clap.latency", &latency },
                                                                { "clap.tail", &tail },
                                                                { "clap.state", &state },
                                                                { "clap.gui", &gui },
                                                                { "clap.timer-support", &timer },
                                                                { "clap.audio-ports", &audioPorts },
                                                                { "clap.note-ports", &notePorts } };
            for (auto& [name, x] : all)
                if (id != nullptr && strcmp (id, name) == 0) return x;
            return nullptr;
        }
    };

    union AnyEvent
    {
        c::EventHeader header;
        c::EventNote note;
        c::EventParam param;
        c::EventMidi midi;
        c::EventSysex sysex;
    };
    struct In
    {
        std::vector<AnyEvent> events;
        c::InputEvents list { this, [] (const c::InputEvents* l) -> std::uint32_t { return (std::uint32_t) static_cast<In*> (l->context)->events.size(); },
                              [] (const c::InputEvents* l, std::uint32_t i) -> const c::EventHeader*
                              {
                                  auto& e = static_cast<In*> (l->context)->events;
                                  return i < e.size() ? &e[i].header : nullptr;
                              } };
        In() { events.reserve (8192); }
        void clear() { events.clear(); }
        AnyEvent* add (c::EventType type, size_t size, int time)
        {
            if (events.size() >= 8192) return nullptr;      // never grows on the audio thread
            events.emplace_back();
            auto& e = events.back();
            memset (&e, 0, sizeof (e));
            e.header = { (std::uint32_t) size, (std::uint32_t) std::max (0, time), 0, (std::uint16_t) type, 0 };
            return &e;
        }
    };
    struct Out
    {
        ClapInstance* owner = nullptr;
        juce::MidiBuffer* midi = nullptr;
        int frames = 0;
        c::OutputEvents list { this, [] (const c::OutputEvents* l, const c::EventHeader* h) { return static_cast<Out*> (l->context)->take (h); } };
        bool take (const c::EventHeader* h)
        {
            if (h == nullptr || h->space != 0 || owner == nullptr) return true;
            const int at = juce::jlimit (0, std::max (0, frames - 1), (int) std::min<std::uint32_t> (h->time, 1u << 30));
            switch (h->type)
            {
                case c::evParamValue: owner->heard (*reinterpret_cast<const c::EventParam*> (h)); break;
                case c::evGestureBegin: owner->grabbed (reinterpret_cast<const c::EventGesture*> (h)->param); break;
                case c::evNoteOn:
                case c::evNoteOff:
                {
                    const auto& n = *reinterpret_cast<const c::EventNote*> (h);
                    if (midi == nullptr || n.key < 0 || n.key > 127) break;
                    const int ch = juce::jlimit (0, 15, (int) n.channel) + 1;
                    const float v = (float) juce::jlimit (0.0, 1.0, n.velocity);
                    midi->addEvent (h->type == c::evNoteOn ? juce::MidiMessage::noteOn (ch, n.key, v) : juce::MidiMessage::noteOff (ch, n.key, v), at);
                    break;
                }
                case c::evMidi:
                    if (midi != nullptr)
                    {
                        const auto& m = *reinterpret_cast<const c::EventMidi*> (h);
                        const int size = m.data[0] < 0x80 ? 0 : juce::MidiMessage::getMessageLengthFromFirstByte (m.data[0]);
                        if (size >= 1 && size <= 3) midi->addEvent (m.data, size, at);
                    }
                    break;
                default: break;
            }
            return true;
        }
    };

    ClapInstance (const BusesProperties& b, const juce::PluginDescription& d, std::shared_ptr<Module> m, std::unique_ptr<HostSide> h, const c::Plugin* p, std::vector<Port> i,
                  std::vector<Port> o)
        : AudioPluginInstance (b), module (std::move (m)), host (std::move (h)), plugin (p), description (d), inPorts (std::move (i)), outPorts (std::move (o))
    {
        host->owner = this;
        out.owner = this;
        description.numInputChannels = inPorts.empty() ? 0 : inPorts[0].channels;
        description.numOutputChannels = outPorts.empty() ? 0 : outPorts[0].channels;
        if (const auto* np = extension<c::PluginNotePorts> ("clap.note-ports"); np != nullptr && np->count (plugin, true) > 0)
        {
            c::NotePortInfo n {};
            if (np->get (plugin, 0, true, &n)) dialects = n.dialects;
        }
        if (const auto* e = extension<c::PluginParams> ("clap.params"))
            for (std::uint32_t k = 0; k < std::min<std::uint32_t> (8192, e->count (plugin)); ++k)
            {
                c::ParamInfo pi {};
                if (! e->info (plugin, k, &pi)) continue;
                pi.name[255] = 0;
                if (! std::isfinite (pi.min) || ! std::isfinite (pi.max) || pi.max < pi.min)
                {
                    pi.min = 0;
                    pi.max = 1;
                }
                auto x = std::make_unique<ClapParameter> (*this, pi);
                x->anyDirty = &anyDirty;
                byId[pi.id] = x.get();
                all.push_back (x.get());
                addHostedParameter (std::move (x));
            }
        readValues();
        startTimer (50);
    }

    void deactivate()
    {
        if (! active) return;
        if (processing && plugin->stopProcessing != nullptr)
        {
            const AudioScope a;      // nothing is processing now
            plugin->stopProcessing (plugin);
        }
        processing = active = false;
        plugin->deactivate (plugin);
    }
    // The audio thread says it is in here, then looks whether it may be; the message thread says it may not, then waits for it to
    // have left. Neither ever waits on a lock.
    struct Inside
    {
        explicit Inside (ClapInstance& i) : owner (i)
        {
            owner.inside.store (true);
            may = ! owner.held.load();
            if (! may) owner.inside.store (false);
        }
        ~Inside() { owner.inside.store (false); }
        ClapInstance& owner;
        bool may = false;
    };
    struct Hold
    {
        explicit Hold (ClapInstance& i) : owner (i)
        {
            owner.held.store (true);
            for (int k = 0; k < 500 && owner.inside.load(); ++k) juce::Thread::sleep (1);
            got = ! owner.inside.load();
        }
        ~Hold() { owner.held.store (false); }
        ClapInstance& owner;
        bool got = false;
    };
    // A latency may only change between deactivating and activating, so that is what a plug-in asks for when it wants another.
    void restart()
    {
        if (! active) return;
        const Hold h (*this);
        if (! h.got) return;
        deactivate();
        active = plugin->activate (plugin, sampleRate, 1, (std::uint32_t) maxBlock);
        readLatency();
        readValues();
    }
    void readLatency()
    {
        if (const auto* l = extension<c::PluginLatency> ("clap.latency"); l != nullptr && active) setLatencySamples ((int) std::min<std::uint32_t> (1u << 20, l->get (plugin)));
    }
    void readValues()
    {
        const auto* e = extension<c::PluginParams> ("clap.params");
        if (e == nullptr) return;
        for (auto* p : all)
        {
            double v = 0;
            if (! p->dirty.load() && e->value (plugin, p->info.id, &v) && std::isfinite (v)) p->value.store (p->norm (v), std::memory_order_relaxed);
        }
    }
    void gatherParameters (In& to)
    {
        if (! anyDirty.exchange (false, std::memory_order_acquire)) return;
        for (auto* p : all)
            if (p->dirty.exchange (false, std::memory_order_acquire))
                if (auto* e = to.add (c::evParamValue, sizeof (c::EventParam), 0))
                {
                    e->param.param = p->info.id;
                    e->param.cookie = p->info.cookie;
                    e->param.noteId = -1;
                    e->param.port = e->param.channel = e->param.key = -1;
                    e->param.value = p->plain (p->value.load (std::memory_order_relaxed));
                }
    }
    void flushIfIdle (bool force = false)
    {
        // while it processes, parameters go with the sound
        if ((! force && ! anyDirty) || juce::Time::getMillisecondCounter() - lastProcess.load() < 200) return;
        const auto* e = extension<c::PluginParams> ("clap.params");
        if (e == nullptr) return;
        const Hold h (*this);      // never at the same time as process
        if (! h.got) return;
        idle.clear();
        gatherParameters (idle);
        Out o;
        o.owner = this;
        // while active, the standard counts this as the audio thread's
        std::optional<AudioScope> scope;
        if (active) scope.emplace();
        e->flush (plugin, &idle.list, &o.list);
    }
    void timerCallback() override { flushIfIdle(); }

    void addMidi (const juce::MidiMessageMetadata& m)
    {
        if (m.numBytes < 1) return;
        const int status = m.data[0] & 0xf0;
        if (m.numBytes == 3 && (status == 0x90 || status == 0x80) && (dialects & 1) != 0)
        {
            const bool on = status == 0x90 && m.data[2] > 0;
            if (auto* e = in.add (on ? c::evNoteOn : c::evNoteOff, sizeof (c::EventNote), m.samplePosition))
            {
                e->note.noteId = -1;
                e->note.port = 0;
                e->note.channel = (std::int16_t) (m.data[0] & 15);
                e->note.key = m.data[1];
                e->note.velocity = m.data[2] / 127.0;
            }
            return;
        }
        if ((dialects & 2) == 0 && (dialects & 1) != 0)
        {
            // notes only: what silences has to be said as notes
            if (m.numBytes == 3 && status == 0xb0 && (m.data[1] == 120 || m.data[1] == 123))
                if (auto* e = in.add (m.data[1] == 120 ? c::evNoteChoke : c::evNoteOff, sizeof (c::EventNote), m.samplePosition))
                {
                    e->note.noteId = -1;
                    e->note.port = e->note.channel = e->note.key = -1;
                }
            return;
        }
        if (m.numBytes <= 3)
        {
            if (auto* e = in.add (c::evMidi, sizeof (c::EventMidi), m.samplePosition)) memcpy (e->midi.data, m.data, (size_t) m.numBytes);
        }
        else if (auto* e = in.add (c::evMidiSysex, sizeof (c::EventSysex), m.samplePosition))
        {
            e->sysex.buffer = m.data;
            e->sysex.size = (std::uint32_t) m.numBytes;
        }
    }
    void fillTransport (c::EventTransport& t) const
    {
        t.header = { sizeof (t), 0, 0, c::evTransport, 0 };
        auto* head = getPlayHead();
        if (head == nullptr) return;
        const auto p = head->getPosition();
        if (! p) return;
        const auto fixed = [] (double v) { return (std::int64_t) std::llround (v * c::kFixed); };
        t.flags = c::hasTempo | c::hasBeats | c::hasSeconds | c::hasSignature;
        t.tempo = p->getBpm().orFallback (120);
        t.beats = fixed (p->getPpqPosition().orFallback (0));
        t.seconds = fixed (p->getTimeInSeconds().orFallback (0));
        t.barStart = fixed (p->getPpqPositionOfLastBarStart().orFallback (0));
        t.barNumber = (std::int32_t) p->getBarCount().orFallback (0);
        const auto sig = p->getTimeSignature().orFallback (juce::AudioPlayHead::TimeSignature {});
        t.sigNum = (std::uint16_t) sig.numerator;
        t.sigDenom = (std::uint16_t) sig.denominator;
        if (p->getIsPlaying()) t.flags |= c::isPlaying;
        if (p->getIsRecording()) t.flags |= c::isRecording;
        if (p->getIsLooping())
        {
            const auto l = p->getLoopPoints().orFallback (juce::AudioPlayHead::LoopPoints {});
            t.flags |= c::isLooping;
            t.loopStartBeats = fixed (l.ppqStart);
            t.loopEndBeats = fixed (l.ppqEnd);
            t.loopStartSeconds = fixed (l.ppqStart * 60 / std::max (1.0, t.tempo));
            t.loopEndSeconds = fixed (l.ppqEnd * 60 / std::max (1.0, t.tempo));
        }
    }
    // from the plug-in, on whichever thread it is processed or flushed
    void heard (const c::EventParam& e)
    {
        const auto it = byId.find (e.param);
        if (it == byId.end() || ! std::isfinite (e.value)) return;
        it->second->value.store (it->second->norm (e.value), std::memory_order_relaxed);
        sendParamChangeMessageToListeners (it->second->getParameterIndex(), it->second->getValue());
    }
    void grabbed (c::Id id)
    {
        if (const auto it = byId.find (id); it != byId.end()) sendParamChangeMessageToListeners (it->second->getParameterIndex(), it->second->getValue());
    }

    std::shared_ptr<Module> module;
    std::unique_ptr<HostSide> host;
    const c::Plugin* plugin;
    juce::PluginDescription description;
    std::vector<Port> inPorts, outPorts;
    std::vector<c::AudioBuffer> inBuffers, outBuffers;
    std::vector<ClapParameter*> all;
    std::map<c::Id, ClapParameter*> byId;      // never changes after it is made
    std::atomic<bool> anyDirty { false }, inside { false }, held { false };
    std::atomic<juce::uint32> lastProcess { 0 };
    std::uint32_t dialects = 2;
    In in, idle;
    Out out;
    bool active = false, processing = false;
    int maxBlock = 0;
    double sampleRate = 0;
    std::int64_t steady = 0;
};

juce::String ClapParameter::getText (float v, int most) const
{
    return owner.textFor (*this, plain (v)).substring (0, most);
}
float ClapParameter::getValueForText (const juce::String& t) const
{
    double v = 0;
    return owner.valueFor (*this, t, v) ? norm (v) : norm (t.getDoubleValue());
}

// ================================================================ its window
class ClapEditor final : public juce::AudioProcessorEditor
{
public:
    explicit ClapEditor (ClapInstance& i) : AudioProcessorEditor (i), instance (i), gui (i.extension<c::PluginGui> ("clap.gui"))
    {
        const auto* p = instance.clapPlugin();
        made = gui->create (p, ClapWindow::api(), false);
        std::uint32_t w = 400, h = 300;
        if (made)
        {
            if (gui->setScale != nullptr) gui->setScale (p, juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->scale);
            gui->getSize (p, &w, &h);
            instance.onResize = [this] (int nw, int nh)
            {
                take (nw, nh);
                return true;
            };
        }
        // a plain window of our own for it to live in
        window = std::make_unique<ClapWindow> ((int) w, (int) h);
        addAndMakeVisible (window->holder());
        window->attach();
        take ((int) w, (int) h);
        if (made)
        {
            c::Window win {};
            win.api = ClapWindow::api();
            win.ptr = window->handle();
            if (gui->setParent (p, &win)) gui->show (p);
        }
    }
    ~ClapEditor() override
    {
        instance.onResize = nullptr;
        const auto* p = instance.clapPlugin();
        if (made)
        {
            gui->hide (p);
            gui->destroy (p);
        }
        window.reset();
        processor.editorBeingDeleted (this);
    }
    void resized() override { window->holder().setBounds (getLocalBounds()); }

private:
    void take (int w, int h)
    {
        // plug-ins count in the screen's own pixels
        const double scale = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->scale;
        setSize (juce::jlimit (40, 5000, juce::roundToInt (w / scale)), juce::jlimit (30, 5000, juce::roundToInt (h / scale)));
    }
    ClapInstance& instance;
    const c::PluginGui* gui;
    std::unique_ptr<ClapWindow> window;
    bool made = false;
};

juce::AudioProcessorEditor* ClapInstance::createEditor()
{
    return hasEditor() ? new ClapEditor (*this) : nullptr;
}
}

// ================================================================ the format
void ClapFormat::findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>& found, const juce::String& file)
{
    const auto m = Module::open (file);
    if (! m) return;
    for (std::uint32_t i = 0; i < std::min<std::uint32_t> (1000, m->factory->count (m->factory)); ++i)
        if (const auto* d = m->factory->descriptor (m->factory, i); d != nullptr && d->id != nullptr) found.add (new juce::PluginDescription (describe (*d, file)));
}

juce::FileSearchPath ClapFormat::getDefaultLocationsToSearch()
{
    juce::FileSearchPath p;
    p.add (juce::File (os::sharedPlugins ("CLAP")[0]));
    p.add (os::userPlugins ("CLAP"));
    return p;
}

void ClapFormat::createPluginInstance (const juce::PluginDescription& d, double rate, int block, PluginCreationCallback done)
{
    juce::String error;
    std::unique_ptr<juce::AudioPluginInstance> p = ClapInstance::create (d, error);
    if (p) p->setRateAndBufferSizeDetails (rate, block);
    done (std::move (p), error);
}
}
