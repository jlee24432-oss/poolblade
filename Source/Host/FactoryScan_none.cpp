// Loading a VST3's file with no system behind it: it cannot be, so the scan loads the plug-in whole, through JUCE.
#include "Host/FactoryScan.h"

namespace lb
{
bool canOpenVst3Factory() { return false; }
Steinberg::IPluginFactory* openVst3Factory (const juce::File&) { return nullptr; }
}
