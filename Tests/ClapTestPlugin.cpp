// CLAP plug-ins of our own to test the hosting with: a synth, an effect with a side-chain and latency, and one that misbehaves.
#include "Host/ClapAbi.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>
#include <utility>
#ifdef _WIN32
#include <windows.h>
#define LB_EXPORT __declspec (dllexport)
#else
#include <chrono>
#include <thread>
#define LB_EXPORT __attribute__ ((visibility ("default")))
#endif

using namespace lb::clap;

namespace
{
enum Kind
{
    synth,
    effect,
    rogue
};
const char* const kSynthFeatures[] = { "instrument", "synthesizer", nullptr };
const char* const kFxFeatures[] = { "audio-effect", nullptr };
const Descriptor kDescs[] = { { kVersion, "com.homebrew.clap-synth", "Test Synth", "Homebrew", "", "", "", "1.0", "A sine for each note", kSynthFeatures },
                              { kVersion, "com.homebrew.clap-fx", "Test Effect", "Homebrew", "", "", "", "1.0", "Gain with a side-chain and 64 samples of latency", kFxFeatures },
                              { kVersion, "com.homebrew.clap-rogue", "Test Rogue", "Homebrew", "", "", "", "1.0", "Misbehaves when told to", kSynthFeatures } };

// Its window is a Windows one. Elsewhere it says it has none to give, until it gets one of that system's own.
#ifdef _WIN32
LRESULT CALLBACK windowProc (HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_PAINT)
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint (h, &ps);
        RECT r;
        GetClientRect (h, &r);
        HBRUSH b = CreateSolidBrush (RGB (60, 120, 40));
        FillRect (dc, &r, b);
        DeleteObject (b);
        EndPaint (h, &ps);
        return 0;
    }
    return DefWindowProcW (h, m, w, l);
}
#endif

struct Instance
{
    Plugin plugin {};
    const Host* host = nullptr;
    Kind kind = synth;
    double params[3] { 0.5, 1, 0 };
    double rate = 48000;
    struct Note
    {
        bool on = false;
        int key = 0;
        double phase = 0, velocity = 0;
    } notes[32];
    float delay[2][256] {};
    int at = 0, late = 64, lateNext = 64;
#ifdef _WIN32
    HWND window = nullptr;
#else
    void* window = nullptr;
#endif
    Id timer = kNoId;
    std::atomic<int> ticks { 0 };
    bool active = false, processing = false, wrong = false;      // wrong: the host broke a rule

    static Instance& of (const Plugin* p) { return *static_cast<Instance*> (p->data); }
    void check (bool ok) { wrong = wrong || ! ok; }
    const HostThreads* threads() const { return static_cast<const HostThreads*> (host->getExtension (host, "clap.thread-check")); }

    void event (const EventHeader* h)
    {
        if (h->space != 0) return;
        if (h->type == evParamValue)
        {
            const auto& e = *reinterpret_cast<const EventParam*> (h);
            if (e.param >= 100 && e.param < 103) params[e.param - 100] = e.value;
            if (kind == effect && e.param == 101)
            {
                lateNext = e.value > 3 ? 200 : 64;
                if (lateNext != late) host->requestRestart (host);
            }
        }
        if (h->type == evNoteOn)
        {
            const auto& e = *reinterpret_cast<const EventNote*> (h);
            for (auto& n : notes)
                if (! n.on)
                {
                    n = { true, e.key, 0, e.velocity };
                    break;
                }
        }
        if (h->type == evNoteOff || h->type == evNoteChoke)
        {
            const auto& e = *reinterpret_cast<const EventNote*> (h);
            for (auto& n : notes)
                if (e.key < 0 || n.key == e.key) n.on = false;
        }
    }
};

