// Host/Loopback.h with no system behind it: what the computer is playing cannot be heard, and start says so.
#include "Host/Loopback.h"

namespace lb
{
Loopback::~Loopback() { stop(); }

juce::String Loopback::error() const
{
    const std::lock_guard l (lock);
    return problem;
}

juce::String Loopback::start()
{
    const std::lock_guard l (lock);
    problem = "Hearing what the computer plays is not on this system yet.";
    started = -1;
    return problem;
}

void Loopback::stop()
{
    quit = true;
    if (thread.joinable()) thread.join();
    on = false;
}

void Loopback::run() {}
}
