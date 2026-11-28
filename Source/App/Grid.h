// The editing grid of the playlist and the piano roll: fixed steps, steps that follow the zoom, triplets, any number to a bar.
#pragma once
#include "App/Studio.h"
#include "App/Theme.h"

namespace lb
{
class Grid
{
public:
    enum class Kind
    {
        adaptive,
        fixed,
        custom
    };
    static constexpr int kFixed = 12;      // 8, 4, 2, 1 bars, then 1/2 to 1/256
    static constexpr int kAdaptive = 5;

    Kind kind = Kind::adaptive;
    int density = 2;         // adaptive: 0 widest .. 4 narrowest
    int step_ = 3;           // fixed: index
    int divisions = 5;       // custom: so many to a bar
    bool triplet = false, snapping = true;

    // In ticks; not always a whole number of them. The length of a bar and the pixels per tick decide what "adaptive" means.
    double step (Tick bar, double ppt) const;
    static double fixedStep (int index, Tick bar);
    static juce::String fixedName (int index);
    static juce::String adaptiveName (int density);
    juce::String name (Tick bar, double ppt) const;

    Tick floorTo (Tick t, Tick bar, double ppt) const;      // as it is when not snapping
    Tick roundTo (Tick t, Tick bar, double ppt) const;
    void narrower() { move (1); }
    void wider() { move (-1); }

    // Calls line (tick, strength): 0 = a step, 1 = a beat, 2 = a bar, 3 = four bars. Never closer than a few pixels.
    template <typename F>
    void lines (Tick from, Tick to, Tick bar, double ppt, F&& line) const
    {
        double s = std::max (1.0, step (bar, ppt));
        while (s * ppt < 5) s *= 2;
        const auto strength = [bar] (Tick t) { return t % (bar * 4) == 0 ? 3 : t % bar == 0 ? 2 : t % kPpq == 0 ? 1 : 0; };
        for (auto n = (juce::int64) std::floor ((double) from / s); (double) n * s <= (double) to; ++n)
            if (const auto t = (Tick) std::llround ((double) n * s); t >= from) line (t, strength (t));
        // bars are always shown, whatever the steps
        Tick b = bar;
        while ((double) b * ppt < 9) b *= 4;
        if (std::abs (std::remainder ((double) b, s)) > 0.5)
            for (Tick t = (from + b - 1) / b * b; t <= to; t += b) line (t, strength (t));
    }

    juce::String toString() const;
    void fromString (const juce::String&);

    void addTo (juce::PopupMenu&, int firstId) const;
    bool choose (int id, int firstId);      // false when the id is not one of these, or wants a number typed
    static constexpr int kMenuIds = 60, kCustomId = 50;
    bool key (const juce::KeyPress&, Tick bar, double ppt);      // Ctrl+1 narrower, 2 wider, 3 triplets, 4 snap, 5 fixed or adaptive

private:
    void move (int by);
};
}
