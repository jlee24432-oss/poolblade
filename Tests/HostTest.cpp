// Scans every installed VST3 as the program would, then drives each one, in its own process, as a song would.
//   HostTest                 everything
//   HostTest name            only plug-ins whose name contains this
#include "Host/Loopback.h"
#include "Core/DjLibrary.h"
#include "Engine/AutoMix.h"
#include "Engine/DeckMidi.h"
#include "Engine/DeckWords.h"
#include "Engine/KeyEar.h"
#include "Engine/Chop.h"
#include <mutex>
#include "../Homebrew/Common/LoopbladeLink.h"
#include "Check.h"
#include "App/Pages.h"
#include "App/PluginProcess.h"
#include "App/Studio.h"
#include "App/Theme.h"
#include "Engine/Freeze.h"
#include "Host/Pack.h"
#include "Host/Separate.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#include <avrt.h>
#pragma comment(lib, "avrt.lib")      // named here too: Core/Os_win.cpp is not in every build
#else
#include <signal.h>
#include <unistd.h>
#endif

using namespace lb;

// the program beside this test, as this system names it
#if JUCE_WINDOWS
static const char* const kProgram = "Loopblade.exe";
#else
static const char* const kProgram = "Loopblade";
#endif

namespace
{
juce::uint32 thisProcess()
{
#ifdef _WIN32
    return GetCurrentProcessId();
#else
    return (juce::uint32) getpid();
#endif
}
}

namespace lbtest
{
std::vector<Test>& tests()
{
    static std::vector<Test> t;
    return t;
}
void fail (const char*, int line, const juce::String& what)
{
    ++failures;
    std::printf ("FAILED line %d: %s\n", line, what.toRawUTF8());
}
}

namespace
{
using namespace lbtest;
juce::File exe()
{
    return juce::File::getSpecialLocation (juce::File::currentExecutableFile);
}
juce::File dataFolder()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("loopblade-hosttest");
}

void pumpMessages (int ms)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (ms);
}

void step (const char* s)
{
    std::printf ("\n@@%s\n", s);
    std::fflush (stdout);
}

// Everything one plug-in is put through. Runs in a child process.
int drive (const juce::String& identifier, bool apart)
{
    PluginLibrary lib (dataFolder(), exe());
    lib.start ({});
    lib.apart = apart ? PluginLibrary::Apart::all : PluginLibrary::Apart::none;
    const PluginEntry* entry = nullptr;
    for (auto& e : lib.entries())
        if (e.desc.createIdentifierString() == identifier) entry = &e;
    if (entry == nullptr) return 9;
    const auto ref = entry->ref();
    step ("open");
    Bench b;
    juce::String error;
    std::shared_ptr<PluginDevice> dev;
    std::vector<std::shared_ptr<PluginDevice>> all;
    b.engine.builder.makePlugin = [&] (const DeviceModel& m) -> DevicePtr
    {
        auto d = lib.open (m.plugin, m.state, error);
        if (d) all.push_back (d);
        dev = d;
        return d;
    };
    Project p = emptyProject();
    Id channel = 0, track = 0;
    if (ref.instrument)
    {
        auto& c = p.addPluginChannel (ref);
        channel = c.id;
    }
    else
    {
        // an effect is fed by a synth, with a drum on its side-chain
        auto& c = p.addChannel (DeviceKind::synth, "Feed");
        channel = c.id;
        track = p.addTrack ("Fx").id;
        p.channel (channel)->track = track;
        const Id key = p.addTrack ("Key").id;
        auto& k = p.addChannel (DeviceKind::drums, "Kick");
        k.track = key;
        auto d = p.makeDevice (DeviceKind::plugin);
        d.plugin = ref;
        d.sidechain = key;
        p.track (track)->fx.push_back (d);
    }
    auto* pat = p.editPattern (p.patterns[0]->id);
    for (int i = 0; i < 16; i += 2)
        for (int k : { 48, 60, 64 }) pat->notes[channel].push_back ({ i * kStep, kStep, k, 0.8f });
    sortNotes (pat->notes[channel]);
    p.loop = true;
    p.loopEnd = kPpq * 4;
    p.lanes[0].clips.push_back (p.makePatternClip (p.patterns[0]->id, 0));
    validate (p);
    b.engine.sync (p);
    if (dev == nullptr)
    {
        std::printf ("cannot open: %s\n", error.toRawUTF8());
        return 8;
    }
    auto* plugin = dev.get();
    pumpMessages (300);
    step ("play");
    b.engine.play();
    juce::Random r (1);
    float peak = 0;
    const auto run = [&] (double seconds, bool wild)
    {
        juce::AudioBuffer<float> out (2, 1024);
        for (double t = 0; t < seconds;)
        {
            const int n = wild ? 1 + r.nextInt (1024) : 480;
            b.engine.process (nullptr, 0, out.getArrayOfWritePointers(), 2, n);
            const float m = out.getMagnitude (0, n);
            CHECK (std::isfinite (m));
            peak = std::max (peak, m);
            t += n / 48000.0;
        }
        b.engine.pump();
        pumpMessages (5);
    };
    run (2, false);
    const double began = juce::Time::getMillisecondCounterHiRes();
    run (3, false);
    const double load = (juce::Time::getMillisecondCounterHiRes() - began) / 3000;
    CHECK (! plugin->crashed);
    step ("editor");
    juce::String size = "none";
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed;
        juce::AudioPluginInstance& inst = plugin->plugin();
        if (auto* away = plugin->remote())
        {
            away->showEditor();
            for (int i = 0; i < 15; ++i)
            {
                run (0.05, false);
                pumpMessages (30);
            }
            CHECK (away->check());
            size = "apart";
            away->hideEditor();
        }
        CHECK (guarded ([&] { ed.reset (inst.hasEditor() ? inst.createEditorIfNeeded() : nullptr); }));
        if (ed)
        {
            size = juce::String (ed->getWidth()) + "x" + juce::String (ed->getHeight());
            ed->setVisible (true);
            ed->addToDesktop (juce::ComponentPeer::windowIsTemporary);
            ed->setTopLeftPosition (40, 40);
            for (int i = 0; i < 10; ++i)
            {
                run (0.05, false);
                pumpMessages (30);
            }
            ed->removeFromDesktop();
        }
    }
    step ("automate");
    const int params = plugin->plugin().getParameters().size();
    for (int i = 0; i < 400 && params > 0; ++i)
    {
        const int k = r.nextInt (params);
        auto* par = plugin->plugin().getParameters()[k];
        const float was = par->getValue();
        plugin->automate (k, r.nextFloat());
        if (i % 8 == 0) run (0.02, true);
        plugin->automate (k, was);
    }
    run (0.2, false);
    step ("state");
    const auto s = plugin->state();
    CHECK (s != nullptr);
    int same = -1;
    if (s && ! s->isEmpty())
    {
        auto q = p;
        q.forEachDevice (
            [&] (DeviceModel& d)
            {
                if (d.kind == DeviceKind::plugin) d.state = s;
            });
        // a second project with the saved state, through a file
        const auto text = toText (q);
        auto back = fromText ({ text.toRawUTF8(), text.getNumBytesAsUTF8() });
        CHECK (back.ok);
        Bench second;
        std::shared_ptr<PluginDevice> other;
        second.engine.builder.makePlugin = [&] (const DeviceModel& m) -> DevicePtr { return other = lib.open (m.plugin, m.state, error); };
        second.engine.sync (back.project);
        CHECK ((other != nullptr) != (! apart && PluginDevice::cannotClose (ref.name)));      // those are refused a second copy
        if (other)
        {
            pumpMessages (200);
            second.engine.play();
            second.run (24000, 512);
            const auto& pa = plugin->plugin().getParameters();
            const auto& pb = other->plugin().getParameters();
            same = 0;
            for (int i = 0; i < std::min (pa.size(), pb.size()); ++i) same += std::abs (pa[i]->getValue() - pb[i]->getValue()) < 0.02f ? 1 : 0;
            CHECK (! other->crashed);
        }
    }
    step ("damaged state");
    for (int i = 0; i < 6 && s && s->getSize() > 8; ++i)
    {
        juce::MemoryBlock bad (*s);
        if (i == 5)
            bad.setSize (bad.getSize() / 2);
        else
            for (int k = 0; k < 8; ++k) static_cast<char*> (bad.getData())[r.nextInt ((int) bad.getSize())] = (char) r.nextInt (256);
        if (! plugin->setState (bad)) std::printf ("note: raised an exception on damaged state (contained)\n");
        run (0.1, true);
    }
    if (s) plugin->setState (*s);
    step ("bypass, rate, offline");
    p.forEachDevice (
        [] (DeviceModel& d)
        {
            if (d.kind == DeviceKind::plugin) d.bypass = true;
        });
    b.engine.sync (p);
    run (0.2, true);
    p.forEachDevice ([] (DeviceModel& d) { d.bypass = false; });
    for (double rate : { 44100.0, 96000.0, 48000.0 })
    {
        b.engine.prepare (rate);
        b.engine.sync (p);
        b.engine.play();
        run (0.3, true);
    }
    p.loop = false;
    b.engine.sync (p);
    const auto song = renderOffline (b.engine, 0, 4, 1, 512);
    CHECK (std::isfinite (song.getMagnitude (0, song.getNumSamples())));
    CHECK (! plugin->crashed);
    step ("close");
    std::printf ("\nRESULT peak %.2f load %.1f%% latency %d params %d editor %s restored %d side %d\n", peak, load * 100, plugin->latency(), params, size.toRawUTF8(), same,
                 plugin->hasSidechain() ? 1 : 0);
    std::fflush (stdout);
    p.channels.clear();
    for (auto& t : p.tracks) t.fx.clear();
    validate (p);
    b.engine.sync (p);
    b.run (2048);
    all.clear();
    dev.reset();
    pumpMessages (200);
    step ("closed");
    return failures == 0 ? 0 : 1;
}

// Plug-ins apart: killing and freezing one must leave the program, the sound of the others and the settings alone.
int sandbox()
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    const auto work = dataFolder().getChildFile ("sandbox");
    work.deleteRecursively();
    work.createDirectory();
    dataFolder().getChildFile ("plugins.xml").copyFileTo (work.getChildFile ("plugins.xml"));
    const auto ms = [] { return juce::Time::getMillisecondCounterHiRes(); };
    juce::StringArray said;
    struct Ear final : Studio::Watcher
    {
        juce::StringArray& to;
        explicit Ear (juce::StringArray& t) : to (t) {}
        void studioToast (const juce::String& s, bool) override { to.add (s); }
    } ear (said);
#ifdef _WIN32
    const auto alive = [] (juce::uint32 pid)
    {
        HANDLE h = OpenProcess (SYNCHRONIZE, FALSE, pid);
        const bool yes = h != nullptr && WaitForSingleObject (h, 0) == WAIT_TIMEOUT;
        if (h != nullptr) CloseHandle (h);
        return yes;
    };
    const auto kill = [] (juce::uint32 pid)
    {
        HANDLE h = OpenProcess (PROCESS_TERMINATE, FALSE, pid);
        TerminateProcess (h, 0xdead);
        CloseHandle (h);
    };
    const auto freeze = [] (juce::uint32 pid, bool on)
    {
        using F = LONG (NTAPI*) (HANDLE);
        static const auto suspend = reinterpret_cast<F> (reinterpret_cast<void*> (GetProcAddress (GetModuleHandleW (L"ntdll"), "NtSuspendProcess")));
        static const auto resume = reinterpret_cast<F> (reinterpret_cast<void*> (GetProcAddress (GetModuleHandleW (L"ntdll"), "NtResumeProcess")));
        HANDLE h = OpenProcess (PROCESS_SUSPEND_RESUME, FALSE, pid);
        (on ? suspend : resume) (h);
        CloseHandle (h);
    };
#else
    const auto alive = [] (juce::uint32 pid) { return ::kill ((pid_t) pid, 0) == 0; };
    const auto kill = [] (juce::uint32 pid) { ::kill ((pid_t) pid, SIGKILL); };
    const auto freeze = [] (juce::uint32 pid, bool on) { ::kill ((pid_t) pid, on ? SIGSTOP : SIGCONT); };
#endif
    juce::uint32 first = 0, second = 0;
    {
        Studio s (work, exe(), false);
        s.addListener (&ear);
        s.library.start ({});
        CHECK (s.library.apart == PluginLibrary::Apart::all);
        pumpMessages (200);
        PluginRef a, b;
        for (auto& e : s.library.entries())
            if (! e.hidden)
            {
                if (e.desc.name == "AC3D") a = e.ref();
                if (e.desc.name == "PUNCH-12") b = e.ref();
            }
        // ---- the same sound apart as inside, to the bit
        const auto render = [&] (PluginLibrary::Apart how)
        {
            s.library.apart = how;
            Bench bench;
            juce::String error;
            bench.engine.builder.makePlugin = [&] (const DeviceModel& m) -> DevicePtr { return s.library.open (m.plugin, m.state, error); };
            Project p = emptyProject();
            const Id ch = p.addPluginChannel (b).id;
            auto* pat = p.editPattern (p.patterns[0]->id);
            for (int i = 0; i < 16; ++i) pat->notes[ch].push_back ({ i * kStep + (i % 3) * 17, kStep, 36 + i % 12, 0.4f + 0.03f * (float) i });
            p.lanes[0].clips.push_back (p.makePatternClip (p.patterns[0]->id, 0));
            {
                // and with a knob moving all the while
                Clip c;
                c.id = p.newId();
                c.type = ClipType::automation;
                c.length = kPpq * 4;
                c.target = { Target::Kind::device, p.channel (ch)->inst.id, 2 };
                c.points = { { 0, 0.2f, 0 }, { kPpq * 2 + 1, 0.8f, 0 }, { kPpq * 2 + 2, 0.4f, 0 }, { kPpq * 4, 0.5f, 0 } };
                p.lanes[1].clips.push_back (c);
            }
            validate (p);
            bench.engine.sync (p);
            pumpMessages (800);
            return renderOffline (bench.engine, 0, 4, 0.5, 512);
        };
        const auto inside = render (PluginLibrary::Apart::none), apart = render (PluginLibrary::Apart::all);
        float worst = 0;
        CHECK_EQ (inside.getNumSamples(), apart.getNumSamples());
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < std::min (inside.getNumSamples(), apart.getNumSamples()); ++i)
                worst = std::max (worst, std::abs (inside.getSample (c, i) - apart.getSample (c, i)));
        std::printf ("[inside against apart: loudest %.3f, difference %.7f]\n", inside.getMagnitude (0, inside.getNumSamples()), worst);
        CHECK (inside.getMagnitude (0, inside.getNumSamples()) > 0.01f);
        CHECK (worst < 1e-6f);
        // ---- a song with two
        s.newProject (Project::blank());
        const Id one = s.addPlugin (a), two = s.addPlugin (b);
        s.closeEditor (one);
        s.closeEditor (two);
        CHECK (s.pluginDevice (one) != nullptr && s.pluginDevice (one)->remote() != nullptr);
        CHECK (s.pluginDevice (two) != nullptr && s.pluginDevice (two)->remote() != nullptr);
        if (s.pluginDevice (one) == nullptr || s.pluginDevice (two) == nullptr) return 1;
        s.doc.edit ("notes",
                    [&] (Project& p)
                    {
                        auto* pat = p.editPattern (p.patterns[0]->id);
                        for (auto& c : p.channels)
                            for (int i = 0; i < 16; i += 2) pat->notes[c.id].push_back ({ i * kStep, kStep, 48, 0.8f });
                        p.lanes[0].clips.push_back (p.makePatternClip (pat->id, 0));
                        p.loop = true;
                        p.loopEnd = kPpq * 4;
                    });
        const auto params = s.usefulParams (one);
        const int k = params[2].first;
        auto* par = s.pluginDevice (one)->plugin().getParameters()[k];
        CHECK (par->getName (40).isNotEmpty() && par->getText (0.5f, 20).isNotEmpty());
        s.setTarget ({ Target::Kind::device, one, k }, 0.37f, true);
        pumpMessages (400);      // nothing is playing: it has to arrive all the same
        s.gatherStates();
        std::atomic<bool> quit { false };
        std::atomic<float> peak { 0 }, slowest { 0 };
        std::atomic<int> bad { 0 }, blocks { 0 };
        std::thread audio (
            [&]
            {
#ifdef _WIN32
                SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
#endif
                juce::AudioBuffer<float> o (2, 480);
                while (! quit)
                {
                    const double t = ms();
                    s.engine.process (nullptr, 0, o.getArrayOfWritePointers(), 2, 480);
                    const float took = (float) (ms() - t), m = o.getMagnitude (0, 480);
                    if (! std::isfinite (m)) ++bad;
                    peak = std::max (peak.load(), m);
                    slowest = std::max (slowest.load(), took);
                    ++blocks;
                    juce::Thread::sleep (std::max (1, 10 - (int) took));
                }
            });
        s.engine.play();
        pumpMessages (2500);
        CHECK (peak > 0.01f);
        std::printf ("[two apart, playing: slowest block %.2f ms]\n", slowest.load());
        // ---- silence everything: at once, quickly, and the sound comes back
        slowest = 0;
        for (int i = 0; i < 20; ++i)
        {
            s.engine.panic();
            pumpMessages (60);
        }
        std::printf ("[silenced twenty times: slowest block %.2f ms]\n", slowest.load());
        peak = 0;
        pumpMessages (2500);
        CHECK (peak > 0.01f);
        // ---- windows
        s.openEditor (one);
        pumpMessages (1500);
        CHECK (s.pluginDevice (one)->remote()->isEditorShown());
        // finding another process's window, closing and moving it as the user would: asked of Windows itself
