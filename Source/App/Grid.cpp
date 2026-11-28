#include "App/Grid.h"

namespace lb
{
namespace
{
constexpr double kWant[Grid::kAdaptive] = { 110, 72, 44, 26, 14 };      // pixels between lines, at least
}

double Grid::fixedStep (int i, Tick bar)
{
    switch (juce::jlimit (0, kFixed - 1, i))
    {
        case 0: return (double) bar * 8;
        case 1: return (double) bar * 4;
        case 2: return (double) bar * 2;
        case 3: return (double) bar;
        default: return (double) kPpq * 2 / (double) (1 << (juce::jlimit (4, kFixed - 1, i) - 4));
    }
}

juce::String Grid::fixedName (int i)
{
    static const char* const names[] = { "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64", "1/128", "1/256" };
    return names[juce::jlimit (0, kFixed - 1, i)];
}

juce::String Grid::adaptiveName (int d)
{
    static const char* const names[] = { "Widest", "Wide", "Medium", "Narrow", "Narrowest" };
    return names[juce::jlimit (0, kAdaptive - 1, d)];
}

double Grid::step (Tick bar, double ppt) const
{
    if (kind == Kind::custom) return std::max (1.0, (double) bar / juce::jlimit (1, 256, divisions));
    double s = fixedStep (step_, bar);
    if (kind == Kind::adaptive)
    {
        // the smallest step whose lines are far enough apart
        int i = 0;
        while (i + 1 < kFixed - 1 && fixedStep (i + 1, bar) * ppt >= kWant[juce::jlimit (0, kAdaptive - 1, density)]) ++i;
        s = fixedStep (i, bar);
    }
    if (triplet && s < (double) bar) s = s * 2 / 3;
    return std::max (1.0, s);
}

juce::String Grid::name (Tick bar, double ppt) const
{
    if (! snapping) return "Off";
    if (kind == Kind::custom) return juce::String (divisions) + " to a bar";
    const double s = step (bar, ppt), plain = triplet && s < (double) bar ? s * 1.5 : s;
    for (int i = 0; i < kFixed; ++i)
        if (std::abs (fixedStep (i, bar) - plain) < 0.5) return fixedName (i) + (triplet && s < (double) bar ? "T" : "");
    return juce::String (s, 0);
}

Tick Grid::floorTo (Tick t, Tick bar, double ppt) const
{
    if (! snapping) return t;
    const double s = step (bar, ppt);
    return (Tick) std::llround (std::floor (((double) t + 0.5) / s) * s);
}

Tick Grid::roundTo (Tick t, Tick bar, double ppt) const
{
    if (! snapping) return t;
    const double s = step (bar, ppt);
    return (Tick) std::llround (std::round ((double) t / s) * s);
}

void Grid::move (int by)
{
    if (kind == Kind::adaptive) density = juce::jlimit (0, kAdaptive - 1, density + by);
    if (kind == Kind::fixed) step_ = juce::jlimit (0, kFixed - 1, step_ + by);
    if (kind == Kind::custom) divisions = juce::jlimit (1, 256, divisions + by);
}

juce::String Grid::toString() const
{
    return juce::String ((int) kind) + " " + juce::String (density) + " " + juce::String (step_) + " " + juce::String (divisions) + " " + juce::String ((int) triplet) + " " +
           juce::String ((int) snapping);
}

void Grid::fromString (const juce::String& s)
{
    const auto w = juce::StringArray::fromTokens (s, " ", "");
    if (w.size() != 6) return;
    kind = (Kind) juce::jlimit (0, 2, w[0].getIntValue());
    density = juce::jlimit (0, kAdaptive - 1, w[1].getIntValue());
    step_ = juce::jlimit (0, kFixed - 1, w[2].getIntValue());
    divisions = juce::jlimit (1, 256, w[3].getIntValue());
    triplet = w[4] == "1";
    snapping = w[5] != "0";
}

void Grid::addTo (juce::PopupMenu& m, int first) const
{
    juce::PopupMenu ad, fx;
    for (int i = 0; i < kAdaptive; ++i) ad.addItem (first + i, adaptiveName (i), true, kind == Kind::adaptive && density == i);
    for (int i = 0; i < kFixed; ++i) fx.addItem (first + 10 + i, fixedName (i), true, kind == Kind::fixed && step_ == i);
    m.addSubMenu ("Grid that follows the zoom", ad);
    m.addSubMenu ("Fixed grid", fx);
    m.addItem (first + kCustomId, "Any number to a bar...", true, kind == Kind::custom);
    m.addItem (first + 30, "Narrower (Ctrl+1)");
    m.addItem (first + 31, "Wider (Ctrl+2)");
    m.addItem (first + 32, "Triplets (Ctrl+3)", kind != Kind::custom, triplet && kind != Kind::custom);
    m.addItem (first + 33, "Snap to grid (Ctrl+4)", true, snapping);
}

bool Grid::choose (int id, int first)
{
    const int k = id - first;
    if (k < 0 || k >= kMenuIds || k == kCustomId) return false;
    if (k < kAdaptive)
    {
        kind = Kind::adaptive;
        density = k;
        snapping = true;
    }
    else if (k >= 10 && k < 10 + kFixed)
    {
        kind = Kind::fixed;
        step_ = k - 10;
        snapping = true;
    }
    else if (k == 30)
        narrower();
    else if (k == 31)
        wider();
    else if (k == 32)
        triplet = ! triplet;
    else if (k == 33)
        snapping = ! snapping;
    else
        return false;
    return true;
}

bool Grid::key (const juce::KeyPress& k, Tick bar, double ppt)
{
    if (! k.getModifiers().isCtrlDown() || k.getModifiers().isAltDown()) return false;
    switch (k.getKeyCode())
    {
        case '1': narrower(); return true;
        case '2': wider(); return true;
        case '3': triplet = ! triplet; return true;
        case '4': snapping = ! snapping; return true;
        case '5':
            if (kind == Kind::adaptive)
            {
                // stays at what it is now
                const double s = step (bar, ppt), plain = triplet && s < (double) bar ? s * 1.5 : s;
                for (int i = 0; i < kFixed; ++i)
                    if (std::abs (fixedStep (i, bar) - plain) < 0.5) step_ = i;
                kind = Kind::fixed;
            }
            else
                kind = Kind::adaptive;
            return true;
        default: return false;
    }
}
}
