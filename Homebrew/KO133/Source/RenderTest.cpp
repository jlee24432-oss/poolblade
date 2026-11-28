// Offline smoke test for PUNCH-12: sequencer, song mode, MiniLab-style MIDI, CCs, punch FX, resampling, chop, state.
#include "PluginProcessor.h"

using namespace p12;

static int failures = 0;
static void check (bool ok, const char* what) { std::printf ("%s %s\n", ok ? "PASS" : "FAIL", what); if (! ok) ++failures; }

static int miniLabScreenTest()
{
    const std::vector<juce::uint8> hdr { 0x00, 0x20, 0x6B, 0x7F, 0x42, 0x04, 0x02, 0x60 };
    auto fullScreen = hdr; for (auto b : { 0x1F, 0x07, 0x01, 0x00, 0x00, 0x00, 0x00 }) fullScreen.push_back ((juce::uint8) b);
    auto param = hdr; for (auto b : { 0x1F, 0x08, 0x02, 74, 0x00 }) param.push_back ((juce::uint8) b);
    int test = 0;
    for (const char* portName : { "Minilab3 MIDI", "Minilab3 ALV" })
    {
        std::unique_ptr<juce::MidiOutput> out;
        for (auto& d : juce::MidiOutput::getAvailableDevices())
            if (d.name.equalsIgnoreCase (portName)) out = juce::MidiOutput::openDevice (d.identifier);
        std::printf ("open '%s': %s\n", portName, out != nullptr ? "OK" : "FAILED");
        for (int kind = 0; kind < 2; ++kind)
        {
            ++test;
            if (out == nullptr) continue;
            const juce::String l1 = "TEST " + juce::String (test);
            const juce::String l2 = juce::String (kind == 0 ? "FULL " : "PARAM ") + juce::String (portName).fromFirstOccurrenceOf (" ", false, false);
            std::vector<juce::uint8> m = kind == 0 ? fullScreen : param;
            m.push_back (0x01); for (auto c : l1) m.push_back ((juce::uint8) c); m.push_back (0x00);
            m.push_back (0x02); for (auto c : l2) m.push_back ((juce::uint8) c); m.push_back (0x00);
            std::printf ("sending %s / %s\n", l1.toRawUTF8(), l2.toRawUTF8());
            for (int i = 0; i < 12; ++i)
            {
                out->sendMessageNow (juce::MidiMessage::createSysExMessage (m.data(), (int) m.size()));
                juce::Thread::sleep (500);
            }
        }
    }
    return 0;
}

struct MonitorCb : juce::MidiInputCallback
{
    juce::String port;
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override
    {
        if (m.isActiveSense() || m.isMidiClock()) return;
        std::printf ("%s | %-22s | %s\n", juce::Time::getCurrentTime().formatted ("%H:%M:%S").toRawUTF8(),
                     port.toRawUTF8(), m.getDescription().toRawUTF8());
        std::fflush (stdout);
    }
};

