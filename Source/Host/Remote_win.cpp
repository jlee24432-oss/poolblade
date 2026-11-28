#include "Host/Remote.h"
#include <windows.h>
#include <emmintrin.h>

namespace lb
{
using namespace remote;

namespace
{
std::mutex listLock;
std::vector<RemoteInstance*> all;
std::vector<HANDLE> closing;

HANDLE job()
{
    static const HANDLE j = []
    {
        HANDLE h = CreateJobObjectW (nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION i {};
        i.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject (h, JobObjectExtendedLimitInformation, &i, sizeof (i));
        return h;
    }();
    return j;
}

DWORD processInFront()
{
    DWORD id = 0;
    GetWindowThreadProcessId (GetForegroundWindow(), &id);
    return id;
}
}

// ================================================================ the other process
struct RemoteInstance::Process
{
    HANDLE handle = nullptr, memory = nullptr, go = nullptr, done = nullptr, quit = nullptr, ready = nullptr;
    Shared* shared = nullptr;
    DWORD id = 0;
    std::unique_ptr<Pipe> pipe;
    bool joined = false;      // one of several in the shared process: closing it leaves the process running
    bool exited() const { return handle == nullptr || WaitForSingleObject (handle, 0) == WAIT_OBJECT_0; }
    bool create (const juce::String& name);      // the named objects both sides open
    bool connect (int ms);                         // waits for the other side to open them
    bool start (const juce::File& program);      // a process of its own
    bool join (const juce::File& program);       // a place in the shared process, started if there is none
    ~Process();
    // the shared process: one control connection, through which it is asked to take more
    static std::unique_ptr<Process>& host()
    {
        static std::unique_ptr<Process> h;
        return h;
    }
    static inline int hostUsers = 0;
};

class RemoteInstance::Pipe final
{
public:
    Wire wire;
    bool sendMessage (const juce::MemoryBlock& b) { return wire.send (b); }
    void received (const juce::MemoryBlock& b)
    {
        if (b.getSize() < 8) return;
        juce::MemoryInputStream in (b, false);
        const auto type = (Msg) in.readInt();
        const int id = in.readInt();
        juce::MemoryBlock rest (static_cast<const char*> (b.getData()) + 8, b.getSize() - 8);
        if (type == Msg::reply)
        {
            const std::lock_guard<std::mutex> l (lock);
            if (auto it = waiting.find (id); it != waiting.end())
            {
                it->second->answer = std::move (rest);
                it->second->event.signal();
            }
            return;
        }
        const std::lock_guard<std::mutex> l (lock);
        if (onEvent) onEvent (type, rest);
    }
    struct Wait
    {
        juce::WaitableEvent event;
        juce::MemoryBlock answer;
    };
    std::mutex lock;
    std::map<int, Wait*> waiting;
    int next = 1;
    std::function<void (Msg, const juce::MemoryBlock&)> onEvent;

    static juce::MemoryBlock frame (Msg type, int id, const juce::MemoryBlock& payload)
    {
        juce::MemoryOutputStream out;
        out.writeInt ((int) type);
        out.writeInt (id);
        out.write (payload.getData(), payload.getSize());
        return out.getMemoryBlock();
    }
};

bool RemoteInstance::Process::create (const juce::String& name)
{
    const Names n (name);
    memory = CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD) sizeof (Shared), n.memory.toWideCharPointer());
    if (memory == nullptr) return false;
    shared = static_cast<Shared*> (MapViewOfFile (memory, FILE_MAP_ALL_ACCESS, 0, 0, sizeof (Shared)));
    go = CreateEventW (nullptr, FALSE, FALSE, n.go.toWideCharPointer());
    done = CreateEventW (nullptr, FALSE, FALSE, n.done.toWideCharPointer());
    quit = CreateEventW (nullptr, TRUE, FALSE, n.quit.toWideCharPointer());
    ready = CreateEventW (nullptr, TRUE, FALSE, n.ready.toWideCharPointer());
    pipe = std::make_unique<Pipe>();
    if (shared == nullptr || go == nullptr || done == nullptr || quit == nullptr || ready == nullptr || ! pipe->wire.listen (n.pipe)) return false;
    shared->magic = kMagic;
    return true;
}

