// Treats the finished VST3 the way a difficult host would. usage: HostTest path/to/SCRAPCAT.vst3
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
using namespace juce;

namespace
{
int failures = 0, passed = 0;
void check (bool ok, const String& what)
{
    ++(ok ? passed : failures);
    if (! ok) std::cout << "FAIL " << what << std::endl;
}
void pump (int ms)
{
    MessageManager::getInstance()->runDispatchLoopUntil (ms);
}

struct Transport : AudioPlayHead
{
    double ppq = 0, bpm = 128;
    bool playing = true, giveNothing = false;
    Optional<PositionInfo> getPosition() const override
    {
        if (giveNothing) return {};
        PositionInfo p;
        p.setBpm (bpm);
        p.setPpqPosition (ppq);
        p.setIsPlaying (playing);
        return p;
    }
};

struct Host
{
    AudioPluginFormatManager formats;
    PluginDescription description;
    Host() { formats.addDefaultFormats(); }
    bool scan (const File& f)
    {
        VST3PluginFormat vst3;
        OwnedArray<PluginDescription> found;
        vst3.findAllTypesForFile (found, f.getFullPathName());
        if (found.isEmpty()) return false;
        description = *found[0];
        return true;
    }
    std::unique_ptr<AudioPluginInstance> open (double rate = 48000, int block = 512)
    {
        String error;
        auto p = formats.createPluginInstance (description, rate, block, error);
        if (p == nullptr) std::cout << error << std::endl;
        return p;
    }
};

bool process (AudioPluginInstance& p, Transport& t, int block, int blocks, double rate, Random& rnd, bool notes, float* peak = nullptr)
{
    AudioBuffer<float> b (jmax (2, p.getTotalNumOutputChannels()), block);
    MidiBuffer m;
    bool ok = true;
    for (int i = 0; i < blocks; ++i)
    {
        m.clear();
        if (notes && rnd.nextInt (4) == 0)
            m.addEvent (rnd.nextBool() ? MidiMessage::noteOn (1 + rnd.nextInt (16), rnd.nextInt (128), rnd.nextFloat()) : MidiMessage::noteOff (1, rnd.nextInt (128)),
                        rnd.nextInt (block));
        if (notes && rnd.nextInt (9) == 0) m.addEvent (MidiMessage::controllerEvent (1, rnd.nextInt (128), rnd.nextInt (128)), rnd.nextInt (block));
        if (notes && rnd.nextInt (50) == 0) m.addEvent (MidiMessage::pitchWheel (1, rnd.nextInt (16384)), 0);
        b.clear();
        p.processBlock (b, m);
        for (int c = 0; c < b.getNumChannels(); ++c)
            for (int k = 0; k < block; ++k)
            {
                const float x = b.getSample (c, k);
                ok = ok && std::isfinite (x) && std::abs (x) <= 1.0f;
                if (peak != nullptr) *peak = jmax (*peak, std::abs (x));
            }
        for (const auto e : m) ok = ok && e.samplePosition >= 0 && e.samplePosition < block;      // events must stay inside the block
        if (t.playing) t.ppq += block * t.bpm / 60 / rate;
    }
    return ok;
}
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    if (argc < 2) return 1;
    Host host;
    check (host.scan (File { String (CharPointer_UTF8 (argv[1])) }), "scans");
    if (failures) return 1;
    std::cout << "   " << host.description.name << " " << host.description.version << " by " << host.description.manufacturerName << ", " << host.description.category << std::endl;
    Random rnd (77);

    // ---- parameters
    auto p = host.open();
    check (p != nullptr, "opens");
    if (p == nullptr) return 1;
    Transport transport;
    p->setPlayHead (&transport);
    p->enableAllBuses();
    p->prepareToPlay (48000, 512);
    std::set<String> names;
    int named = 0;
    for (auto* x : p->getParameters())
    {
        if (! x->isAutomatable()) continue;
        const auto n = x->getName (64);
        if (n.startsWith ("MIDI CC")) continue;
        ++named;
        check (n.isNotEmpty() && names.insert (n).second, "parameter name is unique: " + n);
        const float def = x->getDefaultValue();
        check (def >= 0 && def <= 1, n + " default in range");
        for (float v : { 0.0f, 0.37f, 1.0f })
        {
            x->setValue (v);
            check (x->getValue() >= 0 && x->getValue() <= 1 && x->getText (x->getValue(), 64).isNotEmpty(), n + " reads back with text");
        }
        x->setValue (def);
    }
    std::cout << "   " << named << " parameters" << std::endl;
    check (process (*p, transport, 512, 50, 48000, rnd, true), "plays");

