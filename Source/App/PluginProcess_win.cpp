#include "App/PluginProcess.h"
#include "App/EditorPanel.h"
#include "App/Theme.h"
#include "Host/Clap.h"
#include "Host/Remote.h"
#include <mutex>
#include <optional>
#include <thread>
#include <windows.h>
#include <avrt.h>

#pragma comment(lib, "avrt.lib")

namespace lb
{
using namespace remote;

namespace
{
class PluginProcess final : private juce::Timer, private juce::AudioProcessorListener
{
public:
    // joined: one of several plug-ins in a shared process, so closing it must leave the process and the others running
    PluginProcess (const juce::String& name, DWORD parentId, bool joined_ = false) : names (name), parentId (parentId), joined (joined_)
    {
        parent = OpenProcess (SYNCHRONIZE, FALSE, parentId);
    }

    bool start()
    {
        memory = OpenFileMappingW (FILE_MAP_ALL_ACCESS, FALSE, names.memory.toWideCharPointer());
        if (memory == nullptr || parent == nullptr) return false;
        shared = static_cast<Shared*> (MapViewOfFile (memory, FILE_MAP_ALL_ACCESS, 0, 0, sizeof (Shared)));
        go = OpenEventW (EVENT_ALL_ACCESS, FALSE, names.go.toWideCharPointer());
        done = OpenEventW (EVENT_ALL_ACCESS, FALSE, names.done.toWideCharPointer());
        quit = OpenEventW (EVENT_ALL_ACCESS, FALSE, names.quit.toWideCharPointer());
        auto ready = OpenEventW (EVENT_ALL_ACCESS, FALSE, names.ready.toWideCharPointer());
        if (shared == nullptr || shared->magic != kMagic || go == nullptr || done == nullptr || quit == nullptr || ready == nullptr) return false;
        shared->touched = -1;
        midi.ensureSize (kMidiBytes);
        if (! wire.connect (names.pipe, parent)) return false;
        wire.start (
            [this] (juce::MemoryBlock&& b)
            {
                // in order, on the message thread
                juce::MessageManager::callAsync ([this, m = std::make_shared<juce::MemoryBlock> (std::move (b))] { messageReceived (*m); });
            },
            [this]
            {
                if (! joined) end (2);
                juce::MessageManager::callAsync ([this] { close(); });      // only this one's pipe went
            });
        SetEvent (ready);
        std::thread ([this] { soundMain(); }).detach();      // this object lives as long as the process
        startTimerHz (20);
        return true;
    }

private:
    [[noreturn]] static void end (UINT code)
    {
        // nothing that was loaded is asked to unload: some plug-ins cannot
        TerminateProcess (GetCurrentProcess(), code);
        for (;;) Sleep (1000);
    }

    // ---------------------------------------------------------------- sound
    void soundMain()
    {
        DWORD task = 0;
        AvSetMmThreadCharacteristicsW (L"Pro Audio", &task);
        const juce::ScopedNoDenormals quiet;
        const HANDLE all[] = { go, quit, parent };
        for (;;)
        {
            const auto r = WaitForMultipleObjects (3, all, FALSE, INFINITE);
            if (r == WAIT_OBJECT_0)
            {
                const auto want = shared->request.load (std::memory_order_acquire);
                if (want == shared->done.load (std::memory_order_relaxed)) continue;
                block();
                shared->done.store (want, std::memory_order_release);
                SetEvent (done);
            }
            else if (r == WAIT_OBJECT_0 + 1)
            {
                juce::MessageManager::callAsync ([this] { close(); });
                if (joined) return;      // the others in this process carry on
                Sleep (4000);
                end (0);
            }
            else
                end (2);      // the program is gone
        }
    }