bool RemoteInstance::Process::connect (int ms)
{
    const HANDLE both[] = { ready, handle };
    if (! pipe->wire.accept (handle, ms) || WaitForMultipleObjects (2, both, FALSE, (DWORD) ms) != WAIT_OBJECT_0) return false;
    pipe->wire.start ([p = pipe.get()] (juce::MemoryBlock&& b) { p->received (b); }, {});
    return true;
}

bool RemoteInstance::Process::join (const juce::File& program)
{
    auto& h = host();
    if (h != nullptr && (h->exited() || h->pipe->wire.isLost()))
    {
        // it crashed or was ended: the plug-ins that were in it have died with it, and a new one starts
        h.reset();
        hostUsers = 0;
    }
    if (h == nullptr)
    {
        auto fresh = std::make_unique<Process>();
        if (! fresh->start (program)) return false;
        h = std::move (fresh);
        hostUsers = 0;
    }
    const auto name = juce::Uuid().toString();
    if (! create (name)) return false;
    // the shared process is told to open this one's objects; it is the same process, so its handle stands for this one too
    if (! DuplicateHandle (GetCurrentProcess(), h->handle, GetCurrentProcess(), &handle, 0, FALSE, DUPLICATE_SAME_ACCESS)) return false;
    id = h->id;
    joined = true;
    juce::MemoryOutputStream out;
    out.writeString (name);
    if (! h->pipe->sendMessage (Pipe::frame (Msg::host, 0, out.getMemoryBlock())) || ! connect (20000)) return false;
    ++hostUsers;
    return true;
}

