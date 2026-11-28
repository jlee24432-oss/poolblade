// Velocity: the shaper, the tools, ranges and chance.
#include "Check.h"
#include "Core/Merge.h"
#include "Core/ProjectIO.h"
#include "Core/Velocity.h"

using namespace lb;
using namespace lbtest;

TEST ("velocity: the shaper")
{
    VelocityShape s;
    float v = 0.4f;
    CHECK (shapeVelocity (s, v, 1) && v == 0.4f);      // off: nothing
    s.on = true;
    for (float x : { 0.1f, 0.5f, 1.0f }) CHECK_NEAR (shapedVelocity (s, x), 1.0f / 127 + x * (1 - 1.0f / 127), 1e-4);
    s.outLow = 0.3f;
    s.outHigh = 0.6f;
    CHECK_NEAR (shapedVelocity (s, 0.0f), 0.3, 1e-4);
    CHECK_NEAR (shapedVelocity (s, 1.0f), 0.6, 1e-4);
    s.mode = 2;
    CHECK_NEAR (shapedVelocity (s, 0.2f), 0.6, 1e-4);
    s.mode = 1;
    s.lowest = 0.5f;
    s.range = 0.25f;
    CHECK (shapedVelocity (s, 0.4f) < 0);
    CHECK (shapedVelocity (s, 0.8f) < 0);
    CHECK_NEAR (shapedVelocity (s, 0.75f), 0.6, 1e-4);
    s = {};
    s.on = true;
    s.drive = 0.5f;
    CHECK (shapedVelocity (s, 0.5f) > 0.6f);
    s.drive = -0.5f;
    CHECK (shapedVelocity (s, 0.5f) < 0.4f);
    s.drive = 0;
    s.compand = 0.5f;
    CHECK (shapedVelocity (s, 0.8f) > 0.82f && shapedVelocity (s, 0.2f) < 0.18f);
    s.compand = -0.5f;
    CHECK (shapedVelocity (s, 0.8f) < 0.78f);
    juce::Random r (3);
    for (int i = 0; i < 3000; ++i)
    {
        VelocityShape q { true, r.nextInt (3), r.nextFloat() * 2 - 1, r.nextFloat() * 2 - 1, r.nextFloat(), r.nextFloat(), r.nextFloat(), r.nextFloat(), r.nextFloat() * 0.5f };
        float x = r.nextFloat();
        if (shapeVelocity (q, x, (juce::uint32) i)) CHECK (x >= 1.0f / 128 && x <= 1);
    }
}

TEST ("velocity: the tools")
{
    std::vector<Note> l;
    for (int i = 0; i < 8; ++i) l.push_back ({ i * kStep, kStep, 60, 0.5f });
    const NoteFilter all = [] (auto&) { return true; }, odd = [] (const Note& n) { return n.start / kStep % 2 == 1; };
    velocitySet (l, odd, 0.9f);
    CHECK_NEAR (l[0].velocity, 0.5, 1e-6);
    CHECK_NEAR (l[1].velocity, 0.9, 1e-6);
    velocityScale (l, all, 0.5f);
    CHECK_NEAR (l[0].velocity, 0.6, 1e-5);
    CHECK_NEAR (l[1].velocity, 0.8, 1e-5);
    velocityRamp (l, all, 0.1f, 0.8f);
    for (int i = 0; i < 8; ++i) CHECK_NEAR (l[(size_t) i].velocity, 0.1 + 0.1 * i, 1e-5);
    velocityAdd (l, all, 5);
    for (auto& n : l) CHECK_NEAR (n.velocity, 1, 0);
    velocityAdd (l, all, -5);
    for (auto& n : l) CHECK (n.velocity > 0);
    velocitySet (l, all, 0.5f);
    velocityRandom (l, all, 0.2f, 9);
    int changed = 0;
    for (auto& n : l)
    {
        CHECK (std::abs (n.velocity - 0.5f) <= 0.2001f);
        changed += n.velocity != 0.5f;
    }
    CHECK (changed >= 7);
}

TEST ("velocity: heard, kept, mended and merged")
{
    Bench b;
    auto p = emptyProject();
    const Id ch = addProbe (p);
    auto* pat = &p.addPattern ("x");
    const Id id = pat->id;
    pat->length = kPpq;
    for (int i = 0; i < 4; ++i)
    {
        Note n { i * kStep, kStep / 2, 60 + i, 0.5f };
        if (i == 1) n.chance = 0;
        if (i == 2) n.chance = 0.5f;
        if (i == 3) n.deviation = 0.3f;
        pat->notes[ch].push_back (n);
    }
    pat->notes[ch][0].release = 1;
    p.channel (ch)->velocity = { true, 0, 0, 0, 0.5f, 0.25f, 0, 1, 0 };
    b.engine.sync (p);
    b.engine.setPatternMode (id);
    b.engine.play();
    b.run (24000 * 64);
    auto& hits = b.probe (p.channel (ch)->inst.id).hits;
    int count[4] = {}, least = 127, most = 0;
    for (auto& h : hits)
        if (h.on)
        {
            ++count[h.key - 60];
            CHECK (h.velocity >= 31 && h.velocity <= 64);      // between out low and out high
            if (h.key == 60) CHECK_EQ (h.velocity, 48);
            if (h.key == 63)
            {
                least = std::min (least, h.velocity);
                most = std::max (most, h.velocity);
            }
        }
        else if (h.key == 60)
            CHECK_EQ (h.velocity, 127);
    CHECK_EQ (count[0], 64);
    CHECK_EQ (count[1], 0);
    CHECK (count[2] > 18 && count[2] < 46);
    CHECK (most - least > 8);
    const auto t = toText (p);
    const auto r = fromText ({ t.toRawUTF8(), t.getNumBytesAsUTF8() });
    CHECK (r.ok && r.project.channel (ch)->velocity == p.channel (ch)->velocity);
    CHECK (r.project.pattern (id)->notes.at (ch) == p.pattern (id)->notes.at (ch));
    auto bad = p;
    bad.channel (ch)->velocity = { true, 99, NAN, 7, -1, 3, NAN, 0, 50 };
    auto& n = bad.editPattern (id)->notes[ch][0];
    n.chance = NAN;
    n.deviation = 9;
    n.release = -4;
    validate (bad);
    const auto& v = bad.channel (ch)->velocity;
    CHECK (v.mode >= 0 && v.mode <= 2 && std::abs (v.drive) <= 1 && std::abs (v.compand) <= 1 && v.outHigh > 0 && v.outHigh <= 1 && v.random <= 0.5f);
    const auto& m = bad.pattern (id)->notes.at (ch)[0];
    CHECK (m.chance == 1 && m.deviation == 1 && m.release == 0);
    auto mine = p, theirs = p;
    mine.channel (ch)->gain = 0.3f;
    theirs.channel (ch)->velocity.random = 0.1f;
    const auto both = merge (p, mine, theirs);
    CHECK_NEAR (both.channel (ch)->velocity.random, 0.1, 1e-6);
    CHECK_NEAR (both.channel (ch)->gain, 0.3, 1e-6);
}