// ---- extensions
const PluginAudioPorts kPorts { [] (const Plugin* p, bool input) -> std::uint32_t { return Instance::of (p).kind == effect ? (input ? 2u : 1u)
                                                                                           : input                         ? 0u
                                                                                                                           : 1u; },
                                [] (const Plugin*, std::uint32_t i, bool, AudioPortInfo* o)
                                {
                                    std::memset (o, 0, sizeof (*o));
                                    o->id = i;
                                    std::snprintf (o->name, sizeof (o->name), i == 0 ? "Main" : "Side");
                                    o->flags = i == 0 ? 1u : 0u;
                                    o->channels = 2;
                                    o->type = "stereo";
                                    o->inPlacePair = kNoId;
                                    return true;
                                } };
const PluginNotePorts kNotes { [] (const Plugin* p, bool input) -> std::uint32_t { return input && Instance::of (p).kind != effect ? 1u : 0u; },
                               [] (const Plugin*, std::uint32_t, bool, NotePortInfo* o)
                               {
                                   std::memset (o, 0, sizeof (*o));
                                   o->dialects = 1;
                                   o->preferred = 1;
                                   return true;
                               } };
const PluginParams kParams { [] (const Plugin*) -> std::uint32_t { return 3; },
                             [] (const Plugin* p, std::uint32_t i, ParamInfo* o)
                             {
                                 std::memset (o, 0, sizeof (*o));
                                 o->id = 100 + i;
                                 const char* names[] = { "Level", "Octave", "Extra" };
                                 std::snprintf (o->name, sizeof (o->name), "%s", i == 2 && Instance::of (p).kind == rogue ? "Trouble" : names[i]);
                                 o->flags = automatable | (i == 1 ? stepped : 0u);
                                 o->cookie = &Instance::of (p).params[i];
                                 o->min = 0;
                                 o->max = i == 1 ? 4 : 1;
                                 o->def = i == 0 ? 0.5 : i == 1 ? 1 : 0;
                                 return true;
                             },
                             [] (const Plugin* p, Id id, double* v)
                             {
                                 if (id < 100 || id > 102) return false;
                                 *v = Instance::of (p).params[id - 100];
                                 return true;
                             },
                             [] (const Plugin*, Id id, double v, char* t, std::uint32_t n)
                             {
                                 std::snprintf (t, n, id == 101 ? "oct %.0f" : "%.2f units", v);
                                 return true;
                             },
                             [] (const Plugin*, Id, const char* t, double* v)
                             {
                                 *v = std::atof (t);
                                 return true;
                             },
                             [] (const Plugin* p, const InputEvents* in, const OutputEvents*)
                             {
                                 for (std::uint32_t i = 0; i < in->size (in); ++i) Instance::of (p).event (in->get (in, i));
                             } };
const PluginState kState { [] (const Plugin* p, const OStream* s)
                           {
                               const auto& x = Instance::of (p);
                               if (x.kind == rogue && x.params[2] == 1) std::abort();
                               // in two pieces, as a stream may be written
                               return s->write (s, x.params, 8) == 8 && s->write (s, x.params + 1, 16) == 16;
                           },
                           [] (const Plugin* p, const lb::clap::IStream* s)
                           {
                               double v[3];
                               auto* to = reinterpret_cast<char*> (v);
                               for (std::uint64_t got = 0; got < sizeof (v);)
                               {
                                   const auto n = s->read (s, to + got, sizeof (v) - got);
                                   if (n <= 0) return false;
                                   got += (std::uint64_t) n;
                               }
                               for (double x : v)
                                   if (! (x >= 0 && x <= 4)) return false;
                               std::memcpy (Instance::of (p).params, v, sizeof (v));
                               return true;
                           } };