    void block()
    {
        auto& s = *shared;
        const std::unique_lock<std::mutex> l (soundLock, std::try_to_lock);
        const int n = juce::jlimit (0, kMaxBlock, s.frames);
        midi.clear();
        if (resetting)
        {
            for (auto& o : s.out) memset (o, 0, sizeof (float) * (size_t) n);
            s.midiOutSize = 0;
            return;
        }
        if (! l.owns_lock() || ! device || n == 0)
        {
            // being prepared: silence, or the input as it came
            for (int c = 0; c < 2; ++c)
                if (effect)
                    memcpy (s.out[c], s.in[c], sizeof (float) * (size_t) n);
                else
                    memset (s.out[c], 0, sizeof (float) * (size_t) n);
            s.midiOutSize = 0;
            return;
        }
        takeParameters();
        if (s.resetWanted.exchange (0) != 0)
        {
            if (s.offline != 0)
                guarded ([this] { instance->reset(); });
            else if (! resetting.exchange (true))
                juce::MessageManager::callAsync (
                    [this]
                    {
                        {
                            const std::lock_guard<std::mutex> l2 (soundLock);
                            guarded ([this] { instance->reset(); });
                        }
                        resetting = false;
                    });
        }
        unpackMidi (s.midiIn, s.midiInSize, n, midi);
        float* main[] = { s.out[0], s.out[1] };
        for (int c = 0; c < 2; ++c)
            if (effect)
                memcpy (s.out[c], s.in[c], sizeof (float) * (size_t) n);
            else
                memset (s.out[c], 0, sizeof (float) * (size_t) n);
        float* side[] = { s.in[2], s.in[3] };
        juce::AudioBuffer<float> audio (main, 2, n), sideAudio (side, 2, n);
        ProcessContext c;
        c.rate = rate;
        c.bpm = s.bpm;
        c.beat = s.beat;
        c.beatsPerBar = std::max (1, s.beatsPerBar);
        c.playing = s.playing != 0;
        c.recording = s.recording != 0;
        c.loop = s.loop != 0;
        c.loopStart = s.loopStart;
        c.loopEnd = s.loopEnd;
        c.sample = s.sample;
        c.offline = s.offline != 0;
        // sorted and inside the block, whatever the other side wrote
        int moves = 0;
        for (int i = 0; i < juce::jlimit (0, Device::kMostMoves, s.moves); ++i)
        {
            auto e = s.moving[i];
            e.at = juce::jlimit (moves > 0 ? device->moving[moves - 1].at : 0, n - 1, e.at);
            if (e.param >= 0 && e.param < kMaxParams && std::isfinite (e.value)) device->moving[moves++] = e;
        }
        device->moves = moves;
        device->run (audio, midi, s.hasSide != 0 ? &sideAudio : nullptr, c);
        device->moves = 0;
        if (device->crashed) end (3);
        packMidi (midi, s.midiOut, s.midiOutSize);
    }

    void takeParameters()
    {
        auto& s = *shared;
        if (s.anyDirty.exchange (0, std::memory_order_acquire) == 0) return;
        for (int w = 0; w < kMaxParams / 64; ++w)
        {
            auto bits = s.dirty[w].exchange (0, std::memory_order_acquire);
            while (bits != 0)
            {
                unsigned long b = 0;
                _BitScanForward64 (&b, bits);
                bits &= bits - 1;
                const int k = w * 64 + (int) b;
                const float v = s.wanted[k].load (std::memory_order_relaxed);
                device->automate (k, v);
                s.current[k].store (v, std::memory_order_relaxed);
            }
        }
    }

    // ---------------------------------------------------------------- messages
    void answer (int id, const juce::MemoryBlock& b) { post (Msg::reply, id, b); }
    void post (Msg m, int id, const juce::MemoryBlock& b)
    {
        juce::MemoryOutputStream out;
        out.writeInt ((int) m);
        out.writeInt (id);
        out.write (b.getData(), b.getSize());
        wire.send (out.getMemoryBlock());
    }