#ifdef _WIN32
        struct Find
        {
            DWORD pid;
            HWND found;
        } find { s.pluginDevice (one)->remote()->processId(), nullptr };
        const auto look = [&find]
        {
            find.found = nullptr;
            EnumWindows (
                [] (HWND h, LPARAM p) -> BOOL
                {
                    auto* f = reinterpret_cast<Find*> (p);
                    DWORD id = 0;
                    GetWindowThreadProcessId (h, &id);
                    wchar_t t[64] {};
                    GetWindowTextW (h, t, 60);
                    if (id == f->pid && IsWindowVisible (h) != 0 && wcsstr (t, L"AC3D") != nullptr) f->found = h;
                    return TRUE;
                },
                reinterpret_cast<LPARAM> (&find));
            return find.found != nullptr;
        };
        CHECK (look());
        if (find.found != nullptr) PostMessageW (find.found, WM_CLOSE, 0, 0);      // as the user would
        pumpMessages (800);
        CHECK (! look());
        CHECK (! s.pluginDevice (one)->remote()->isEditorShown());
        // ---- the window of a plug-in in its own process: opens where the song says, pinned on top, and its moves come back
        s.rememberEditor (one, juce::Point<int> (210, 190), true);
        s.openEditor (one);
        pumpMessages (1500);
        CHECK (look());
        if (find.found != nullptr)
        {
            RECT rect {};
            GetWindowRect (find.found, &rect);
            const bool top = (GetWindowLongW (find.found, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
            std::printf ("[its own window at %d,%d, on top %d]\n", (int) rect.left, (int) rect.top, top ? 1 : 0);
            CHECK (std::abs (rect.left - 210) < 60 && std::abs (rect.top - 190) < 60 && top);
            SetWindowPos (find.found, nullptr, 330, 260, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            pumpMessages (800);
            const auto place = s.editorPlace (one);
            std::printf ("[moved, the song now says %d,%d]\n", place.x, place.y);
            CHECK (place.placed && place.pinned && std::abs (place.x - 330) < 60 && std::abs (place.y - 260) < 60);
            PostMessageW (find.found, WM_CLOSE, 0, 0);
            pumpMessages (800);
        }
#endif
        // ---- one is killed
        first = s.pluginDevice (one)->remote()->processId();
        second = s.pluginDevice (two)->remote()->processId();
        CHECK (first != second && first != thisProcess());
        slowest = 0;
        kill (first);
        pumpMessages (1500);
        std::printf ("[killed: slowest block %.2f ms; %s]\n", slowest.load(), said.joinIntoString (" / ").toRawUTF8());
        CHECK (slowest < 60);
        CHECK (said.joinIntoString (" ").contains ("AC3D crashed"));
        CHECK (alive (second));
        for (int i = 0; i < 100 && (s.pluginDevice (one) == nullptr || s.pluginDevice (one)->crashed); ++i) pumpMessages (50);
        CHECK (s.pluginDevice (one) != nullptr && ! s.pluginDevice (one)->crashed);
        if (s.pluginDevice (one) != nullptr)
        {
            CHECK (s.pluginDevice (one)->remote()->processId() != first);
            CHECK_NEAR (s.pluginDevice (one)->plugin().getParameters()[k]->getValue(), 0.37, 0.02);      // with its settings
            // ---- again at once: it stays off, and opening it starts it
            kill (s.pluginDevice (one)->remote()->processId());
            pumpMessages (1500);
            CHECK (s.pluginDevice (one)->crashed);
            CHECK (said.joinIntoString (" ").contains ("again, so it is switched off"));
            s.openEditor (one);
            pumpMessages (1000);
            CHECK (! s.pluginDevice (one)->crashed);
            s.closeEditor (one);
            pumpMessages (300);
        }
        // ---- the other one freezes, and wakes
        peak = 0;
        slowest = 0;
        freeze (second, true);
        pumpMessages (1500);
        const float during = slowest;
        freeze (second, false);
        pumpMessages (1000);
        CHECK (s.pluginDevice (two) != nullptr && ! s.pluginDevice (two)->crashed && alive (second));
        CHECK (peak > 0.005f);
        std::printf ("[frozen for a second and a half: slowest block %.2f ms; alive %d; %s]\n", during, (int) alive (second), said.joinIntoString (" / ").toRawUTF8());
        CHECK (during < 60);
        // ---- and freezes for good: given up, ended, started again
        freeze (second, true);
        for (int i = 0; i < 300 && alive (second); ++i) pumpMessages (50);
        CHECK (! alive (second));
        for (int i = 0; i < 100 && (s.pluginDevice (two) == nullptr || s.pluginDevice (two)->crashed); ++i) pumpMessages (50);
        CHECK (s.pluginDevice (two) != nullptr && ! s.pluginDevice (two)->crashed);
        CHECK (said.joinIntoString (" ").contains ("PUNCH-12 stopped answering"));
        // ---- removed, undone, removed again while playing
        for (int i = 0; i < 4; ++i)
        {
            s.doc.edit ("remove", [] (Project& p) { p.removeChannel (p.channels[0].id); });
            pumpMessages (150);
            s.doc.undo();
            pumpMessages (150);
        }
        CHECK (s.pluginDevice (one) != nullptr && ! s.pluginDevice (one)->crashed);
        CHECK_NEAR (s.pluginDevice (one)->plugin().getParameters()[k]->getValue(), 0.37, 0.02);
        // ---- killed at random while everything goes on
        juce::Random r (6);
        for (int i = 0; i < 12; ++i)
        {
            auto* d = s.pluginDevice (r.nextBool() ? one : two);
            if (d != nullptr && d->remote() != nullptr && ! d->crashed)
            {
                if (r.nextBool()) s.gatherStates();
                kill (d->remote()->processId());
            }
            if (r.nextBool()) s.gatherStates();      // asking one that is gone
            pumpMessages (r.nextInt (300));
            s.openEditor (r.nextBool() ? one : two);
            pumpMessages (r.nextInt (300));
        }
        s.closeAllEditors();
        pumpMessages (500);
        for (const Id id : { one, two })
        {
            s.restartPlugin (id);
            pumpMessages (300);
            CHECK (s.pluginDevice (id) != nullptr && ! s.pluginDevice (id)->crashed);
        }
        CHECK_NEAR (s.pluginDevice (one)->plugin().getParameters()[k]->getValue(), 0.37, 0.02);
        CHECK_EQ (bad.load(), 0);
        std::printf ("[%d blocks, none bad]\n", blocks.load());
        // ---- many at once: what they cost
        s.engine.stop();
        s.newProject (Project::blank());
        for (int i = 0; i < 16; ++i)
        {
            const Id id = s.addPlugin (i % 2 == 0 ? a : b);
            s.closeEditor (id);
        }
        slowest = 0;
        pumpMessages (3000);
        std::printf ("[sixteen apart: engine %.1f%%, slowest block %.2f ms of 10]\n", s.engine.getCpu() * 100, slowest.load());
        CHECK (s.engine.getCpu() < 0.5);
        first = s.pluginDevice (s.doc.get().channels[0].inst.id)->remote()->processId();
        second = s.pluginDevice (s.doc.get().channels[15].inst.id)->remote()->processId();
        quit = true;
        audio.join();
        s.removeListener (&ear);
    }
    RemoteInstance::waitForAll (6000);
    CHECK (! alive (first) && ! alive (second));      // none is left behind
    // ---- the shared process: several plug-ins in one; closing one leaves the others playing; a crash there takes them
    // all, never Loopblade, and they start again; none is left behind
    juce::uint32 together = 0;
    {
        Studio s (work, exe(), false);
        s.addListener (&ear);
        s.library.start ({});
        pumpMessages (200);
        PluginRef a, b, c;
        for (auto& e : s.library.entries())
            if (! e.hidden)
            {
                if (e.desc.name == "AC3D") a = e.ref();
                if (e.desc.name == "PUNCH-12") b = e.ref();
                if (e.desc.name == "GRAIN-6") c = e.ref();
            }
        for (auto& r : { a, b, c }) s.library.setSandbox (r, Sandbox::shared);
        CHECK (s.library.placeOf (*s.library.find (b)) == Sandbox::shared);
        s.newProject (Project::blank());
        const Id one = s.addPlugin (a), two = s.addPlugin (b), three = s.addPlugin (c);
        for (Id id : { one, two, three }) s.closeEditor (id);
        const auto pid = [&s] (Id id) -> juce::uint32
        {
            auto* d = s.pluginDevice (id);
            return d != nullptr && d->remote() != nullptr && ! d->crashed ? d->remote()->processId() : 0u;
        };
        together = pid (one);
        CHECK (together != 0 && pid (two) == together && pid (three) == together);
        CHECK (s.pluginDevice (one) != nullptr && s.pluginDevice (one)->remote()->isTogether());
        CHECK_EQ (RemoteInstance::togetherCount(), 3);
        s.doc.edit ("notes",
                    [&] (Project& p)
                    {
                        auto* pat = p.editPattern (p.patterns[0]->id);
                        for (auto& ch : p.channels)
                            for (int i = 0; i < 16; i += 2) pat->notes[ch.id].push_back ({ i * kStep, kStep, 48, 0.8f });
                        p.lanes[0].clips.push_back (p.makePatternClip (pat->id, 0));
                        p.loop = true;
                        p.loopEnd = kPpq * 4;
                    });
        std::atomic<bool> quit { false };
        std::atomic<float> peak { 0 };
        std::thread audio (
            [&]
            {
                juce::AudioBuffer<float> o (2, 480);
                while (! quit)
                {
                    s.engine.process (nullptr, 0, o.getArrayOfWritePointers(), 2, 480);
                    peak = std::max (peak.load(), o.getMagnitude (0, 480));
                    juce::Thread::sleep (8);
                }
            });
        s.engine.play();
        pumpMessages (2000);
        CHECK (peak > 0.01f);
        // one taken out: the process and the other two carry on
        s.doc.edit ("out", [&] (Project& p) { p.removeChannel (p.channels[0].id); });
        pumpMessages (300);
        s.doc.edit ("tempo", [] (Project& p) { p.bpm = 121; });      // the engine lets go of a removed device one change later
        pumpMessages (800);
        CHECK_EQ (RemoteInstance::togetherCount(), 2);
        CHECK (alive (together) && pid (two) == together && pid (three) == together);
        peak = 0;
        pumpMessages (1500);
        CHECK (peak > 0.01f);
        // the shared process killed: both are said to have crashed, Loopblade lives, and they start again together
        said.clear();
        kill (together);
        for (int i = 0; i < 60 && (pid (two) == 0 || pid (two) == together); ++i) pumpMessages (100);
        pumpMessages (500);
        std::printf ("[shared process killed: %s]\n", said.joinIntoString (" / ").toRawUTF8());
        CHECK (said.joinIntoString (" ").contains ("PUNCH-12") && said.joinIntoString (" ").contains ("GRAIN-6"));
        CHECK (pid (two) != 0 && pid (two) != together && pid (two) == pid (three));
        together = pid (two);
        peak = 0;
        pumpMessages (1500);
        CHECK (peak > 0.01f);
        // one of its own beside them: another process
        s.library.setSandbox (a, Sandbox::own);
        const Id four = s.addPlugin (a);
        s.closeEditor (four);
        CHECK (pid (four) != 0 && pid (four) != together && ! s.pluginDevice (four)->remote()->isTogether());
        quit = true;
        audio.join();
        s.removeListener (&ear);
    }
    RemoteInstance::waitForAll (6000);
    pumpMessages (500);
    CHECK (! alive (together));      // the shared process went with the last plug-in in it
    // the choice is kept: a new library reads it back
    {
        PluginLibrary again (work, exe());
        again.start ({});
        pumpMessages (200);
        bool shared = false;
        for (auto& e : again.entries())
            if (e.desc.name == "PUNCH-12" && ! e.hidden) shared = e.sandbox == Sandbox::shared;
        CHECK (shared);
    }
    // ---- what comes from a damaged process is not believed
    {
        juce::uint8 raw[256];
        juce::Random r (8);
        for (int i = 0; i < 20000; ++i)
        {
            for (auto& x : raw) x = (juce::uint8) r.nextInt (256);
            if (r.nextBool())
            {
                const int head[2] = { r.nextInt (1000) - 200, r.nextInt (300) - 20 };
                memcpy (raw, head, 8);
            }
            juce::MidiBuffer m;
            remote::unpackMidi (raw, r.nextInt (257), 480, m);
            for (const auto e : m) CHECK (e.samplePosition >= 0 && e.samplePosition < 480 && e.numBytes <= 256);
        }
    }
    std::printf ("sandbox: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

// Where the time goes in a heavy song. Steady first, then with edits. Prints; judges nothing.
int slowBlocks (const juce::StringArray& args)
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    const auto work = dataFolder().getChildFile ("slow");
    work.deleteRecursively();
    work.createDirectory();
    dataFolder().getChildFile ("plugins.xml").copyFileTo (work.getChildFile ("plugins.xml"));
    Studio s (work, exe(), false);
    if (args.contains ("--inside")) s.library.apart = PluginLibrary::Apart::none;
    if (args.contains ("--alone")) s.engine.workers.setHelpers (0);
    s.library.start ({});
    pumpMessages (200);
    s.newProject (Project::blank());
    std::atomic<bool> quit { false };
    std::atomic<int> phase { 4 };
    struct Slow
    {
        int phase;
        float ms;
        juce::String who;
    };
    std::vector<float> took[5];
    std::vector<Slow> slow;
    for (auto& v : took) v.reserve (100000);
    slow.reserve (2000);
    struct Known
    {
        juce::String name;
        std::shared_ptr<Device> held;
        PluginDevice* d = nullptr;
    };
    std::vector<Known> devices (32);
    std::atomic<int> count { 0 };
    std::thread audio (
        [&]
        {
            // as the sound card's own thread
#ifdef _WIN32
            DWORD task = 0;
            HANDLE h = args.contains ("--normal") ? nullptr : AvSetMmThreadCharacteristicsW (L"Pro Audio", &task);
            if (h != nullptr) AvSetMmThreadPriority (h, AVRT_PRIORITY_CRITICAL);
#endif
            const int frames = args.contains ("--small") ? 144 : 480;
            const double period = frames / 48.0;
            juce::AudioBuffer<float> o (2, frames);
            double next = juce::Time::getMillisecondCounterHiRes();
            while (! quit)
            {
                const double t = juce::Time::getMillisecondCounterHiRes();
                s.engine.process (nullptr, 0, o.getArrayOfWritePointers(), 2, frames);
                const float ms = (float) (juce::Time::getMillisecondCounterHiRes() - t);
                const int ph = phase;
                if (ph < 5) took[ph].push_back (ms);
                if (ms > period * 0.4 && slow.size() < 2000)
                {
                    juce::String who;
                    if (ph != 2)
                        for (int q = 0; q < count; ++q)
                            if (const auto& [n, held, d] = devices[(size_t) q]; d->lastMs > 1) who << n << " " << juce::String (d->lastMs.load(), 1) << "  ";
                    slow.push_back ({ ph, ms, who });
                }
                next += period;
                while (juce::Time::getMillisecondCounterHiRes() < next)
                {
                    if (next - juce::Time::getMillisecondCounterHiRes() > 1.6) juce::Thread::sleep (1);
                }
                if (juce::Time::getMillisecondCounterHiRes() > next + 50) next = juce::Time::getMillisecondCounterHiRes();
            }
        });
    s.engine.play();
    pumpMessages (500);
    const char* names[] = { "PUNCH-12", "BEAT-8", "GRAIN-6", "VOICE-4", "AC3D", "SCRAPCAT", "Serum 2", "TRIVET", "OTT", "BEAM Space", "BEAM Haze", "DJMFilter", "TRIVET" };
    std::vector<Id> ids;
    size_t at = 0;
    for (auto* n : names)
        for (auto& e : s.library.entries())
            if (! e.hidden && e.desc.name == n)
            {
                const auto& tracks = s.doc.get().tracks;
                const Id id = e.desc.isInstrument ? s.addPlugin (e.ref()) : s.addEffect (tracks[1 + at++ % (tracks.size() - 1)].id, e.ref());
                s.closeEditor (id);
                ids.push_back (id);
                if (auto* d = s.pluginDevice (id))
                {
                    devices[(size_t) count.load()] = { d->plugin().getName(), {}, d };
                    ++count;
                }
                pumpMessages (500);
                break;
            }
    s.doc.edit ("notes",
                [&] (Project& p)
                {
                    auto* pat = p.editPattern (p.patterns[0]->id);
                    for (auto& c : p.channels)
                        for (int i = 0; i < 16; i += 2) pat->notes[c.id].push_back ({ i * kStep, kStep, 48, 0.8f });
                    auto c = p.makePatternClip (pat->id, 0);
                    c.length = kPpq * 16;
                    p.lanes[0].clips.push_back (c);
                    p.loop = true;
                });
    pumpMessages (500);
    phase = 0;
    pumpMessages (12000);      // 0: steady
    phase = 1;                 // 1: knobs, mutes, seeking
    juce::Random r (4);
    for (int i = 0; i < 250; ++i)
    {
        const auto& p = s.doc.get();
        const auto& c = p.channels[(size_t) r.nextInt ((int) p.channels.size())];
        switch (r.nextInt (4))
        {
            case 0: s.doc.edit ("mute", [id = c.id] (Project& q) { q.channel (id)->mute = ! q.channel (id)->mute; }); break;
            case 1: s.engine.seek (r.nextInt (16)); break;
            case 2: s.engine.noteOn (c.id, 40 + r.nextInt (40), 0.7f); break;
            default:
                if (const auto u = s.usefulParams (c.inst.id); ! u.empty())
                    s.setTarget ({ Target::Kind::device, c.inst.id, u[(size_t) r.nextInt (std::min (30, (int) u.size()))].first }, r.nextFloat(), true);
        }
        pumpMessages (40);
    }
    phase = 2;      // 2: taking out and bringing back
    for (int i = 0; i < 6; ++i)
    {
        s.doc.edit ("remove", [&] (Project& q) { q.removeChannel (q.channels[(size_t) r.nextInt ((int) q.channels.size())].id); });
        pumpMessages (400);
        s.doc.undo();
        pumpMessages (1200);
    }
    {
        // the ones there are now
        for (int q = 0; q < count; ++q)
            if (auto* d = s.pluginDevice (ids[(size_t) q])) devices[(size_t) q].d = d;
    }
    s.gatherStates (true);      // brought-back ones are read once
    pumpMessages (300);
    phase = 3;      // 3: saving settings, as autosave does in the middle of a song
    for (int i = 0; i < 6; ++i)
    {
        s.gatherStates (true);
        pumpMessages (800);
    }
    phase = 5;
    quit = true;
    audio.join();
    const char* what[] = { "steady", "knobs", "remove", "save", "adding" };
    for (int k = 0; k < 5; ++k)
    {
        auto v = took[k];
        if (v.empty()) continue;
        std::sort (v.begin(), v.end());
        int over = 0;
        for (float x : v) over += x > (args.contains ("--small") ? 3.0f : 10.0f) ? 1 : 0;
        std::printf ("%-7s %5d blocks  median %.2f  99%% %.2f  99.9%% %.2f  worst %.2f ms  late: %d\n", what[k], (int) v.size(), v[v.size() / 2], v[v.size() * 99 / 100],
                     v[v.size() * 999 / 1000], v.back(), over);
    }
    for (size_t i = 0; i < std::min<size_t> (14, slow.size()); ++i) std::printf ("   %s %.1f ms: %s\n", what[std::min (4, slow[i].phase)], slow[i].ms, slow[i].who.toRawUTF8());
    return 0;
}
// Which of a plug-in's controls make it heavy: each in turn at its ends, under held notes.
int heavyKnobs (const juce::String& name)
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    PluginLibrary lib (dataFolder(), exe());
    lib.start ({});
    juce::String error;
    std::shared_ptr<PluginDevice> d;
    for (auto& e : lib.entries())
        if (! e.hidden && e.desc.name == name) d = lib.open (e.ref(), {}, error);
    if (! d) return 1;
    d->prepare (48000, 512);
    juce::AudioBuffer<float> a (2, 512);
    ProcessContext ctx;
    ctx.playing = true;
    const auto measure = [&]
    {
        juce::MidiBuffer m;
        for (int k : { 36, 43, 48, 55 }) m.addEvent (juce::MidiMessage::noteOn (1, k, 0.9f), 0);
        double best = 0;
        std::vector<double> v;
        for (int i = 0; i < 60; ++i)
        {
            a.clear();
            const double t = juce::Time::getMillisecondCounterHiRes();
            d->process (a, m, nullptr, ctx);
            v.push_back (juce::Time::getMillisecondCounterHiRes() - t);
            m.clear();
            ctx.sample += 512;
            ctx.beat += 512 * 2 / 48000.0;
        }
        std::sort (v.begin(), v.end());
        best = v[v.size() / 2];
        m.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        a.clear();
        d->process (a, m, nullptr, ctx);
        pumpMessages (5);
        return best;
    };
    std::printf ("as it opens: %.2f ms a block of 512 (10.7 ms)\n", measure());
    auto& ps = d->plugin().getParameters();
    for (int i = 0; i < std::min (80, ps.size()); ++i)
    {
        const auto n = ps[i]->getName (30);
        if (n.startsWith ("MIDI CC")) break;
        const float was = ps[i]->getValue();
        for (float v : { 0.0f, 0.33f, 0.66f, 1.0f })
        {
            ps[i]->setValue (v);
            pumpMessages (20);
            const double ms = measure();
            if (ms > 1.2) std::printf ("%-28s %.2f -> %.2f ms\n", n.toRawUTF8(), v, ms);
        }
        ps[i]->setValue (was);
        pumpMessages (10);
    }
    // all at random: the worst of many
    juce::Random r (3);
    for (int k = 0; k < 40; ++k)
    {
        for (int i = 0; i < std::min (60, ps.size()); ++i)
            if (! ps[i]->getName (30).startsWith ("MIDI CC")) ps[i]->setValue (r.nextFloat());
        pumpMessages (20);
        if (const double ms = measure(); ms > 3)
        {
            std::printf ("random %d -> %.2f ms:", k, ms);
            for (int i = 0; i < std::min (60, ps.size()); ++i)
                if (ps[i]->isDiscrete()) std::printf (" %s=%s", ps[i]->getName (20).toRawUTF8(), ps[i]->getText (ps[i]->getValue(), 12).toRawUTF8());
            std::printf ("\n");
        }
    }
    return 0;
}
// CLAP, with plug-ins that know whether the host keeps the rules: 123 in the sound means that it did not.
int clapTests()
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    const auto work = dataFolder().getChildFile ("clap");
    work.deleteRecursively();
    work.createDirectory();
    for (const bool apart : { false, true })
    {
        if (apart && ! RemoteInstance::canRunApart())
        {
            std::printf ("apart: not on this system yet\n");
            continue;
        }
        std::printf ("%s\n", apart ? "apart" : "inside");
        Studio s (work.getChildFile (apart ? "a" : "b"), exe(), false);
        s.library.apart = apart ? PluginLibrary::Apart::all : PluginLibrary::Apart::none;
        s.library.start ({ exe().getSiblingFile ("ClapTest").getFullPathName() });
        for (int i = 0; i < 100 && (s.library.entries().size() < 3 || s.library.isScanning()); ++i) pumpMessages (100);
        PluginRef synth, fx, rogue;
        for (auto& e : s.library.entries())
        {
            if (e.desc.name == "Test Synth CLAP") synth = e.ref();
            if (e.desc.name == "Test Effect CLAP") fx = e.ref();
            if (e.desc.name == "Test Rogue CLAP") rogue = e.ref();
        }
        CHECK (synth.instrument && ! fx.instrument && fx.name.isNotEmpty() && rogue.name.isNotEmpty());
        CHECK (synth.vendor == "Homebrew" && synth.identifier.startsWith ("CLAP"));
        if (synth.name.isEmpty()) return 1;
        juce::String error;
        std::vector<std::shared_ptr<PluginDevice>> made;
        auto bench = [&] (Bench& b)
        {
            b.engine.builder.makePlugin = [&] (const DeviceModel& m) -> DevicePtr
            {
                auto d = s.library.open (m.plugin, m.state, error);
                made.push_back (d);
                return d;
            };
        };
        // ---- notes at their samples, knobs at theirs
        {
            Bench b;
            bench (b);
            auto p = emptyProject();
            p.bpm = 120;
            auto& ch = p.addPluginChannel (synth);
            const Id chan = ch.id, dev = ch.inst.id;
            p.channel (chan)->gain = 1;
            p.editPattern (p.patterns[0]->id)->notes[chan] = { { 100, 400, 69, 1.0f } };      // 2500 samples in, 10000 long
            p.lanes[0].clips.push_back (p.makePatternClip (p.patterns[0]->id, 0));
            Clip c;
            c.id = p.newId();
            c.type = ClipType::automation;
            c.length = kPpq * 4;
            c.target = { Target::Kind::device, dev, 0 };
            c.points = { { 0, 0.5f, 0 }, { 300, 0.5f, 0 }, { 301, 1.0f, 0 } };      // louder at 7525
            p.lanes[1].clips.push_back (c);
            validate (p);
            b.engine.sync (p);
            pumpMessages (300);
            b.engine.play();
            const auto out = b.run (20000, 480);
            CHECK (out.getMagnitude (0, 2500) < 1e-6f);
            CHECK (std::abs (out.getSample (0, 2502)) > 1e-4f);
            CHECK_NEAR (out.getMagnitude (0, 3000, 4000), 0.2, 0.01);
            CHECK_NEAR (out.getMagnitude (0, 8000, 4000), 0.4, 0.01);
            CHECK (out.getMagnitude (0, 12600, 7000) < 1e-6f);
            CHECK (out.getMagnitude (0, out.getNumSamples()) < 1);      // 123: a rule was broken
            // the very sample of the change: a sine's slope doubles there
            float before = 0, after = 0;
            for (int i = 7200; i < 7500; ++i) before = std::max (before, std::abs (out.getSample (0, i)));
            for (int i = 7560; i < 7900; ++i) after = std::max (after, std::abs (out.getSample (0, i)));
            CHECK (before < 0.21f && after > 0.39f);
            // ---- values, words, settings
            auto& d = *made.back();
            auto& ps = d.plugin().getParameters();
            CHECK_EQ (ps.size(), 3);
            CHECK (ps[0]->getName (40) == "Level" && ps[1]->isDiscrete() && ps[1]->getNumSteps() == 5);
            CHECK (ps[0]->getText (0.25f, 40) == "0.25 units");
            CHECK (ps[1]->getText (0.5f, 40) == "oct 2");
            b.engine.stop();
            b.run (4800, 480);
            pumpMessages (400);
            ps[1]->setValueNotifyingHost (0.75f);
            ps[2]->setValueNotifyingHost (0.3f);
            pumpMessages (500);      // nothing plays: they get there all the same
            const auto st = d.state();
            CHECK (st != nullptr && st->getSize() == 24);
            auto copy = s.library.open (synth, st, error);
            CHECK (copy != nullptr);
            if (copy)
            {
                pumpMessages (100);
                CHECK_NEAR (copy->plugin().getParameters()[1]->getValue(), 0.75, 0.001);
                CHECK_NEAR (copy->plugin().getParameters()[2]->getValue(), 0.3, 0.001);
                // a preset is its settings
                const auto f = work.getChildFile ("x.vstpreset");
                CHECK (copy->savePreset (f));
                copy->plugin().getParameters()[1]->setValueNotifyingHost (0);
                pumpMessages (200);
                CHECK (copy->loadPreset (f));
                pumpMessages (200);
                CHECK_NEAR (copy->plugin().getParameters()[1]->getValue(), 0.75, 0.001);
                juce::MemoryBlock rubbish (7);
                copy->setState (rubbish);
                CHECK (! copy->crashed);
            }
            // ---- its window
            const auto window = []
            {
#ifdef _WIN32
                struct Look
                {
                    bool found = false;
                } look;
                EnumWindows (
                    [] (HWND h, LPARAM l) -> BOOL
                    {
                        EnumChildWindows (
                            h,
                            [] (HWND k, LPARAM q) -> BOOL
                            {
                                wchar_t t[64] {};
                                GetClassNameW (k, t, 60);
                                RECT r {};
                                GetWindowRect (k, &r);
                                if (wcscmp (t, L"LoopbladeClapTest") == 0 && IsWindowVisible (k) != 0 && r.right - r.left == 500) reinterpret_cast<Look*> (q)->found = true;
                                return TRUE;
                            },
                            l);
                        return TRUE;
                    },
                    reinterpret_cast<LPARAM> (&look));
                return look.found;
#else
                return false;      // the test plug-in has no window off Windows yet
#endif
            };
            if (apart)
            {
                d.remote()->showEditor();
                for (int i = 0; i < 40 && ! window(); ++i) pumpMessages (50);
                CHECK (window());
                d.remote()->hideEditor();
                for (int i = 0; i < 40 && window(); ++i) pumpMessages (50);
                CHECK (! window());
            }
            else
                for (int again = 0; again < 3; ++again)
                {
                    std::unique_ptr<juce::AudioProcessorEditor> ed (d.plugin().createEditorIfNeeded());
                    CHECK (ed != nullptr);
                    if (! ed) break;
                    ed->setVisible (true);
                    ed->addToDesktop (juce::ComponentPeer::windowIsTemporary);
                    ed->setTopLeftPosition (60, 60);
                    pumpMessages (300);
#ifdef _WIN32
                    CHECK (window());
#endif
                    ed->removeFromDesktop();
                    ed.reset();
                    pumpMessages (50);
                    CHECK (! window());
                }
        }
        made.clear();
        // ---- an effect: latency reported, side-chain heard, in time with what is not delayed
        {
            Bench b;
            bench (b);
            auto p = emptyProject();
            p.bpm = 120;
            const Id dry = p.addPluginChannel (synth).id;
            p.channel (dry)->gain = 1;
            const Id track = p.addTrack ("Fx").id;
            p.channel (dry)->track = track;
            auto d = p.makeDevice (DeviceKind::plugin);
            d.plugin = fx;
            p.track (track)->fx.push_back (d);
            p.editPattern (p.patterns[0]->id)->notes[dry] = { { 100, 400, 69, 1.0f } };
            p.lanes[0].clips.push_back (p.makePatternClip (p.patterns[0]->id, 0));
            validate (p);
            b.engine.sync (p);
            pumpMessages (300);
            PluginDevice* dev = nullptr;
            for (auto& m : made)
                if (m && m->plugin().getName().contains ("Effect")) dev = m.get();
            CHECK (dev != nullptr && dev->latency() == 64 && dev->hasSidechain());
            b.engine.play();
            const auto out = b.run (12000, 333);
            CHECK (out.getMagnitude (0, 2564) < 1e-6f);      // the note, 64 later
            CHECK_NEAR (out.getMagnitude (0, 3000, 4000), 0.2, 0.01);
            CHECK (out.getMagnitude (0, out.getNumSamples()) < 1);
            // another latency, while it plays: it asks to be restarted, and everything else waits for it again
            if (dev != nullptr)
            {
                dev->plugin().getParameters()[1]->setValue (1.0f);
                for (int i = 0; i < 60 && dev->latency() != 200; ++i)
                {
                    b.run (480, 480);
                    pumpMessages (20);
                    if (dev->remote() != nullptr) dev->remote()->check();
                }
                CHECK_EQ (dev->latency(), 200);
                CHECK (dev->latencyChanged.load() && ! dev->crashed);
                b.engine.sync (p);
                b.engine.stop();
                b.run (4800, 480);
                b.engine.seek (0);
                b.engine.play();
                const auto again = b.run (12000, 333);
                CHECK (again.getMagnitude (0, 2700) < 1e-6f);
                CHECK_NEAR (again.getMagnitude (0, 3200, 4000), 0.2, 0.01);
                CHECK (again.getMagnitude (0, again.getNumSamples()) < 1);
            }
        }
        made.clear();
        // ---- misbehaving
        for (const float trouble : { 0.3f, 0.7f })
        {
            if (trouble < 0.5f && ! apart && ! canContainFaults())
            {
                std::printf ("[a fault inside this process is not survived on this system: not tried]\n");
                continue;
            }
            Bench b;
            bench (b);
            auto p = emptyProject();
            const Id ch = p.addPluginChannel (rogue).id;
            p.editPattern (p.patterns[0]->id)->notes[ch] = { { 0, 4000, 60, 1.0f } };
            p.lanes[0].clips.push_back (p.makePatternClip (p.patterns[0]->id, 0));
            validate (p);
            b.engine.sync (p);
            pumpMessages (200);
            b.engine.play();
            b.run (4800, 480);
            auto& d = *made.back();
            CHECK (! d.crashed);
            d.plugin().getParameters()[2]->setValue (trouble);
            const auto out = b.run (9600, 480);
            CHECK (std::isfinite (out.getMagnitude (0, out.getNumSamples())) && out.getMagnitude (0, out.getNumSamples()) < 2);
            if (trouble < 0.5f) CHECK (d.crashed);      // a fault: contained, in here or out there
            made.clear();
        }
        if (apart)
        {
            // it never returns: given up on, and the rest goes on
            Bench b;
            bench (b);
            auto p = emptyProject();
            const Id ch = p.addPluginChannel (rogue).id;
            p.editPattern (p.patterns[0]->id)->notes[ch] = { { 0, 4000, 60, 1.0f } };
            p.lanes[0].clips.push_back (p.makePatternClip (p.patterns[0]->id, 0));
            validate (p);
            b.engine.sync (p);
            pumpMessages (200);
            b.engine.play();
            b.run (4800, 480);
            made.back()->plugin().getParameters()[2]->setValue (0.5f);
            const double t = juce::Time::getMillisecondCounterHiRes();
            b.run (48000, 480);
            CHECK (juce::Time::getMillisecondCounterHiRes() - t < 500);
            for (int i = 0; i < 220 && made.back()->remote()->check(); ++i) pumpMessages (50);
            CHECK (made.back()->remote()->isDead());
            made.clear();
        }
    }
    // ---- files that are not what they say
    {
        PluginLibrary lib (work.getChildFile ("lib"), exe());
        const auto bad = work.getChildFile ("bad");
        bad.createDirectory();
        bad.getChildFile ("rubbish.clap").replaceWithText ("no");
        // a real library of the system that is no CLAP; where the system keeps none in files, this program itself
#ifdef _WIN32
        juce::File::getSpecialLocation (juce::File::windowsSystemDirectory).getChildFile ("version.dll").copyFileTo (bad.getChildFile ("other.clap"));
#else
        juce::File::getSpecialLocation (juce::File::currentExecutableFile).copyFileTo (bad.getChildFile ("other.clap"));
#endif
        lib.start ({ bad.getFullPathName() });
        for (int i = 0; i < 100 && lib.failures().size() < 2; ++i) pumpMessages (100);
        CHECK (lib.failures().size() >= 2);
        for (auto& e : lib.entries()) CHECK (! e.desc.fileOrIdentifier.startsWith (bad.getFullPathName()));
    }
    std::printf ("clap: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
// ---- freezing with real plug-ins
// How far apart two renders are: the loudest single difference, and the worst difference of loudness in any 50 ms that can be heard.
struct Apartness
{
    float sample = 0, db = 0, whole = 0;
    int lag = 0;
};
Apartness compare (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int most)
{
    Apartness r;
    const int n = std::min ({ a.getNumSamples(), b.getNumSamples(), most }), w = 2400;
    const float top = std::max (a.getMagnitude (0, n), b.getMagnitude (0, n));
    double ea = 0, eb = 0;
    for (int i = 0; i + w <= n; i += w)
    {
        float x = 0, y = 0;
        for (int c = 0; c < 2; ++c)
        {
            x += a.getRMSLevel (c, i, w);
            y += b.getRMSLevel (c, i, w);
        }
        ea += x * x;
        eb += y * y;
        if (std::max (x, y) > top * 0.02f) r.db = std::max (r.db, std::abs (juce::Decibels::gainToDecibels (x, -60.0f) - juce::Decibels::gainToDecibels (y, -60.0f)));
    }
    r.whole = (float) (10 * std::log10 ((eb + 1e-12) / (ea + 1e-12)));
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i) r.sample = std::max (r.sample, std::abs (a.getSample (c, i) - b.getSample (c, i)));
    // in time? the shift at which they match best
    double best = -1;
    for (int k = -1200; k <= 1200; ++k)
    {
        double sum = 0;
        for (int i = 2400; i + 2400 < n; i += 5) sum += (double) a.getSample (0, i) * b.getSample (0, i + k);
        sum += k == 0 ? std::abs (sum) * 1e-4 : 0;
        if (sum > best)
        {
            best = sum;
            r.lag = k;
        }
    }
    return r;
}
juce::AudioBuffer<float> hear (Studio& s, double to)
{
    pumpMessages (250);
    s.beginExport();      // as the program does for an export
    pumpMessages (50);
    juce::AudioBuffer<float> out;
    std::atomic<bool> done { false };
    std::thread t (
        [&]
        {
            out = renderOffline (s.engine, 0, to, 1, 512);
            done = true;
        });
    while (! done) pumpMessages (10);
    t.join();
    s.endExport();
    pumpMessages (50);
    return out;
}
// What the Freeze command does, without its window.
juce::String freezeIt (Studio& s, Id track, const juce::File& to)
{
    if (const auto why = cannotFreeze (s.doc.get(), track); why.isNotEmpty()) return why;
    s.gatherStates();
    const Project q = onlyTrack (s.doc.get(), track);
    const double beats = (double) soundingLength (s.doc.get()) / kPpq;
    s.beginExport (&q);
    Bounced b;
    juce::Result result = juce::Result::ok();
    std::atomic<bool> done { false };
    std::thread t (
        [&]
        {
            b = bounce (s.engine, q, track, 0, beats, {});
            result = writeBounce (b, s.engine.getRate(), to);
            done = true;
        });
    while (! done) pumpMessages (10);
    t.join();
    s.endExport();
    if (result.failed()) return result.getErrorMessage();
    s.engine.assets.loadNow (to.getFullPathName());
    s.doc.edit ("Freeze",
                [&] (Project& p)
                {
                    if (auto* x = p.track (track)) x->frozen = { to.getFullPathName(), b.markers, b.length };
                });
    pumpMessages (100);
    return {};
}
// milliseconds for a second of sound, played as it is when you listen
double cost (Studio& s)
{
    pumpMessages (200);
    juce::AudioBuffer<float> o (2, 480);
    s.setSongMode (true);
    s.engine.seek (0);
    s.engine.play();
    double ms = 0;
    for (int i = 0; i < 200; ++i)
    {
        const double t = juce::Time::getMillisecondCounterHiRes();
        s.engine.process (nullptr, 0, o.getArrayOfWritePointers(), 2, 480);
        if (i >= 100) ms += juce::Time::getMillisecondCounterHiRes() - t;
        if (i % 10 == 0) pumpMessages (2);
    }
    s.engine.stop();
    s.engine.stop();
    for (int i = 0; i < 8; ++i) s.engine.process (nullptr, 0, o.getArrayOfWritePointers(), 2, 480);
    pumpMessages (20);
    return ms;
}
std::vector<float> settings (Studio& s, Id device)
{
    std::vector<float> v;
    if (auto* d = s.pluginDevice (device))
        for (auto& [k, name] : s.usefulParams (device))
        {
            auto* par = d->plugin().getParameters()[k];
            if (! par->isDiscrete() && ! par->isBoolean()) v.push_back (par->getValue());
        }
    return v;
}
int differing (const std::vector<float>& a, const std::vector<float>& b)
{
    int n = (int) std::max (a.size(), b.size()) - (int) std::min (a.size(), b.size());
    for (size_t i = 0; i < std::min (a.size(), b.size()); ++i) n += std::abs (a[i] - b[i]) > 0.02f ? 1 : 0;
    return n;
}
void freezeFolder (juce::File& work, const char* name)
{
    work = dataFolder().getChildFile (name);
    work.deleteRecursively();
    work.createDirectory();
    dataFolder().getChildFile ("plugins.xml").copyFileTo (work.getChildFile ("plugins.xml"));
}

// One plug-in on a track of its own, frozen. Runs in a child process.
int freezeOne (const juce::String& identifier)
{
    juce::File work;
    freezeFolder (work, "freeze");
    juce::String verdict;
    {
        Studio s (work, exe(), false);
        s.library.start ({});
        pumpMessages (200);
        PluginRef ref;
        for (auto& e : s.library.entries())
            if (e.desc.createIdentifierString() == identifier) ref = e.ref();
        if (ref.identifier.isEmpty()) return 9;
        step ("open");
        Project song = emptyProject();
        song.bpm = 120;
        Id channel = 0, track = song.addTrack ("Mine").id, device = 0;
        if (ref.instrument)
        {
            auto& c = song.addPluginChannel (ref);
            c.track = track;
            channel = c.id;
            device = c.inst.id;
        }
        else
        {
            auto& c = song.addChannel (DeviceKind::synth, "Feed");
            c.track = track;
            channel = c.id;
            auto d = song.makeDevice (DeviceKind::plugin);
            d.plugin = ref;
            device = d.id;
            song.track (track)->fx.push_back (d);
        }
        auto* pat = song.editPattern (song.patterns[0]->id);
        for (int i = 0; i < 16; i += 2)
            for (int k : { 36, 48, 60, 64 }) pat->notes[channel].push_back ({ i * kStep, kStep, k, 0.8f });
        sortNotes (pat->notes[channel]);
        for (int i = 0; i < 2; ++i) song.lanes[0].clips.push_back (song.makePatternClip (song.patterns[0]->id, i * kPpq * 4));
        s.newProject (song);
        pumpMessages (1500);
        if (s.pluginDevice (device) == nullptr) return 8;
        // not as it opens: a few knobs moved a little, so that coming back as new would show
        const auto useful = s.usefulParams (device);
        int moved = 0;
        for (auto& [k, name] : useful)
        {
            auto* par = s.pluginDevice (device)->plugin().getParameters()[k];
            if (par->isDiscrete() || par->isBoolean() || name.containsIgnoreCase ("bypass") || name.containsIgnoreCase ("volume") || moved >= 3) continue;
            const float v = par->getValue();
            s.setTarget ({ Target::Kind::device, device, k }, v > 0.5f ? v - 0.12f : v + 0.12f, true);
            ++moved;
        }
        pumpMessages (500);
        s.gatherStates();
        step ("live");
        hear (s, 2);      // whatever it starts with only once
        const auto a = hear (s, 8), b = hear (s, 8);
        const int n = 48000 * 4;
        auto itself = compare (a, b, n);
        const float loud = a.getMagnitude (0, a.getNumSamples());
        const double before = cost (s);
        // controls, without any freezing: played after having been listened to, and saved and opened again
        {
            const auto x = compare (a, hear (s, 8), n);
            std::printf ("control after listening: %.5f %.1f dB lag %d\n", x.sample, x.db, x.lag);
            itself.sample = std::max (itself.sample, x.sample);
            itself.db = std::max (itself.db, x.db);
            itself.whole = std::max (std::abs (itself.whole), std::abs (x.whole));
            itself.lag = std::max (std::abs (itself.lag), std::abs (x.lag));
            cost (s);
        }
        const auto played = settings (s, device);      // playing itself moves some
        int plain = 0;
        {
            s.gatherStates();
            const Project kept = s.doc.get();
            const auto file = work.getChildFile ("plain.loopblade");
            CHECK (s.save (file));
            s.newProject (Project::blank());
            pumpMessages (300);
            CHECK (s.open (file));
            pumpMessages (1500);
            plain = differing (played, settings (s, device));
            hear (s, 2);
            plain = std::max (plain, differing (played, settings (s, device)));
            // what was random stays random in a fresh copy too
            for (int k = 0; k < 2; ++k)
            {
                const auto x = compare (a, hear (s, 8), n);
                itself.sample = std::max (itself.sample, x.sample);
                itself.db = std::max (itself.db, x.db);
                itself.whole = std::max (std::abs (itself.whole), std::abs (x.whole));
                itself.lag = std::max (std::abs (itself.lag), std::abs (x.lag));
            }
            cost (s);
        }
        const auto was2 = settings (s, device);
        step ("freeze");
        const auto why = freezeIt (s, track, work.getChildFile ("f.wav"));
        if (why.isNotEmpty())
        {
            CHECK (! s.doc.get().track (track)->frozen.on() && ! s.isExporting() && loud < 1e-5f);
            CHECK (s.pluginDevice (device) != nullptr && ! s.pluginDevice (device)->crashed);
            verdict = "makes no sound by itself: refused (" + why + ")";
        }
        else
        {
            CHECK (s.doc.get().track (track)->frozen.on());
            step ("frozen");
            const auto c = hear (s, 8);
            const auto d = compare (a, c, n);
            const double after = cost (s);
            CHECK (s.pluginDevice (device) != nullptr && ! s.pluginDevice (device)->crashed);      // asleep, and still there
            CHECK (differing (was2, settings (s, device)) <= plain);
            // no further from a live pass than a live pass is from another
            CHECK (std::abs (d.lag) <= std::max (2, std::abs (itself.lag)));
            CHECK (std::abs (d.whole) < 0.5f + 1.5f * std::abs (itself.whole));
            CHECK (d.db < 1.0f + 2.0f * itself.db);
            CHECK (d.sample < 0.003f + 2 * itself.sample);
            step ("save and open");
            const auto file = work.getChildFile ("song.loopblade");
            CHECK (s.save (file));
            s.newProject (Project::blank());
            pumpMessages (300);
            CHECK (s.open (file));
            pumpMessages (1500);
            CHECK (s.doc.get().track (track)->frozen.on());
            const auto again = compare (c, hear (s, 8), n);
            CHECK (again.sample < 0.001f);
            // not loaded until it is needed; its settings are in the song
            CHECK (s.pluginDevice (device) == nullptr && s.doc.get().device (device)->state != nullptr && s.missingReason (device).isEmpty());
            s.openEditor (device);
            CHECK (s.pluginDevice (device) == nullptr);
            // saved once more without having been played
            s.gatherStates();
            CHECK (s.save (file) && s.open (file));
            pumpMessages (1500);
            step ("unfreeze");
            unfreezeTrack (s, track);
            pumpMessages (1500);
            for (int k = 0; k < 10 && hear (s, 2).getMagnitude (0, 48000) < loud * 0.1f; ++k)
            {
                std::printf ("still loading\n");      // some fetch their sounds after they open
                pumpMessages (2000);
            }
            const auto u = compare (a, hear (s, 8), n);
            CHECK (differing (was2, settings (s, device)) <= plain);
            CHECK (std::abs (u.whole) < 0.5f + 1.5f * std::abs (itself.whole));
            CHECK (u.db < 1.0f + 2.0f * itself.db);
            step ("flatten and undo");
            s.doc.undo();
            pumpMessages (300);
            CHECK (s.doc.get().track (track)->frozen.on());
            flattenTrack (s, track);
            pumpMessages (300);
            CHECK (s.pluginDevice (device) == nullptr);
            const auto f = compare (c, hear (s, 8), n);
            CHECK (f.sample < 0.01f);
            s.doc.undo();
            pumpMessages (1500);
            CHECK (s.doc.get().track (track)->frozen.on());
            unfreezeTrack (s, track);
            pumpMessages (1500);
            CHECK (s.pluginDevice (device) != nullptr);
            CHECK (differing (was2, settings (s, device)) <= plain);
            verdict << "sound " << juce::String (loud, 2) << "  live/live " << juce::String (itself.sample, 5) << " " << juce::String (itself.db, 1) << "dB  live/frozen "
                    << juce::String (d.sample, 5) << " " << juce::String (d.db, 1) << "dB lag " << d.lag << "  reopened " << juce::String (again.sample, 5) << "  unfrozen "
                    << juce::String (u.db, 1) << "dB  flat " << juce::String (f.sample, 5) << "  cost " << juce::String (before, 0) << ">" << juce::String (after, 0)
                    << "ms  knobs " << (int) was2.size() << " (plain reopen moves " << plain << ")  unfrozen differs " << juce::String (u.sample, 5) << " of level "
                    << juce::String (u.whole, 2) << "dB";
        }
        step ("close");
        std::printf ("\nRESULT %s\n", verdict.toRawUTF8());
        std::fflush (stdout);
        s.newProject (Project::blank());
        pumpMessages (200);
    }
    RemoteInstance::waitForAll (6000);
    step ("closed");
    return failures == 0 ? 0 : 1;
}

// A copy of the starter with more of this computer's plug-ins on it: every track frozen, one after the other.
int freezeSong()
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    juce::File work;
    freezeFolder (work, "freezesong");
    {
        Studio s (work, exe(), false);
        s.library.start ({});
        pumpMessages (300);
        s.newProject (s.homebrewSong());
        pumpMessages (1500);
        for (auto* n : { "Serum 2", "Groove Generator" })
            for (auto& e : s.library.entries())
                if (! e.hidden && e.desc.name == n)
                {
                    s.closeEditor (s.addPlugin (e.ref()));
                    const Id ch = s.channel;
                    s.doc.edit ("notes",
                                [&] (Project& p)
                                {
                                    const Id pid = p.addPattern (n).id;
                                    for (int i = 0; i < 16; i += 4) p.editPattern (pid)->notes[ch].push_back ({ i * kStep, kStep * 2, 43, 0.8f });
                                    const Id lane = p.addLane (n).id;
                                    auto c = p.makePatternClip (pid, 0);
                                    c.length = kPpq * 32;
                                    p.lane (lane)->clips.push_back (c);
                                });
                    pumpMessages (600);
                    break;
                }
        const char* fx[] = { "TRIVET", "OTT", "BEAM Haze", "BEAM Space", "VOICE-4", "TRIVET", "DJMFilter" };
        size_t at = 0;
        for (auto* n : fx)
            for (auto& e : s.library.entries())
                if (! e.hidden && e.desc.name == n)
                {
                    const auto& tracks = s.doc.get().tracks;
                    while (cannotFreeze (s.doc.get(), tracks[1 + at % (tracks.size() - 1)].id).isNotEmpty()) ++at;
                    s.closeEditor (s.addEffect (tracks[1 + at++ % (tracks.size() - 1)].id, e.ref()));
                    pumpMessages (500);
                    break;
                }
        pumpMessages (1500);
        std::map<Id, std::vector<float>> was;
        s.gatherStates();
        s.doc.get().forEachDevice (
            [&] (auto& d)
            {
                if (d.kind == DeviceKind::plugin) was[d.id] = settings (s, d.id);
            });
        const auto same = [&]
        {
            int bad = 0;
            for (auto& [id, v] : was)
                if (s.pluginDevice (id) == nullptr || s.pluginDevice (id)->crashed || differing (v, settings (s, id)) > 0)
                {
                    ++bad;
                    {
                        const auto* m = s.doc.get().device (id);
                        std::printf ("  %s: %d of %d settings differ%s\n", m != nullptr ? m->plugin.name.toRawUTF8() : "gone",
                                     s.pluginDevice (id) == nullptr ? -1 : differing (v, settings (s, id)), (int) v.size(),
                                     s.pluginDevice (id) != nullptr && s.pluginDevice (id)->crashed ? " CRASHED" : "");
                    }
                }
            return bad;
        };
        hear (s, 4);
        const auto a = hear (s, 32), b = hear (s, 32);
        const int n = a.getNumSamples() - 48000;
        auto itself = compare (a, b, n);
        for (int k = 0; k < 6; ++k)
        {
            const auto x = compare (a, hear (s, 32), n);
            std::printf ("live pass %d: %.1f dB, whole %.2f dB\n", k, x.db, x.whole);
            itself.db = std::max (itself.db, x.db);
            itself.whole = std::max (std::abs (itself.whole), std::abs (x.whole));
        }
        std::printf ("%d plug-ins; live against live: %.5f, %.1f dB, whole %.2f dB, lag %d\n", (int) was.size(), itself.sample, itself.db, itself.whole, itself.lag);
        const double before = cost (s);
        {
            std::printf ("control, saved and opened without freezing:\n");
            const auto plain = work.getChildFile ("plain.loopblade");
            CHECK (s.save (plain));
            s.newProject (Project::blank());
            pumpMessages (500);
            CHECK (s.open (plain));
            pumpMessages (4000);
            same();
            hear (s, 4);
            const auto x = compare (a, hear (s, 32), n);
            std::printf ("control against live: %.5f, %.1f dB, whole %.2f dB\n", x.sample, x.db, x.whole);
            same();
            std::printf ("...\n");
            // what does not come back without freezing says nothing about freezing
            std::erase_if (was, [&] (auto& w) { return s.pluginDevice (w.first) != nullptr && differing (w.second, settings (s, w.first)) > 0; });
            CHECK (was.size() >= 14);
        }
        int frozen = 0;
        std::vector<Id> ids;
        for (auto& t : s.doc.get().tracks) ids.push_back (t.id);
        for (Id id : ids)
        {
            const auto name = s.doc.get().track (id)->name;
            const auto why = freezeIt (s, id, work.getChildFile ("t" + juce::String (id) + ".wav"));
            if (why.isEmpty()) ++frozen;
            std::printf ("  %-20s %s\n", name.toRawUTF8(), why.isEmpty() ? "frozen" : why.toRawUTF8());
            const auto d = compare (a, hear (s, 32), n);
            std::printf ("     mix against live: %.5f, %.1f dB, whole %.2f dB, lag %d\n", d.sample, d.db, d.whole, d.lag);
            CHECK (std::abs (d.lag) <= std::max (2, std::abs (itself.lag)));
            CHECK (std::abs (d.whole) < 0.5f + 1.5f * std::abs (itself.whole) && d.db < 1.0f + 2.0f * itself.db);
        }
        CHECK (frozen >= 7);
        const double after = cost (s);
        std::printf ("a second of sound takes %.0f ms live, %.0f ms frozen\n", before, after);
        CHECK (after < before);
        CHECK_EQ (same(), 0);
        const auto f = hear (s, 32);
        const auto file = work.getChildFile ("song.loopblade");
        CHECK (s.save (file));
        s.newProject (Project::blank());
        pumpMessages (500);
        CHECK (s.open (file));
        pumpMessages (3000);
        const auto r = compare (f, hear (s, 32), n);
        std::printf ("reopened, frozen: %.5f\n", r.sample);
        CHECK (r.sample < 0.001f);
        for (Id id : ids) unfreezeTrack (s, id);
        pumpMessages (4000);
        hear (s, 4);
        const auto u = compare (a, hear (s, 32), n);
        std::printf ("unfrozen: %.5f, %.1f dB, whole %.2f dB\n", u.sample, u.db, u.whole);
        CHECK (std::abs (u.whole) < 0.5f + 1.5f * std::abs (itself.whole) && u.db < 1.0f + 2.0f * itself.db);
        CHECK_EQ (same(), 0);
        s.newProject (Project::blank());
        pumpMessages (300);
    }
    RemoteInstance::waitForAll (6000);
    std::printf ("freezing a song: %d checks, %d failures\n", checks, failures);
    std::fflush (stdout);
    return failures == 0 ? 0 : 1;
}

