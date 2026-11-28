// Draws a plug-in's window into a PNG, for looking at the Loopblade copies without a host: Shot <file.png> [width]
#include <juce_audio_processors/juce_audio_processors.h>
#include SHOT_HEADER

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2) return 1;
    auto p = std::make_unique<SHOT_PROC>();
    p->setPlayConfigDetails (2, 2, 48000, 512);
    p->prepareToPlay (48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> e (p->createEditor());
    if (e == nullptr) return 2;
    if (argc > 2 && e->isResizable()) e->setSize (juce::String (argv[2]).getIntValue(), e->getHeight() * juce::String (argv[2]).getIntValue() / std::max (1, e->getWidth()));
    juce::MessageManager::getInstance()->runDispatchLoopUntil (400);
    const auto img = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f);
    const juce::File f { juce::String (juce::CharPointer_UTF8 (argv[1])) };
    f.deleteFile();
    juce::FileOutputStream o (f);
    const bool ok = o.openedOk() && juce::PNGImageFormat().writeImageToStream (img, o);
    e.reset();
    p->releaseResources();
    return ok ? 0 : 3;
}