const PluginLatency kLatency { [] (const Plugin* p) -> std::uint32_t { return Instance::of (p).kind == effect ? (std::uint32_t) Instance::of (p).late : 0u; } };
const PluginTimer kTimer { [] (const Plugin* p, Id) { ++Instance::of (p).ticks; } };
const PluginGui kGui { [] (const Plugin*, const char* api, bool floating) { return std::strcmp (api, "win32") == 0 && ! floating; },
                       [] (const Plugin*, const char** api, bool* floating)
                       {
                           *api = "win32";
                           *floating = false;
                           return true;
                       },
                       [] (const Plugin*, const char*, bool) { return true; },
                       [] (const Plugin* p)
                       {
                           auto& x = Instance::of (p);
#ifdef _WIN32
                           if (x.window != nullptr) DestroyWindow (x.window);
#endif
                           x.window = nullptr;
                       },
                       [] (const Plugin*, double) { return true; },
                       [] (const Plugin*, std::uint32_t* w, std::uint32_t* h)
                       {
                           *w = 500;
                           *h = 260;
                           return true;
                       },
                       [] (const Plugin*) { return false; },
                       [] (const Plugin*, void*) { return false; },
                       [] (const Plugin*, std::uint32_t*, std::uint32_t*) { return false; },
                       [] (const Plugin*, std::uint32_t, std::uint32_t) { return false; },
                       [] (const Plugin* p, const Window* w)
                       {
#ifdef _WIN32
                           auto& x = Instance::of (p);
                           static const ATOM cls = []
                           {
                               WNDCLASSW c {};
                               c.lpfnWndProc = windowProc;
                               c.hInstance = GetModuleHandleW (nullptr);
                               c.lpszClassName = L"LoopbladeClapTest";
                               return RegisterClassW (&c);
                           }();
                           x.window = CreateWindowExW (0, MAKEINTRESOURCEW (cls), L"LoopbladeClapTestWindow", WS_CHILD, 0, 0, 500, 260, static_cast<HWND> (w->win32), nullptr,
                                                       GetModuleHandleW (nullptr), nullptr);
                           return x.window != nullptr;
#else
                           (void) p;
                           (void) w;
                           return false;
#endif
                       },
                       [] (const Plugin*, const Window*) { return false; },
                       [] (const Plugin*, const char*) {},
                       [] (const Plugin* p)
                       {
#ifdef _WIN32
                           ShowWindow (Instance::of (p).window, SW_SHOW);
                           return true;
#else
                           (void) p;
                           return false;
#endif
                       },
                       [] (const Plugin* p)
                       {
#ifdef _WIN32
                           ShowWindow (Instance::of (p).window, SW_HIDE);
                           return true;
#else
                           (void) p;
                           return false;
#endif
                       } };

std::int32_t processIt (const Plugin* p, const Process* pr)
{
    auto& x = Instance::of (p);
    if (const auto* t = x.threads()) x.check (t->isAudio (x.host) && ! t->isMain (x.host));
    x.check (x.active && x.processing);
    if (x.kind == rogue)
    {
        if (x.params[2] > 0.2 && x.params[2] < 0.4) *static_cast<volatile int*> (nullptr) = 1;
        if (x.params[2] > 0.4 && x.params[2] < 0.6)
#ifdef _WIN32
            for (;;) Sleep (1000);
#else
            for (;;) std::this_thread::sleep_for (std::chrono::seconds (1));
#endif
    }
    std::uint32_t next = 0;
    const auto count = pr->inEvents->size (pr->inEvents);
    std::uint32_t lastTime = 0;
    float** out = pr->outputs[0].data32;
    for (std::uint32_t i = 0; i < pr->frames; ++i)
    {
        while (next < count)
        {
            const auto* h = pr->inEvents->get (pr->inEvents, next);
            x.check (h->time >= lastTime && h->time < pr->frames);      // in order, inside the block
            if (h->time > i) break;
            lastTime = h->time;
            x.event (h);
            ++next;
        }
        if (x.kind == effect)
        {
            for (int c = 0; c < 2; ++c)
            {
                const float in = pr->inputs[0].data32[c][i] * (float) x.params[0] * 2 + pr->inputs[1].data32[c][i] * (float) x.params[2];
                out[c][i] = x.delay[c][x.at];
                x.delay[c][x.at] = in;
            }
            x.at = (x.at + 1) % x.late;
        }
        else
        {
            float s = 0;
            for (auto& n : x.notes)
                if (n.on)
                {
                    s += (float) (std::sin (n.phase) * n.velocity * 0.4 * x.params[0]);
                    n.phase += 6.283185307 * 440 * std::pow (2.0, (n.key - 69) / 12.0 + x.params[1] - 1) / x.rate;
                }
            if (x.kind == rogue && x.params[2] > 0.6 && x.params[2] < 0.8) s = NAN;
            out[0][i] = out[1][i] = s;
        }
    }
    if (x.wrong) out[0][0] = 123.0f;      // the tests look for it
    return 1;
}