int freezeAll (const juce::String& filter)
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    std::vector<PluginEntry> entries;
    {
        PluginLibrary lib (dataFolder(), exe());
        lib.start ({});
        pumpMessages (300);
        entries = lib.entries();
    }
    int good = 0, total = 0;
    for (auto& e : entries)
    {
        if (e.hidden || e.desc.name == "Vital" || e.desc.name == "Analog Lab V" || e.desc.name == "Loopcloud Play" || e.desc.name.startsWith ("Test ")) continue;
        if (filter.isNotEmpty() && ! e.desc.name.containsIgnoreCase (filter)) continue;
        ++total;
        const auto log = dataFolder().getChildFile ("freeze.log");
        juce::ChildProcess child;
        child.start (juce::StringArray { exe().getFullPathName(), "--freeze-one", e.desc.createIdentifierString(), log.getFullPathName() }, 0);
        const bool hung = ! child.waitForProcessToFinish (240000);
        if (hung) child.kill();
        const auto code = hung ? 99u : child.getExitCode();
        const auto out = log.loadFileAsString();
        log.deleteFile();
        const auto result = out.fromFirstOccurrenceOf ("RESULT ", false, false).upToFirstOccurrenceOf ("\n", false, false).trim();
        good += code == 0 ? 1 : 0;
        std::printf ("%-4s %-26s %s\n", code == 0 ? "ok" : "BAD", e.desc.name.toRawUTF8(), result.toRawUTF8());
        if (code != 0)
        {
            std::printf ("       exit %x at %s\n", (int) code, out.fromLastOccurrenceOf ("@@", false, false).upToFirstOccurrenceOf ("\n", false, false).trim().toRawUTF8());
            for (auto& l : juce::StringArray::fromLines (out))
                if (l.startsWith ("FAILED")) std::printf ("       %s\n", l.toRawUTF8());
        }
    }
    std::printf ("%d of %d\n", good, total);
    return good == total ? 0 : 1;
}

