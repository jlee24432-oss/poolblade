// Offline smoke test for GRAIN-6: pattern, granular pad, all 20 MFX, bus routing, resampling, sample tools, state.
#include "Grain6Processor.h"

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    Grain6Processor p;
    const double sr = 44100; const int bs = 512;
    p.setPlayConfigDetails (0, 2, sr, bs);
    p.prepareToPlay (sr, bs);
    p.internalPlay = true; p.resetInternal = true;
    juce::AudioBuffer<float> blk (2, bs);
    int bad = 0, fails = 0; float peak = 0; double sum = 0; long cnt = 0;
    auto run = [&] (double secs, std::function<void (int)> each = {})
    {
        for (int b = 0; b < (int) (secs * sr / bs); ++b)
        {
            juce::MidiBuffer m;
            if (each) each (b);
            if (b % 30 == 0) { m.addEvent (juce::MidiMessage::noteOn (10, 42, (juce::uint8) 100), 0); m.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 90), 5); }
            if (b % 30 == 20) { m.addEvent (juce::MidiMessage::noteOff (10, 42), 0); m.addEvent (juce::MidiMessage::noteOff (1, 64), 0); }
            p.processBlock (blk, m);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < bs; ++i) { const float s = blk.getSample (c, i); if (! std::isfinite (s)) ++bad; peak = juce::jmax (peak, std::abs (s)); sum += s * s; ++cnt; }
        }
    };
    run (3.0);
    const double rmsPlain = std::sqrt (sum / juce::jmax (1L, cnt));
    // every MFX type for 0.6 s each, with all three buses in use
    { const juce::SpinLock::ScopedLockType sl (p.lock); p.slots[1].p[g6::ppBus] = 0; p.slots[2].p[g6::ppBus] = 1; p.slots[0].p[g6::ppSendDly] = 0.5f; p.slots[0].p[g6::ppSendRev] = 0.5f; p.mfxCtrl[g6::fxLooper][2] = 1.0f; }
    for (int t = 0; t < g6::kNumMfx; ++t) { p.mfxType = t; p.mfxOn = true; run (0.6); }
    p.mfxOn = false;
    // resample 1 bar into slot 40 with 8 slices, then play its slices
    p.smpSource = 1; p.smpTarget = 40; p.smpSlices = 8; p.smpLenBars = 1; p.smpTrigger = 0; p.smpState = Grain6Processor::smpArmed;
    run (2.5);
    if (p.smpState.load() == Grain6Processor::smpDone) p.finishSampling();
    { const juce::SpinLock::ScopedLockType sl (p.lock); if (p.slots[40].s == nullptr || juce::roundToInt (p.slots[40].p[g6::ppSlices]) != 8) { ++fails; std::printf ("FAIL resample\n"); } }
    // sample tools
    { const juce::SpinLock::ScopedLockType sl (p.lock); p.slots[13].p[g6::ppStart] = 0.25f; p.slots[13].p[g6::ppEnd] = 0.75f; }
    const int lenBefore = p.slots[13].s->buf.getNumSamples();
    p.snapToZero (13); p.truncate (13); p.normalize (13); p.downsample (13); p.reverseSample (13);
    { const juce::SpinLock::ScopedLockType sl (p.lock); const int now = p.slots[13].s->buf.getNumSamples(); if (std::abs (now - lenBefore / 4) > 2000) { ++fails; std::printf ("FAIL tools len %d vs %d\n", now, lenBefore / 4); } }
    // state round trip
    juce::MemoryBlock mb; p.getStateInformation (mb);
    Grain6Processor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
    if (q.patterns[0].s[0].count != p.patterns[0].s[0].count || q.slots[40].s == nullptr) { ++fails; std::printf ("FAIL state\n"); }
    unsigned trig = 0; for (auto& t : p.trig) trig += t.load();
    std::printf ("rms(plain) %.3f peak %.3f nan %d triggers %u fails %d\n", rmsPlain, peak, bad, trig, fails);
    for (auto f : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("GRAIN-6/Samples").findChildFiles (juce::File::findFiles, false, "*.wav")) f.deleteFile();
    return (bad == 0 && fails == 0 && rmsPlain > 0.01 && trig > 30) ? 0 : 1;
}
