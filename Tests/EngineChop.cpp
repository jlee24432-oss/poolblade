// Cutting up, finding parts, keys, the slicer, and taking songs apart.
#include "Check.h"
#include "Core/ProjectIO.h"
#include "Engine/Chop.h"
#include "Host/Separate.h"

using namespace lb;
using namespace lbtest;

namespace
{
std::shared_ptr<AudioAsset> beatLoop (double bpm, int bars, int key = 0)
{
    auto a = std::make_shared<AudioAsset>();
    a->rate = 48000;
    const double beat = 60 / bpm;
    a->audio.setSize (2, (int) (bars * 4 * beat * 48000));
    a->audio.clear();
    juce::Random r (4);
    for (int b = 0; b < bars * 4; ++b)
        for (int i = 0; i < 9000; ++i)
        {
            const int k = (int) (b * beat * 48000) + i;
            if (k >= a->audio.getNumSamples()) break;
            const float env = std::exp (-(float) i / 1500);
            float x = b % 2 == 0 ? (float) std::sin (i * 0.008) : (r.nextFloat() - 0.5f);
            x *= env * (b % 4 == 0 ? 0.8f : 0.5f);
            if (key > 0)
                for (int n : { key, key + 3, key + 7 }) x += 0.06f * (float) std::sin (juce::MathConstants<double>::twoPi * 440 * std::exp2 ((n - 69) / 12.0) * k / 48000);
            for (int c = 0; c < 2; ++c) a->audio.addSample (c, k, x);
        }
    a->finishPeaks();
    a->onsets = AssetPool::findOnsets (a->audio, 48000);
    return a;
}
}

TEST ("chop: at hits, beats and in parts")
{
    const auto a = beatLoop (120, 4);
    const auto hits = cutsAtHits (*a, 0, a->seconds(), 1);
    CHECK (hits.size() >= 15 && hits.size() <= 18);
    for (size_t i = 1; i < hits.size(); ++i)
    {
        CHECK (hits[i] > hits[i - 1]);
        CHECK_NEAR (std::remainder (hits[i], 0.5), 0, 0.02);
    }
    CHECK (cutsAtHits (*a, 0, a->seconds(), 0).size() <= hits.size());
    const auto beats = cutsAtBeats (0, 8, 120, 1);
    CHECK_EQ ((int) beats.size(), 16);
    CHECK_NEAR (beats[3], 1.5, 1e-9);
    CHECK_EQ ((int) cutsEqual (1, 3, 8).size(), 8);
    CHECK_EQ ((int) cutsAtBeats (0, 10000, 120, 0.25).size(), kMostCuts);
    CHECK_EQ ((int) cutsAtBeats (0, 1, 0, 1).size(), 1);
}

TEST ("chop: good parts are whole bars on the beat, and keys")
{
    const auto a = beatLoop (124, 16);
    const auto p = bestParts (*a, 124, 8);
    CHECK (! p.empty() && p.size() <= 8);
    for (auto& x : p)
    {
        CHECK_NEAR (x.to - x.from, x.bars * 4 * 60.0 / 124, 0.01);
        CHECK_NEAR (std::remainder (x.from, 60.0 / 124), 0, 0.03);
        CHECK (x.score >= 0 && x.score <= 1);
    }
    CHECK (bestParts (*a, 0, 8).empty());
    const auto k = guessKey (*beatLoop (120, 8, 57), 0, 16);      // A minor
    CHECK_EQ (k.key, 9);
    CHECK (k.minor);
    CHECK (keysFit (9, true, 0, false));      // A minor, C major
    CHECK (keysFit (0, false, 7, false));
    CHECK (! keysFit (0, false, 1, false));
    CHECK (keysFit (-1, false, 4, true));
}