// One song with the user's own plug-ins and the popular third-party ones together, as the program itself would hold it.
int song()
{
    const auto work = dataFolder().getChildFile ("song");
    work.deleteRecursively();
    work.createDirectory();
    dataFolder().getChildFile ("plugins.xml").copyFileTo (work.getChildFile ("plugins.xml"));
    Studio s (work, exe(), false);
    s.library.start ({});
    pumpMessages (200);
    s.newProject (Project::blank());
    const char* synths[] = { "PUNCH-12", "BEAT-8", "GRAIN-6", "VOICE-4", "AC3D", "SCRAPCAT", "Serum 2" };
    const char* effects[] = { "TRIVET", "OTT", "BEAM Space", "BEAM Haze", "DJMFilter", "TRIVET" };
    juce::AudioBuffer<float> out (2, 512);
    std::atomic<bool> quit { false }, hold { false }, held { false };
    std::atomic<int> bad { 0 }, blocks { 0 }, lateBlocks { 0 };
    std::atomic<float> peak { 0 }, worst { 0 };
    std::thread audio (
        [&]
        {
#ifdef _WIN32
            DWORD task = 0;
            if (HANDLE mm = AvSetMmThreadCharacteristicsW (L"Pro Audio", &task); mm != nullptr) AvSetMmThreadPriority (mm, AVRT_PRIORITY_CRITICAL);
#endif
            juce::AudioBuffer<float> o (2, 512);
            while (! quit)
            {
                held = hold.load();
                if (hold)
                {
                    juce::Thread::sleep (2);
                    continue;
                }
                const double t = juce::Time::getMillisecondCounterHiRes();
                s.engine.process (nullptr, 0, o.getArrayOfWritePointers(), 2, 512);
                const float ms = (float) (juce::Time::getMillisecondCounterHiRes() - t), m = o.getMagnitude (0, 512);
                if (! std::isfinite (m)) ++bad;
                peak = std::max (peak.load(), m);
                if (ms > 10.7f) ++lateBlocks;
                if (blocks > 200) worst = std::max (worst.load(), ms);
                ++blocks;
                juce::Thread::sleep (std::max (1, 10 - (int) ms));
            }
        });
    int loaded = 0;
    for (auto* n : synths)
        for (auto& e : s.library.entries())
            if (e.desc.name == n)
            {
                const Id id = s.addPlugin (e.ref());
                s.closeEditor (id);
                CHECK (s.pluginDevice (id) != nullptr);
                ++loaded;
                const Id ch = s.channel;
                s.doc.edit ("notes",
                            [&] (Project& p)
                            {
                                auto* pat = p.editPattern (p.patterns[0]->id);
                                for (int i = loaded % 4; i < 16; i += 4) pat->notes[ch].push_back ({ i * kStep, kStep, 48 + loaded, 0.8f });
                            });
                pumpMessages (50);
                break;
            }
    size_t at = 0;
    for (auto* n : effects)
        for (auto& e : s.library.entries())
            if (e.desc.name == n)
            {
                const auto& tracks = s.doc.get().tracks;
                const Id track = tracks[1 + at++ % (tracks.size() - 1)].id;
                const Id id = s.addEffect (track, e.ref());
                s.closeEditor (id);
                CHECK (s.pluginDevice (id) != nullptr);
                ++loaded;
                pumpMessages (50);
                break;
            }
    s.doc.edit ("place",
                [] (Project& p)
                {
                    auto c = p.makePatternClip (p.patterns[0]->id, 0);
                    c.length = kPpq * 16;
                    p.lanes[0].clips.push_back (c);
                    p.loop = true;
                });
    s.engine.play();
    juce::Random r (4);
    // a busy minute: parameters, mutes, removing and undoing plug-ins, launching
    const auto until = juce::Time::getMillisecondCounter() + 60000u;
    int removed = 0;
    while (juce::Time::getMillisecondCounter() < until)
    {
        pumpMessages (30);
        const auto& p = s.doc.get();
        if (p.channels.empty()) break;
        const auto& c = p.channels[(size_t) r.nextInt ((int) p.channels.size())];
        switch (r.nextInt (12))
        {
            case 0: s.doc.edit ("mute", [id = c.id] (Project& q) { q.channel (id)->mute = ! q.channel (id)->mute; }); break;
            case 1:
            case 2:
                if (const auto u = s.usefulParams (c.inst.id); ! u.empty())
                    s.setTarget ({ Target::Kind::device, c.inst.id, u[(size_t) r.nextInt (std::min (30, (int) u.size()))].first }, r.nextFloat(), true);
                break;
            case 3:
                if (removed < 6)
                {
                    ++removed;
                    s.doc.edit ("remove", [id = c.id] (Project& q) { q.removeChannel (id); });
                    pumpMessages (200);
                    s.doc.undo();
                }
                break;
            case 4: s.engine.seek (r.nextInt (16)); break;
            case 5: s.engine.noteOn (c.id, 40 + r.nextInt (40), 0.7f); break;
            case 6: s.engine.panic(); break;
            default: break;
        }
    }
    CHECK_EQ (bad.load(), 0);
    CHECK (lateBlocks <= 3);
    CHECK (peak > 0.01f);
    std::printf ("\n[%d plug-ins at once, %d blocks, peak %.2f, worst block %.1f ms of 10.7, %d late] ", loaded, blocks.load(), peak.load(), worst.load(), lateBlocks.load());
    int crashed = 0;
    s.engine.builder.forEachDevice (
        [&] (Id, Device& d)
        {
            if (auto* p = dynamic_cast<PluginDevice*> (&d)) crashed += p->crashed ? 1 : 0;
        });
    CHECK_EQ (crashed, 0);
    // the project survives a save and a reopen with every setting
    std::vector<juce::String> names;
    auto values = [&]
    {
        std::vector<float> v;
        names.clear();
        for (auto& c : s.doc.get().channels)
            if (auto* d = s.pluginDevice (c.inst.id))
                for (auto& [k, name] : s.usefulParams (c.inst.id))
                {
                    // a switch set half way has no exact value to come back to, and PUNCH-12 keeps its knobs per pad
                    auto* par = d->plugin().getParameters()[k];
                    if (par->isDiscrete() || par->isBoolean() || d->plugin().getName() == "PUNCH-12") continue;
                    v.push_back (par->getValue());
                    names.push_back (d->plugin().getName() + "/" + name);
                }
        return v;
    };
    s.engine.stop();
    pumpMessages (300);
    const auto before = values();
    const auto file = work.getChildFile ("song.loopblade");
    CHECK (s.save (file));
    hold = true;
    while (! held) juce::Thread::sleep (1);
    s.newProject (Project::blank());
    hold = false;
    pumpMessages (300);
    CHECK (s.open (file));
    pumpMessages (800);
    const auto after = values();
    int same = 0;
    for (size_t i = 0; i < std::min (before.size(), after.size()); ++i)
        if (std::abs (before[i] - after[i]) < 0.02f)
            ++same;
        else
            std::printf ("\n#diff %s %.3f %.3f\n", names[i].toRawUTF8(), before[i], after[i]);
    std::printf ("[%d of %d settings back] ", same, (int) before.size());
    CHECK (before.size() == after.size() && same >= (int) (before.size() * 95 / 100));
    // The busy minute mutes channels at random and ends by the clock, so how it leaves them depends on how fast this
    // computer was: every one muted is a silent song, and nothing wrong. All are heard for the export.
    {
        int muted = 0;
        for (auto& c : s.doc.get().channels) muted += c.mute ? 1 : 0;
        std::printf ("[%d of %d channels were left muted] ", muted, (int) s.doc.get().channels.size());
        s.doc.edit ("unmute",
                    [] (Project& p)
                    {
                        for (auto& c : p.channels) c.mute = false;
                    });
        pumpMessages (100);
    }
    // export twice on another thread, as the program does
    hold = true;
    while (! held) juce::Thread::sleep (1);
    s.beginExport();
    const Project snapshot = s.doc.get();
    ExportOptions o;
    o.file = work.getChildFile ("mix.flac");
    o.format = ExportOptions::Format::flac24;
    o.stems = true;
    o.toBeat = 16;
    o.tailSeconds = 1;
    juce::Result result = juce::Result::ok();
    std::atomic<bool> done { false };
    std::thread t (
        [&]
        {
            result = exportSong (s.engine, snapshot, o, {});
            done = true;
        });
    while (! done) pumpMessages (20);
    t.join();
    s.endExport();
    CHECK (result.wasOk());
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    const auto mix = AssetPool::decode (fm, o.file, 48000);
    CHECK (mix != nullptr && mix->audio.getMagnitude (0, mix->audio.getNumSamples()) > 0.01f);
    PackOptions po;
    po.out = work.getChildFile ("song.loopbladepack");
    po.renders = work;
    po.ownVendors = { "Homebrew" };
    for (auto& f : work.findChildFiles (juce::File::findFiles, false, "*.wav")) f.deleteFile();
    CHECK (writePack (s.doc.get(), s.library, po).wasOk());
    PackInfo info;
    CHECK (openPack (po.out, work.getChildFile ("in"), info).wasOk());
    int bundled = 0, linked = 0;
    for (auto& p : info.plugins) (p.bundled.isNotEmpty() ? bundled : linked)++;
    std::printf ("[pack: %d MB, %d of your own plug-ins inside, %d links, %d stems] ", (int) (po.out.getSize() >> 20), bundled, linked, info.stems.size());
    CHECK (bundled >= 6 && linked >= 1);
    for (auto& p : info.plugins) CHECK (p.bundled.isEmpty() || p.ref.vendor == "Homebrew");
    // two songs whose plug-ins have the same ids must not share settings
    {
        hold = true;
        while (! held) juce::Thread::sleep (1);
        PluginRef ref;
        for (auto& e : s.library.entries())
            if (! e.hidden && e.desc.name == "AC3D") ref = e.ref();
        Project one = Project::blank();
        const Id dev = one.addPluginChannel (ref).inst.id;
        s.newProject (one);
        const auto params = s.usefulParams (dev);
        const int k = params[1].first;
        s.setTarget ({ Target::Kind::device, dev, k }, 0.9f, false);
        s.gatherStates();
        const Project first = s.doc.get();
        s.newProject (one);      // same ids, plug-in as new
        CHECK (std::abs (s.targetValue ({ Target::Kind::device, dev, k }) - 0.9f) > 0.02f);
        s.newProject (first);
        CHECK_NEAR (s.targetValue ({ Target::Kind::device, dev, k }), 0.9, 0.02);
        // and undo still brings a removed plug-in back as it was
        s.setTarget ({ Target::Kind::device, dev, k }, 0.3f, false);
        s.doc.edit ("remove", [&] (Project& p) { p.removeChannel (p.channels[0].id); });
        s.doc.undo();
        CHECK_NEAR (s.targetValue ({ Target::Kind::device, dev, k }), 0.3, 0.02);
        hold = false;
    }
    // the Homebrew starter: the seven that are part of the program, each heard on its own
    {
        hold = true;
        while (! held) juce::Thread::sleep (1);
        s.newProject (s.homebrewSong());
        hold = false;
        pumpMessages (1500);
        int permanent = 0, hidden = 0;
        for (auto& e : s.library.entries())
        {
            permanent += e.permanent;
            hidden += e.hidden && e.desc.name != "Serato Hex FX";
            if (e.desc.name == "Serato Hex FX")
            {
                // not listed, and a song that has it still gets it
                CHECK (e.hidden && s.library.find (e.ref()) != nullptr);
                juce::String why;
                CHECK (s.library.open (e.ref(), {}, why) != nullptr);
                std::printf ("[a song with it: %s] ", why.isEmpty() ? "opens" : why.toRawUTF8());
            }
        }
        std::printf ("\n[%d permanent, %d installed copies hidden, %d channels] ", permanent, hidden, (int) s.doc.get().channels.size());
        CHECK_EQ (permanent, 7);
        CHECK_EQ (hidden, 7);
        CHECK_EQ ((int) s.doc.get().channels.size(), 5);
        hold = true;
        while (! held) juce::Thread::sleep (1);
        s.beginExport();
        struct Levels final : TrackTap
        {
            std::map<Id, float> top;
            void track (Id id, const juce::AudioBuffer<float>& a, int n, int) override { top[id] = std::max (top[id], a.getMagnitude (0, n)); }
        } levels;
        renderOffline (s.engine, 0, 16, 0.5, 512, {}, &levels);
        s.endExport();
        for (auto& c : s.doc.get().channels)
        {
            auto* d = s.pluginDevice (c.inst.id);
            CHECK (d != nullptr && juce::File (d->plugin().getPluginDescription().fileOrIdentifier).isAChildOf (s.library.toolsFolder()));
            std::printf ("[%s %.2f] ", c.name.toRawUTF8(), levels.top[c.track]);
            CHECK (levels.top[c.track] > 0.01f);
        }
        std::printf ("\n");
    }
    quit = true;
    audio.join();
    std::fflush (stdout);
    return failures == 0 ? 0 : 1;
}
}

