// A trained network (an .onnx file), run by whatever the system has for that. The system's own: StemNet_win.cpp.
#pragma once
#include <juce_core/juce_core.h>
#include <cstdint>
#include <memory>
#include <vector>

namespace lb
{
// What is thrown when the system cannot load or run a network, in words for the user.
struct StemNetError
{
    juce::String text;
};

class StemNet
{
public:
    // gpu: tried first, with a piece of quiet sound; the processor does the work when that fails. answer: how many numbers
    // the network gives back for one input of inputShape.
    StemNet (const juce::File&, bool gpu, std::vector<int64_t> inputShape, size_t answer);
    ~StemNet();
    void run (const std::vector<float>& in, std::vector<float>& out);
    bool onGpu = false;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// Lives on the thread that uses networks, around all of them.
struct StemNetThread
{
    StemNetThread();
    ~StemNetThread();
    StemNetThread (const StemNetThread&) = delete;
    StemNetThread& operator= (const StemNetThread&) = delete;

private:
    bool mine = false;
};
}