TEST ("slicer: each key its own slice, to the sample, and kept with the song")
{
    Bench b;
    const auto f = juce::File::createTempFile (".wav");
    {
        juce::AudioBuffer<float> x (2, 48000);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 48000; ++i) x.setSample (c, i, 0.1f * (float) (1 + i / 12000));      // four steps
        std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), 48000, 2, 32, {}, 0));
        w->writeFromAudioSampleBuffer (x, 0, 48000);
    }
    auto p = emptyProject();
    auto& ch = p.addChannel (DeviceKind::slicer, "Chop");
    ch.gain = 1;
    ch.inst.sample = f.getFullPathName();
    ch.inst.cuts = { 0.75, 0, 0.25, 0.5, NAN, -3 };
    const Id id = ch.id;
    validate (p);
    CHECK_EQ ((int) p.channel (id)->inst.cuts.size(), 4);
    CHECK_NEAR (p.channel (id)->inst.cuts[3], 0.75, 0);
    b.engine.assets.loadNow (f.getFullPathName(), true);
    b.engine.sync (p);
    b.run (1024);
    for (int k = 0; k < 4; ++k)
    {
        b.engine.noteOn (id, 36 + k, 1);
        const auto a = b.run (6000);
        CHECK_NEAR (a.getSample (0, 4000), 0.1 * (k + 1) * (a.getSample (0, 4000) > 0 ? 1 : 1), 0.05 * (k + 1));
        b.engine.noteOff (id, 36 + k);
        b.run (9000);
    }
    b.engine.noteOn (id, 90, 1);      // no such slice
    CHECK (b.run (4000).getMagnitude (0, 4000) < 1e-4f);
    const auto t = toText (p);
    const auto r = fromText ({ t.toRawUTF8(), t.getNumBytesAsUTF8() });
    CHECK (r.ok && r.project.channel (id)->inst.cuts == p.channel (id)->inst.cuts);
    f.deleteFile();
}

TEST ("stems: the transform undoes itself, and the parts add up")
{
    StemFft fft;
    juce::Random r (3);
    std::vector<float> x (5120), y (5120), re (StemFft::kBins), im (StemFft::kBins);
    for (auto& v : x) v = r.nextFloat() - 0.5f;
    fft.forward (x.data(), re.data(), im.data());
    fft.inverse (re.data(), im.data(), y.data());
    float worst = 0;
    for (size_t i = 0; i < x.size(); ++i) worst = std::max (worst, std::abs (x[i] - y[i]));
    CHECK (worst < 1e-5f);
    for (size_t i = 0; i < x.size(); ++i) x[i] = (float) std::cos (juce::MathConstants<double>::twoPi * 37 * (double) i / 5120);
    fft.forward (x.data(), re.data(), im.data());
    CHECK_NEAR (re[37], 2560, 0.5);
    CHECK_NEAR (re[38], 0, 0.5);

    // clicks over a low note over a high one
    juce::AudioBuffer<float> in (2, 44100 * 3), d, b, o;
    for (int i = 0; i < in.getNumSamples(); ++i)
        for (int c = 0; c < 2; ++c)
        {
            float v =
                0.2f * (float) std::sin (i * juce::MathConstants<double>::twoPi * 60 / 44100) + 0.1f * (float) std::sin (i * juce::MathConstants<double>::twoPi * 1500 / 44100);
            if (i % 11025 < 300) v += (r.nextFloat() - 0.5f) * (1 - (float) (i % 11025) / 300);
            in.setSample (c, i, v);
        }
    splitInstrumental (in, d, b, o, {});
    float off = 0;
    for (int i = 0; i < in.getNumSamples(); i += 7) off = std::max (off, std::abs (in.getSample (0, i) - d.getSample (0, i) - b.getSample (0, i) - o.getSample (0, i)));
    CHECK (off < 1e-5f);
    const auto level = [] (const juce::AudioBuffer<float>& x2, int from, int n) { return x2.getRMSLevel (0, from, n); };
    CHECK (level (b, 50000, 4000) > 0.1f);              // the low note is the bass
    CHECK (level (o, 50000, 4000) > 0.05f);             // the high one the rest
    CHECK (level (d, 44100 + 5000, 2000) < 0.03f);      // between clicks there are no drums
    CHECK (level (d, 44100, 250) > 0.1f);
    juce::AudioBuffer<float> tiny (2, 100);
    tiny.clear();
    CHECK (! separate (tiny, 44100, {}).ok());
    CHECK (! separate (in, 44100, {}).ok());      // no network: says so
}
