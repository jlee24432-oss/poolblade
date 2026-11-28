// App/PluginProcess.h with no system behind it: this program is never a plug-in's own process.
#include "App/PluginProcess.h"

namespace lb
{
bool startPluginProcessIfAsked (const juce::StringArray&) { return false; }
}
