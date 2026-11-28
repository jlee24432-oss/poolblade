// Any plug-in with a control for the key whose values say notes.
#include "App/Studio.h"
#include "Engine/Tune.h"

namespace lb
{
bool keyToPlugin (juce::AudioProcessor& p, int k, bool minor)
{
    const auto choices = [] (juce::AudioProcessorParameter& x)
    {
        juce::StringArray a;
        const int n = juce::jlimit (2, 64, x.getNumSteps());
        for (int i = 0; i < n; ++i) a.add (x.getText ((float) i / (float) (n - 1), 32));
        return a;
    };
    const auto named = [&p] (std::initializer_list<const char*> names) -> juce::AudioProcessorParameter*
    {
        for (auto* n : names)
            for (auto* x : p.getParameters())
                if (x->getName (40).trim().equalsIgnoreCase (n)) return x;
        return nullptr;
    };
    auto* kp = named ({ "Key", "Root", "Root Note", "Key Root", "Scale Root", "Key Note", "Tonic" });
    if (kp == nullptr || ! kp->isAutomatable() || kp->getNumSteps() > 64) return false;
    const auto keys = choices (*kp);
    const int at = sayKey (keys, k);
    if (at < 0) return false;
    kp->setValueNotifyingHost ((float) at / (float) (keys.size() - 1));
    if (auto* sp = named ({ "Scale", "Scale Type", "Key Scale", "Mode" }); sp != nullptr && sp->getNumSteps() <= 64)
    {
        const auto scales = choices (*sp);
        if (const int s = sayScale (scales, minor); s >= 0) sp->setValueNotifyingHost ((float) s / (float) (scales.size() - 1));
    }
    return true;
}
}
