// Offline test for VOICE-4: shifter gain at unity, pitch tracking, +12 shift, harmony/vocoder/looper sanity.
#include "Voice4Processor.h"

static float zcFreq (const std::vector<float>& x, double sr)
{
    int zc = 0; for (size_t i = 1; i < x.size(); ++i) if (x[i - 1] <= 0 && x[i] > 0) ++zc;
    return (float) (zc * sr / x.size());
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const double sr = 44100;
    int fails = 0;
    // 1) spectral shifter alone
    {
        v4::SpectralShifter s; s.prepare();
        float ratios[4] = { 1, 1, 1, 1 }, gains[4] = { 1, 0, 0, 0 };
        double inE = 0, outE = 0;
        std::vector<float> out2;
        for (int pass = 0; pass < 2; ++pass)
        {
            ratios[0] = pass == 0 ? 1.0f : 2.0f;
            std::vector<float> o;
            for (int i = 0; i < 44100; ++i)
            {
                const float x = 0.3f * std::sin (2 * 3.14159265 * 220.0 * i / sr);
                const float y = s.process (x, ratios, gains, 1, 1.0f);
                if (i > 4096) { if (pass == 0) { inE += x * x; outE += y * y; } o.push_back (y); }
            }
            if (pass == 1) out2 = o;
        }
        const double gain = std::sqrt (outE / inE);
        const float f2 = zcFreq (out2, sr);
        std::printf ("shifter unity gain %.3f, +12 freq %.1f Hz\n", gain, f2);
        if (gain < 0.7 || gain > 1.4) ++fails;
        if (std::abs (f2 - 440.0f) > 25.0f) ++fails;
    }
    // 2) pitch tracker
    {
        v4::PitchTracker t; t.prepare (sr);
        for (int i = 0; i < 8192; ++i) t.push (0.3f * (float) std::sin (2 * 3.14159265 * 196.0 * i / sr) + 0.1f * (float) std::sin (2 * 3.14159265 * 392.0 * i / sr));
        std::printf ("tracker f0 %.1f (want 196)\n", t.f0);
        if (std::abs (t.f0 - 196.0f) > 4.0f) ++fails;
    }
    // 3) full processor with all features
    Voice4Processor p;
    p.setPlayConfigDetails (2, 2, sr, 512);
    p.prepareToPlay (sr, 512);
    juce::AudioBuffer<float> blk (2, 512);
    int bad = 0; float peak = 0; double ph = 0;
    auto run = [&] (int blocks, juce::MidiBuffer* mm)
    {
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < 512; ++i) { ph += 180.0 / sr; const float saw = (float) (2 * (ph - std::floor (ph)) - 1) * 0.25f; blk.setSample (0, i, saw); blk.setSample (1, i, saw); }
            juce::MidiBuffer m; if (mm != nullptr && b == 0) m = *mm;
            p.processBlock (blk, m);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) { const float s = blk.getSample (c, i); if (! std::isfinite (s)) ++bad; peak = juce::jmax (peak, std::abs (s)); }
        }
    };
    run (40, nullptr);
    p.setParam ("autoPitch", 1); p.setParam ("harmony", 1); p.setParam ("formant", 4); p.setParam ("pitch", 3); run (60, nullptr);
    p.setParam ("apMode", 3); run (40, nullptr);
    p.setParam ("vocoder", 1); juce::MidiBuffer chord; chord.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0); chord.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0); run (60, &chord);
    for (int t = 0; t < 4; ++t) { p.setParam ("fxType", (float) t); p.setParam ("reverb", 0.6f); run (20, nullptr); }
    p.loopCmd = 1; run (80, nullptr); p.loopCmd = 1; run (40, nullptr);   // record ~1 s, then play
    const bool looping = p.loopState.load() == Voice4Processor::lpPlay;
    p.setParam ("scatter", 0.55f); run (80, nullptr);
    const float detectedBpm = p.loopBpm.load();
    p.loopCmd = 1; run (20, nullptr); p.loopCmd = 4; run (10, nullptr); p.loopCmd = 3; run (5, nullptr);
    std::printf ("full chain: nan %d peak %.3f looper %s, bpm detect %.1f\n", bad, peak, looping ? "ok" : "BAD", detectedBpm);
    if (detectedBpm < 80) ++fails;
    if (bad || peak < 0.01f || ! looping) ++fails;
    std::printf ("%d failure(s)\n", fails);
    return fails == 0 ? 0 : 1;
}
