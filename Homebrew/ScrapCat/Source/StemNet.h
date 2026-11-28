#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// Splits music into drums, bass, other and vocals with the Demucs v4 model (MIT licence), running entirely on this computer.
struct StemNet
{
    static constexpr int kSegment = 343980, kRate = 44100;      // 7.8 s
    enum
    {
        drums,
        bass,
        other,
        vocals,
        kStems
    };
    StemNet();
    ~StemNet();
    static bool supported();      // needs AVX2 + FMA
    bool load (const std::string& utf8Path, std::string& error);
    bool loaded() const;
    // left/right at 44.1 kHz; out[stem * 2 + channel]. progress returns false to cancel.
    bool separate (const float* l, const float* r, int n, std::vector<float> (&out)[8], int threads, const std::function<bool (float)>& progress);
    struct Impl;
    std::unique_ptr<Impl> p;
};
