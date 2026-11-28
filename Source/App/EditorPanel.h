// What is inside a plug-in's window: its own editor, under a bar with presets, bypass, automate and learn.
// Used in the program itself, and in a plug-in's own process, so it knows nothing about songs.
#pragma once
#include "App/Theme.h"
#include "Host/PluginDevice.h"

namespace lb
{
struct EditorActions
{
    std::function<void()> automate, learn;
    std::function<void (bool)> bypass;
    std::function<std::vector<juce::File>()> presets;
    std::function<juce::File()> presetFolder;      // where new ones go
    std::function<void (const juce::String&)> say;
    std::function<void (bool)> pin;      // kept above every other window, Loopblade's or not
    bool pinned = false;
};

class EditorPanel final : public juce::Component
{
public:
    EditorPanel (PluginDevice&, EditorActions);
    ~EditorPanel() override;
    void setStatus (const juce::String& automateText, bool canAutomate, bool bypassed);
    void resized() override;
    void childBoundsChanged (juce::Component*) override;
    void paint (juce::Graphics& g) override { g.fillAll (col::themed (0xff0a0e13)); }

private:
    static constexpr int kBar = 32;
    void showPresets();
    void savePreset();
    PluginDevice& plugin;
    EditorActions actions;
    juce::TextButton automateButton { "Move a control, then automate it here" }, learnButton { "MIDI learn" }, presetButton { "Presets" }, bypassButton { "Bypass" },
        pinButton { "Pin" };
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    std::unique_ptr<juce::Component> generic;
    std::unique_ptr<juce::FileChooser> chooser;
};
}
