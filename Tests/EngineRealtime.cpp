// Fails when the audio thread allocates, locks, waits or touches files; then stress and soak.
#include "Check.h"
#include "Social/Voice.h"
#ifdef _WIN32
#include <windows.h>
#include <dbghelp.h>
#else
#include <cstdlib>
#include <new>
#endif
#include <atomic>
#include <mutex>
#include <thread>

using namespace lb;
using namespace lbtest;

// The program's import table is patched, so every call it makes to these system functions is seen,
// including those from the C runtime, JUCE and std::mutex.
namespace
{
thread_local int inAudio = 0;
std::atomic<int> caught { 0 };
const char* lastCaught = "";
void trip (const char* what)
{
    if (inAudio > 0)
    {
        ++caught;
        lastCaught = what;
    }
}

template <typename F>
struct Hooked
{
    static inline F original = nullptr;
};

#ifdef _WIN32
const int kMustPatch = 6, kMustCatch = 3;
#define LB_HOOK(ret, name, params, args)                                                                                                                                           \
    decltype (&::name) real_##name = nullptr;                                                                                                                                      \
    ret WINAPI hook_##name params                                                                                                                                                  \
    {                                                                                                                                                                              \
        trip (#name);                                                                                                                                                              \
        return real_##name args;                                                                                                                                                   \
    }
LB_HOOK (LPVOID, HeapAlloc, (HANDLE h, DWORD f, SIZE_T n), (h, f, n))
LB_HOOK (LPVOID, HeapReAlloc, (HANDLE h, DWORD f, LPVOID p, SIZE_T n), (h, f, p, n))
LB_HOOK (BOOL, HeapFree, (HANDLE h, DWORD f, LPVOID p), (h, f, p))
LB_HOOK (void, EnterCriticalSection, (LPCRITICAL_SECTION c), (c))
LB_HOOK (void, AcquireSRWLockExclusive, (PSRWLOCK c), (c))
LB_HOOK (void, AcquireSRWLockShared, (PSRWLOCK c), (c))
LB_HOOK (DWORD, WaitForSingleObject, (HANDLE h, DWORD t), (h, t))
LB_HOOK (DWORD, WaitForSingleObjectEx, (HANDLE h, DWORD t, BOOL a), (h, t, a))
LB_HOOK (void, Sleep, (DWORD t), (t))
LB_HOOK (HANDLE, CreateFileW, (LPCWSTR n, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sec, DWORD c, DWORD f, HANDLE t), (n, a, s, sec, c, f, t))
LB_HOOK (BOOL, WriteFile, (HANDLE h, LPCVOID b, DWORD n, LPDWORD w, LPOVERLAPPED o), (h, b, n, w, o))
LB_HOOK (BOOL, SetEvent, (HANDLE h), (h))

int patched = 0;
void patch (const char* name, void* hook, void** real)
{
    auto* base = reinterpret_cast<BYTE*> (GetModuleHandleW (nullptr));
    ULONG size = 0;
    auto* imp = static_cast<IMAGE_IMPORT_DESCRIPTOR*> (ImageDirectoryEntryToData (base, TRUE, IMAGE_DIRECTORY_ENTRY_IMPORT, &size));
    for (; imp != nullptr && imp->Name != 0; ++imp)
    {
        auto* names = reinterpret_cast<IMAGE_THUNK_DATA*> (base + imp->OriginalFirstThunk);
        auto* funcs = reinterpret_cast<IMAGE_THUNK_DATA*> (base + imp->FirstThunk);
        for (; names->u1.AddressOfData != 0; ++names, ++funcs)
        {
            if (IMAGE_SNAP_BY_ORDINAL (names->u1.Ordinal)) continue;
            auto* by = reinterpret_cast<IMAGE_IMPORT_BY_NAME*> (base + names->u1.AddressOfData);
            if (strcmp (by->Name, name) != 0) continue;
            DWORD old = 0;
            VirtualProtect (&funcs->u1.Function, sizeof (void*), PAGE_READWRITE, &old);
            *real = reinterpret_cast<void*> (funcs->u1.Function);
            funcs->u1.Function = reinterpret_cast<ULONGLONG> (hook);
            VirtualProtect (&funcs->u1.Function, sizeof (void*), old, &old);
            ++patched;
        }
    }
}

void install()
{
    static bool done = false;
    if (done) return;
    done = true;
#define LB_PATCH(n) patch (#n, reinterpret_cast<void*> (&hook_##n), reinterpret_cast<void**> (&real_##n))
    LB_PATCH (HeapAlloc);
    LB_PATCH (HeapReAlloc);
    LB_PATCH (HeapFree);
    LB_PATCH (EnterCriticalSection);
    LB_PATCH (AcquireSRWLockExclusive);
    LB_PATCH (AcquireSRWLockShared);
    LB_PATCH (WaitForSingleObject);
    LB_PATCH (WaitForSingleObjectEx);
    LB_PATCH (Sleep);
    LB_PATCH (CreateFileW);
    LB_PATCH (WriteFile);
    LB_PATCH (SetEvent);
}
#else
// Off Windows there is no import table to patch. What is seen there is every new and delete in the program, which are
// replaced just below; locks, waits and file use on the audio thread are not seen until that system has a trap of its own.
const int kMustPatch = 2, kMustCatch = 2;
int patched = 0;
void install() { patched = 2; }
}
void* operator new (std::size_t n)
{
    trip ("new");
    if (void* p = std::malloc (n > 0 ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[] (std::size_t n) { return operator new (n); }
void operator delete (void* p) noexcept
{
    trip ("delete");
    std::free (p);
}
void operator delete[] (void* p) noexcept { operator delete (p); }
void operator delete (void* p, std::size_t) noexcept { operator delete (p); }
void operator delete[] (void* p, std::size_t) noexcept { operator delete (p); }
namespace
{
#endif

struct Audio
{
    Audio() { ++inAudio; }
    ~Audio() { --inAudio; }
};

Project busyProject (const juce::File& loop)
{
    auto p = Project::houseTemplate();
    for (auto k : { DeviceKind::eq, DeviceKind::compressor, DeviceKind::reverb, DeviceKind::delay, DeviceKind::limiter, DeviceKind::filter, DeviceKind::utility })
        p.tracks[1].fx.push_back (p.makeDevice (k));
    for (int i = 0; i < 8; ++i) p.addChannel (DeviceKind::synth, "S").track = p.tracks[1].id;
    auto& s = p.addChannel (DeviceKind::sampler, "Sampler");
    s.inst.sample = loop.getFullPathName();
    const Id sid = s.id;
    for (int i = 0; i < 16; i += 3) toggleStep (*p.editPattern (p.patterns[0]->id), sid, i, 60 + i);
    Clip c;
    c.id = p.newId();
    c.type = ClipType::audio;
    c.length = kPpq * 64;
    c.loopLength = kPpq * 4;
    c.audio.file = loop.getFullPathName();
    c.audio.markers = { { 0, 0 }, { 4, 2.2 } };
    p.lanes[3].clips.push_back (c);
    // the spectral way of stretching, later on the same lane
    c.id = p.newId();
    c.start = kPpq * 64;
    c.audio.complex = true;
    p.lanes[3].clips.push_back (c);
    c.start = 0;
    c.audio.complex = false;
    c.id = p.newId();
    c.audio.tonal = true;
    c.audio.semitones = 3;
    p.lanes[4].slots[0] = c;
    Clip a;
    a.id = p.newId();
    a.type = ClipType::automation;
    a.length = kPpq * 64;
    a.target = { Target::Kind::device, p.tracks[1].fx[0].id, 4 };
    for (int i = 0; i < 64; ++i) a.points.push_back ({ i * kPpq, (float) (i % 5) / 4, 0.3f });
    p.lanes[5].clips.push_back (a);
    a.id = p.newId();
    a.target = { Target::Kind::tempo, 0, 0 };
    for (auto& pt : a.points) pt.value = 0.4f + 0.1f * pt.value;
    p.lanes[5].clips.push_back (a);
    validate (p);
    return p;
}

juce::File loopFile()
{
    const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-rt-loop.wav");
    auto p = Project::houseTemplate();
    Bench b;
    b.engine.sync (p);
    const auto a = renderOffline (b.engine, 0, 4, 0, 512);
    juce::WavAudioFormat w;
    f.deleteFile();
    std::unique_ptr<juce::AudioFormatWriter> out (w.createWriterFor (new juce::FileOutputStream (f), 48000, 2, 24, {}, 0));
    out->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
    return f;
}
}

TEST ("real-time: the trap itself works")
{
    install();
    CHECK (patched >= kMustPatch);
    caught = 0;
    {
        const Audio a;
        // kept where the compiler must look: Clang may otherwise take out a new that is deleted at once
        static char* volatile kept;
        kept = new char[100];
        delete[] kept;
        juce::CriticalSection cs;
        const juce::ScopedLock sl (cs);
        static std::mutex m;
        m.lock();
        m.unlock();
    }
    CHECK (caught >= kMustCatch);
}

TEST ("real-time: no allocation, lock, wait or file use while playing everything")
{
    install();
    Workers::watch = [] (bool entering) { inAudio += entering ? 1 : -1; };      // the helpers are held to the same rules
    const auto f = loopFile();
    Bench b;
    b.engine.assets.streamOver = 0.5;
    CHECK (b.engine.assets.loadNow (f.getFullPathName())->stream != nullptr);
    auto p = busyProject (f);
    b.engine.assets.loadNow (f.getFullPathName(), true);      // the sampler's
    b.engine.sync (p);
    Recorder rec;
    CHECK (rec.start (f.getSiblingFile ("lb-rt-rec.wav"), 48000, 2).wasOk());
    b.engine.setInputSink (&rec);
    b.engine.setMetronome (true);
    b.engine.setRecordNotes (true);
    b.engine.setFocus (p.channels[0].id);
    juce::AudioBuffer<float> out (2, 2048), in (2, 2048);
    in.clear();
    juce::Random r (21);
    caught = 0;
    b.engine.play();
    for (int i = 0; i < 6000; ++i)
    {
        // the message thread's side, interleaved
        switch (r.nextInt (40))
        {
            case 0: b.engine.seek (r.nextInt (60)); break;
            case 1: b.engine.launch (p.lanes[4].id, p.lanes[4].slots[0]->id); break;
            case 2: b.engine.launch (p.lanes[0].id, p.lanes[0].slots[0]->id); break;
            case 3: b.engine.launch (p.lanes[4].id, 0); break;
            case 4: b.engine.backToArrangement(); break;
            case 5: b.engine.stop(); break;
            case 6:
            case 7: b.engine.play(); break;
            case 8: b.engine.setPatternMode (p.patterns[0]->id); break;
            case 9: b.engine.setPatternMode (0); break;
            case 10:
                p.bpm = 90 + r.nextInt (80);
                p.tracks[1].fx[1].bypass = r.nextBool();
                p.loop = r.nextBool();
                b.engine.sync (p);
                break;
            case 11: b.engine.midiIn (juce::MidiMessage::noteOn (1, 40 + r.nextInt (40), 0.8f)); break;
            case 12: b.engine.midiIn (juce::MidiMessage::controllerEvent (1, 74, r.nextInt (128))); break;
            case 13: b.engine.noteOn (p.channels[6].id, 60, 0.5f); break;
            case 14: b.engine.panic(); break;
            case 15:
            {
                auto q = p;
                q.lanes[3].clips.clear();
                q.removeChannel (q.channels[0].id);
                b.engine.sync (q);
                break;
            }
            case 16: b.engine.sync (p); break;
            default: break;
        }
        const int n = 1 + r.nextInt (2048);
        {
            const Audio a;
            b.engine.process (in.getArrayOfReadPointers(), 2, out.getArrayOfWritePointers(), 2, n);
        }
        b.engine.pump();
        Notice note;
        while (b.engine.nextNotice (note))
        {
        }
        const float m = out.getMagnitude (0, n);
        CHECK (std::isfinite (m) && m < 4);
    }
    if (caught > 0) std::printf ("\n    %d calls, last %s\n", caught.load(), lastCaught);
    CHECK_EQ (caught.load(), 0);
    Workers::watch = nullptr;
    b.engine.setInputSink (nullptr);
    rec.finish();
    f.getSiblingFile ("lb-rt-rec.wav").deleteFile();
    f.deleteFile();
}

TEST ("real-time: voice chat neither allocates nor waits on the audio thread")
{
    install();
    auto voice = std::make_unique<social::VoiceChat>();
    std::atomic<int> packets { 0 };
    voice->onPacket = [&] (const social::Bytes&) { ++packets; };
    voice->setMicrophone (true);
    voice->setListening (true);
    juce::AudioBuffer<float> in (2, 512), out (2, 512);
    juce::Random r (3);
    social::AdpcmState st;
    float frame[social::kVoiceFrame];
    caught = 0;
    for (int i = 0; i < 400; ++i)
    {
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < 512; ++k) in.setSample (c, k, r.nextFloat() - 0.5f);
        for (auto& x : frame) x = r.nextFloat() - 0.5f;
        voice->receive ("someone " + juce::String (i % 10), social::encodeVoice (frame, st));
        if (i % 50 == 0) voice->forget ("someone 3");
        out.clear();
        const float* ins[] = { in.getReadPointer (0), in.getReadPointer (1) };
        float* outs[] = { out.getWritePointer (0), out.getWritePointer (1) };
        {
            const Audio a;
            voice->extra (ins, 2, outs, 2, 1 + r.nextInt (512), i % 2 == 0 ? 48000.0 : 44100.0);
        }
        CHECK (std::isfinite (out.getMagnitude (0, 512)));
        if (i % 10 == 0) juce::Thread::sleep (5);
    }
    CHECK_EQ (caught.load(), 0);
    CHECK (packets > 0);
}

TEST ("stress: editing, launching and playing from different threads at once")
{
    const auto f = loopFile();
    Bench b;
    b.engine.assets.loadNow (f.getFullPathName());
    auto p = busyProject (f);
    b.engine.sync (p);
    b.engine.play();
    std::atomic<bool> quit { false };
    std::atomic<int> bad { 0 }, blocks { 0 };
    std::thread audio (
        [&]
        {
            juce::AudioBuffer<float> out (2, 512);
            while (! quit)
            {
                b.engine.process (nullptr, 0, out.getArrayOfWritePointers(), 2, 256);
                if (! std::isfinite (out.getMagnitude (0, 256))) ++bad;
                ++blocks;
            }
        });
    std::thread midi (
        [&]
        {
            juce::Random r (2);
            while (! quit)
            {
                b.engine.midiIn (juce::MidiMessage::noteOn (1, r.nextInt (128), 0.5f));
                juce::Thread::sleep (1);
            }
        });
    juce::Random r (77);
    const auto until = juce::Time::getMillisecondCounter() + 8000;
    int edits = 0;
    while (juce::Time::getMillisecondCounter() < until)
    {
        auto q = p;
        switch (r.nextInt (6))
        {
            case 0: q.removeChannel (q.channels[(size_t) r.nextInt ((int) q.channels.size())].id); break;
            case 1: q.removeTrack (q.tracks.back().id); break;
            case 2: q.addTrack ("x").fx.push_back (q.makeDevice (DeviceKind::reverb)); break;
            case 3: q.lanes.pop_back(); break;
            case 4: q.lanes[4].slots[0].reset(); break;
            default: q.patterns.pop_back();
        }
        validate (q);
        b.engine.sync (q);
        b.engine.launch (p.lanes[(size_t) r.nextInt (5)].id, r.nextBool() ? p.lanes[4].slots[0]->id : p.lanes[0].slots[0]->id);
        Notice n;
        while (b.engine.nextNotice (n))
        {
        }
        ++edits;
    }
    quit = true;
    audio.join();
    midi.join();
    CHECK_EQ (bad.load(), 0);
    CHECK (blocks > 1000 && edits > 200);
    f.deleteFile();
}

TEST ("speed: the starter song and a hundred channels leave room")
{
    int helpers = Workers::mostHelpers();
    auto measure = [&helpers] (const Project& p, double beats)
    {
        Bench b;
        b.engine.workers.setHelpers (helpers);
        b.engine.sync (p);
        b.engine.play();
        juce::AudioBuffer<float> out (2, 256);
        const int blocks = (int) (beats * 60 / p.bpm * 48000 / 256);
        const double began = juce::Time::getMillisecondCounterHiRes();
        double worst = 0;
        for (int i = 0; i < blocks; ++i)
        {
            const double t = juce::Time::getMillisecondCounterHiRes();
            b.engine.process (nullptr, 0, out.getArrayOfWritePointers(), 2, 256);
            worst = std::max (worst, juce::Time::getMillisecondCounterHiRes() - t);
        }
        const double ms = juce::Time::getMillisecondCounterHiRes() - began, real = blocks * 256 / 48.0;
        std::printf ("[%.1f%% avg, %.0f%% worst block] ", 100 * ms / real, 100 * worst / (256 / 48.0));
        return ms / real;
    };
    CHECK (measure (Project::houseTemplate(), 64) < 0.25);
    auto p = Project::houseTemplate();
    const Id pat = p.patterns[0]->id;
    for (int i = 0; i < 100; ++i)
    {
        auto& c = p.addChannel (i % 2 == 0 ? DeviceKind::drums : DeviceKind::synth, "c");
        const Id id = c.id;
        c.gain = 0.05f;
        c.track = p.addTrack ("t").id;
        for (int s = 0; s < 16; s += 2) toggleStep (*p.editPattern (pat), id, s, 60);
    }
    validate (p);
    CHECK (measure (p, 32) < 0.8);
    helpers = 0;
    CHECK (measure (p, 32) < 0.9);
}

TEST ("soak: an hour of music, with edits, stays healthy")
{
    auto p = Project::houseTemplate();
    p.loop = true;
    Bench b;
    b.engine.sync (p);
    b.engine.play();
    juce::AudioBuffer<float> out (2, 512);
    float early = 0, late = 0;
    const int blocks = 48000 * 3600 / 512;
    for (int i = 0; i < blocks; ++i)
    {
        b.engine.process (nullptr, 0, out.getArrayOfWritePointers(), 2, 512);
        const float m = out.getMagnitude (0, 512);
        if (! (m < 1.1f))
        {
            CHECK (false);
            break;
        }
        if (i > 3000 && i < 8000) early = std::max (early, m);
        if (i > blocks - 5000) late = std::max (late, m);
        if (i % 500 == 0)
        {
            p.tracks[1].gain = 0.9f + 0.1f * (float) ((i / 500) % 2);
            b.engine.sync (p);
        }
    }
    CHECK_NEAR (early, late, 0.1);
}