    void messageReceived (const juce::MemoryBlock& b)
    {
        if (b.getSize() < 8) return;
        juce::MemoryInputStream in (b, false);
        const auto m = (Msg) in.readInt();
        const int id = in.readInt();
        const juce::MemoryBlock rest (static_cast<const char*> (b.getData()) + 8, b.getSize() - 8);
        if (m == Msg::open) return open (id, in);
        if (m == Msg::host)
        {
            // this is the shared process: one more plug-in, on objects of its own; it lives as long as the process
            auto* more = new PluginProcess (in.readString(), parentId, true);
            if (! more->start()) delete more;
            return;
        }
        if (! device) return;
        {
            // what was moved before the question comes before the answer
            const std::lock_guard<std::mutex> l (soundLock);
            takeParameters();
        }
        juce::MemoryBlock out;
        switch (m)
        {
            case Msg::prepare:
            {
                rate = in.readDouble();
                const int n = in.readInt();
                const std::lock_guard<std::mutex> l (soundLock);
                device->setOffline (shared->offline != 0);
                device->prepare (rate, n);
                shared->latency = device->latency();
                if (device->crashed) end (3);
                break;
            }
            case Msg::getState:
                if (const auto s = device->state()) out = *s;
                break;
            case Msg::setState:
                device->setState (rest);
                refresh();
                break;
            case Msg::getText:
            {
                const int k = in.readInt();
                const float v = in.readFloat();
                juce::String t;
                guarded (
                    [&]
                    {
                        if (auto* p = instance->getParameters()[k]) t = p->getText (v, 64);
                    });
                out.append (t.toRawUTF8(), t.getNumBytesAsUTF8());
                break;
            }
            case Msg::setProgram:
                guarded ([&] { instance->setCurrentProgram (in.readInt()); });
                refresh();
                break;
            case Msg::getPreset:
            {
                const auto f = juce::File::createTempFile (".vstpreset");
                if (device->savePreset (f)) f.loadFileAsData (out);
                f.deleteFile();
                break;
            }
            case Msg::setPreset:
            {
                const auto f = juce::File::createTempFile (".vstpreset");
                f.replaceWithData (rest.getData(), rest.getSize());
                const char ok = device->loadPreset (f) ? 1 : 0;
                f.deleteFile();
                out.append (&ok, 1);
                refresh();
                break;
            }
            case Msg::showEditor:
            {
                // where it was last time in this song, and whether it is pinned
                if (rest.getSize() >= 10)
                {
                    place = { in.readInt(), in.readInt() };
                    placed = in.readBool();
                    pinned = in.readBool();
                }
                showEditor();
                return;
            }
            case Msg::hideEditor: window.reset(); return;
            case Msg::status:
                statusText = in.readString();
                canAutomate = in.readBool();
                bypassed = in.readBool();
                if (window) window->panel->setStatus (statusText, canAutomate, bypassed);
                return;
            default: return;
        }
        answer (id, out);
    }

    void open (int id, juce::MemoryInputStream& in)
    {
        juce::PluginDescription d;
        const auto xml = juce::parseXML (in.readString());
        rate = in.readDouble();
        const int n = in.readInt();
        presetFolders = juce::StringArray::fromLines (in.readString());
        juce::Desktop::getInstance().setGlobalScaleFactor (juce::jlimit (0.7f, 2.0f, in.readFloat()));
        juce::String error;
        bool ok = xml != nullptr && d.loadFromXml (*xml);
        if (ok)
        {
            formats.addFormat (new juce::VST3PluginFormat());
            formats.addFormat (new ClapFormat());
            ok = guarded (
                [&]
                {
                    auto p = formats.createPluginInstance (d, rate, n, error);
                    if (! p) return;
                    instance = p.get();
                    device = std::make_unique<PluginDevice> (std::move (p));
                });
            if (! ok) end (3);      // half-opened by a crash
        }
        juce::MemoryOutputStream out;
        out.writeBool (device != nullptr);
        if (! device)
        {
            out.writeString (error);
            answer (id, out.getMemoryBlock());
            return;
        }
        instance->addListener (this);
        effect = instance->getMainBusNumInputChannels() > 0;
        shared->latency = juce::jlimit (0, 1 << 20, instance->getLatencySamples());
        name = d.name;
        out.writeBool (effect);
        out.writeBool (device->hasSidechain());
        out.writeInt (shared->latency.load());
        out.writeDouble (instance->getTailLengthSeconds());
        const int np = std::min (500, instance->getNumPrograms());
        out.writeInt (np);
        out.writeInt (instance->getCurrentProgram());
        for (int i = 0; i < np; ++i) out.writeString (instance->getProgramName (i));
        const auto& ps = instance->getParameters();
        const int count = std::min (kMaxParams, ps.size());
        out.writeInt (count);
        for (int i = 0; i < count; ++i)
        {
            auto* p = ps.getUnchecked (i);
            auto* h = dynamic_cast<juce::HostedAudioProcessorParameter*> (p);
            out.writeString (h != nullptr ? h->getParameterID() : juce::String (i));
            out.writeString (p->getName (128));
            out.writeString (p->getLabel());
            out.writeFloat (p->getDefaultValue());
            out.writeInt (p->getNumSteps());
            out.writeInt ((p->isDiscrete() ? 1 : 0) | (p->isBoolean() ? 2 : 0) | (p->isAutomatable() ? 4 : 0) | (p->isMetaParameter() ? 8 : 0));
        }
        refresh();
        answer (id, out.getMemoryBlock());
    }

