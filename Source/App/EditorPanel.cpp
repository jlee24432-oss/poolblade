#include "App/EditorPanel.h"

namespace lb
{
EditorPanel::EditorPanel (PluginDevice& p, EditorActions a) : plugin (p), actions (std::move (a))
{
    for (auto* b : { &automateButton, &learnButton, &presetButton, &bypassButton, &pinButton }) addAndMakeVisible (b);
    bypassButton.setClickingTogglesState (true);
    pinButton.setClickingTogglesState (true);
    pinButton.setToggleState (actions.pinned, juce::dontSendNotification);
    pinButton.setTooltip ("Pinned: this window stays above every other, even when another program is in front");
    pinButton.onClick = [this]
    {
        if (actions.pin) actions.pin (pinButton.getToggleState());
    };
    pinButton.setVisible (actions.pin != nullptr);
    automateButton.setEnabled (false);
    learnButton.setEnabled (false);
    automateButton.onClick = [this] { actions.automate(); };
    learnButton.onClick = [this] { actions.learn(); };
    bypassButton.onClick = [this] { actions.bypass (bypassButton.getToggleState()); };
    presetButton.onClick = [this] { showPresets(); };
    const bool ok = guarded ([&] { editor.reset (plugin.plugin().hasEditor() ? plugin.plugin().createEditorIfNeeded() : nullptr); });
    if (! ok) juce::ignoreUnused (editor.release());      // half-built by a crash: not safe to destroy
    if (! editor)
    {
        generic = std::make_unique<juce::GenericAudioProcessorEditor> (plugin.plugin());
        addAndMakeVisible (*generic);
        setSize (520, 560);
    }
    else
    {
        addAndMakeVisible (*editor);
        setSize (std::max (420, editor->getWidth()), editor->getHeight() + kBar);
    }
}

EditorPanel::~EditorPanel()
{
    if (editor)
    {
        auto* raw = editor.release();
        guarded ([raw] { delete raw; });
    }
}

void EditorPanel::setStatus (const juce::String& text, bool can, bool bypassed)
{
    automateButton.setEnabled (can);
    learnButton.setEnabled (can);
    if (automateButton.getButtonText() != text) automateButton.setButtonText (text);
    bypassButton.setToggleState (bypassed, juce::dontSendNotification);
}

void EditorPanel::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (kBar).reduced (4, 3);
    presetButton.setBounds (bar.removeFromLeft (84));
    bypassButton.setBounds (bar.removeFromLeft (74).withTrimmedLeft (4));
    if (pinButton.isVisible()) pinButton.setBounds (bar.removeFromLeft (54).withTrimmedLeft (4));
    learnButton.setBounds (bar.removeFromRight (90));
    automateButton.setBounds (bar.removeFromRight (std::min (240, bar.getWidth())).withTrimmedRight (4));
    if (editor)
        editor->setTopLeftPosition (std::max (0, (getWidth() - editor->getWidth()) / 2), kBar);
    else if (generic)
        generic->setBounds (r);
}

void EditorPanel::childBoundsChanged (juce::Component* c)
{
    if (editor && c == editor.get() && (getWidth() != std::max (420, editor->getWidth()) || getHeight() != editor->getHeight() + kBar))
        setSize (std::max (420, editor->getWidth()), editor->getHeight() + kBar);
}

void EditorPanel::showPresets()
{
    auto files = std::make_shared<std::vector<juce::File>> (actions.presets());
    juce::PopupMenu menu, programs;
    menu.addItem (1, "Save preset...");
    const int np = std::min (500, plugin.plugin().getNumPrograms());
    for (int i = 0; i < np && np > 1; ++i) programs.addItem (10000 + i, plugin.plugin().getProgramName (i), true, i == plugin.plugin().getCurrentProgram());
    if (np > 1) menu.addSubMenu ("Programs in the plug-in", programs);
    menu.addSeparator();
    for (size_t i = 0; i < files->size() && i < 500; ++i) menu.addItem (100 + (int) i, (*files)[i].getFileNameWithoutExtension());
    if (files->empty()) menu.addItem (-1, "No preset files for this plug-in yet", false, false);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetButton),
                        [safe = juce::Component::SafePointer<EditorPanel> (this), files] (int r)
                        {
                            if (safe == nullptr || r <= 0) return;
                            if (r >= 10000)
                                safe->plugin.plugin().setCurrentProgram (r - 10000);
                            else if (r >= 100)
                            {
                                if (! safe->plugin.loadPreset ((*files)[(size_t) (r - 100)])) safe->actions.say ("That preset could not be loaded");
                            }
                            else
                                safe->savePreset();
                        });
}

void EditorPanel::savePreset()
{
    const auto dir = actions.presetFolder();
    dir.createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Save preset", dir.getChildFile ("My preset.vstpreset"), "*.vstpreset");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode,
                          [this] (const juce::FileChooser& c)
                          {
                              const auto f = c.getResult();
                              if (f != juce::File() && ! plugin.savePreset (f.withFileExtension (".vstpreset"))) actions.say ("The preset could not be saved");
                          });
}
}
