// The looper, beat repeat, punch in and out, and the loop.
#include "Check.h"
#include "Core/Merge.h"
#include "Core/ProjectIO.h"
#include "Engine/Loopers.h"

using namespace lb;
using namespace lbtest;

namespace
{
struct Rig
{
    ProcessContext ctx;
    juce::MidiBuffer midi;
    Rig()
    {
        ctx.rate = 48000;
        ctx.bpm = 120;
        ctx.playing = true;
    }
    template <typename F>
    juce::AudioBuffer<float> run (Device& d, int frames, F&& input, int block = 480)
    {
        juce::AudioBuffer<float> all (2, frames);
        for (int at = 0; at < frames;)
        {
            const int n = std::min (block, frames - at);
            juce::AudioBuffer<float> b (2, n);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i) b.setSample (c, i, input (clock + i));
            midi.clear();
            d.process (b, midi, nullptr, ctx);
            for (int c = 0; c < 2; ++c) all.copyFrom (c, at, b, c, 0, n);
            at += n;
            clock += n;
            if (ctx.playing) ctx.beat += n * ctx.bpm / (60 * 48000);
        }
        return all;
    }
    juce::int64 clock = 0;
};
float tone (juce::int64 i)
{
    return 0.3f * (float) std::sin ((double) i * 0.05);
}
float silence (juce::int64)
{
    return 0;
}
}

TEST ("looper: records on the bar, plays it back exactly, round and round")
{
    for (int block : { 64, 480, 1000 })
    {
        Looper l;
        l.prepare (48000, 1024);
        l.params[1] = 3;      // one bar
        l.params[3] = 1;      // then play
        Rig r;
        r.run (l, 30000, silence, block);      // not on a bar
        l.pressed = Looper::pressMain;
        r.run (l, 10000, tone, block);
        CHECK (l.isWaiting());
        CHECK_EQ (l.getState(), (int) Looper::stopped);
        r.run (l, 96000 - 40000 + 48000, tone, block);      // to half-way through the next bar
        CHECK_EQ (l.getState(), (int) Looper::recording);
        l.pressed = Looper::pressMain;
        r.run (l, 48000, tone, block);
        const auto a = r.run (l, 96000, silence, block);
        CHECK_EQ (l.getState(), (int) Looper::playing);
        CHECK_NEAR (l.getSeconds(), 2, 1e-9);
        float worst = 0;
        for (int i = 1000; i < 90000; ++i) worst = std::max (worst, std::abs (a.getSample (0, i) - tone (96000 + i)));
        CHECK (worst < 1e-5f);
        const auto again = r.run (l, 96000, silence, block);
        for (int i = 1000; i < 96000; i += 37) CHECK (a.getSample (0, i) == again.getSample (0, i));
        const auto c = l.copy();
        CHECK_EQ (c.getNumSamples(), 96000);
    }
}

TEST ("looper: overdub, undo, redo, feedback, stop and clear")
{
    Looper l;
    l.prepare (48000, 1024);
    l.params[1] = 0;
    l.params[3] = 1;
    Rig r;
    r.ctx.playing = false;
    const auto press = [&] (int b) { l.pressed = b; };
    press (Looper::pressMain);
    r.run (l, 48000, [] (juce::int64) { return 0.25f; });
    press (Looper::pressMain);
    r.run (l, 48000, silence);
    press (Looper::pressMain);      // overdub
    r.run (l, 96000, [] (juce::int64) { return 0.1f; });
    press (Looper::pressMain);
    auto a = r.run (l, 48000, silence);
    CHECK_NEAR (a.getSample (0, 24000), 0.45, 0.001);      // twice round
    press (Looper::pressUndo);
    a = r.run (l, 48000, silence);
    CHECK_NEAR (a.getSample (0, 24000), 0.25, 0.001);
    press (Looper::pressUndo);
    a = r.run (l, 48000, silence);
    CHECK_NEAR (a.getSample (0, 24000), 0.45, 0.001);
    press (Looper::pressUndo);
    r.run (l, 480, silence);
    // another over the undone one: goes on from what is heard
    l.params[4] = 0.5f;
    press (Looper::pressMain);
    r.run (l, 48000, [] (juce::int64) { return 0.05f; });
    press (Looper::pressMain);
    a = r.run (l, 48000, silence);
    CHECK_NEAR (a.getSample (0, 24000), 0.25 * 0.5 + 0.05, 0.001);
    press (Looper::pressUndo);
    a = r.run (l, 48000, silence);
    CHECK_NEAR (a.getSample (0, 24000), 0.25, 0.001);
    press (Looper::pressStop);
    r.run (l, 4800, silence);
    CHECK (r.run (l, 4800, silence).getMagnitude (0, 4800) < 1e-6f);
    l.reset();      // a panic or an export must not lose it
    press (Looper::pressMain);
    CHECK_NEAR (r.run (l, 48000, silence).getSample (0, 24000), 0.25, 0.001);
    press (Looper::pressClear);
    r.run (l, 480, silence);
    CHECK_NEAR (l.getSeconds(), 0, 0);
    CHECK (l.copy().getNumSamples() == 0);
}