const Plugin* make (const Factory*, const Host* host, const char* id)
{
    for (int k = 0; k < 3; ++k)
        if (std::strcmp (id, kDescs[k].id) == 0)
        {
            auto* x = new Instance();
            x->host = host;
            x->kind = (Kind) k;
            auto& p = x->plugin;
            p.desc = &kDescs[k];
            p.data = x;
            p.init = [] (const Plugin* q)
            {
                auto& y = Instance::of (q);
                y.host->requestCallback (y.host);
                if (const auto* t = static_cast<const HostTimer*> (y.host->getExtension (y.host, "clap.timer-support"))) t->add (y.host, 30, &y.timer);
                return y.host->version.major >= 1;
            };
            p.destroy = [] (const Plugin* q)
            {
                auto* y = &Instance::of (q);
                if (const auto* t = static_cast<const HostTimer*> (y->host->getExtension (y->host, "clap.timer-support"))) t->remove (y->host, y->timer);
                delete y;
            };
            p.activate = [] (const Plugin* q, double rate, std::uint32_t, std::uint32_t)
            {
                auto& y = Instance::of (q);
                y.check (! y.active);
                y.rate = rate;
                y.late = y.lateNext;      // only here may it change
                y.at = 0;
                std::memset (y.delay, 0, sizeof (y.delay));
                return y.active = true;
            };
            p.deactivate = [] (const Plugin* q)
            {
                auto& y = Instance::of (q);
                y.check (y.active && ! y.processing);
                y.active = false;
            };
            p.startProcessing = [] (const Plugin* q)
            {
                auto& y = Instance::of (q);
                y.check (y.active && ! y.processing);
                return y.processing = true;
            };
            p.stopProcessing = [] (const Plugin* q) { Instance::of (q).processing = false; };
            p.reset = [] (const Plugin* q)
            {
                for (auto& n : Instance::of (q).notes) n.on = false;
            };
            p.process = processIt;
            p.getExtension = [] (const Plugin*, const char* e) -> const void*
            {
                const std::pair<const char*, const void*> all[] = { { "clap.audio-ports", &kPorts },  { "clap.note-ports", &kNotes }, { "clap.params", &kParams },
                                                                    { "clap.state", &kState },        { "clap.latency", &kLatency },  { "clap.gui", &kGui },
                                                                    { "clap.timer-support", &kTimer } };
                for (auto& [n, v] : all)
                    if (std::strcmp (n, e) == 0) return v;
                return nullptr;
            };
            p.onMainThread = [] (const Plugin* q)
            {
                auto& y = Instance::of (q);
                if (const auto* t = y.threads()) y.check (t->isMain (y.host));
            };
            return &p;
        }
    return nullptr;
}

const Factory kFactory { [] (const Factory*) -> std::uint32_t { return 3; }, [] (const Factory*, std::uint32_t i) -> const Descriptor* { return i < 3 ? &kDescs[i] : nullptr; },
                         make };
}

extern "C" LB_EXPORT const Entry clap_entry { kVersion, [] (const char*) { return true; }, [] {},
                                                           [] (const char* id) -> const void* { return std::strcmp (id, "clap.plugin-factory") == 0 ? &kFactory : nullptr; } };
