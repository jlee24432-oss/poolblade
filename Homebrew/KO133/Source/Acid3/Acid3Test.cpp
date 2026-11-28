// Offline test for ACID-3: sequencer runs, output is finite/audible, accents/slides/rests behave, state round-trips,
// MIDI legato works, and the filter resonance self-oscillation stays bounded.
#include "Acid3Processor.h"
#include "Acid3Editor.h"

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    int fails = 0;
    const double sr = 44100;
    Acid3Processor p;
    p.setPlayConfigDetails (0, 2, sr, 512);
    p.prepareToPlay (sr, 512);
    juce::AudioBuffer<float> b (2, 512);
    juce::MidiBuffer m;

    auto render = [&] (int blocks, double& rms, float& peak, int& bad)
    {
        double acc = 0; long cnt = 0;
        for (int i = 0; i < blocks; ++i)
        {
            juce::MidiBuffer mm = m; m.clear();
            p.processBlock (b, mm);
            for (int c = 0; c < 2; ++c)
                for (int s = 0; s < 512; ++s)
                {
                    const float v = b.getSample (c, s);
                    if (! std::isfinite (v)) ++bad;
                    peak = std::max (peak, std::abs (v)); acc += v * v; ++cnt;
                }
        }
        rms = std::sqrt (acc / juce::jmax (1L, cnt));
    };

    // 1) default pattern via internal transport, ~4 bars at 126 bpm
    p.resetInternal = true; p.internalPlay = true;
    double rms = 0; float peak = 0; int bad = 0;
    const unsigned g0 = p.gateFlash.load();
    render (650, rms, peak, bad);
    const unsigned notes = p.gateFlash.load() - g0;
    std::printf ("pattern: rms %.3f peak %.3f nan %d notes %u step %d\n", rms, peak, bad, notes, p.curStep.load());
    if (bad || rms < 0.02 || peak > 4.0f || notes < 30) ++fails;

    // 2) square wave + max reso + drive + delay stays finite and bounded
    p.setParam ("wave", 1); p.setParam ("reso", 1.0f); p.setParam ("drive", 0.8f); p.setParam ("delay", 0.5f); p.setParam ("accent", 1.0f);
    rms = 0; peak = 0; bad = 0;
    render (300, rms, peak, bad);
    std::printf ("hot settings: rms %.3f peak %.3f nan %d\n", rms, peak, bad);
    if (bad || peak > 4.0f || rms < 0.01) ++fails;

    // 3) stop -> silence tail
    p.internalPlay = false;
    rms = 0; peak = 0; bad = 0;
    render (40, rms, peak, bad);
    p.setParam ("delay", 0.0f);
    render (200, rms, peak, bad);
    rms = 0; peak = 0;
    render (20, rms, peak, bad);
    std::printf ("after stop: peak %.5f\n", peak);
    if (peak > 0.01f) ++fails;

    // 4) MIDI legato
    m.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 110), 0);
    m.addEvent (juce::MidiMessage::noteOn (1, 43, (juce::uint8) 90), 300);
    rms = 0; peak = 0; bad = 0;
    render (30, rms, peak, bad);
    m.addEvent (juce::MidiMessage::noteOff (1, 43), 0); m.addEvent (juce::MidiMessage::noteOff (1, 36), 0);
    render (2, rms, peak, bad);
    std::printf ("midi: rms %.3f nan %d\n", rms, bad);
    if (bad || rms < 0.01) ++fails;

    // 5) state round trip
    p.randomPattern (5);
    p.patterns[5].length = 11; p.patterns[5].triplet = true;
    juce::MemoryBlock mb; p.getStateInformation (mb);
    Acid3Processor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
    bool same = q.patterns[5].length == 11 && q.patterns[5].triplet;
    for (int i = 0; i < a3::kSteps; ++i)
    {
        const auto &x = p.patterns[5].s[i], &y = q.patterns[5].s[i];
        same = same && x.note == y.note && x.oct == y.oct && x.acc == y.acc && x.slide == y.slide && x.time == y.time;
    }
    std::printf ("state round trip %s, wave %.0f\n", same ? "ok" : "BAD", q.param ("wave"));
    if (! same || q.param ("wave") < 0.5f) ++fails;

    // 6) undo / redo / clear / random
    p.curPat = 0;
    const auto before = p.patterns[0]; const float cut = p.param ("cutoff");
    p.pushUndo(); p.randomPattern (0); p.randomSound();
    p.pushUndo(); p.clearPattern (0);
    bool allRest = true; for (auto& s : p.patterns[0].s) allRest = allRest && s.time == a3::tRest;
    p.undo(); p.undo();
    bool back = std::abs (p.param ("cutoff") - cut) < 1e-4f;
    for (int i = 0; i < 16; ++i) back = back && before.s[i].note == p.patterns[0].s[i].note && before.s[i].time == p.patterns[0].s[i].time && before.s[i].acc == p.patterns[0].s[i].acc;
    p.redo(); p.redo();
    bool redone = true; for (auto& s : p.patterns[0].s) redone = redone && s.time == a3::tRest;
    p.undo(); p.undo();
    std::printf ("clear %d undo %d redo %d\n", allRest, back, redone);
    if (! allRest || ! back || ! redone) ++fails;

    // 7) each effect changes the sound, stays finite, and bypass is clean
    for (auto id : { "drive", "delay", "accent" }) p.setParam (id, 0);
    for (auto id : { "phOn", "hyOn", "cvOn" }) p.setParam (id, 0);
    p.setParam ("reso", 0.7f); p.setParam ("volume", 0.75f); p.setParam ("source", 0);
    auto capture = [&] (std::vector<float>& o)
    {
        Acid3Processor z; juce::MemoryBlock st; p.getStateInformation (st); z.setStateInformation (st.getData(), (int) st.getSize());
        z.setPlayConfigDetails (0, 2, sr, 512); z.prepareToPlay (sr, 512); juce::Thread::sleep (700);
        z.resetInternal = true; z.internalPlay = true; float w = 0;
        juce::AudioBuffer<float> zb (2, 512);
        for (int i = 0; i < 200; ++i) { juce::MidiBuffer mm; z.processBlock (zb, mm); for (int s = 0; s < 512; ++s) { o.push_back (zb.getSample (0, s)); w += std::abs (zb.getSample (0, s) - zb.getSample (1, s)); } }
        return w;
    };
    std::vector<float> dry; capture (dry);
    auto rmsOf = [] (const std::vector<float>& v) { double e = 0; for (float x : v) e += x * x; return std::sqrt (e / v.size()); };
    auto tryFx = [&] (const char* name, const char* onId, std::function<void()> extra)
    {
        p.setParam (onId, 1); extra();
        std::vector<float> o; const float w = capture (o); double d = 0; int nanc = 0; float pk = 0;
        for (size_t i = 0; i < o.size(); ++i) { if (! std::isfinite (o[i])) ++nanc; d += std::abs (o[i] - dry[i]); pk = std::max (pk, std::abs (o[i])); }
        std::printf ("%-12s diff %.4f rms %.3f (dry %.3f) peak %.2f width %.0f nan %d\n", name, d / o.size(), rmsOf (o), rmsOf (dry), pk, w, nanc);
        const double ratio = rmsOf (o) / rmsOf (dry);
        if (nanc || d / o.size() < 0.003 || pk > 1.001f || ratio < 0.4 || ratio > 2.2) { std::printf ("   ^ FAIL\n"); ++fails; }
        p.setParam (onId, 0);
    };
    tryFx ("drive", "drive", [] {});
    tryFx ("phaser", "phOn", [&] { p.setParam ("phFb", 1); p.setParam ("phMix", 0.5f); });
    tryFx ("hyper/dim", "hyOn", [&] { p.setParam ("hyMix", 1); p.setParam ("dimMix", 0.6f); });
    for (int t = 0; t < 6; ++t) tryFx (("conv " + juce::String (t)).toRawUTF8(), "cvOn", [&] { p.setParam ("cvType", (float) t); p.setParam ("cvMix", 0.5f); });

    // 8) sampler: chop and keys, reverse, gate, state restore
    auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("ac3d_test.wav"); wav.deleteFile();
    {
        juce::AudioBuffer<float> sb (1, 44100); for (int i = 0; i < 44100; ++i) sb.setSample (0, i, 0.6f * std::sin (6.2831853f * (200 + i / 100) * i / 44100.0f));
        juce::WavAudioFormat wf; std::unique_ptr<juce::AudioFormatWriter> wr (wf.createWriterFor (new juce::FileOutputStream (wav), 44100, 1, 16, {}, 0));
        wr->writeFromAudioSampleBuffer (sb, 0, 44100);
    }
    if (! p.loadSample (wav)) { std::printf ("sample load BAD\n"); ++fails; }
    p.setParam ("source", 2);
    for (int mode = 0; mode < 2; ++mode) for (int rv = 0; rv < 2; ++rv) for (int flt = 0; flt < 2; ++flt)
    {
        p.setParam ("sMode", (float) mode); p.setParam ("sReverse", (float) rv); p.setParam ("sFilter", (float) flt); p.setParam ("sGate", (float) flt);
        std::vector<float> o; capture (o); float pk = 0; int nanc = 0; for (float v : o) { if (! std::isfinite (v)) ++nanc; pk = std::max (pk, std::abs (v)); }
        std::printf ("sampler mode %d rev %d filter %d: rms %.3f peak %.2f nan %d\n", mode, rv, flt, rmsOf (o), pk, nanc);
        if (nanc || rmsOf (o) < 0.01 || pk > 1.001f) ++fails;
    }
    // 9) MIDI export
    {
        auto mf = p.exportMidi (0); juce::FileInputStream is (mf); juce::MidiFile mid; const bool ok = is.openedOk() && mid.readFrom (is);
        int on = 0, want = 0; if (ok) for (auto* ev : *mid.getTrack (0)) on += ev->message.isNoteOn(); for (auto& s : p.patterns[0].s) want += s.time == a3::tNote;
        std::printf ("midi export %d notes, want %d\n", on, want); if (! ok || on != want) ++fails;
    }
    // 9b) the song's key: A minor moves the pattern to A and keeps every note in the scale
    {
        p.setParam ("key", 10.0f); p.setParam ("scale", 0.0f);
        auto mf = p.exportMidi (0); juce::FileInputStream is (mf); juce::MidiFile mid; const bool ok = is.openedOk() && mid.readFrom (is);
        int out = 0, roots = 0, n = 0;
        static const bool inA[12] = { 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 0 };      // from A: A B C D E F G
        if (ok) for (auto* ev : *mid.getTrack (0)) if (ev->message.isNoteOn()) { ++n; const int k = ((ev->message.getNoteNumber() - 9) % 12 + 12) % 12; out += ! inA[k]; roots += k == 0; }
        std::printf ("key A minor: %d notes, %d out of the scale, %d on A\n", n, out, roots);
        if (! ok || n == 0 || out != 0 || roots == 0) ++fails;
        for (int note = 24; note < 96; ++note) if (p.inKey (note) < 0 || p.inKey (note) > 127) ++fails;
        p.setParam ("key", 0.0f);
        if (p.inKey (40) != 40) { std::printf ("key Off changed a note\n"); ++fails; }
    }
    // 10) UI shots
    {
        auto dir = juce::File::getCurrentWorkingDirectory();
        std::unique_ptr<Acid3Editor> ed (dynamic_cast<Acid3Editor*> (p.createEditor()));
        p.setParam ("phOn", 1); p.setParam ("hyOn", 1); p.setParam ("cvOn", 1);
        auto shot = [&] (const char* n) { auto im = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.5f); juce::PNGImageFormat png; auto f = dir.getChildFile (n); f.deleteFile(); juce::FileOutputStream o (f); png.writeImageToStream (im, o); };
        shot ("ac3d_synth.png"); ed->setPage (1); shot ("ac3d_sampler.png"); ed->setHelp (true); shot ("ac3d_help.png");
    }

    std::printf ("%d failure(s)\n", fails);
    return fails == 0 ? 0 : 1;
}