TEST ("looper: fixed length, speed, reverse, and nonsense")
{
    Looper l;
    l.prepare (48000, 1024);
    l.params[1] = 0;
    l.params[2] = 1;      // one bar
    l.params[3] = 1;
    Rig r;
    l.pressed = Looper::pressMain;
    r.run (l, 96000, tone);
    r.run (l, 960, silence);
    CHECK_EQ (l.getState(), (int) Looper::playing);
    CHECK_NEAR (l.getSeconds(), 2, 1e-9);
    l.params[6] = 1;
    l.params[5] = 12;
    const auto a = r.run (l, 96000, silence);
    CHECK (a.getMagnitude (0, 96000) > 0.2f);
    juce::Random rnd (5);
    for (int i = 0; i < 3000; ++i)
    {
        for (auto& q : l.params)
            if (rnd.nextInt (20) == 0) q = rnd.nextFloat() * 8 - 4;
        l.params[5] = rnd.nextFloat() * 48 - 24;
        if (rnd.nextInt (10) == 0) l.pressed = 1 << rnd.nextInt (4);
        if (rnd.nextInt (200) == 0) l.reset();
        const auto b = r.run (l, 1 + rnd.nextInt (900), [&] (juce::int64) { return rnd.nextFloat() - 0.5f; }, 512);
        for (int k = 0; k < b.getNumSamples(); k += 50) CHECK (std::isfinite (b.getSample (0, k)));
    }
}

TEST ("looper: full after a minute, and no more")
{
    Looper l;
    l.prepare (8000, 1024);
    l.params[1] = 0;
    l.params[3] = 1;
    Rig r;
    l.pressed = Looper::pressMain;
    r.run (l, (int) (8000 * 70), tone);
    CHECK_EQ (l.getState(), (int) Looper::playing);
    CHECK_NEAR (l.getSeconds(), Looper::kMost, 1e-9);
}

TEST ("beat repeat: catches a slice on time and repeats it exactly")
{
    const auto d = makeBeatRepeat();
    d->prepare (48000, 1024);
    d->params[0] = 2;      // every bar
    d->params[1] = 0;
    d->params[2] = 4;      // a quarter long
    d->params[3] = 3;      // sixteenths
    d->params[4] = 0;
    d->params[5] = 1;
    d->params[9] = 1;      // insert
    for (int block : { 64, 333, 1024 })
    {
        d->reset();
        Rig r;
        const auto a = r.run (*d, 96000, tone, block);
        // beat 0: 6000 caught, then three more of it
        for (int turn = 1; turn < 4; ++turn)
            for (int i = 200; i < 5800; i += 11) CHECK (std::abs (a.getSample (0, turn * 6000 + i) - tone (i)) < 1e-4f);
        for (int i = 24200; i < 95000; i += 101) CHECK (std::abs (a.getSample (0, i) - tone (i)) < 1e-4f);      // and out of the way again
        const auto b = r.run (*d, 24000, tone, block);
        for (int i = 200; i < 5800; i += 11) CHECK (std::abs (b.getSample (0, 6000 + i) - tone (96000 + i)) < 1e-4f);
    }
    // never, at no chance
    d->params[5] = 0;
    d->reset();
    Rig r;
    const auto a = r.run (*d, 96000, tone);
    for (int i = 0; i < 96000; i += 7) CHECK (std::abs (a.getSample (0, i) - tone (i)) < 1e-6f);
    // the same by chance every time
    d->params[5] = 0.5f;
    d->params[4] = 1;
    d->params[0] = 0;
    Rig x, y;
    d->reset();
    const auto p = x.run (*d, 480000, tone, 512);
    d->reset();
    const auto q = y.run (*d, 480000, tone, 97);
    float apart = 0;
    for (int i = 0; i < 480000; ++i) apart = std::max (apart, std::abs (p.getSample (0, i) - q.getSample (0, i)));
    CHECK (apart < 1e-3f);
    juce::Random rnd (5);
    for (int i = 0; i < 3000; ++i)
    {
        for (size_t k = 0; k < d->params.size(); ++k)
            if (rnd.nextInt (30) == 0) d->params[k] = d->info->params[k].fromNorm (rnd.nextFloat());
        x.ctx.bpm = 20 + rnd.nextFloat() * 380;
        x.ctx.playing = rnd.nextInt (5) != 0;
        if (rnd.nextInt (40) == 0) x.ctx.beat = rnd.nextFloat() * 100;
        const auto b = x.run (*d, 1 + rnd.nextInt (900), tone, 512);
        for (int k = 0; k < b.getNumSamples(); k += 50) CHECK (std::isfinite (b.getSample (0, k)) && std::abs (b.getSample (0, k)) < 8);
    }
}

TEST ("loop devices and punch are kept with the song, and merged")
{
    auto p = emptyProject();
    p.punchIn = true;
    p.tracks[0].fx.push_back (p.makeDevice (DeviceKind::looper));
    p.tracks[0].fx.push_back (p.makeDevice (DeviceKind::beatRepeat));
    validate (p);
    CHECK_EQ ((int) p.tracks[0].fx.size(), 2);
    CHECK (p.tracks[0].fx[1].kind == DeviceKind::beatRepeat);
    const auto f = juce::File::createTempFile (".loopblade");
    CHECK (saveProject (p, f).wasOk());
    const auto r = loadProject (f);
    f.deleteFile();
    CHECK (r.ok && r.project.punchIn && ! r.project.punchOut);
    CHECK (r.project.tracks[0].fx[0].kind == DeviceKind::looper);
    auto mine = p, theirs = p;
    mine.punchOut = true;
    theirs.punchIn = false;
    const auto m = merge (p, mine, theirs);
    CHECK (m.punchOut && ! m.punchIn);
    Bench b;
    b.engine.sync (p);
    b.engine.play();
    b.run (48000);
    CHECK (b.engine.builder.device (p.tracks[0].fx[0].id) != nullptr);
}