// A DJ controller that is plugged in: asked where its controls stand, and heard. Nothing is played.
int djController (int seconds)
{
    Decks decks;
    DeckMidi midi (decks);
    struct In final : juce::MidiInputCallback
    {
        DeckMidi& m;
        std::atomic<int> all { 0 }, used { 0 };
        std::mutex lock;
        std::map<juce::String, int> seen;
        explicit In (DeckMidi& d) : m (d) {}
        void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& x) override
        {
            ++all;
            const bool u = m.incoming (x);
            if (u) ++used;
            if (x.isActiveSense() || x.isMidiClock()) return;
            const std::lock_guard l (lock);
            ++seen[(u ? "" : "NOT USED ") + juce::String::toHexString (x.getRawData(), std::min (2, x.getRawDataSize()))];
        }
    } in (midi);
    std::unique_ptr<juce::MidiInput> i;
    std::unique_ptr<juce::MidiOutput> o;
    for (auto& d : juce::MidiInput::getAvailableDevices())
        if (d.name.containsIgnoreCase ("DDJ")) i = juce::MidiInput::openDevice (d.identifier, &in);
    for (auto& d : juce::MidiOutput::getAvailableDevices())
        if (d.name.containsIgnoreCase ("DDJ")) o = juce::MidiOutput::openDevice (d.identifier);
    std::printf ("in %s, out %s\n", i ? i->getName().toRawUTF8() : "none", o ? o->getName().toRawUTF8() : "none");
    if (! i) return 1;
    i->start();
    if (o)
    {
        const juce::uint8 ask[] = { 0x00, 0x40, 0x05, 0x00, 0x00, 0x04, 0x05, 0x00, 0x50, 0x02 };
        o->sendMessageNow (juce::MidiMessage::createSysExMessage (ask, (int) sizeof (ask)));
    }
    for (int k = 0; k < seconds * 5; ++k)
    {
        juce::Thread::sleep (200);
        const juce::uint8 here[] = { 0x00, 0x40, 0x05, 0x00, 0x00, 0x04, 0x05, 0x00, 0x50, 0x02 };
        if (o) o->sendMessageNow (juce::MidiMessage::createSysExMessage (here, (int) sizeof (here)));
    }
    i->stop();
    std::printf ("%d messages, %d used\n", in.all.load(), in.used.load());
    for (auto& [k, n] : in.seen) std::printf ("%s x%d\n", k.toRawUTF8(), n);
    for (int d = 0; d < 2; ++d)
    {
        auto& s = decks.deck[d];
        std::printf ("deck %d: tempo %.3f trim %.2f high %.2f mid %.2f low %.2f filter %.2f fader %.2f\n", d + 1, s.tempo.load(), s.trim.load(), s.high.load(), s.mid.load(),
                     s.low.load(), s.filter.load(), s.fader.load());
    }
    std::printf ("crossfader %.2f, headphone mix %.2f, effect %.2f\n", decks.crossfader.load(), decks.phonesMix.load(), decks.fxAmount.load());
    return 0;
}