static int midiMonitor (int seconds)
{
    std::vector<std::unique_ptr<juce::MidiInput>> ins;
    std::vector<std::unique_ptr<MonitorCb>> cbs;
    for (auto& d : juce::MidiInput::getAvailableDevices())
    {
        auto cb = std::make_unique<MonitorCb>();
        cb->port = d.name;
        auto in = juce::MidiInput::openDevice (d.identifier, cb.get());
        std::printf ("listen '%s': %s\n", d.name.toRawUTF8(), in != nullptr ? "OK" : "FAILED (port busy?)");
        if (in != nullptr) { in->start(); ins.push_back (std::move (in)); cbs.push_back (std::move (cb)); }
    }
    std::fflush (stdout);
    juce::Thread::sleep (seconds * 1000);
    for (auto& in : ins) in->stop();
    std::printf ("done\n");
    return 0;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 2 && juce::String (argv[1]) == "--monitor") return midiMonitor (juce::String (argv[2]).getIntValue());
    if (argc > 1 && juce::String (argv[1]) == "--minilab") return miniLabScreenTest();
    Punch12Processor proc;
    const double sr = 44100.0; const int bs = 512;
    proc.setPlayConfigDetails (0, 2, sr, bs);
    proc.prepareToPlay (sr, bs);

    const int total = (int) (sr * 16);
    juce::AudioBuffer<float> out (2, total), blk (2, bs);
    juce::MidiBuffer midi;
    proc.internalPlay = true;
    proc.resetInternal = true;

    // song: scene 1 = A pattern 1, scene 2 = A pattern 2 (2 bars, only snares)
    {
        const juce::SpinLock::ScopedLockType sl (proc.lock);
        auto& P = proc.proj();
        auto& p2 = P.pat[0][1];
        p2.bars = 2;
        for (int s = 0; s < 32; s += 2) p2.insert ({ s * kTicksPer16, kTicksPer16, 0.8f, 1, 0 });
        P.scene[1][0] = 1;
        P.songLen = 2; P.song[0] = 0; P.song[1] = 1;
    }

    int nanCount = 0, midiOutNotes = 0;
    bool sawSongPos1 = false;
    int ccPad = -1;
    for (int pos = 0; pos < total; pos += bs)
    {
        const double t = pos / sr;
        midi.clear();
        if (t >= 2.0 && t < 2.02) proc.songMode = true;
        if (proc.songPos.load() == 1) sawSongPos1 = true;
        // MiniLab pads (ch10) at 8..9 s, group select pad 14 (note 49 -> group B)
        if (t >= 8.0 && t < 9.0)
        {
            static int last = -1;
            const int idx = (int) ((t - 8.0) * 12.0);
            if (idx != last) { midi.addEvent (juce::MidiMessage::noteOn (10, 36 + idx % 12, (juce::uint8) 100), 0); last = idx; }
        }
        if (t >= 9.0 && t < 9.02) midi.addEvent (juce::MidiMessage::noteOn (10, 49, (juce::uint8) 100), 0);
        if (t >= 9.1 && t < 9.12) midi.addEvent (juce::MidiMessage::controllerEvent (1, 74, 20), 0); // knob 1 -> LEVEL of selected pad
        // punch fx via MiniLab pads with pressure
        if (t >= 10.0 && t < 10.02) { proc.punchMode = true; midi.addEvent (juce::MidiMessage::noteOn (10, 36 + 9, (juce::uint8) 100), 0); }
        if (t >= 10.5 && t < 10.52) midi.addEvent (juce::MidiMessage::channelPressureChange (10, 127), 0);
        if (t >= 11.0 && t < 11.02) { midi.addEvent (juce::MidiMessage::noteOff (10, 36 + 9), 0); }
        if (t >= 11.1 && t < 11.12) proc.punchMode = false;
        // resample 12..13 s
        if (t >= 12.0 && t < 12.02) { proc.samplerSource = 1; proc.samplerGroup = 3; proc.samplerPad = 0; proc.samplerState = Punch12Processor::smpArmed; }
        if (t >= 13.0 && t < 13.02) proc.samplerState = Punch12Processor::smpDone;
        // MIDI-out pad: group C pad 0 -> channel 2, triggered at 14 s
        if (t >= 14.0 && t < 14.02)
        {
            { const juce::SpinLock::ScopedLockType sl (proc.lock); proc.proj().params[2][0][pMidiCh] = 2; }
            midi.addEvent (juce::MidiMessage::noteOn (1, 36 + 24, (juce::uint8) 100), 0);
        }

        proc.processBlock (blk, midi);
        if (t >= 9.1 && t < 9.12) ccPad = proc.selPad.load();
        for (const auto m : midi) if (m.getMessage().isNoteOn() && m.getMessage().getChannel() == 2) ++midiOutNotes;
        const int n = juce::jmin (bs, total - pos);
        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < n; ++i) if (! std::isfinite (blk.getSample (c, i))) ++nanCount;
            out.copyFrom (c, pos, blk, c, 0, n);
        }
    }
    auto rms = [&] (double a, double b) { return out.getRMSLevel (0, (int) (a * sr), (int) ((b - a) * sr)); };
    std::printf ("RMS pattern 0-2s %.3f | song 2-8s %.3f | pads 8-9s %.3f | punch 10-11s %.3f | peak %.3f\n",
                 rms (0, 2), rms (2, 8), rms (8, 9), rms (10, 11), out.getMagnitude (0, total));
    check (nanCount == 0, "no NaN/inf");
    check (rms (0, 2) > 0.01f, "pattern plays");
    check (sawSongPos1, "song mode advanced to position 2");
    check (proc.selGroup.load() == 1, "MiniLab pad 14 selected group B");
    {
        const juce::SpinLock::ScopedLockType sl (proc.lock);
        check (std::abs (proc.proj().params[1][juce::jmax (0, ccPad)][pLevel] - 20.0f / 127.0f) < 0.01f, "CC74 set LEVEL of selected pad");
    }
    check (midiOutNotes >= 1, "MIDI-channel pad sent MIDI out on ch 2");

    auto rec = proc.takeRecording();
    check (rec != nullptr && rec->buf.getNumSamples() > (int) (sr * 0.5), "resampled ~1s of audio");
    if (rec != nullptr)
    {
        proc.setSample (3, 0, rec);
        proc.chopPad (3, 0, false);
        const juce::SpinLock::ScopedLockType sl (proc.lock);
        check (proc.proj().samples[3][1] == proc.proj().samples[3][0] && proc.proj().params[3][1][pStart] > 0.0f, "chop sliced sample across pads");
        std::printf ("recording saved to: %s\n", rec->path.toRawUTF8());
    }

    juce::File f (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getChildFile ("render.wav").getFullPathName());
    f.deleteFile();
    juce::WavAudioFormat wav;
    if (auto os = std::unique_ptr<juce::OutputStream> (f.createOutputStream()))
        if (auto w = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (os.get(), sr, 2, 24, {}, 0)))
        {
            os.release();
            w->writeFromAudioSampleBuffer (out, 0, total);
        }

    juce::MemoryBlock mb;
    proc.getStateInformation (mb);
    Punch12Processor p2;
    p2.setStateInformation (mb.getData(), (int) mb.getSize());
    {
        const juce::SpinLock::ScopedLockType a (proc.lock), b (p2.lock);
        check (p2.proj().pat[0][1].notes.size() == proc.proj().pat[0][1].notes.size() && p2.proj().pat[0][1].bars == 2
               && p2.proj().songLen == 2 && p2.proj().scene[1][0] == 1, "state round-trip (patterns, scenes, song)");
    }
    // ---- sample library randomizer / swap / undo / redo
    {
        auto lib = proc.library;
        const auto t0 = juce::Time::getMillisecondCounter();
        while (! lib->isReady() && juce::Time::getMillisecondCounter() - t0 < 120000) juce::Thread::sleep (100);
        std::printf ("library: %d samples indexed in %.1fs\n", lib->size(), (juce::Time::getMillisecondCounter() - t0) / 1000.0);
        int perCat[SampleLibrary::kNumCats] {};
        juce::Random rr (1);
        for (int c = 0; c < SampleLibrary::kNumCats; ++c) perCat[c] = lib->pick (c, -1, rr, {}).isNotEmpty() ? 1 : 0;
        check (lib->isReady() && lib->size() > 100, "library scanned");

        for (int c : { 0, 1, 3 })
        {
            const auto path = lib->pick (c, lib->packOf (lib->pick (0, -1, rr, {})), rr, {});
            auto s = loadSampleFile (juce::File (path));
            std::printf ("debug pick cat %d -> %s  loaded=%d\n", c, path.toRawUTF8(), s != nullptr ? 1 : 0);
        }
        auto names = [&] (int g) { juce::StringArray a; for (int p = 0; p < kPads; ++p) { auto s = proc.getSample (g, p); a.add (s ? s->name : "-"); } return a; };
        const auto before = names (0);
        proc.randomize (0, Punch12Processor::rndKit);
        const auto after = names (0);
        int changed = 0; for (int p = 0; p < kPads; ++p) if (before[p] != after[p]) ++changed;
        std::printf ("random kit group A:\n");
        for (int p = 0; p < kPads; ++p)
        {
            auto s = proc.getSample (0, p);
            std::printf ("  pad %-5s %-9s %s\n", padLabel (p), SampleLibrary::catName (proc.padCategory (0, p)), s ? s->path.toRawUTF8() : "-");
        }
        check (changed >= 8, "RANDOM loaded library samples onto the pads");
        check (SampleLibrary::categorize (proc.getSample (0, 0)->path) == SampleLibrary::catKick, "kick pad got a kick");

        const auto k0 = proc.getSample (0, 0)->path;
        check (proc.swapPad (0, 0) && proc.getSample (0, 0)->path != k0
               && SampleLibrary::categorize (proc.getSample (0, 0)->path) == SampleLibrary::catKick, "swap icon: different kick");
        proc.undo();
        check (proc.getSample (0, 0)->path == k0, "UNDO restores previous sample");
        proc.redo();
        check (proc.getSample (0, 0)->path != k0, "REDO re-applies swap");
        proc.undo(); proc.undo();
        check (names (0) == before, "UNDO back to the original kit");
        juce::ignoreUnused (perCat);
    }

    // ---- pad tools + new sound params
    {
        {
            const juce::SpinLock::ScopedLockType sl (proc.lock);
            auto& P = proc.proj();
            P.curPat[0] = 0;
            P.pat[0][0].notes.clear();
            P.pat[0][0].insert ({ 24, 24, 1.0f, 0, 0 });
            P.pat[0][0].insert ({ 96, 24, 1.0f, 0, 0 });
        }
        proc.copyPadNotes (0, 0);
        proc.pastePadNotes (0, 5);
        proc.nudgePad (0, 5, 6);
        {
            const juce::SpinLock::ScopedLockType sl (proc.lock);
            int n5 = 0, tick = -1;
            for (auto& n : proc.proj().pat[0][0].notes) if (n.pad == 5) { ++n5; if (tick < 0) tick = n.tick; }
            check (n5 == 2 && tick == 30, "copy/paste notes + nudge");
        }
        proc.resetSample (0, 2);
        const int lenBefore = proc.getSample (0, 2)->buf.getNumSamples();
        { const juce::SpinLock::ScopedLockType sl (proc.lock); proc.proj().params[0][2][pStart] = 0.25f; proc.proj().params[0][2][pEnd] = 0.75f; }
        check (proc.reversePad (0, 2) && proc.getSample (0, 2)->path.isNotEmpty(), "reverse pad writes a new sample");
        check (proc.cropPad (0, 2) && std::abs (proc.getSample (0, 2)->buf.getNumSamples() - lenBefore / 2) < 4, "crop pad to START/END");
        proc.copyPadSound (0, 2);
        check (proc.pastePadSound (0, 3) && proc.getSample (0, 3) == proc.getSample (0, 2), "copy/paste sound");
        proc.resetGroupKit (0);
        check (proc.getSample (0, 2) == kit::get (0, 2), "reset group to built-in kit");

        // filter envelope + insert fx + FX2 render cleanly
        {
            const juce::SpinLock::ScopedLockType sl (proc.lock);
            auto& k = proc.proj().params[1][1];
            k[pFEnvAmt] = 0.8f; k[pFEnvDec] = 0.3f; k[pInsType] = insDrive; k[pInsAmt] = 0.7f;
            auto& k2 = proc.proj().params[1][2];
            k2[pInsType] = insCrush; k2[pInsAmt] = 0.6f;
            auto& k3 = proc.proj().params[1][3];
            k3[pInsType] = insRing; k3[pInsAmt] = 0.5f;
        }
        proc.setParam ("fx2Type", 2.0f);
        proc.internalPlay = false;
        int bad = 0; float peak = 0;
        for (int b = 0; b < 200; ++b)
        {
            juce::MidiBuffer mm;
            if (b % 20 == 0) for (int nn : { 49, 50, 51 }) mm.addEvent (juce::MidiMessage::noteOn (1, nn, (juce::uint8) 110), 0);
            proc.processBlock (blk, mm);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < bs; ++i) { const float s = blk.getSample (c, i); if (! std::isfinite (s)) ++bad; peak = juce::jmax (peak, std::abs (s)); }
        }
        check (bad == 0 && peak > 0.01f, "filter env + insert FX + FX2 render cleanly");
        for (auto f : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("PUNCH-12/Samples").findChildFiles (juce::File::findFiles, false, "rev_*;crop_*")) f.deleteFile();
    }

    // ---- clear sequencers
    {
        {
            const juce::SpinLock::ScopedLockType sl (proc.lock);
            auto& P = proc.proj();
            P.curPat[0] = 0; P.curPat[1] = 0;
            P.pat[0][0].insert ({ 0, 24, 1.0f, 0, 0 }); P.pat[0][5].insert ({ 0, 24, 1.0f, 0, 0 }); P.pat[0][5].bars = 4;
            P.pat[1][0].insert ({ 0, 24, 1.0f, 0, 0 });
        }
        proc.clearSequences (0b0001, false, false); // A current only
        {
            const juce::SpinLock::ScopedLockType sl (proc.lock);
            auto& P = proc.proj();
            check (P.pat[0][0].notes.empty() && ! P.pat[0][5].notes.empty() && ! P.pat[1][0].notes.empty(), "CLEAR: group A current pattern only");
        }
        proc.clearSequences (0b0011, true, true); // A+B all patterns + reset length
        {
            const juce::SpinLock::ScopedLockType sl (proc.lock);
            auto& P = proc.proj();
            check (P.pat[0][5].notes.empty() && P.pat[0][5].bars == 1 && P.pat[1][0].notes.empty(), "CLEAR: A+B all patterns + reset length");
        }
        proc.undo();
        {
            const juce::SpinLock::ScopedLockType sl (proc.lock);
            check (! proc.proj().pat[1][0].notes.empty(), "UNDO restores a cleared current pattern");
        }
    }

    std::printf ("state bytes: %d\n%d failure(s)\n", (int) mb.getSize(), failures);
    return failures == 0 ? 0 : 1;
}
