// What Perf asks the system, with no system behind it: time counts from when the program's code was loaded, and
// memory is not known.
#include "App/Perf.h"

namespace lb::perf
{
namespace
{
const double loadedAt = juce::Time::getMillisecondCounterHiRes();
}

double sinceProcessStart() { return (juce::Time::getMillisecondCounterHiRes() - loadedAt) / 1000.0; }
juce::int64 memoryOf (juce::uint32) { return 0; }
}
