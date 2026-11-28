// Loading a VST3's file on Windows, as far as its factory.
#include "Host/FactoryScan.h"
#include <windows.h>
#include <pluginterfaces/base/ipluginbase.h>

namespace lb
{
bool canOpenVst3Factory() { return true; }

Steinberg::IPluginFactory* openVst3Factory (const juce::File& file)
{
    using namespace Steinberg;
    juce::File binary = file;
    if (file.isDirectory()) binary = file.getChildFile ("Contents").getChildFile ("x86_64-win").getChildFile (file.getFileName());
    auto module = LoadLibraryExW (binary.getFullPathName().toWideCharPointer(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (module == nullptr) return nullptr;
    using Init = bool (*)();
    using Get = IPluginFactory*(PLUGIN_API*) ();
    if (auto init = reinterpret_cast<Init> (reinterpret_cast<void*> (GetProcAddress (module, "InitDll")))) init();
    auto get = reinterpret_cast<Get> (reinterpret_cast<void*> (GetProcAddress (module, "GetPluginFactory")));
    return get != nullptr ? get() : nullptr;
}
}