    // ---- block sizes and rates, including sizes smaller than it was prepared for
    for (double rate : { 22050.0, 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
        for (int block : { 32, 64, 441, 1024, 4096 })
        {
            p->releaseResources();
            p->prepareToPlay (rate, block);
            check (process (*p, transport, block, 12, rate, rnd, true) && process (*p, transport, jmax (1, block / 3), 12, rate, rnd, true),
                   String (rate, 0) + " Hz, blocks of " + String (block));
        }
    p->prepareToPlay (48000, 512);
    p->prepareToPlay (48000, 512);      // twice in a row
    transport.giveNothing = true;
    check (process (*p, transport, 512, 20, 48000, rnd, true), "a host without transport information");
    transport.giveNothing = false;
    transport.ppq = -8;
    check (process (*p, transport, 512, 60, 48000, rnd, true), "negative song positions (count-in)");
    for (double bpm : { 1.0, 20.0, 999.0 })
    {
        transport.bpm = bpm;
        check (process (*p, transport, 512, 20, 48000, rnd, true), "tempo " + String (bpm));
    }
    transport.bpm = 128;
    for (int i = 0; i < 40; ++i)
    {
        transport.ppq = rnd.nextInt (500);
        transport.playing = rnd.nextBool();
        check (process (*p, transport, 256, 3, 48000, rnd, true), "the song position jumping about");
    }
    transport.playing = true;
    p->setNonRealtime (true);
    check (process (*p, transport, 512, 50, 48000, rnd, true), "offline rendering");
    p->setNonRealtime (false);

    // ---- fuzzing every parameter while playing
    for (int i = 0; i < 400; ++i)
    {
        for (int k = 0; k < 4; ++k) p->getParameters()[rnd.nextInt (p->getParameters().size())]->setValue (rnd.nextFloat());
        check (process (*p, transport, 128, 2, 48000, rnd, true), "parameter fuzzing");
    }

    // ---- silence: no input, transport stopped, must go quiet
    transport.playing = false;
    for (auto* x : p->getParameters()) x->setValue (x->getDefaultValue());
    {
        AudioBuffer<float> b (jmax (2, p->getTotalNumOutputChannels()), 512);
        MidiBuffer m;
        for (int c = 1; c <= 16; ++c) m.addEvent (MidiMessage::allNotesOff (c), 0);
        p->processBlock (b, m);
        float peak = 0;
        process (*p, transport, 512, 1400, 48000, rnd, false);
        process (*p, transport, 512, 20, 48000, rnd, false, &peak);
        check (peak < 0.0005f, "all notes off goes quiet, peak " + String (peak, 5));
    }

    // ---- state
    for (int i = 0; i < 60; ++i)
    {
        for (auto* x : p->getParameters())
            if (rnd.nextInt (3) == 0) x->setValue (rnd.nextFloat());
        MemoryBlock state;
        p->getStateInformation (state);
        auto q = i % 20 == 0 ? host.open() : nullptr;
        auto* target = q != nullptr ? q.get() : p.get();
        target->setStateInformation (state.getData(), (int) state.getSize());
        MemoryBlock again;
        target->getStateInformation (again);
        check (state.getSize() > 100 && again.getSize() > 100, "state round trip");
        if (i % 5 == 0)      // and damaged
        {
            for (int k = 0; k < 60; ++k) ((char*) state.getData())[(size_t) rnd.nextInt ((int) state.getSize())] = (char) rnd.nextInt (256);
            p->setStateInformation (state.getData(), (int) state.getSize());
        }
        check (process (*p, transport, 256, 3, 48000, rnd, true), "playing after a state change");
    }

    // ---- the editor, with audio running on another thread
    {
        struct Audio : Thread
        {
            AudioPluginInstance& p;
            Transport& t;
            std::atomic<bool> ok { true };
            Audio (AudioPluginInstance& x, Transport& y) : Thread ("audio"), p (x), t (y) {}
            void run() override
            {
                Random r (9);
                while (! threadShouldExit())
                {
                    if (! process (p, t, 256, 1, 48000, r, true)) ok = false;
                    Thread::sleep (2);
                }
            }
        } audio (*p, transport);
        transport.playing = true;
        audio.startThread();
        for (int i = 0; i < 15; ++i)
        {
            std::unique_ptr<AudioProcessorEditor> e (p->createEditorIfNeeded());
            check (e != nullptr && e->getWidth() > 100, "editor opens");
            if (e == nullptr) break;
            e->addToDesktop (ComponentPeer::windowIsTemporary);
            e->setVisible (true);
            pump (i == 0 ? 1500 : 120);
            if (i % 4 == 1) e->setSize (900, 585);
            MemoryBlock state;
            p->getStateInformation (state);
            p->setStateInformation (state.getData(), (int) state.getSize());
            pump (60);
        }
        audio.stopThread (3000);
        check (audio.ok, "audio stayed clean while the window opened and closed");
    }

    // ---- many instances
    {
        std::vector<std::unique_ptr<AudioPluginInstance>> many;
        const double t0 = Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 16; ++i)
        {
            many.push_back (host.open());
            check (many.back() != nullptr, "instance " + String (i));
            if (many.back() == nullptr) break;
            many.back()->setPlayHead (&transport);
            many.back()->prepareToPlay (48000, 256);
        }
        std::cout << "   sixteen instances opened in " << String (Time::getMillisecondCounterHiRes() - t0, 0) << " ms" << std::endl;
        for (int round = 0; round < 30; ++round)
            for (auto& m : many) check (process (*m, transport, 256, 1, 48000, rnd, true), "instances together");
        while (! many.empty()) many.erase (many.begin() + rnd.nextInt ((int) many.size()));
    }
    p->setPlayHead (nullptr);
    p.reset();
    pump (200);
    std::cout << (failures ? "FAILED " : "ALL PASSED ") << passed << " passed, " << failures << " failed" << std::endl;
    return failures;
}
