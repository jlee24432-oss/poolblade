// Offline smoke test for BEAT-8: plays the starter pattern, random rhythm/bass, all kits, checks audio.
#include "Beat8Processor.h"

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    Beat8Processor p;
    const double sr = 44100; const int bs = 512;
    p.setPlayConfigDetails (0, 2, sr, bs);
    p.prepareToPlay (sr, bs);
    p.internalPlay = true; p.resetInternal = true;
    juce::AudioBuffer<float> blk (2, bs);
    int bad = 0; double sum = 0; long cnt = 0; float peak = 0;
    for (int b = 0; b < (int) (sr * 12 / bs); ++b)
    {
        const double t = b * bs / sr;
        if (b == (int) (4 * sr / bs)) { p.randomRhythm(); p.randomBass(); }
        if (b == (int) (8 * sr / bs)) for (auto id : { "kit_bd", "kit_sd", "kit_tom", "kit_clap", "kit_ch", "kit_oh" }) p.setParam (id, 1.0f);
        if (b == (int) (10 * sr / bs)) { p.setParam ("drive", 0.6f); p.setParam ("sidechain", 0.8f); p.setParam ("delay", 0.5f); p.setParam ("reverb", 0.5f); }
        juce::MidiBuffer m;
        if (b % 40 == 0) { m.addEvent (juce::MidiMessage::noteOn (10, 38, (juce::uint8) 100), 0); m.addEvent (juce::MidiMessage::noteOn (1, 48, (juce::uint8) 100), 10); }
        p.processBlock (blk, m);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < bs; ++i) { const float s = blk.getSample (c, i); if (! std::isfinite (s)) ++bad; sum += s * s; ++cnt; peak = juce::jmax (peak, std::abs (s)); }
        juce::ignoreUnused (t);
    }
    const double rms = std::sqrt (sum / juce::jmax (1L, cnt));
    unsigned hits = 0; for (int t = 0; t < b8::tACC; ++t) hits += p.trig[t].load();
    juce::MemoryBlock mb; p.getStateInformation (mb);
    Beat8Processor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
    const bool stateOk = q.patterns[0].s[b8::tBASS][0].on == p.patterns[0].s[b8::tBASS][0].on && q.patterns[0].last == p.patterns[0].last;
    std::printf ("rms %.3f peak %.3f nan %d triggers %u state %s\n", rms, peak, bad, hits, stateOk ? "ok" : "BAD");
    // the song's key: D major keeps the bass in D major; Off leaves it alone
    int keyBad = 0;
    {
        auto* kp = p.apvts.getParameter ("key"); auto* sp = p.apvts.getParameter ("scale");
        keyBad += kp == nullptr || sp == nullptr || kp->getName (40) != "Key" || sp->getName (40) != "Scale";
        if (kp != nullptr && sp != nullptr)
        {
            kp->setValueNotifyingHost (kp->convertTo0to1 (3.0f)); sp->setValueNotifyingHost (sp->convertTo0to1 (1.0f));
            static const bool inD[12] = { 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1 };
            for (int n = 24; n < 100; ++n) keyBad += ! inD[((p.inKey (n) - 2) % 12 + 12) % 12];
            kp->setValueNotifyingHost (0.0f);
            for (int n = 24; n < 100; ++n) keyBad += p.inKey (n) != n;
        }
        std::printf ("key: %d wrong\n", keyBad);
    }
    int midiBad = 0;
    {
        const auto f = p.exportMidi (p.curPat.load());
        juce::FileInputStream is (f);
        juce::MidiFile mf;
        const bool ok = is.openedOk() && mf.readFrom (is);
        int drums = 0, bassNotes = 0, wantDrums = 0, wantBass = 0;
        for (int t = 0; ok && t < mf.getNumTracks(); ++t)
            for (auto* e : *mf.getTrack (t))
                if (e->message.isNoteOn()) (e->message.getChannel() == 10 ? drums : bassNotes)++;
        const auto& P = p.patterns[(size_t) p.curPat.load()];
        for (int i = 0; i < P.last; ++i)
        {
            for (int t = 0; t < b8::kDrums; ++t) wantDrums += P.s[t][i].on;
            wantBass += P.s[b8::tBASS][i].on;
        }
        midiBad = ! ok || drums != wantDrums || bassNotes != wantBass || wantDrums == 0;
        std::printf ("midi: %d drum and %d bass notes, want %d and %d\n", drums, bassNotes, wantDrums, wantBass);
    }
    return (bad == 0 && rms > 0.01 && hits > 50 && stateOk && keyBad == 0 && midiBad == 0) ? 0 : 1;
}
