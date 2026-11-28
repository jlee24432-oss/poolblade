#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

namespace Steinberg
{
class IPluginFactory;
}

namespace lb
{
std::vector<juce::PluginDescription> readFactory (const juce::File& vst3);
// Loads the plug-in's file as the system does and asks it for its factory; null when it cannot. The file stays loaded.
// The system's own: FactoryScan_win.cpp.
Steinberg::IPluginFactory* openVst3Factory (const juce::File& vst3);
bool canOpenVst3Factory();      // false where no system's own file does it: the scan then loads the plug-in whole instead
}
