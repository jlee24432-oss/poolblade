#pragma once
#include <algorithm>
#include <cmath>

// Stereo-linked output limiter with no latency. It drops the gain at once, holds it over
// the next low cycle, then lets go slowly: a loud passage is turned down, not squared off.
class Limiter
{
public:
    static constexpr float kCeiling = 0.97f;

    void prepare (double sampleRate)
    {
        hold = std::max (1, (int) (sampleRate * 0.03));
        release = 1.0f - (float) std::exp (-1.0 / (sampleRate * 0.15));
        gain = 1;
        held = 0;
    }

    void process (float& l, float& r)
    {
        const float a = std::max (std::abs (l), std::abs (r));
        const float wanted = a > kCeiling ? kCeiling / a : 1.0f;
        if (wanted <= gain)
        {
            gain = wanted;
            held = hold;
        }
        else if (held > 0)
            --held;
        else
            gain += release * (1.0f - gain);
        // releasing may have risen past what this sample allows
        gain = std::min (gain, wanted);
        l *= gain;
        r *= gain;
    }

private:
    float gain = 1, release = 0.0002f;
    int hold = 1, held = 0;
};
