// The key of a whole song, by ear.
#pragma once
#include "Engine/Assets.h"
#include <array>

namespace lb
{
constexpr int kKeyBands = 3;                                              // bass, middle, high
using KeyFeel = std::array<float, 12 * kKeyBands>;                        // how much of each note, band by band; each band adds up to one
KeyFeel keyFeel (const AudioAsset&, double from = 0, double to = 0, float* tuning = nullptr);      // slow
struct HeardKey
{
    int key = -1, second = -1;
    bool minor = false, secondMinor = false;
    float sure = 0;      // 0..1
};
HeardKey keyFrom (const KeyFeel&);
HeardKey hearKey (const AudioAsset&);
}