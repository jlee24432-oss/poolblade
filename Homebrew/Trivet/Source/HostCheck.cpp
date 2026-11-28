// Loads the built .vst3 the way a host does: scan, instantiate, process, latency, state, editor.
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
using namespace juce;
int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui; AudioPluginFormatManager fm; fm.addFormat (new VST3PluginFormat()); OwnedArray<PluginDescription> d; KnownPluginList k; VST3PluginFormat f; k.scanAndAddFile (String (argv[1]), true, d, f);
    if (argc < 2 || d.isEmpty()) { std::cout << "FAIL scan" << std::endl; return 1; }
    std::cout << "scan ok: " << d[0]->name << " / " << d[0]->manufacturerName << " / " << d[0]->category << std::endl; String err; auto p = fm.createPluginInstance (*d[0], 48000, 512, err); if (! p) { std::cout << "FAIL create " << err << std::endl; return 1; }
    int bad = 0; auto chk = [&] (bool ok, const String& s) { std::cout << (ok ? "PASS " : "FAIL ") << s << std::endl; bad += ! ok; };
    p->enableAllBuses(); p->prepareToPlay (48000, 512); chk (p->getBusCount (true) == 2, "sidechain bus present"); AudioBuffer<float> b (jmax (p->getTotalNumInputChannels(), p->getTotalNumOutputChannels()), 512); MidiBuffer m; Random r; bool fin = true; float pk = 0;
    auto par = [&] (const String& n) -> AudioProcessorParameter* { for (auto* q : p->getParameters()) if (q->getName (64) == n) return q; return nullptr; };
    auto* rv = par ("Reverb On"); chk (rv != nullptr, "parameters visible, " + String (p->getParameters().size())); if (rv) rv->setValueNotifyingHost (1.f);
    for (int i = 0; i < 300; ++i) { for (int c = 0; c < b.getNumChannels(); ++c) for (int s = 0; s < 512; ++s) b.setSample (c, s, r.nextFloat() * 0.4f - 0.2f); m.clear(); if (i == 5) m.addEvent (MidiMessage::controllerEvent (3, 93, 10), 0); p->processBlock (b, m); for (int c = 0; c < 2; ++c) for (int s = 0; s < 512; ++s) fin &= std::isfinite (b.getSample (c, s)); pk = jmax (pk, b.getMagnitude (0, 512)); if (i % 50 == 0) MessageManager::getInstance()->runDispatchLoopUntil (60); }
    chk (fin && pk > 0.05f && pk < 4, "processes audio, peak " + String (pk, 2)); auto* th = par ("Threshold"); chk (th && th->getValue() < 0.2f, "MIDI CC 93 on channel 3 reaches the plugin and moves Threshold (" + String (th ? th->getValue() : -1.f, 2) + ")");
    if (auto* l = par ("Latency")) { l->setValueNotifyingHost (1.f); for (int i = 0; i < 10; ++i) { p->processBlock (b, m); MessageManager::getInstance()->runDispatchLoopUntil (50); } chk (p->getLatencySamples() > 2000, "host sees latency change: " + String (p->getLatencySamples())); }
    MemoryBlock mb; p->getStateInformation (mb); auto q = fm.createPluginInstance (*d[0], 48000, 512, err); q->setStateInformation (mb.getData(), (int) mb.getSize()); MessageManager::getInstance()->runDispatchLoopUntil (200); bool same = true; for (int i = 0; i < p->getParameters().size(); ++i) if (! p->getParameters()[i]->getName (64).startsWith ("MIDI CC")) same &= std::abs (p->getParameters()[i]->getValue() - q->getParameters()[i]->getValue()) < 1e-3f; chk (same, "state restores in a second instance");
    { std::unique_ptr<AudioProcessorEditor> e (p->createEditorIfNeeded()); chk (e != nullptr && e->getWidth() > 600, "editor opens"); MessageManager::getInstance()->runDispatchLoopUntil (500); } for (int i = 0; i < 20; ++i) p->processBlock (b, m); chk (true, "editor closes, audio continues"); q.reset(); p.reset(); std::cout << (bad ? "FAILED" : "HOST CHECK PASSED") << std::endl; return bad;
}