    void refresh()
    {
        const auto& ps = instance->getParameters();
        guarded (
            [&]
            {
                for (int i = 0; i < std::min (kMaxParams, ps.size()); ++i)
                    if ((shared->dirty[i / 64].load (std::memory_order_relaxed) >> (i % 64) & 1) == 0)
                        shared->current[i].store (ps.getUnchecked (i)->getValue(), std::memory_order_relaxed);
            });
    }

    void timerCallback() override
    {
        if (! device) return;
        // while nothing plays, nobody else takes the program's parameter moves
        const auto r = shared->request.load();
        if (r == lastRequest)
        {
            const std::unique_lock<std::mutex> l (soundLock, std::try_to_lock);
            if (l.owns_lock()) takeParameters();
        }
        lastRequest = r;
        refresh();
        if (window)
        {
            // pinned: always above; otherwise only while Loopblade is in front
            const bool top = pinned || shared->appActive != 0;
            if (window->isAlwaysOnTop() != top) window->setAlwaysOnTop (top);
        }
    }

    void audioProcessorParameterChanged (juce::AudioProcessor*, int i, float v) override
    {
        if (i < 0 || i >= kMaxParams) return;
        shared->current[i].store (v, std::memory_order_relaxed);
        touch (i);
    }
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int i) override { touch (i); }
    void touch (int i)
    {
        shared->touched.store (i, std::memory_order_relaxed);
        shared->touchCount.fetch_add (1, std::memory_order_release);
    }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& c) override
    {
        if (c.latencyChanged) shared->latency = juce::jlimit (0, 1 << 20, instance->getLatencySamples());
    }

    // ---------------------------------------------------------------- the window
    struct Window final : juce::DocumentWindow
    {
        Window (const juce::String& n, std::unique_ptr<EditorPanel> p, std::function<void()> c, std::optional<juce::Point<int>> at)
            : DocumentWindow (n, col::themed (0xff0a0e13), closeButton | minimiseButton), panel (p.get()), closed (std::move (c))
        {
            setUsingNativeTitleBar (true);
            setContentOwned (p.release(), true);
            setResizable (false, false);
            centreWithSize (getWidth(), getHeight());
            // where it was, if that is still on a screen
            if (at && juce::Desktop::getInstance().getDisplays().getDisplayForPoint (*at + juce::Point<int> (40, 20)) != nullptr) setTopLeftPosition (*at);
            setVisible (true);
            ready = true;
        }
        ~Window() override { clearContentComponent(); }
        int getDesktopWindowStyleFlags() const override { return DocumentWindow::getDesktopWindowStyleFlags() & ~juce::ComponentPeer::windowAppearsOnTaskbar; }
        void closeButtonPressed() override { closed(); }
        void moved() override
        {
            DocumentWindow::moved();
            if (ready && onMoved) onMoved (getScreenPosition());
        }
        EditorPanel* panel;
        std::function<void()> closed;
        std::function<void (juce::Point<int>)> onMoved;
        bool ready = false;
    };

