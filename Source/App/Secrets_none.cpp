// App/Secrets.h with no system behind it: nothing is kept, so a key has to be typed again each time. Never a file of
// our own: a secret belongs in the system's keeping or nowhere.
#include "App/Secrets.h"

namespace lb::secrets
{
bool store (const juce::String&, const juce::String&) { return false; }
juce::String read (const juce::String&) { return {}; }
bool forget (const juce::String&) { return false; }
}
