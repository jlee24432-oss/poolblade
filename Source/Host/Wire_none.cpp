// Host/Wire.h with no system behind it: no wire is ever made, so no second process can be talked to.
#include "Host/Wire.h"

namespace lb::remote
{
Wire::~Wire() { close(); }
bool Wire::listen (const juce::String&) { return false; }
bool Wire::connect (const juce::String&, void*) { return false; }
bool Wire::accept (void*, int) { return false; }

void Wire::start (std::function<void (juce::MemoryBlock&&)> m, std::function<void()> l)
{
    message = std::move (m);
    lostCall = std::move (l);
    lost = true;
}

bool Wire::send (const juce::MemoryBlock&, int)
{
    const std::lock_guard l (writeLock);
    return false;
}

void Wire::close()
{
    if (thread.joinable()) thread.join();
    pipe = peer = stop = readEvent = writeEvent = nullptr;
}

bool Wire::transfer (bool, void*, juce::uint32, void*, juce::int64) { return false; }
void Wire::run() {}
}