    void showEditor()
    {
        if (! window)
        {
            EditorActions a;
            a.automate = [this] { post (Msg::automate, 0, {}); };
            a.learn = [this] { post (Msg::learn, 0, {}); };
            a.bypass = [this] (bool on)
            {
                const char c = on ? 1 : 0;
                post (Msg::bypass, 0, { &c, 1 });
            };
            a.presets = [this]
            {
                std::vector<juce::File> out;
                for (auto& f : presetFolders)
                    if (juce::File::isAbsolutePath (f))
                        for (auto& x : juce::File (f).findChildFiles (juce::File::findFiles, true, "*.vstpreset"))
                            if (out.size() < 2000) out.push_back (x);
                return out;
            };
            a.presetFolder = [this] { return juce::File (presetFolders[presetFolders.size() - 1]); };
            a.say = [] (const juce::String& t) { juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Loopblade", t); };
            a.pinned = pinned;
            a.pin = [this] (bool on)
            {
                pinned = on;
                const char c = on ? 1 : 0;
                post (Msg::pinned, 0, { &c, 1 });
                if (window) window->setAlwaysOnTop (on || shared->appActive != 0);
            };
            window = std::make_unique<Window> (
                name, std::make_unique<EditorPanel> (*device, std::move (a)),
                [this]
                {
                    juce::MessageManager::callAsync (
                        [this]
                        {
                            window.reset();
                            post (Msg::editorClosed, 0, {});
                        });
                },
                placed ? std::optional<juce::Point<int>> (place) : std::nullopt);
            window->onMoved = [this] (juce::Point<int> p)
            {
                place = p;
                placed = true;
                juce::MemoryOutputStream out;
                out.writeInt (p.x);
                out.writeInt (p.y);
                post (Msg::editorMoved, 0, out.getMemoryBlock());
            };
            if (pinned) window->setAlwaysOnTop (true);
            window->panel->setStatus (statusText.isEmpty() ? juce::String ("Move a control, then automate it here") : statusText, canAutomate, bypassed);
        }
        window->setMinimised (false);
        window->toFront (true);
    }

    void close()
    {
        if (closed) return;
        closed = true;
        window.reset();
        if (joined)
        {
            // only this plug-in goes; one that cannot be closed safely is left resting until the process ends
            stopTimer();
            if (device && ! PluginDevice::cannotClose (name))
            {
                const std::lock_guard<std::mutex> l (soundLock);
                instance->removeListener (this);
                device.reset();
            }
            return;
        }
        if (device && PluginDevice::cannotClose (name)) end (0);
        {
            const std::lock_guard<std::mutex> l (soundLock);
            if (device) instance->removeListener (this);
            device.reset();
        }
        end (0);
    }

    const Names names;
    const DWORD parentId;
    const bool joined;
    bool closed = false, placed = false, pinned = false;
    juce::Point<int> place;
    Wire wire;
    HANDLE parent = nullptr, memory = nullptr, go = nullptr, done = nullptr, quit = nullptr;
    Shared* shared = nullptr;
    juce::AudioPluginFormatManager formats;
    juce::AudioPluginInstance* instance = nullptr;
    std::unique_ptr<PluginDevice> device;
    std::unique_ptr<Window> window;
    std::mutex soundLock;      // between this process's own two threads; the program never waits for it
    juce::MidiBuffer midi;
    juce::String name, statusText;
    juce::StringArray presetFolders;
    std::atomic<bool> resetting { false };
    bool effect = false, canAutomate = false, bypassed = false;
    double rate = 48000;
    juce::uint32 lastRequest = 0;
};
}

bool startPluginProcessIfAsked (const juce::StringArray& args)
{
    const int at = args.indexOf ("--plugin-host");
    if (at < 0 || at + 2 >= args.size()) return false;
    // a crash here is reported by the program, not by Windows
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    juce::LookAndFeel::setDefaultLookAndFeel (new Look());
    auto* p = new PluginProcess (args[at + 1], (DWORD) args[at + 2].getLargeIntValue());
    if (! p->start()) TerminateProcess (GetCurrentProcess(), 4);
    return true;
}
}
