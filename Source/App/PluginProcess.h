// The other side of Host/Remote.h: this program, started with --plugin-host, holding one plug-in.
#pragma once
#include <juce_core/juce_core.h>

namespace lb
{
// True when the command line asked for it. The caller then only has to run its message loop: the process ends itself.
bool startPluginProcessIfAsked (const juce::StringArray& args);
}
