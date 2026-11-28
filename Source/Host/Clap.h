// CLAP plug-ins, as JUCE plug-in instances, so that everything else treats them like VST3.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace lb
{
class ClapFormat final : public juce::AudioPluginFormat
{
public:
    static constexpr const char* kName = "CLAP";
    juce::String getName() const override { return kName; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String& file) override;
    bool fileMightContainThisPluginType (const juce::String& file) override { return juce::File::createFileWithoutCheckingPath (file).hasFileExtension ("clap"); }
    juce::String getNameOfPluginFromIdentifier (const juce::String& file) override { return juce::File (file).getFileNameWithoutExtension(); }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription& d) override { return juce::File (d.fileOrIdentifier).exists(); }
    bool canScanForPlugins() const override { return true; }
    bool isTrivialToScan() const override { return false; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override;

private:
    void createPluginInstance (const juce::PluginDescription&, double rate, int block, PluginCreationCallback) override;
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }
};
}