// Loopblade's own copies of the Homebrew plug-ins, loaded from a folder as Loopblade loads plug-ins: version, the song's
// key, sound, state and window. Only the given folder is used.
int homebrew (const juce::File& folder)
{
    juce::AudioPluginFormatManager fm;
    fm.addFormat (new juce::VST3PluginFormat());
    auto& vst3 = *fm.getFormat (0);
    const juce::StringArray names { "AC3D", "BEAT-8", "GRAIN-6", "PUNCH-12", "SCRAPCAT", "TRIVET", "VOICE-4" };
    const juce::StringArray keyed { "AC3D", "BEAT-8", "SCRAPCAT", "VOICE-4" };
    for (auto& n : names)
    {
        const auto f = folder.getChildFile (n + ".vst3");
        CHECK (f.exists());
        if (! f.exists()) continue;
        juce::OwnedArray<juce::PluginDescription> found;
        vst3.findAllTypesForFile (found, f.getFullPathName());
        CHECK_EQ (found.size(), 1);
        if (found.isEmpty()) continue;
        const auto& d = *found[0];
        CHECK_EQ (d.manufacturerName, juce::String ("Homebrew"));
        CHECK_EQ (d.version, juce::String ("3.0.0"));      // newer than any installed for Live, so Loopblade lists its own
        juce::String err;
        auto p = fm.createPluginInstance (d, 48000, 480, err);
        CHECK (p != nullptr);
        if (p == nullptr)
        {
            std::printf ("%s: %s\n", n.toRawUTF8(), err.toRawUTF8());
            continue;
        }
        p->enableAllBuses();
        p->prepareToPlay (48000, 480);
        if (keyed.contains (n))
        {
            // the song is in A minor, then D major
            CHECK (keyToPlugin (*p, 9, true));
            juce::AudioProcessorParameter *kp = nullptr, *sp = nullptr;
            for (auto* x : p->getParameters())
            {
                if (x->getName (40).equalsIgnoreCase ("Key")) kp = x;
                if (x->getName (40).equalsIgnoreCase ("Scale")) sp = x;
            }
            CHECK (kp != nullptr && sp != nullptr);
            if (kp != nullptr) CHECK_EQ (kp->getCurrentValueAsText(), juce::String ("A"));
            if (sp != nullptr) CHECK (sp->getCurrentValueAsText().equalsIgnoreCase ("Minor"));
            CHECK (keyToPlugin (*p, 2, false));
            if (kp != nullptr) CHECK_EQ (kp->getCurrentValueAsText(), juce::String ("D"));
            if (sp != nullptr) CHECK (sp->getCurrentValueAsText().equalsIgnoreCase ("Major"));
        }
        // sound: a few notes, nothing broken
        juce::AudioBuffer<float> buf (std::max (2, std::max (p->getTotalNumInputChannels(), p->getTotalNumOutputChannels())), 480);
        juce::Random rnd (3);
        int bad = 0;
        float peak = 0;
        for (int b = 0; b < 400; ++b)
        {
            juce::MidiBuffer m;
            if (b % 25 == 0) m.addEvent (juce::MidiMessage::noteOn (1, 36 + rnd.nextInt (24), 0.8f), 0);
            if (b % 25 == 12) m.addEvent (juce::MidiMessage::allNotesOff (1), 0);
            for (int c = 0; c < buf.getNumChannels(); ++c)
                for (int i = 0; i < 480; ++i) buf.setSample (c, i, n == "TRIVET" || n == "VOICE-4" ? 0.2f * std::sin (0.05f * (float) (b * 480 + i)) : 0.0f);
            p->processBlock (buf, m);
            for (int c = 0; c < buf.getNumChannels(); ++c)
                for (int i = 0; i < 480; ++i)
                {
                    const float v = buf.getSample (c, i);
                    bad += ! std::isfinite (v);
                    peak = std::max (peak, std::abs (v));
                }
        }
        CHECK_EQ (bad, 0);
        CHECK (peak < 8.0f);
        // a sound sent from Loopblade lands in it: its saved state changes
        if (n == "PUNCH-12" || n == "GRAIN-6" || n == "AC3D")
        {
            const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("loopblade sent sound.wav");
            {
                juce::AudioBuffer<float> s (1, 24000);
                for (int i = 0; i < 24000; ++i) s.setSample (0, i, 0.5f * std::sin (0.06f * (float) i) * (1.0f - (float) i / 24000.0f));
                wav.deleteFile();
                std::unique_ptr<juce::OutputStream> os (wav.createOutputStream());
                std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (os.get(), 48000, 1, 16, {}, 0));
                if (w != nullptr)
                {
                    os.release();
                    w->writeFromAudioSampleBuffer (s, 0, 24000);
                }
            }
            juce::MemoryBlock before;
            p->getStateInformation (before);
            juce::MidiBuffer m;
            m.addEvent (lblink::loadMessage (lblink::kChosenPad, wav.getFullPathName()), 0);
            p->processBlock (buf, m);
            pumpMessages (600);
            juce::MemoryBlock after;
            p->getStateInformation (after);
            CHECK (after != before);
            std::printf ("%-9s took a sound from Loopblade: state %d -> %d bytes\n", n.toRawUTF8(), (int) before.getSize(), (int) after.getSize());
        }
        // state goes out and comes back
        juce::MemoryBlock st;
        p->getStateInformation (st);
        CHECK (st.getSize() > 0);
        p->setStateInformation (st.getData(), (int) st.getSize());
        juce::MemoryBlock again;
        p->getStateInformation (again);
        CHECK (again.getSize() > 0);
        // its window opens and closes
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditorIfNeeded());
            CHECK (ed != nullptr);
            pumpMessages (200);
            if (ed != nullptr) p->editorBeingDeleted (ed.get());
        }
        p->releaseResources();
        std::printf ("%-9s ok: %s, peak %.2f, state %d bytes\n", n.toRawUTF8(), d.version.toRawUTF8(), peak, (int) st.getSize());
    }
    std::printf ("%d failures\n", lbtest::failures);
    return lbtest::failures == 0 ? 0 : 1;
}

// What a plug-in shows a host: its parameters and programs. Only reads.
int probe (const juce::File& file)
{
    juce::AudioPluginFormatManager fm;
    fm.addFormat (new juce::VST3PluginFormat());
    juce::OwnedArray<juce::PluginDescription> found;
    fm.getFormat (0)->findAllTypesForFile (found, file.getFullPathName());
    if (found.isEmpty()) return 1;
    juce::String err;
    auto p = fm.createPluginInstance (*found[0], 48000, 480, err);
    if (p == nullptr) return 2;
    std::printf ("%s %s: %d parameters, %d programs\n", found[0]->name.toRawUTF8(), found[0]->version.toRawUTF8(), p->getParameters().size(), p->getNumPrograms());
    for (auto* x : p->getParameters()) std::printf ("P%d\t%s\t%s\n", x->getParameterIndex(), x->getName (60).toRawUTF8(), x->getCurrentValueAsText().toRawUTF8());
    for (int i = 0; i < std::min (40, p->getNumPrograms()); ++i) std::printf ("G%d\t%s\n", i, p->getProgramName (i).toRawUTF8());
    return 0;
}

// A pretend scanner, for the scan of a thousand: a file named "lb-fake-plugins\Fake N.vst3" is one plug-in, answered at once;
// one with "crash" in its name crashes, as some real ones do.
bool fakeScanIfAsked (const juce::StringArray& args, int& code)
{
    const int at = std::max (args.indexOf ("--scan"), args.indexOf ("--scan-lite"));
    if (at < 0 || at + 2 >= args.size() || ! args[at + 1].contains ("lb-fake-plugins")) return false;
    const juce::File file (args[at + 1].unquoted());
    if (file.getFileName().containsIgnoreCase ("crash"))
#ifdef _WIN32
        TerminateProcess (GetCurrentProcess(), 3);
#else
        std::_Exit (3);
#endif
    juce::PluginDescription d;
    d.name = file.getFileNameWithoutExtension();
    d.descriptiveName = d.name;
    d.pluginFormatName = "VST3";
    d.category = "Fx";
    d.manufacturerName = "Pretend";
    d.version = "1.0";
    d.fileOrIdentifier = file.getFullPathName();
    d.uniqueId = d.deprecatedUid = d.name.hashCode();
    d.isInstrument = d.name.hashCode() % 3 == 0;
    d.numInputChannels = d.isInstrument ? 0 : 2;
    d.numOutputChannels = 2;
    juce::XmlElement xml ("FOUND");
    xml.addChildElement (d.createXml().release());
    xml.writeTo (juce::File (args[at + 2].unquoted()));
    code = 0;
    return true;
}

