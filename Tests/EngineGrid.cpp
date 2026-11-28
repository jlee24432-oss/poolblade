// The editing grid's arithmetic.
#include "App/Grid.h"
#include "Check.h"
#include <set>

using namespace lb;
using namespace lbtest;

TEST ("grid: fixed, triplet, custom and zoom-following steps")
{
    const Tick bar = kPpq * 4;
    Grid g;
    g.kind = Grid::Kind::fixed;
    const double want[] = { 30720, 15360, 7680, 3840, 1920, 960, 480, 240, 120, 60, 30, 15 };
    for (int i = 0; i < Grid::kFixed; ++i)
    {
        g.step_ = i;
        CHECK_NEAR (g.step (bar, 0.02), want[i], 0);
        CHECK (g.name (bar, 0.02) == Grid::fixedName (i));
    }
    g.step_ = 7;
    CHECK_EQ (g.floorTo (500, bar, 0.02), (Tick) 480);
    CHECK_EQ (g.floorTo (479, bar, 0.02), (Tick) 240);
    CHECK_EQ (g.roundTo (500, bar, 0.02), (Tick) 480);
    CHECK_EQ (g.roundTo (601, bar, 0.02), (Tick) 720);
    g.triplet = true;
    CHECK_NEAR (g.step (bar, 0.02), 160, 0);
    CHECK (g.name (bar, 0.02) == "1/16T");
    g.step_ = 2;
    CHECK_NEAR (g.step (bar, 0.02), 7680, 0);      // bars have no triplets
    g.snapping = false;
    CHECK_EQ (g.floorTo (501, bar, 0.02), (Tick) 501);
    g.snapping = true;
    g.triplet = false;
    // sevenths of a bar land on whole ticks and come round exactly
    g.kind = Grid::Kind::custom;
    g.divisions = 7;
    for (int k = 0; k < 200; ++k)
    {
        const auto t = (Tick) std::llround (k * 3840.0 / 7);
        CHECK_EQ (g.floorTo (t, bar, 0.02), t);
        CHECK_EQ (g.roundTo (t, bar, 0.02), t);
        CHECK_EQ (g.floorTo (t + 300, bar, 0.02), t);
    }
    CHECK_EQ (g.roundTo (3840 * 9, bar, 0.02), (Tick) 3840 * 9);
    // following the zoom: always far enough apart, never coarser than it has to be, and finer as it zooms in
    g.kind = Grid::Kind::adaptive;
    for (int d = 0; d < Grid::kAdaptive; ++d)
    {
        g.density = d;
        double last = 1e9;
        for (double ppt = 0.0005; ppt < 0.8; ppt *= 1.1)
        {
            const double s = g.step (bar, ppt);
            CHECK (s <= last);
            last = s;
            if (s < 30000) CHECK (s * ppt >= 13.9);
        }
        if (d > 0)
        {
            Grid w = g;
            w.density = d - 1;
            CHECK (g.step (bar, 0.02) <= w.step (bar, 0.02));
        }
    }
    // other bars
    for (const int beats : { 2, 3, 5, 7 })
    {
        g.kind = Grid::Kind::fixed;
        g.step_ = 3;
        CHECK_NEAR (g.step (kPpq * beats, 0.02), (double) kPpq * beats, 0);
    }
}

TEST ("grid: lines are in view, not too close, and bars are never left out")
{
    juce::Random r (3);
    for (int i = 0; i < 3000; ++i)
    {
        Grid g;
        g.kind = (Grid::Kind) r.nextInt (3);
        g.density = r.nextInt (5);
        g.step_ = r.nextInt (Grid::kFixed);
        g.divisions = 1 + r.nextInt (256);
        g.triplet = r.nextBool();
        const Tick bar = kPpq * (2 + r.nextInt (8)), from = r.nextInt (2000000);
        const double ppt = 0.0004 * std::pow (2000.0, r.nextDouble());
        const auto to = from + (Tick) (1000 / ppt);
        int n = 0, bars = 0;
        g.lines (from, to, bar, ppt,
                 [&] (Tick t, int strength)
                 {
                     ++n;
                     CHECK (t >= from && t <= to + 1 && strength >= 0 && strength <= 3);
                     bars += t % bar == 0 ? 1 : 0;
                 });
        CHECK (n < 700);
        if ((double) bar * ppt > 60) CHECK (bars >= (int) ((double) (to - from) / (double) bar) - 1);
        Grid back;
        back.fromString (g.toString());
        CHECK (back.toString() == g.toString());
    }
    Grid g;
    for (auto* rubbish : { "", "x", "9 9 9 9 9 9", "-1 -1 -1 -1 -1 -1", "1 2 3" })
    {
        g.fromString (rubbish);
        CHECK (g.step (kPpq * 4, 0.02) >= 1);
    }
}