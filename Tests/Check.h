// A very small test harness, and the fake devices the engine tests share.
#pragma once
#include "Core/Document.h"
#include "Engine/Render.h"
#include <cstdio>
#include <functional>
#include <vector>

namespace lbtest
{
struct Test
{
    const char* name;
    void (*run)();
};
std::vector<Test>& tests();
inline int failures = 0, checks = 0;
struct Register
{
    Register (const char* n, void (*f)()) { tests().push_back ({ n, f }); }
};
void fail (const char* file, int line, const juce::String& what);

template <typename A, typename B>
void checkEq (const char* file, int line, const char* expr, const A& a, const B& b)
{
    ++checks;
    if (! (a == b)) fail (file, line, juce::String (expr) + ": " + juce::String (a) + " vs " + juce::String (b));
}

// Fires a one-sample impulse for every note-on, and remembers when notes came.
struct Probe final : lb::Device
{
    struct Hit
    {
        juce::int64 at;
        int key, velocity;
        bool on;
    };
    std::vector<Hit> hits;
    juce::int64 clock = 0;
    int late = 0;
    Probe() { hits.reserve (200000); }
    void prepare (double, int) override {}
    int latency() const override { return late; }
    void reset() override {}
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer& m, const juce::AudioBuffer<float>*, const lb::ProcessContext&) override
    {
        for (const auto e : m)
        {
            const auto msg = e.getMessage();
            if (! msg.isNoteOnOrOff()) continue;
            if (hits.size() < hits.capacity()) hits.push_back ({ clock + e.samplePosition, msg.getNoteNumber(), msg.getVelocity(), msg.isNoteOn() });
            if (msg.isNoteOn())
                for (int c = 0; c < 2; ++c) a.addSample (c, e.samplePosition, 1.0f);
        }
        clock += a.getNumSamples();
    }
    std::vector<juce::int64> ons() const
    {
        std::vector<juce::int64> o;
        for (auto& h : hits)
            if (h.on) o.push_back (h.at);
        return o;
    }
};

// An effect that is honestly late.
struct Late final : lb::Device
{
    int n;
    juce::AudioBuffer<float> line;
    int at = 0;
    explicit Late (int samples) : n (samples), line (2, samples) { line.clear(); }
    void prepare (double, int) override {}
    int latency() const override { return n; }
    void reset() override
    {
        line.clear();
        at = 0;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const lb::ProcessContext&) override
    {
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            for (int c = 0; c < 2; ++c)
            {
                const float x = a.getSample (c, i);
                a.setSample (c, i, line.getSample (c, at));
                line.setSample (c, at, x);
            }
            at = (at + 1) % n;
        }
    }
};

// Copies its side-chain over its input.
struct SideCopy final : lb::Device
{
    void prepare (double, int) override {}
    void reset() override {}
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>* s, const lb::ProcessContext&) override
    {
        for (int c = 0; c < 2 && s != nullptr; ++c) a.copyFrom (c, 0, *s, c, 0, a.getNumSamples());
    }
};

struct Bench
{
    lb::Engine engine;
    std::map<juce::String, std::function<lb::DevicePtr()>> fakes;
    std::map<lb::Id, lb::DevicePtr> made;
    Bench (double rate = 48000)
    {
        engine.prepare (rate);
        engine.builder.makePlugin = [this] (const lb::DeviceModel& m) -> lb::DevicePtr
        {
            auto it = fakes.find (m.plugin.name);
            if (it == fakes.end()) return {};
            return made[m.id] = it->second();
        };
        fakes["probe"] = [] { return std::make_shared<Probe>(); };
    }
    Probe& probe (lb::Id device) { return static_cast<Probe&> (*made.at (device)); }
    juce::AudioBuffer<float> run (int frames, int block = 512)
    {
        juce::AudioBuffer<float> all (2, frames);
        for (int at = 0; at < frames;)
        {
            const int n = std::min (block, frames - at);
            float* p[2] = { all.getWritePointer (0, at), all.getWritePointer (1, at) };
            engine.process (nullptr, 0, p, 2, n);
            at += n;
        }
        engine.pump();
        return all;
    }
};

inline lb::Project emptyProject()
{
    auto p = lb::Project::blank();
    p.tracks[0].fx.clear();
    p.bpm = 120;
    return p;
}

inline lb::Id addProbe (lb::Project& p, const char* name = "probe")
{
    lb::PluginRef r;
    r.identifier = r.name = name;
    auto& c = p.addChannel (lb::DeviceKind::plugin, name);
    c.inst.plugin = r;
    c.gain = 1;
    return c.id;
}

inline lb::DeviceModel fakeFx (lb::Project& p, const char* name)
{
    auto d = p.makeDevice (lb::DeviceKind::plugin);
    d.plugin.identifier = d.plugin.name = name;
    return d;
}
}

#define LB_JOIN2(a, b) a##b
#define LB_JOIN(a, b) LB_JOIN2 (a, b)
#define TEST(name)                                                                                                                                                                 \
    static void LB_JOIN (test_, __LINE__)();                                                                                                                                       \
    static const lbtest::Register LB_JOIN (reg_, __LINE__) (name, &LB_JOIN (test_, __LINE__));                                                                                     \
    static void LB_JOIN (test_, __LINE__)()
#define CHECK(x)                                                                                                                                                                   \
    do                                                                                                                                                                             \
    {                                                                                                                                                                              \
        ++lbtest::checks;                                                                                                                                                          \
        if (! (x)) lbtest::fail (__FILE__, __LINE__, #x);                                                                                                                          \
    } while (false)
#define CHECK_EQ(a, b) lbtest::checkEq (__FILE__, __LINE__, #a " == " #b, a, b)
#define CHECK_NEAR(a, b, tol)                                                                                                                                                      \
    do                                                                                                                                                                             \
    {                                                                                                                                                                              \
        ++lbtest::checks;                                                                                                                                                          \
        const double va_ = (double) (a), vb_ = (double) (b);                                                                                                                       \
        if (! (std::abs (va_ - vb_) <= (tol))) lbtest::fail (__FILE__, __LINE__, juce::String (#a " ~ " #b ": ") + juce::String (va_, 9) + " vs " + juce::String (vb_, 9));        \
    } while (false)