// 1100 plug-ins at once, some of which crash while being checked: the scan finishes, the crashing ones are set aside with a
// reason, and the window's thread is never held up for long while it runs.
int scanMany()
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    const auto work = dataFolder().getChildFile ("scan-many");
    work.deleteRecursively();
    work.createDirectory();
    const auto fakes = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-fake-plugins");
    fakes.deleteRecursively();
    fakes.createDirectory();
    constexpr int kMany = 1100;
    int kCrashing = 0;      // about one in ninety
    for (int i = 0; i < kMany; ++i)
    {
        const bool crash = i % 91 == 7;
        kCrashing += crash;
        fakes.getChildFile ((crash ? "Crash " : "Fake ") + juce::String (i) + ".vst3").replaceWithText ("x");
    }
    PluginLibrary lib (work, juce::File::getSpecialLocation (juce::File::currentExecutableFile));
    // the window's thread: a timer that should fire every 10 ms; the longest gap is how long it was held up
    struct Beat final : juce::Timer
    {
        double last = 0, worst = 0;
        int beats = 0;
        void timerCallback() override
        {
            const double now = juce::Time::getMillisecondCounterHiRes();
            if (last > 0) worst = std::max (worst, now - last);
            last = now;
            ++beats;
        }
    } beat;
    struct Told final : PluginLibrary::Listener
    {
        int times = 0;
        void pluginsChanged() override { ++times; }
    } told;
    lib.addListener (&told);
    const double began = juce::Time::getMillisecondCounterHiRes();
    lib.start ({ fakes.getFullPathName() });
    beat.startTimer (10);
    pumpMessages (500);
    while (lib.isScanning() && juce::Time::getMillisecondCounterHiRes() - began < 20 * 60 * 1000.0) pumpMessages (100);
    pumpMessages (800);
    beat.stopTimer();
    lib.removeListener (&told);
    int fake = 0;
    for (auto& e : lib.entries()) fake += e.desc.manufacturerName == "Pretend";
    int crashed = 0;
    for (auto& f : lib.failures()) crashed += f.file.contains ("Crash") && f.reason.contains ("crashed");
    std::printf ("[%d plug-ins in %.0f s; %d crashed and were set aside; the window's thread held up at most %.0f ms; pages told %d times]\n", fake,
                 (juce::Time::getMillisecondCounterHiRes() - began) / 1000, crashed, beat.worst, told.times);
    CHECK_EQ (fake, kMany - kCrashing);
    CHECK_EQ (crashed, kCrashing);
    CHECK (beat.worst < 250);
    CHECK (told.times < 400);      // not once a plug-in
    // read back as they were, without scanning again
    {
        PluginLibrary again (work, juce::File::getSpecialLocation (juce::File::currentExecutableFile));
        again.start ({ fakes.getFullPathName() });
        pumpMessages (1500);
        int back = 0;
        for (auto& e : again.entries()) back += e.desc.manufacturerName == "Pretend";
        CHECK_EQ (back, kMany - kCrashing);
        CHECK (! again.isScanning());
    }
    fakes.deleteRecursively();
    std::printf ("scan of many: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

// Loopblade itself crashed on purpose, in each way it can: each time a report saying what and where, and a minidump, are
// left on this computer, the program is gone, and Windows was not asked to report it.
int crashOnPurpose()
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    const auto program = exe().getSiblingFile (kProgram);
    struct Way
    {
        int how;
        const char* what;
        const char* thread;
    };
    for (const Way w : { Way { 1, "What: a bad memory access", "Thread: the main one" }, Way { 2, "What: a bad memory access", "Thread: another one" },
                         Way { 3, "exception", "Thread: the main one" }, Way { 4, "What: std::terminate", "Thread: the main one" },
                         Way { 5, "What: a stack overflow", "Thread: the main one" } })
    {
        const auto work = dataFolder().getChildFile ("crash-" + juce::String (w.how));
        work.deleteRecursively();
        work.createDirectory();
        juce::ChildProcess p;
        const double began = juce::Time::getMillisecondCounterHiRes();
        CHECK (p.start (juce::StringArray { program.getFullPathName(), "--data", work.getFullPathName(), "--silent", "--test-crash", juce::String (w.how) }, 0));
        const bool ended = p.waitForProcessToFinish (60000);
        if (! ended) p.kill();
        CHECK (ended && p.getExitCode() != 0);
        const auto reports = crash::reports (work.getChildFile ("Crash reports"));
        CHECK_EQ ((int) reports.size(), 1);
        if (reports.empty()) continue;
        const auto& r = reports.front();
        const auto text = r.text.loadFileAsString();
        std::printf ("crash %d: %s; dump %d KB; %.1f s\n", w.how, r.what.toRawUTF8(), (int) (r.dump.getSize() / 1024), (juce::Time::getMillisecondCounterHiRes() - began) / 1000);
        CHECK (text.contains (w.what) && text.contains (w.thread));
        // the stack has the names of the functions, from the program's symbols
        CHECK (text.contains ("The calls that led there") && text.contains ("crashOnPurpose"));
        CHECK (text.contains ("The last things Loopblade did") && text.contains ("Crashing on purpose"));
        CHECK (text.contains ("Nothing was sent anywhere"));      // the end: the whole report was written
        if (w.how == 1) CHECK (text.contains ("writing address 0000000000000000") && text.contains ("Where: Loopblade.exe"));
        if (w.how == 3) CHECK (text.contains ("a test exception that nothing catches") || text.contains ("C++ exception"));
        CHECK (r.dump.getSize() > 20 * 1024);
        const auto log = work.getChildFile ("Crash reports").getChildFile ("Loopblade log.txt").loadFileAsString();
        CHECK (log.contains ("started") && log.contains ("Crashed: ") && log.contains (r.text.getFileName()));
        if (w.how == 5) CHECK (text.contains ("more times"));      // the endless calls folded into one line
        if (failures == 0) work.deleteRecursively();      // kept to look at otherwise
    }
    std::printf ("crash reports: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

// Loopblade started as a person starts it, with the list of plug-ins already made: how long until it can be used. The
// first start in a new folder also writes the themes and the settings; the next ones are the usual case.
int startupTime()
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    const auto cache = dataFolder().getChildFile ("plugins.xml");
    if (! cache.existsAsFile())
    {
        std::printf ("no list of plug-ins yet: run HostTest once first\n");
        return 1;
    }
    const auto work = dataFolder().getChildFile ("startup");
    work.deleteRecursively();
    work.createDirectory();
    cache.copyFileTo (work.getChildFile ("plugins.xml"));
    const auto program = exe().getSiblingFile (kProgram);
    std::vector<double> took;
    for (int run = 0; run < 4; ++run)
    {
        juce::ChildProcess p;
        CHECK (p.start (juce::StringArray { program.getFullPathName(), "--data", work.getFullPathName(), "--quit-after-start" }, 0));
        const bool ended = p.waitForProcessToFinish (60000);
        if (! ended) p.kill();
        CHECK (ended && p.getExitCode() == 0);
        const auto log = work.getChildFile ("Crash reports").getChildFile ("Loopblade log.txt").loadFileAsString();
        const auto line = log.fromLastOccurrenceOf ("Started in ", false, false).upToFirstOccurrenceOf ("\n", false, false);
        std::printf ("start %d%s: %s\n", run + 1, run == 0 ? " (new folder)" : "", line.toRawUTF8());
        took.push_back (line.getDoubleValue());
    }
    CHECK_EQ ((int) took.size(), 4);
    if (took.size() == 4)
    {
        const double slowest = *std::max_element (took.begin() + 1, took.end());
        std::printf ("with the plug-ins known: slowest of three %.2f s\n", slowest);
        CHECK (slowest > 0 && slowest < 5.0);
        CHECK (took[0] > 0 && took[0] < 10.0);
    }
    work.deleteRecursively();
    std::printf ("start-up: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juce;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add (juce::String::fromUTF8 (argv[i]));
    int code = 0;
    if (fakeScanIfAsked (args, code)) return code;
    if (args.size() == 1 && args[0] == "--scan1000") return scanMany();
    if (args.size() == 1 && args[0] == "--crash") return crashOnPurpose();
    if (args.size() == 1 && args[0] == "--startup") return startupTime();
    if (PluginLibrary::runScanIfAsked (args, code)) return code;
    if (startPluginProcessIfAsked (args))
    {
        juce::MessageManager::getInstance()->runDispatchLoop();
        return 0;
    }
    if (args.size() == 2 && args[0] == "--probe") return probe (juce::File (args[1]));
    if (args.size() == 2 && args[0] == "--homebrew") return homebrew (juce::File (args[1]));
    if (args.size() == 1 && args[0] == "--readsamples")
    {
        // every sample of this computer, read as the preview reads it; nothing that would be downloaded
        const auto kept = juce::File::createTempFile ("index");
        SampleIndex x (kept);
        x.scanNow (usualSampleFolders());
        const auto c = x.get();
        std::atomic<int> next { 0 }, good { 0 }, cloud { 0 }, silent { 0 };
        std::mutex m;
        std::map<juce::String, int> bad;
        std::map<juce::String, juce::String> first;
        std::map<juce::String, int> clouds;
        std::vector<std::thread> crew;
        for (int t = 0; t < 8; ++t)
            crew.emplace_back (
                [&]
                {
                    AssetPool pool;
                    pool.setRate (48000);
                    for (int i; (i = next++) < (int) c->samples.size();)
                    {
                        const auto& s = c->samples[(size_t) i];
                        const juce::File f = juce::File::createFileWithoutCheckingPath (s.path);
                        const auto from = s.source < c->folders.size() ? c->folders[s.source].name : juce::String ("?");
                        if (s.cloud)
                        {
                            ++cloud;
                            const std::lock_guard<std::mutex> l (m);
                            ++clouds[from];
                            continue;
                        }
                        const auto a = pool.loadStart (s.path, 1);
                        if (a && a->length() > 0)
                        {
                            ++good;
                            silent += a->audio.getMagnitude (0, a->length()) <= 0 ? 1 : 0;
                            continue;
                        }
                        char head[17] {};
                        bool opened = false;
                        {
                            juce::FileInputStream in (f);
                            opened = in.openedOk();
                            if (opened) in.read (head, 16);
                        }
                        for (auto& h : head)
                            if (h != 0 && (h < 32 || h > 126)) h = 46;
                        const auto key = from + " " + f.getFileExtension().toLowerCase() +
                                         (! f.existsAsFile() ? " GONE"
                                          : opened           ? juce::String (" starts with ") + juce::String (head, 4)
                                                             : " cannot be opened");
                        const std::lock_guard<std::mutex> l (m);
                        if (++bad[key] == 1) first[key] = s.path + "  (" + juce::String (s.size) + " bytes)";
                    }
                });
        for (auto& t : crew) t.join();
        std::printf ("%d samples: %d read, %d of them silent in the first second; %d in the cloud\n", (int) c->samples.size(), good.load(), silent.load(), cloud.load());
        for (auto& [k, n] : clouds) std::printf ("  cloud %6d  %s\n", n, k.toRawUTF8());
        for (auto& [k, n] : bad) std::printf ("  BAD %6d  %s\n             %s\n", n, k.toRawUTF8(), first[k].toRawUTF8());
        kept.deleteFile();
        return 0;
    }
    if (args.size() == 1 && args[0] == "--samples")
    {
        // this computer's own library: only listed
        const auto kept = juce::File::createTempFile ("index");
        SampleIndex x (kept);
        auto t = juce::Time::getMillisecondCounterHiRes();
        const auto where = usualSampleFolders();
        const double w = juce::Time::getMillisecondCounterHiRes() - t;
        t = juce::Time::getMillisecondCounterHiRes();
        x.scanNow (where);
        const auto c = x.get();
        std::printf ("%d samples, %d doubles left out; folders %.0f ms, scan %.0f ms\n", (int) c->samples.size(), c->duplicates, w, juce::Time::getMillisecondCounterHiRes() - t);
        for (size_t i = 0; i < c->folders.size(); ++i)
            std::printf ("  %6d  %s  %s\n", (int) std::count_if (c->samples.begin(), c->samples.end(), [i] (auto& s) { return s.source == i; }), c->folders[i].name.toRawUTF8(),
                         c->folders[i].folder.getFullPathName().toRawUTF8());
        for (int k = 0; k < (int) SampleKind::count; ++k)
            std::printf ("  %6d  %s\n", (int) std::count_if (c->samples.begin(), c->samples.end(), [k] (auto& s) { return (int) s.kind == k; }),
                         sampleKindName ((SampleKind) k).toRawUTF8());
        std::printf ("  %d loops, %d in the cloud\n", (int) std::count_if (c->samples.begin(), c->samples.end(), [] (auto& s) { return s.loop; }),
                     (int) std::count_if (c->samples.begin(), c->samples.end(), [] (auto& s) { return s.cloud; }));
        t = juce::Time::getMillisecondCounterHiRes();
        SampleIndex y (kept);
        y.load();
        std::printf ("  read back in %.0f ms: %d\n", juce::Time::getMillisecondCounterHiRes() - t, (int) y.get()->samples.size());
        kept.deleteFile();
        return 0;
    }
    if (args.size() >= 2 && args[0] == "--stemscore")
    {
        // MUSDB: <n>_T__s0 is the song, 1 drums, 2 bass, 3 other, 4 vocals
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const auto read = [&] (const juce::File& f)
        {
            std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (f));
            juce::AudioBuffer<float> b (2, r ? (int) r->lengthInSamples : 0);
            if (r) r->read (&b, 0, b.getNumSamples(), 0, true, true);
            if (r && r->numChannels == 1) b.copyFrom (1, 0, b, 0, 0, b.getNumSamples());
            return b;
        };
        std::vector<double> scores[4];
        const juce::File dir (args[1]);
        auto songs = dir.findChildFiles (juce::File::findFiles, false, "*_T__s0.wav");
        songs.sort();
        const int every = std::max (1, songs.size() / std::max (1, args.size() > 2 ? args[2].getIntValue() : 10));
        for (int k = 0; k < songs.size(); k += every)
        {
            const auto mix = read (songs[k]);
            SeparateOptions o;
            o.model = bundledStemModel();
            o.way = args.size() > 3 ? args[3].getIntValue() : 0;
            if (o.way >= 0) o.fourModel = bundledFourModel();
            const auto s = separate (mix, 44100, o);
            if (! s.ok())
            {
                std::printf ("%s\n", s.error.toRawUTF8());
                continue;
            }
            const int which[4] = { 4, 1, 2, 3 };
            for (int q = 0; q < 4; ++q)
            {
                const auto real = read (songs[k].getSiblingFile (songs[k].getFileName().replace ("__s0", "__s" + juce::String (which[q]))));
                const auto& got = s.stems[(size_t) q];
                double sig = 0, err = 0;
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < std::min (real.getNumSamples(), got.getNumSamples()); ++i)
                    {
                        const double a = real.getSample (c, i), e = a - got.getSample (c, i);
                        sig += a * a;
                        err += e * e;
                    }
                if (sig / std::max (1, real.getNumSamples()) > 1e-6) scores[q].push_back (10 * std::log10 ((sig + 1e-9) / (err + 1e-9)));
            }
        }
        for (int q = 0; q < 4; ++q)
        {
            auto& v = scores[q];
            std::sort (v.begin(), v.end());
            if (! v.empty())
                std::printf ("%-7s middle SDR %.1f dB over %d songs (worst %.1f, best %.1f)\n", stemName ((Stem) q), v[v.size() / 2], (int) v.size(), v.front(), v.back());
        }
        return 0;
    }
    if (args.size() >= 2 && args[0] == "--stems")
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (juce::File (args[1])));
        if (! r) return 1;
        const double most = args.size() > 2 ? args[2].getDoubleValue() : 30;
        juce::AudioBuffer<float> b (2, (int) std::min<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * most)));
        r->read (&b, 0, b.getNumSamples(), 0, true, true);
        for (bool gpu : { true, false })
        {
            SeparateOptions o;
            o.model = bundledStemModel();
            o.fourModel = bundledFourModel();
            o.useGpu = gpu;
            const auto t = juce::Time::getMillisecondCounterHiRes();
            const auto s = separate (b, r->sampleRate, o);
            std::printf ("%.1f s of music in %.1f s on the %s %s\n", b.getNumSamples() / r->sampleRate, (juce::Time::getMillisecondCounterHiRes() - t) / 1000, s.engine.toRawUTF8(),
                         s.error.toRawUTF8());
            if (! s.ok()) continue;
            for (int k = 0; k < 4; ++k) std::printf ("  %s rms %.4f\n", stemName ((Stem) k), (double) s.stems[(size_t) k].getRMSLevel (0, 0, s.stems[(size_t) k].getNumSamples()));
            if (args.size() > 3)
                for (int k = 0; k < 4; ++k)
                {
                    const juce::File f = juce::File (args[3]).getChildFile (juce::String (stemName ((Stem) k)) + ".wav");
                    f.deleteFile();
                    std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), kStemRate, 2, 24, {}, 0));
                    w->writeFromAudioSampleBuffer (s.stems[(size_t) k], 0, s.stems[(size_t) k].getNumSamples());
                }
        }
        return 0;
    }
    if (args.size() >= 2 && args[0] == "--hear")
    {
        for (int i = 1; i < args.size(); ++i)
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (juce::File (args[i])));
            if (! r) continue;
            juce::AudioBuffer<float> b (2, (int) std::min<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * 30)));
            r->read (&b, 0, b.getNumSamples(), 0, true, true);
            if (r->numChannels == 1) b.copyFrom (1, 0, b, 0, 0, b.getNumSamples());
            const auto t = juce::Time::getMillisecondCounterHiRes();
            Sample said;
            describeSample (said, juce::File (args[i]).getFileName());
            ListenOptions o;
            const bool isDrums = said.kind >= SampleKind::kick && said.kind <= SampleKind::drumLoop, one = said.kind == SampleKind::bass || said.kind == SampleKind::vocal;
            o.as = isDrums ? Listen::drums : one ? Listen::melody : Listen::automatic;
            o.notDrums = said.kind != SampleKind::other && said.kind != SampleKind::effect;
            const auto h = transcribe (b, r->sampleRate, o);
            std::printf ("%s\n  %.1f s heard in %.0f ms as %s: %d notes\n   ", args[i].toRawUTF8(), b.getNumSamples() / r->sampleRate, juce::Time::getMillisecondCounterHiRes() - t,
                         h.as == Listen::drums    ? "drums"
                         : h.as == Listen::melody ? "melody"
                                                  : "chords",
                         (int) h.notes.size());
            for (size_t k = 0; k < std::min<size_t> (16, h.notes.size()); ++k) std::printf (" %.2f:%d", h.notes[k].start, h.notes[k].key);
            std::printf ("\n");
        }
        return 0;
    }
    if (args.size() == 1 && args[0] == "--audio")
    {
        // silent: an empty engine on the real sound card
        Engine e;
        e.prepare (48000);
        AudioHost a (e);
        a.onRateChanged = [&e] (double rate) { e.prepare (rate); };
        std::printf ("start: %s\n", a.start (nullptr).toRawUTF8());
        for (auto* ty : a.devices.getAvailableDeviceTypes())
        {
            ty->scanForDevices();
            std::printf ("%s: %d outputs\n", ty->getTypeName().toRawUTF8(), ty->getDeviceNames (false).size());
        }
        const auto show = [&a]
        {
            if (auto* d = a.devices.getCurrentAudioDevice())
                std::printf ("now %s, %d samples at %.0f, output latency %d\n", d->getTypeName().toRawUTF8(), d->getCurrentBufferSizeSamples(), d->getCurrentSampleRate(),
                             d->getOutputLatencyInSamples());
        };
        show();
        // each ASIO driver in turn
        for (auto* ty : a.devices.getAvailableDeviceTypes())
            if (ty->getTypeName() == "ASIO")
                for (auto& n : ty->getDeviceNames (false))
                {
                    a.devices.setCurrentAudioDeviceType ("ASIO", true);
                    auto s = a.devices.getAudioDeviceSetup();
                    s.inputDeviceName = s.outputDeviceName = n;
                    s.sampleRate = 0;
                    s.bufferSize = 0;
                    const auto error = a.devices.setAudioDeviceSetup (s, true);
                    pumpMessages (1500);
                    auto* d = a.devices.getCurrentAudioDevice();
                    std::printf ("ASIO %s: %s%s\n", n.toRawUTF8(), error.toRawUTF8(),
                                 d == nullptr ? ""
                                              : (juce::String (d->isPlaying() ? " running, " : " not running, ") + juce::String (d->getCurrentBufferSizeSamples()) +
                                                 " samples at " + juce::String (d->getCurrentSampleRate()) + ", output latency " + juce::String (d->getOutputLatencyInSamples()) +
                                                 ", " + juce::String (d->getActiveInputChannels().countNumberOfSetBits()) + " in")
                                                    .toRawUTF8());
                    std::fflush (stdout);
                }
        for (auto* name : { "Windows Audio", "ASIO", "Windows Audio" })
        {
            std::printf ("to %s...", name);
            std::fflush (stdout);
            a.devices.setCurrentAudioDeviceType (name, true);
            std::printf (" done\n");
            show();
            std::fflush (stdout);
        }
        std::printf ("%s\n", a.useLowestLatency().toRawUTF8());
        show();
        Project p = Project::blank();
        e.sync (p);
        const int before = a.devices.getXRunCount();
        pumpMessages (4000);
        std::printf ("cpu %.2f%%, dropouts %d\n", e.getCpu() * 100, a.devices.getXRunCount() - before);
        a.stop();
        return 0;
    }
    if (args.size() == 2 && args[0] == "--symbol")
    {
        for (int n : { 16, 20, 24, 32, 40, 48, 64, 128, 256 })
        {
            const auto f = juce::File::getCurrentWorkingDirectory().getChildFile (args[1]).getChildFile ("symbol-" + juce::String (n) + ".png");
            f.deleteFile();
            f.getParentDirectory().createDirectory();
            juce::FileOutputStream o (f);
            juce::PNGImageFormat().writeImageToStream (symbolImage (n), o);
        }
        return 0;
    }
    if (args.size() == 5 && args[0] == "--mix")      // a playlist of a collection, so many songs, to a file
    {
        const auto l = readCollection (juce::File (args[1]));
        std::vector<MixSong> songs;
        for (auto& p : l.lists)
            if (p.name == args[2])
                for (int i : p.songs)
                    if ((int) songs.size() < args[3].getIntValue())
                    {
                        const auto& s = l.songs[(size_t) i];
                        MixSong x;
                        x.path = s.path;
                        x.bpm = s.steady ? s.bpm : 0;
                        x.first = s.first;
                        songs.push_back (x);
                    }
        std::atomic<float> at { 0 };
        std::atomic<bool> stop { false };
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        const auto r = renderMix (songs, 64, juce::File (args[4]), at, stop);
        std::printf ("%s %.0f s of music in %.1f s, %d left out\n", r.problem.toRawUTF8(), r.seconds, (juce::Time::getMillisecondCounterHiRes() - t0) / 1000, r.skipped);
        for (size_t i = 0; i < r.starts.size(); ++i) std::printf ("%7.1f s\n", r.starts[i].first);
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (juce::File (args[4])));
        if (reader != nullptr)
        {
            float lo[2], hi[2], top = 0;
            int quiet = 0;
            juce::AudioBuffer<float> b (2, 44100);
            for (juce::int64 k = 0; k + 44100 < reader->lengthInSamples - 44100; k += 44100)
            {
                reader->read (&b, 0, 44100, k, true, true);
                const float m = b.getMagnitude (0, 44100);
                top = std::max (top, m);
                quiet += m < 0.01f;
            }
            juce::ignoreUnused (lo, hi);
            std::printf ("loudest %.3f, %d seconds nearly silent\n", top, quiet);
        }
        return 0;
    }
    if (args.size() == 2 && args[0] == "--drive-read")      // only reads
    {
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        const auto l = juce::File (args[1]).isDirectory() ? readDrive (juce::File (args[1])) : readCollection (juce::File (args[1]));
        const double took = juce::Time::getMillisecondCounterHiRes() - t0;
        int here = 0, bpm = 0, keyed = 0, artist = 0, odd = 0;
        for (auto& s : l.songs)
        {
            here += juce::File (s.path).existsAsFile();
            bpm += s.bpm > 0;
            keyed += s.key >= 0;
            artist += s.artist.isNotEmpty();
            odd += s.title.isEmpty();
        }
        std::printf ("%s: %d songs in %.0f ms, %d files there, %d with BPM, %d with key, %d with artist, %d without title, %d playlists. %s\n", l.name.toRawUTF8(),
                     (int) l.songs.size(), took, here, bpm, keyed, artist, odd, (int) l.lists.size(), l.problem.toRawUTF8());
        for (auto& p : l.lists) std::printf ("   %4d  %s\n", (int) p.songs.size(), p.name.toRawUTF8());
        int read = 0, steady = 0, cues = 0, asked = 0;
        double worst = 0;
        if (juce::File (args[1]).isDirectory())
            for (size_t i = 0; i < l.songs.size(); i += std::max<size_t> (1, l.songs.size() / 150))
            {
                auto s = l.songs[i];
                if (s.analysis.isEmpty()) continue;
                ++asked;
                const double was = s.bpm;
                read += readAnalysis (l.root, s);
                steady += s.steady;
                if (s.steady) worst = std::max (worst, std::abs (s.bpm - was));
                for (double c : s.cues) cues += c >= 0 && c <= s.seconds + 1;
            }
        std::printf ("analysis: %d of %d read, %d steady, %d hot cues inside their songs, tempo differs by at most %.2f\n", read, asked, steady, cues, worst);
        return 0;
    }
    if (args.size() == 3 && args[0] == "--keyfeel")      // what the notes of every keyed song are like, for fitting; only reads songs
    {
        const auto all = readRekordbox (juce::File (args[1]));
        std::vector<RekordboxSong> some;
        for (auto& s : all)
            if (s.key >= 0 && juce::File (s.path).existsAsFile()) some.push_back (s);
        std::vector<juce::String> lines (some.size());
        std::atomic<size_t> next { 0 };
        std::vector<std::thread> workers;
        for (int w = 0; w < 10; ++w)
            workers.emplace_back (
                [&]
                {
                    juce::AudioFormatManager fm;
                    fm.registerBasicFormats();
                    for (size_t i; (i = next++) < some.size();)
                    {
                        const auto a = AssetPool::decode (fm, juce::File (some[i].path), 44100, 44100 * 60 * 12);
                        if (a == nullptr || a->stream) continue;
                        const auto f = keyFeel (*a);
                        const auto old = guessKey (*a, a->seconds() * 0.15, std::min (a->seconds(), a->seconds() * 0.15 + 150));
                        juce::String l =
                            juce::String (some[i].key) + "," + juce::String ((int) some[i].minor) + "," + juce::String (old.key) + "," + juce::String ((int) old.minor);
                        for (float x : f) l += "," + juce::String (x, 6);
                        lines[i] = l + "," + juce::String::toHexString (juce::File (some[i].path).getFileNameWithoutExtension().hashCode());
                    }
                });
        for (auto& w : workers) w.join();
        juce::String text;
        for (auto& l : lines)
            if (l.isNotEmpty()) text << l << "\n";
        juce::File (args[2]).replaceWithText (text);
        std::printf ("%d songs\n", (int) some.size());
        return 0;
    }
    if (args.size() >= 3 && args[0] == "--grids")      // what is found by ear against what a rekordbox collection says; nothing is written
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        const auto all = readRekordbox (juce::File (args[1]));
        std::vector<RekordboxSong> some;
        for (auto& s : all)
            if (s.steady && s.bpm > 0 && juce::File (s.path).existsAsFile()) some.push_back (s);
        std::printf ("%d songs, %d steady and here\n", (int) all.size(), (int) some.size());
        const int want = args[2].getIntValue();
        int n = 0, same = 0, octave = 0, keys = 0, keyed = 0;
        std::vector<double> off;
        for (int k = 0; k < want; ++k)
        {
            const auto& s = some[(size_t) ((juce::int64) k * (juce::int64) some.size() / want)];
            auto a = AssetPool::decode (fm, juce::File (s.path), 44100, 44100 * 60 * 15);
            if (a == nullptr || a->stream) continue;
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            const auto g = findGrid (*a);
            const double took = juce::Time::getMillisecondCounterHiRes() - t0;
            ++n;
            const double ratio = g.bpm / s.bpm;
            const bool ok = std::abs (ratio - 1) < 0.004, oct = std::abs (ratio - 2) < 0.01 || std::abs (ratio - 0.5) < 0.004;
            same += ok;
            octave += oct;
            double d = 0;
            if (ok)
            {
                const auto h = findGrid (*a, s.bpm);
                const double b = 60 / s.bpm, x = h.first - s.first;
                d = (x - std::round (x / b) * b) * 1000;
                off.push_back (d);
            }
            const double from = a->seconds() * 0.15;
            const double kt = juce::Time::getMillisecondCounterHiRes();
            const auto key = hearKey (*a);
            juce::ignoreUnused (from);
            std::printf ("%.0f ms ", juce::Time::getMillisecondCounterHiRes() - kt);
            if (s.key >= 0)
            {
                ++keyed;
                keys += key.key == s.key && key.minor == s.minor;
            }
            std::printf ("key %+d %d %d  ", (key.key - s.key + 18) % 12 - 6, (int) key.minor, (int) s.minor);
            std::printf ("%s %7.2f %7.2f %6.1f ms  %.0f ms  %s\n", ok ? "  " : oct ? "o " : "X ", s.bpm, g.bpm, d, took, juce::File (s.path).getFileExtension().toRawUTF8());
        }
        std::sort (off.begin(), off.end());
        int in = 0;
        const double mid = off.empty() ? 0 : off[off.size() / 2];
        for (double x : off) in += std::abs (x - mid) < 15;
        std::printf ("%d: same %d, half or double %d, other %d; phase: middle %.1f ms, %d of %d within 15 ms of it; keys %d of %d\n", n, same, octave, n - same - octave, mid, in,
                     (int) off.size(), keys, keyed);
        return 0;
    }
    if (args.size() == 1 && args[0] == "--song") return song();
    if (args.size() == 1 && args[0] == "--sandbox") return sandbox();
    if (args.size() == 1 && args[0] == "--freezesong") return freezeSong();
    if (args.size() >= 1 && args[0] == "--freeze") return freezeAll (args.size() > 1 ? args[1] : juce::String());
    if (args.size() == 3 && args[0] == "--freeze-one")
    {
        if (std::freopen (args[2].toRawUTF8(), "w", stdout) == nullptr) return 7;
        const int verdict = freezeOne (args[1]);
        std::fflush (stdout);
        return verdict;
    }
    if (args.size() == 1 && args[0] == "--clap") return clapTests();
    if (args.size() == 2 && args[0] == "--heavy") return heavyKnobs (args[1]);
    if (args.size() >= 1 && args[0] == "--slow") return slowBlocks (args);
    if (args.size() >= 2 && args[0].startsWith ("--drive"))
    {
        if (args.size() >= 3 && std::freopen (args[2].toRawUTF8(), "w", stdout) == nullptr) return 7;
        // skip destructors of third-party statics after the verdict
        const int verdict = drive (args[1], args[0] == "--drive-apart");
        std::fflush (stdout);
        return verdict;
    }

    dataFolder().deleteRecursively();
    std::vector<PluginEntry> entries;
    {
        PluginLibrary lib (dataFolder(), exe());
        const double began = juce::Time::getMillisecondCounterHiRes();
        auto where = PluginLibrary::defaultFolders();
        where.add (exe().getSiblingFile ("ClapTest").getFullPathName());      // our own CLAP plug-ins
        lib.start (where);
        pumpMessages (1500);
        while (lib.isScanning()) pumpMessages (200);
        pumpMessages (300);
        std::printf ("scanned in %.1f s: %d plug-ins, %d unusable files\n", (juce::Time::getMillisecondCounterHiRes() - began) / 1000, (int) lib.entries().size(),
                     (int) lib.failures().size());
        for (auto& f : lib.failures()) std::printf ("   %s: %s\n", juce::File (f.file).getFileName().toRawUTF8(), f.reason.toRawUTF8());
        entries = lib.entries();
        // a plug-in that cannot exist
        juce::String error;
        CHECK (lib.open ({ "VST3-none", "none", "none", "x", 1, true }, {}, error) == nullptr);
        CHECK (error.isNotEmpty());
    }
    {
        // a second start reads the list and scans nothing
        PluginLibrary lib (dataFolder(), exe());
        auto where = PluginLibrary::defaultFolders();
        where.add (exe().getSiblingFile ("ClapTest").getFullPathName());
        lib.start (where);
        CHECK_EQ ((int) lib.entries().size(), (int) entries.size());
        pumpMessages (1500);
        CHECK (! lib.isScanning());
        // new plug-ins are noticed: a folder added while running
        const auto extra = dataFolder().getChildFile ("extra");
        extra.createDirectory();
        extra.getChildFile ("Broken.vst3").replaceWithText ("this is not a plug-in");
        bool found = false;
        lib.setFolders ({ extra.getFullPathName(), "C:\\Program Files\\Common Files\\VST3" });
        for (int i = 0; i < 100 && ! found; ++i)
        {
            pumpMessages (100);
            for (auto& f : lib.failures()) found = found || f.file.contains ("Broken");
        }
        CHECK (found);
    }
    {
        // the crash marker quarantines
        const auto shown = std::find_if (entries.begin(), entries.end(), [] (auto& e) { return ! e.hidden && ! e.permanent; });
        const auto id = shown == entries.end() ? juce::String() : shown->desc.createIdentifierString();
        dataFolder().getChildFile ("opening.txt").replaceWithText (id);
        PluginLibrary lib (dataFolder(), exe());
        lib.start ({});
        CHECK (lib.crashedLastTime().isNotEmpty());
        juce::String error;
        CHECK (lib.open (shown->ref(), {}, error) == nullptr);
        lib.setQuarantined (shown->ref(), false);
    }
    const juce::StringArray own { "AC3D", "BEAT-8", "GRAIN-6", "PUNCH-12", "SCRAPCAT", "TRIVET", "VOICE-4" };
    if (args.contains ("--dj")) return djController (3);
    if (args.contains ("--ear"))      // what another program plays meanwhile
    {
        Loopback l;
        std::printf ("%s\n", l.start().toRawUTF8());
        juce::Thread::sleep (6000);
        const auto a = l.memory.get (0, l.memory.end());
        double hz = 0;
        int n = 0, first = -1, last = 0;
        for (int i = 1; i < a.getNumSamples(); ++i)
            if (a.getSample (0, i - 1) < 0 && a.getSample (0, i) >= 0 && a.getMagnitude (0, std::max (0, i - 100), std::min (200, a.getNumSamples() - i)) > 0.002f)
            {
                if (first < 0) first = i;
                last = i;
                ++n;
            }
        if (n > 1) hz = (n - 1) * 48000.0 / (last - first);
        std::printf ("heard %.2f s, peak %.4f, %.1f Hz over %.2f s\n", a.getNumSamples() / 48000.0, a.getMagnitude (0, a.getNumSamples()), hz, (last - first) / 48000.0);
        return 0;
    }
    const bool apart = args.contains ("--apart");
    args.removeString ("--apart");
    const bool every = args.contains ("--every");
    args.removeString ("--every");
    const auto filter = args.isEmpty() ? juce::String() : args[0];
    int good = 0, total = 0;
    juce::StringArray ownSeen;
    for (auto& e : entries)
    {
        // not working on this computer, whatever holds them: named with --every
        if (! every && filter.isEmpty() && (e.desc.name == "Vital" || e.desc.name == "Analog Lab V" || e.desc.name == "Loopcloud Play" || e.desc.name == "Test Rogue CLAP"))
            continue;
        if (e.hidden || (filter.isNotEmpty() && ! e.desc.name.containsIgnoreCase (filter))) continue;
        ++total;
        // output goes to a file, because reading a pipe would block on a plug-in that hangs
        const auto log = dataFolder().getChildFile ("drive.log");
        juce::ChildProcess child;
        child.start (juce::StringArray { exe().getFullPathName(), apart ? "--drive-apart" : "--drive", e.desc.createIdentifierString(), log.getFullPathName() }, 0);
        const bool hung = ! child.waitForProcessToFinish (90000);
        if (hung) child.kill();
        const auto code2 = hung ? 99u : child.getExitCode();
        const auto out = log.loadFileAsString();
        log.deleteFile();
        const auto result = out.fromFirstOccurrenceOf ("RESULT ", false, false).upToFirstOccurrenceOf ("\n", false, false).trim();
        const auto last = out.fromLastOccurrenceOf ("@@", false, false).upToFirstOccurrenceOf ("\n", false, false).trim();
        const bool ok = code2 == 0;
        good += ok ? 1 : 0;
        std::printf ("%-4s %-28s %-6s %s%s\n", ok ? "ok" : "BAD", e.desc.name.toRawUTF8(), e.desc.isInstrument ? "synth" : "fx", result.toRawUTF8(),
                     ok ? "" : (" [exit " + juce::String::toHexString ((int) code2) + " at " + last + "]").toRawUTF8());
        std::fflush (stdout);
        if (own.contains (e.desc.name.toUpperCase()))
        {
            ownSeen.add (e.desc.name.toUpperCase());
            CHECK (ok);
        }
    }
    std::printf ("%d of %d plug-ins passed everything; %d of 7 Homebrew present; %d checks failed here\n", good, total, ownSeen.size(), failures);
    if (filter.isEmpty()) CHECK_EQ (ownSeen.size(), 7);
    return failures == 0 ? 0 : 1;
}
