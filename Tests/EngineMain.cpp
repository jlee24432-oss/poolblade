#include "Check.h"
#include <juce_events/juce_events.h>

namespace lbtest
{
std::vector<Test>& tests()
{
    static std::vector<Test> t;
    return t;
}
void fail (const char* file, int line, const juce::String& what)
{
    if (++failures < 200) std::printf ("    FAILED %s:%d  %s\n", juce::File (file).getFileName().toRawUTF8(), line, what.toRawUTF8());
}
}

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juce;
    juce::FloatVectorOperations::disableDenormalisedNumberSupport (false);
    const juce::String filter = argc > 1 ? argv[1] : "";
    int ran = 0;
    for (auto& t : lbtest::tests())
    {
        if (filter.isNotEmpty() && ! juce::String (t.name).containsIgnoreCase (filter)) continue;
        const int before = lbtest::failures;
        const auto began = juce::Time::getMillisecondCounterHiRes();
        std::printf ("%-58s", t.name);
        std::fflush (stdout);
        t.run();
        std::printf (" %s %6.0f ms\n", lbtest::failures == before ? "ok  " : "FAIL", juce::Time::getMillisecondCounterHiRes() - began);
        ++ran;
    }
    std::printf ("%d tests, %d checks, %d failures\n", ran, lbtest::checks, lbtest::failures);
    return lbtest::failures == 0 ? 0 : 1;
}
