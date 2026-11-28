// A second-order filter; its settings are the usual ones from the audio EQ cookbook.
#pragma once
#include <algorithm>
#include <cmath>
#include <juce_core/juce_core.h>

namespace lb
{
struct ToneFilter
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    float run (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void clear() { z1 = z2 = 0; }
    void put (double p0, double p1, double p2, double q0, double q1, double q2)
    {
        b0 = (float) (p0 / q0);
        b1 = (float) (p1 / q0);
        b2 = (float) (p2 / q0);
        a1 = (float) (q1 / q0);
        a2 = (float) (q2 / q0);
    }
    static double w (double hz, double rate) { return juce::MathConstants<double>::twoPi * std::min (hz, rate * 0.45) / rate; }
    void high (double hz, double q, double rate)
    {
        const double c = std::cos (w (hz, rate)), al = std::sin (w (hz, rate)) / (2 * q);
        put ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    // gentle: turns what is far below it by a quarter of a round at most, so that it can be mixed with the sound itself
    void high1 (double hz, double rate)
    {
        const double k = std::tan (w (hz, rate) / 2);
        put (1, -1, 0, 1 + k, k - 1, 0);
    }
    void low (double hz, double q, double rate)
    {
        const double c = std::cos (w (hz, rate)), al = std::sin (w (hz, rate)) / (2 * q);
        put ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void peak (double hz, double q, double db, double rate)
    {
        const double a = std::pow (10.0, db / 40), c = std::cos (w (hz, rate)), al = std::sin (w (hz, rate)) / (2 * q);
        put (1 + al * a, -2 * c, 1 - al * a, 1 + al / a, -2 * c, 1 - al / a);
    }
    void shelf (double hz, double db, bool top, double rate)
    {
        const double a = std::pow (10.0, db / 40), c = std::cos (w (hz, rate)) * (top ? -1 : 1), s = 2 * std::sqrt (a) * std::sin (w (hz, rate)) / std::sqrt (2.0);
        const double p0 = a * ((a + 1) - (a - 1) * c + s), p1 = 2 * a * ((a - 1) - (a + 1) * c), p2 = a * ((a + 1) - (a - 1) * c - s);
        const double q0 = (a + 1) + (a - 1) * c + s, q1 = -2 * ((a - 1) + (a + 1) * c), q2 = (a + 1) + (a - 1) * c - s;
        put (p0, top ? -p1 : p1, p2, q0, top ? -q1 : q1, q2);
    }
};
}