bool RemoteInstance::Process::start (const juce::File& program)
{
    const auto name = juce::Uuid().toString();
    if (! create (name)) return false;
    juce::String line = "\"" + program.getFullPathName() + "\" --plugin-host " + name + " " + juce::String ((juce::int64) GetCurrentProcessId());
    STARTUPINFOW si {};
    si.cb = sizeof (si);
    PROCESS_INFORMATION pi {};
    std::vector<wchar_t> buffer (line.toWideCharPointer(), line.toWideCharPointer() + line.length() + 1);
    if (! CreateProcessW (nullptr, buffer.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
    AssignProcessToJobObject (job(), pi.hProcess);
    ResumeThread (pi.hThread);
    CloseHandle (pi.hThread);
    handle = pi.hProcess;
    id = pi.dwProcessId;
    return connect (20000);
}

RemoteInstance::Process::~Process()
{
    if (quit != nullptr) SetEvent (quit);
    if (pipe)
    {
        pipe->wire.close();
    }
    if (joined)
    {
        // its place in the shared process closes; the process goes when the last one has
        if (shared != nullptr) UnmapViewOfFile (shared);
        for (HANDLE x : { handle, memory, go, done, quit, ready })
            if (x != nullptr) CloseHandle (x);
        // counted only against the process it was in: after a crash a new one may have started, with plug-ins of its own
        if (host() != nullptr && host()->id == id && --hostUsers <= 0)
        {
            hostUsers = 0;
            host().reset();
        }
        return;
    }
    if (handle != nullptr)
    {
        // it may take its time to close; a few seconds later it is ended
        HANDLE mine = nullptr;
        DuplicateHandle (GetCurrentProcess(), handle, GetCurrentProcess(), &mine, 0, FALSE, DUPLICATE_SAME_ACCESS);
        {
            const std::lock_guard<std::mutex> l (listLock);
            std::erase_if (closing,
                           [] (HANDLE h)
                           {
                               if (WaitForSingleObject (h, 0) != WAIT_OBJECT_0) return false;
                               CloseHandle (h);
                               return true;
                           });
            closing.push_back (mine);
        }
        HANDLE again = nullptr;
        DuplicateHandle (GetCurrentProcess(), handle, GetCurrentProcess(), &again, 0, FALSE, DUPLICATE_SAME_ACCESS);
        std::thread (
            [again]
            {
                if (WaitForSingleObject (again, 5000) != WAIT_OBJECT_0) TerminateProcess (again, 1);
                CloseHandle (again);
            })
            .detach();
    }
    if (shared != nullptr) UnmapViewOfFile (shared);
    for (HANDLE h : { handle, memory, go, done, quit, ready })
        if (h != nullptr) CloseHandle (h);
}

void RemoteInstance::waitForAll (int ms)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    const std::lock_guard<std::mutex> l (listLock);
    for (HANDLE h : closing)
    {
        const auto now = juce::Time::getMillisecondCounter();
        WaitForSingleObject (h, now < end ? end - now : 0);
        CloseHandle (h);
    }
    closing.clear();
}

// ================================================================ parameters
class RemoteInstance::Parameter final : public HostedParameter
{
public:
    Parameter (RemoteInstance& o, int i, juce::MemoryInputStream& in) : owner (o), index (i)
    {
        id = in.readString();
        name = in.readString();
        label = in.readString();
        def = in.readFloat();
        steps = in.readInt();
        flags = in.readInt();
    }
    juce::String getParameterID() const override { return id; }
    float getValue() const override { return owner.process->shared->current[index].load (std::memory_order_relaxed); }
    void setValue (float v) override
    {
        auto& s = *owner.process->shared;
        s.wanted[index].store (v, std::memory_order_relaxed);
        s.current[index].store (v, std::memory_order_relaxed);
        s.dirty[index / 64].fetch_or (1ull << (index % 64), std::memory_order_release);
        s.anyDirty.fetch_add (1, std::memory_order_release);
    }
    float getDefaultValue() const override { return def; }
    juce::String getName (int n) const override { return name.substring (0, n); }
    juce::String getLabel() const override { return label; }
    int getNumSteps() const override { return steps; }
    bool isDiscrete() const override { return (flags & 1) != 0; }
    bool isBoolean() const override { return (flags & 2) != 0; }
    bool isAutomatable() const override { return (flags & 4) != 0; }
    bool isMetaParameter() const override { return (flags & 8) != 0; }
    juce::String getText (float v, int most) const override
    {
        if (v == textFor && text.isNotEmpty()) return text.substring (0, most);
        juce::MemoryOutputStream out;
        out.writeInt (index);
        out.writeFloat (v);
        juce::MemoryBlock answer;
        if (! owner.call (Msg::getText, out.getMemoryBlock(), answer, 150, false)) return juce::String (v, 2);
        text = answer.toString();
        textFor = v;
        return text.substring (0, most);
    }
    float getValueForText (const juce::String& t) const override { return t.getFloatValue(); }

private:
    RemoteInstance& owner;
    const int index;
    juce::String id, name, label;
    float def = 0;
    int steps = 0, flags = 0;
    mutable juce::String text;
    mutable float textFor = -1;
};

// ================================================================ opening and closing
bool RemoteInstance::canRunApart() { return true; }

bool RemoteInstance::isTogether() const
{
    return process->joined;
}

int RemoteInstance::togetherCount()
{
    return Process::host() != nullptr ? Process::hostUsers : 0;
}

std::unique_ptr<RemoteInstance> RemoteInstance::open (const juce::File& program, const juce::PluginDescription& d, const juce::StringArray& presetFolders, double rate,
                                                      juce::String& error, bool together)
{
    auto proc = std::make_unique<Process>();
    if (! (together ? proc->join (program) : proc->start (program)))
    {
        error = d.name + (together ? " could not be put in the shared process" : " could not be given a process of its own");
        return {};
    }
    juce::MemoryOutputStream out;
    out.writeString (d.createXml()->toString());
    out.writeDouble (rate);
    out.writeInt (kMaxBlock);
    out.writeString (presetFolders.joinIntoString ("\n"));
    out.writeFloat (juce::Desktop::getInstance().getGlobalScaleFactor());
    // the first call is made before there is an instance: how many buses it has is in the answer
    Pipe::Wait w;
    {
        const std::lock_guard<std::mutex> l (proc->pipe->lock);
        proc->pipe->waiting[0] = &w;
    }
    bool answered = proc->pipe->sendMessage (Pipe::frame (Msg::open, 0, out.getMemoryBlock()));
    for (int t = 0; answered && ! w.event.wait (50); t += 50)
        if (proc->exited() || proc->pipe->wire.isLost() || t > 60000) answered = false;
    {
        const std::lock_guard<std::mutex> l (proc->pipe->lock);
        proc->pipe->waiting.erase (0);
    }
    if (! answered)
    {
        error = d.name + (proc->exited() ? " crashed while opening. Loopblade is not affected" : " did not answer while opening");
        return {};
    }
    juce::MemoryInputStream in (w.answer, false);
    if (! in.readBool())
    {
        error = in.readString();
        if (error.isEmpty()) error = d.name + " could not be opened";
        return {};
    }
    const bool effect = in.readBool(), hasSide = in.readBool();
    const int latency = in.readInt();
    const double tail = in.readDouble();
    const int numPrograms = juce::jlimit (0, 500, in.readInt());
    const int currentProgram = in.readInt();
    juce::StringArray names;
    for (int i = 0; i < numPrograms; ++i) names.add (in.readString());
    BusesProperties buses;
    const auto stereo = juce::AudioChannelSet::stereo();
    if (effect) buses.addBus (true, "In", stereo, true);
    if (effect && hasSide) buses.addBus (true, "Side", stereo, true);
    buses.addBus (false, "Out", stereo, true);
    std::unique_ptr<RemoteInstance> r (new RemoteInstance (buses, std::move (proc), d));
    r->programs = names;
    r->program = currentProgram;
    r->tail = std::isfinite (tail) ? tail : 0;
    r->side = effect && hasSide;
    r->seenLatency = latency;
    r->setLatencySamples (latency);
    const int params = juce::jlimit (0, kMaxParams, in.readInt());
    for (int i = 0; i < params && ! in.isExhausted(); ++i) r->addHostedParameter (std::make_unique<Parameter> (*r, i, in));
    return r;
}

RemoteInstance::RemoteInstance (const BusesProperties& b, std::unique_ptr<Process> p, const juce::PluginDescription& d)
    : AudioPluginInstance (b), process (std::move (p)), description (d)
{
    pid = process->id;
    const std::lock_guard<std::mutex> pl (process->pipe->lock);
    process->pipe->onEvent = [this, ok = alive] (Msg m, const juce::MemoryBlock& b2)
    {
        const bool flag = ! b2.isEmpty() && b2[0] != 0;
        int x = 0, y = 0;
        if (m == Msg::editorMoved && b2.getSize() >= 8)
        {
            juce::MemoryInputStream in (b2, false);
            x = juce::jlimit (-100000, 100000, in.readInt());
            y = juce::jlimit (-100000, 100000, in.readInt());
        }
        juce::MessageManager::callAsync (
            [this, ok, m, flag, x, y]
            {
                if (! ok->load()) return;
                if (m == Msg::editorClosed)
                {
                    editorShown = false;
                    if (onEditorClosed) onEditorClosed();
                }
                if (m == Msg::automate && onAutomate) onAutomate();
                if (m == Msg::learn && onLearn) onLearn();
                if (m == Msg::bypass && onBypass) onBypass (flag);
                if (m == Msg::editorMoved && onEditorMoved) onEditorMoved (x, y);
                if (m == Msg::pinned && onPinned) onPinned (flag);
            });
    };
    const std::lock_guard<std::mutex> l (listLock);
    all.push_back (this);
}

RemoteInstance::~RemoteInstance()
{
    alive->store (false);
    {
        const std::lock_guard<std::mutex> l (listLock);
        std::erase (all, this);
    }
    process.reset();
}

void RemoteInstance::die (const char* why)
{
    if (! dead.exchange (true)) reason = why;
}

juce::String RemoteInstance::whyDead() const
{
    return reason.load();
}

bool RemoteInstance::check()
{
    if (! dead && process->exited())
    {
        DWORD x = 0;
        GetExitCodeProcess (process->handle, &x);
        juce::Logger::writeToLog (description.name + " ended with code " + juce::String::toHexString ((int) x));
        die ("crashed");
    }
    if (! dead && late && process->shared->done.load (std::memory_order_acquire) != process->shared->request.load (std::memory_order_relaxed) &&
        juce::Time::getMillisecondCounter() - lateSince > 8000)
        die ("stopped answering");
    if (dead)
    {
        if (! process->exited()) TerminateProcess (process->handle, 1);
        return false;
    }
    auto& s = *process->shared;
    if (const int l = juce::jlimit (0, 1 << 20, s.latency.load()); l != seenLatency)
    {
        seenLatency = l;
        setLatencySamples (l);
    }
    if (const auto t = s.touchCount.load(); t != seenTouches)
    {
        seenTouches = t;
        const int k = s.touched.load();
        if (k >= 0 && k < getParameters().size()) sendParamChangeMessageToListeners (k, s.current[k]);
    }
    return true;
}

void RemoteInstance::tickAll()
{
    std::vector<RemoteInstance*> now;
    {
        const std::lock_guard<std::mutex> l (listLock);
        now = all;
    }
    const bool front = programIsInFront();
    for (auto* r : now)
    {
        r->process->shared->appActive = front ? 1u : 0u;
        r->check();
    }
}

bool RemoteInstance::programIsInFront()
{
    const auto id = processInFront();
    if (id == GetCurrentProcessId()) return true;
    const std::lock_guard<std::mutex> l (listLock);
    return std::any_of (all.begin(), all.end(), [id] (auto* r) { return r->pid == id; });
}

RemoteInstance* RemoteInstance::inFront()
{
    const auto id = processInFront();
    const std::lock_guard<std::mutex> l (listLock);
    for (auto* r : all)
        if (r->pid == id) return r;
    return nullptr;
}

// ================================================================ calls
bool RemoteInstance::call (Msg m, const juce::MemoryBlock& payload, juce::MemoryBlock& answer, int timeoutMs, bool killIfLate)
{
    if (dead) return false;
    auto& p = *process->pipe;
    Pipe::Wait w;
    int id;
    {
        const std::lock_guard<std::mutex> l (p.lock);
        id = p.next++;
        p.waiting[id] = &w;
    }
    bool good = p.sendMessage (Pipe::frame (m, id, payload));
    for (int t = 0; good && ! w.event.wait (std::min (50, timeoutMs)); t += 50)
        if (process->exited() || p.wire.isLost() || t + 50 >= timeoutMs) good = false;
    {
        const std::lock_guard<std::mutex> l (p.lock);
        p.waiting.erase (id);
    }
    if (good)
    {
        answer = std::move (w.answer);
        return true;
    }
    if (process->exited() || p.wire.isLost())
        die ("crashed");
    else if (killIfLate)
    {
        die ("stopped answering");
        TerminateProcess (process->handle, 1);
    }
    return false;
}

void RemoteInstance::prepareToPlay (double rate, int block)
{
    juce::MemoryOutputStream out;
    out.writeDouble (rate);
    out.writeInt (std::min (block, kMaxBlock));
    juce::MemoryBlock a;
    if (! call (Msg::prepare, out.getMemoryBlock(), a, 20000)) return;
    process->shared->rate = rate;
    seenLatency = juce::jlimit (0, 1 << 20, process->shared->latency.load());
    setLatencySamples (seenLatency);
}

void RemoteInstance::getStateInformation (juce::MemoryBlock& b)
{
    // one that is stuck is not waited for: the settings last known are kept
    if (late || ! call (Msg::getState, {}, b, 10000)) b.reset();
}

void RemoteInstance::setStateInformation (const void* d, int n)
{
    juce::MemoryBlock a;
    call (Msg::setState, { d, (size_t) n }, a, 30000);
}

void RemoteInstance::setCurrentProgram (int i)
{
    juce::MemoryOutputStream out;
    out.writeInt (i);
    juce::MemoryBlock a;
    if (call (Msg::setProgram, out.getMemoryBlock(), a, 10000)) program = i;
}

bool RemoteInstance::getPreset (juce::MemoryBlock& b)
{
    return call (Msg::getPreset, {}, b, 10000) && ! b.isEmpty();
}

bool RemoteInstance::setPreset (const juce::MemoryBlock& b)
{
    juce::MemoryBlock a;
    return call (Msg::setPreset, b, a, 30000) && ! a.isEmpty() && a[0] != 0;
}

void RemoteInstance::getExtensions (juce::ExtensionsVisitor& v) const
{
    struct Client final : juce::ExtensionsVisitor::VST3Client
    {
        explicit Client (RemoteInstance& o) : owner (o) {}
        Steinberg::Vst::IComponent* getIComponentPtr() const noexcept override { return nullptr; }
        juce::MemoryBlock getPreset() const override
        {
            juce::MemoryBlock b;
            owner.getPreset (b);
            return b;
        }
        bool setPreset (const juce::MemoryBlock& b) const override { return owner.setPreset (b); }
        RemoteInstance& owner;
    };
    v.visitVST3Client (Client (const_cast<RemoteInstance&> (*this)));
}

void RemoteInstance::showEditor (int x, int y, bool placed, bool pinned)
{
    if (dead) return;
    AllowSetForegroundWindow (pid);
    editorShown = true;
    juce::MemoryOutputStream out;
    out.writeInt (x);
    out.writeInt (y);
    out.writeBool (placed);
    out.writeBool (pinned);
    process->pipe->sendMessage (Pipe::frame (Msg::showEditor, 0, out.getMemoryBlock()));
}

void RemoteInstance::hideEditor()
{
    editorShown = false;
    if (! dead) process->pipe->sendMessage (Pipe::frame (Msg::hideEditor, 0, {}));
}

void RemoteInstance::setStatus (const juce::String& text, bool can, bool bypassed)
{
    const auto now = text + (can ? "|1" : "|0") + (bypassed ? "1" : "0");
    if (dead || now == lastStatus) return;
    lastStatus = now;
    juce::MemoryOutputStream out;
    out.writeString (text);
    out.writeBool (can);
    out.writeBool (bypassed);
    process->pipe->sendMessage (Pipe::frame (Msg::status, 0, out.getMemoryBlock()));
}

// ================================================================ sound
void RemoteInstance::reset()
{
    process->shared->resetWanted = 1;
}

void RemoteInstance::setNonRealtime (bool o) noexcept
{
    AudioProcessor::setNonRealtime (o);
    process->shared->offline = o ? 1u : 0u;
}

void RemoteInstance::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    auto& s = *process->shared;
    const int n = std::min (audio.getNumSamples(), kMaxBlock);
    // without an answer an instrument is silent, and an effect passes its input on
    const bool effect = getTotalNumInputChannels() > 0;
    const auto giveUp = [&]
    {
        if (! effect) audio.clear();
        midi.clear();
    };
    if (dead.load (std::memory_order_relaxed)) return giveUp();
    if (late.load (std::memory_order_relaxed))
    {
        // it still has an earlier block: do not wait for it again
        if (s.done.load (std::memory_order_acquire) != s.request.load (std::memory_order_relaxed)) return giveUp();
        late = false;
    }
    for (int c = 0; c < std::min (4, getTotalNumInputChannels()); ++c) memcpy (s.in[c], audio.getReadPointer (c), sizeof (float) * (size_t) n);
    packMidi (midi, s.midiIn, s.midiInSize);
    s.frames = n;
    s.moves = std::min (numMoves, Device::kMostMoves);
    for (int i = 0; i < s.moves; ++i)
    {
        s.moving[i] = moves[i];
        if (moves[i].param >= 0 && moves[i].param < kMaxParams) s.current[moves[i].param].store (moves[i].value, std::memory_order_relaxed);
    }
    numMoves = 0;
    s.hasSide = side ? 1 : 0;
    if (auto* head = getPlayHead())
        if (const auto p = head->getPosition())
        {
            s.bpm = p->getBpm().orFallback (120);
            s.beat = p->getPpqPosition().orFallback (0);
            s.sample = p->getTimeInSamples().orFallback (0);
            s.beatsPerBar = p->getTimeSignature().orFallback (juce::AudioPlayHead::TimeSignature {}).numerator;
            s.playing = p->getIsPlaying();
            s.recording = p->getIsRecording();
            s.loop = p->getIsLooping();
            const auto lp = p->getLoopPoints().orFallback (juce::AudioPlayHead::LoopPoints {});
            s.loopStart = lp.ppqStart;
            s.loopEnd = lp.ppqEnd;
        }
    const auto want = s.request.load (std::memory_order_relaxed) + 1;
    s.request.store (want, std::memory_order_release);
    SetEvent (process->go);
    const auto finished = [&] { return s.done.load (std::memory_order_acquire) == want; };
    for (int i = 0; i < 300 && ! finished(); ++i) _mm_pause();
    const DWORD most = isNonRealtime() ? 15000 : 20;
    const auto began = juce::Time::getMillisecondCounter();
    while (! finished())
    {
        const auto spent = juce::Time::getMillisecondCounter() - began;
        const HANDLE both[] = { process->done, process->handle };
        const auto r = spent >= most ? WAIT_TIMEOUT : WaitForMultipleObjects (2, both, FALSE, most - spent);
        if (r == WAIT_OBJECT_0) continue;
        if (r == WAIT_TIMEOUT)
        {
            if (finished()) break;
            lateSince = juce::Time::getMillisecondCounter();
            late = true;
            if (isNonRealtime()) die ("stopped answering");
            return giveUp();
        }
        die ("crashed");
        return giveUp();
    }
    for (int c = 0; c < std::min (2, audio.getNumChannels()); ++c) memcpy (audio.getWritePointer (c), s.out[c], sizeof (float) * (size_t) n);
    midi.clear();
    unpackMidi (s.midiOut, s.midiOutSize, n, midi);
}
}
