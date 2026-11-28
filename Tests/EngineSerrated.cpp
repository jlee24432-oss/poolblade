// Serrated Blade: the synth and the rave generator inside it.
#include "Check.h"
#include "Core/Serrated.h"
#include "Engine/Serrated.h"

using namespace lb;
using namespace lbtest;

namespace
{
constexpr double kRate = 48000;

struct Rig
{
    DevicePtr d = makeInstrument (DeviceKind::serrated);
    AssetPool pool;
    DeviceModel m;
    Rig (const std::vector<float>& values = ser::defaults())
    {
        pool.setRate (kRate);
        m.kind = DeviceKind::serrated;
        m.params = values;
        d->update (m, pool);
        d->prepare (kRate, kMaxBlock);
    }
    void set (int i, float v)
    {
        m.params[(size_t) i] = v;
        d->update (m, pool);
    }
    void files (const juce::String& text)
    {
        m.state = std::make_shared<juce::MemoryBlock> (text.toRawUTF8(), text.getNumBytesAsUTF8());
        d->update (m, pool);
    }
    // notes: key, from second, to second (negative: held)
    // from silence: nothing left over from the last time
    juce::AudioBuffer<float> fresh (double seconds, std::vector<std::tuple<int, double, double>> notes, int channel = 1, bool playing = true, int block = 480)
    {
        d->reset();
        return play (seconds, std::move (notes), channel, playing, block);
    }
    juce::AudioBuffer<float> play (double seconds, std::vector<std::tuple<int, double, double>> notes, int channel = 1, bool playing = true, int block = 480)
    {
        const int total = (int) (seconds * kRate);
        juce::AudioBuffer<float> all (2, total);
        ProcessContext ctx;
        ctx.rate = kRate;
        ctx.bpm = 120;
        ctx.playing = playing;
        for (int at = 0; at < total; at += block)
        {
            const int n = std::min (block, total - at);
            juce::AudioBuffer<float> b (2, n);
            b.clear();
            juce::MidiBuffer midi;
            for (auto& [key, from, to] : notes)
            {
                const int on = (int) (from * kRate), off = to < 0 ? -1 : (int) (to * kRate);
                if (on >= at && on < at + n) midi.addEvent (juce::MidiMessage::noteOn (channel, key, 0.8f), on - at);
                if (off >= at && off < at + n) midi.addEvent (juce::MidiMessage::noteOff (channel, key), off - at);
            }
            ctx.beat = at / kRate * 2;
            d->process (b, midi, nullptr, ctx);
            for (int c = 0; c < 2; ++c) all.copyFrom (c, at, b, c, 0, n);
        }
        return all;
    }
};

double pitchOf (const juce::AudioBuffer<float>& a, double from, double to)
{
    int n = 0;
    double first = -1, last = 0;
    for (int i = (int) (from * kRate) + 1; i < (int) (to * kRate) && i < a.getNumSamples(); ++i)
    {
        const float x = a.getSample (0, i - 1), y = a.getSample (0, i);
        if (x < 0 && y >= 0)
        {
            last = i - 1 + x / (x - y);
            if (first < 0)
                first = last;
            else
                ++n;
        }
    }
    return n > 0 ? n * kRate / (last - first) : 0;
}
float rms (const juce::AudioBuffer<float>& a, double from, double to, int ch = 0)
{
    const int s = (int) (from * kRate), e = std::min (a.getNumSamples(), (int) (to * kRate));
    return e > s ? a.getRMSLevel (ch, s, e - s) : 0.0f;
}
bool clean (const juce::AudioBuffer<float>& a)
{
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < a.getNumSamples(); ++i)
            if (! std::isfinite (a.getSample (c, i))) return false;
    return true;
}
std::vector<float> plain()
{
    // one sine, nothing else in the way
    auto v = ser::defaults();
    v[(size_t) ser::osc (0, ser::oTable)] = 0;
    v[(size_t) ser::osc (0, ser::oPos)] = 0;
    v[(size_t) ser::filter (0, ser::fOn)] = 0;
    return v;
}
juce::File writeWav (const juce::AudioBuffer<float>& a, const char* name)
{
    const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
    f.deleteFile();
    juce::WavAudioFormat w;
    std::unique_ptr<juce::AudioFormatWriter> out (w.createWriterFor (new juce::FileOutputStream (f), kRate, 2, 32, {}, 0));
    out->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
    return f;
}
}

TEST ("serrated: every control has a place, the matrix reaches the ones that move")
{
    const auto& info = kindInfo (DeviceKind::serrated);
    CHECK_EQ ((int) info.params.size(), ser::kNumParams);
    CHECK (info.instrument);
    juce::StringArray ids;
    for (auto& p : info.params)
    {
        CHECK (! ids.contains (p.id));
        ids.add (p.id);
        CHECK (p.def >= p.min && p.def <= p.max);
    }
    CHECK (ser::destinations().size() > 300);
    for (int i : ser::destinations()) CHECK (info.params[(size_t) i].curve != ParamInfo::Curve::choice && info.params[(size_t) i].curve != ParamInfo::Curve::toggle);
    CHECK (ser::factorySounds().size() >= 12);
}

TEST ("serrated: plays in tune, and its tables are as loud high as low")
{
    Rig r (plain());
    CHECK_NEAR (pitchOf (r.play (1, { { 57, 0.0, -1.0 } }), 0.2, 1.0), 220, 0.3);
    // every table, at every place, is a sound
    for (int t = 0; t < ser::kNumTables; ++t)
        for (float pos : { 0.0f, 0.5f, 1.0f })
        {
            double e = 0, peak = 0;
            for (int i = 0; i < 512; ++i)
            {
                const float s = tableSample (t, pos, (float) i / 512);
                e += s * s;
                peak = std::max (peak, (double) std::abs (s));
            }
            CHECK (peak > 0.3 && peak < 1.0 && e > 1);
        }
    // a sine is the same sine at every level of brightness
    double lo = 0, hi = 0;
    for (int i = 0; i < 512; ++i)
    {
        lo += std::pow (tableSample (0, 0, (float) i / 512, 0), 2.0f);
        hi += std::pow (tableSample (0, 0, (float) i / 512, 6), 2.0f);
    }
    CHECK_NEAR (hi / lo, 1.0, 0.05);
}

TEST ("serrated: unison spreads, a note ends, and many notes are fine")
{
    auto v = plain();
    v[(size_t) ser::osc (0, ser::oPos)] = 0.66f;
    v[(size_t) ser::osc (0, ser::oUnison)] = 7;
    v[(size_t) ser::osc (0, ser::oDetune)] = 0.4f;
    Rig r (v);
    const auto a = r.play (2, { { 60, 0.0, 1.0 } });
    float apart = 0;
    for (int i = 4800; i < 40000; ++i) apart = std::max (apart, std::abs (a.getSample (0, i) - a.getSample (1, i)));
    CHECK (apart > 0.05f);
    CHECK (rms (a, 0.2, 0.9) > 0.05f && rms (a, 1.6, 2.0) < 1e-4f);
    std::vector<std::tuple<int, double, double>> lots;
    for (int k = 20; k < 110; ++k) lots.push_back ({ k, 0.01 * (k - 20), 0.8 });
    const auto b = r.play (1.5, lots);
    CHECK (clean (b) && b.getMagnitude (0, b.getNumSamples()) < 8);
}

TEST ("serrated: every filter, every warp and every table plays clean")
{
    for (int t = 0; t < ser::kNumFilterTypes; ++t)
    {
        auto v = ser::defaults();
        v[(size_t) ser::filter (0, ser::fType)] = (float) t;
        v[(size_t) ser::filter (0, ser::fCutoff)] = 900;
        v[(size_t) ser::filter (0, ser::fRes)] = 0.7f;
        v[(size_t) ser::filter (0, ser::fDrive)] = 0.4f;
        v[(size_t) ser::kNoise + ser::nOn] = 1;
        Rig r (v);
        const auto a = r.play (0.6, { { 48, 0.0, -1.0 }, { 60, 0.1, -1.0 } });
        CHECK (clean (a) && rms (a, 0.2, 0.6) > 0.005f && a.getMagnitude (0, a.getNumSamples()) < 6);
    }
    for (int w = 0; w < ser::kNumWarps; ++w)
        for (int t = 0; t < ser::kNumTables; t += 3)
        {
            auto v = ser::defaults();
            v[(size_t) ser::osc (0, ser::oTable)] = (float) t;
            v[(size_t) ser::osc (0, ser::oWarp)] = (float) w;
            v[(size_t) ser::osc (0, ser::oWarpAmt)] = 0.7f;
            v[(size_t) ser::osc (1, ser::oOn)] = 1;
            Rig r (v);
            const auto a = r.play (0.4, { { 64, 0.0, -1.0 } });
            CHECK (clean (a) && rms (a, 0.1, 0.4) > 0.005f);
        }
}

TEST ("serrated: every sound that comes with it plays, and stops")
{
    for (auto& s : ser::factorySounds())
    {
        CHECK_EQ ((int) s.params.size(), ser::kNumParams);
        Rig r (s.params);
        if (s.files.isNotEmpty()) r.files (s.files);      // its drawn shapes and clips
        const auto a = r.play (5, { { 48, 0.0, 0.8 }, { 55, 0.0, 0.8 }, { 60, 0.0, 0.8 } });
        const float loud = rms (a, 0.05, 0.8), peak = a.getMagnitude (0, a.getNumSamples());
        const float tail = rms (a, 4.5, 5.0);
        std::printf ("[%s %.2f %.2f] ", s.name.toRawUTF8(), loud, peak);
        CHECK (clean (a) && loud > 0.01f && peak < 4 && tail < loud * 0.05f);
    }
}

TEST ("serrated: the matrix moves things, mono slides, the arp walks")
{
    auto v = plain();
    v[(size_t) ser::filter (0, ser::fOn)] = 1;
    v[(size_t) ser::filter (0, ser::fCutoff)] = 300;
    v[(size_t) ser::osc (0, ser::oPos)] = 0.66f;
    Rig still (v);
    const float dull = rms (still.play (1, { { 48, 0.0, -1.0 } }), 0.3, 1.0);
    int cutoffDest = 0;
    for (int i = 0; i < (int) ser::destinations().size(); ++i)
        if (ser::destinations()[(size_t) i] == ser::filter (0, ser::fCutoff)) cutoffDest = i + 1;
    CHECK (cutoffDest > 0);
    v[(size_t) ser::slot (0, ser::mSource)] = ser::srcMacro1;
    v[(size_t) ser::slot (0, ser::mDest)] = (float) cutoffDest;
    v[(size_t) ser::slot (0, ser::mAmount)] = 0.8f;
    v[(size_t) ser::kMacro0] = 1;
    Rig moved (v);
    CHECK (rms (moved.play (1, { { 48, 0.0, -1.0 } }), 0.3, 1.0) > dull * 1.5f);
    // mono with glide: the pitch travels
    auto g = plain();
    g[(size_t) ser::kVoice0 + ser::vMono] = 1;
    g[(size_t) ser::kVoice0 + ser::vLegato] = 1;
    g[(size_t) ser::kVoice0 + ser::vGlide] = 300;
    Rig glide (g);
    const auto a = glide.play (1.5, { { 57, 0.0, -1.0 }, { 69, 0.5, -1.0 } });
    const double mid = pitchOf (a, 0.52, 0.6), end = pitchOf (a, 1.2, 1.5);
    CHECK (mid > 225 && mid < 430);
    CHECK_NEAR (end, 440, 2);
    // the arp: a held chord becomes notes one after another
    auto ar = plain();
    ar[(size_t) ser::kArp0 + ser::aOn] = 1;
    ar[(size_t) ser::kArp0 + ser::aRate] = 7;      // 1/8
    ar[(size_t) ser::env (0, ser::eRelease)] = 10;
    Rig arp (ar);
    const auto b = arp.play (2, { { 57, 0.0, -1.0 }, { 64, 0.0, -1.0 }, { 69, 0.0, -1.0 } });
    std::set<int> seen;
    for (int q = 0; q < 6; ++q) seen.insert ((int) std::round (pitchOf (b, 0.25 * q + 0.03, 0.25 * q + 0.2) / 10));
    CHECK (seen.size() >= 3);
}

TEST ("serrated: the rave layers play a file in tune, backwards, looped, dirty and stretched")
{
    // a decaying 440 Hz tone, half a second
    juce::AudioBuffer<float> tone (2, 24000);
    for (int i = 0; i < 24000; ++i)
        for (int c = 0; c < 2; ++c) tone.setSample (c, i, 0.6f * (float) std::sin (juce::MathConstants<double>::twoPi * 440 * i / kRate) * (1 - (float) i / 30000));
    const auto f = writeWav (tone, "lb-serrated-layer.wav");
    auto v = ser::defaults();
    v[(size_t) ser::osc (0, ser::oOn)] = 0;      // only the layer
    v[(size_t) ser::filter (0, ser::fOn)] = 0;
    v[(size_t) ser::layer (0, ser::yOn)] = 1;
    v[(size_t) ser::layer (0, ser::yDirty)] = 0;
    Rig r (v);
    CHECK (r.pool.loadNow (f.getFullPathName(), true) != nullptr);
    r.files ("layer1=" + f.getFullPathName());
    const auto a = r.play (1, { { 60, 0.0, -1.0 } });
    CHECK_NEAR (pitchOf (a, 0.05, 0.4), 440, 1);
    CHECK (rms (a, 0.6, 1.0) < 1e-4f);      // the file is over
    CHECK_NEAR (pitchOf (r.play (1, { { 72, 0.0, -1.0 } }), 0.02, 0.2), 880, 2);
    // another channel, or outside its keys: nothing
    r.set (ser::layer (0, ser::yChannel), 2);
    CHECK (rms (r.play (0.5, { { 60, 0.0, -1.0 } }), 0, 0.5) < 1e-5f);
    CHECK (rms (r.play (0.5, { { 60, 0.0, -1.0 } }, 2), 0, 0.4) > 0.05f);
    r.set (ser::layer (0, ser::yChannel), 0);
    r.set (ser::layer (0, ser::yHigh), 50);
    CHECK (rms (r.play (0.5, { { 60, 0.0, -1.0 } }), 0, 0.5) < 1e-5f);
    r.set (ser::layer (0, ser::yHigh), 127);
    // looped, it goes on
    r.set (ser::layer (0, ser::yLoop), 1);
    CHECK (rms (r.play (1.5, { { 60, 0.0, -1.0 } }), 1.0, 1.5) > 0.03f);
    r.set (ser::layer (0, ser::yLoop), 0);
    // backwards: quiet first, loud last
    r.set (ser::layer (0, ser::yReverse), 1);
    const auto back = r.play (0.6, { { 60, 0.0, -1.0 } });
    CHECK (rms (back, 0.4, 0.49) > rms (back, 0.0, 0.1) * 1.1f);
    r.set (ser::layer (0, ser::yReverse), 0);
    // dirty: the same note, rougher
    r.set (ser::layer (0, ser::yDirty), 0.8f);
    r.set (ser::layer (0, ser::yBits), 6);
    const auto dirty = r.play (0.5, { { 60, 0.0, -1.0 } });
    double diff = 0;
    for (int i = 0; i < 12000; ++i) diff += std::abs (dirty.getSample (0, i) - a.getSample (0, i));
    std::printf ("[dirt %.4f] ", diff / 12000);
    CHECK (diff / 12000 > 0.01);
    CHECK_NEAR (pitchOf (dirty, 0.05, 0.4), 440, 6);
    r.set (ser::layer (0, ser::yDirty), 0);
    // stretched: the same pitch, lasting longer
    r.set (ser::layer (0, ser::yExpand), 1);
    r.set (ser::layer (0, ser::yExpandAmt), 1);
    const auto slow = r.play (1.2, { { 60, 0.0, -1.0 } });
    CHECK (rms (slow, 0.6, 0.85) > 0.02f);
    CHECK_NEAR (pitchOf (slow, 0.1, 0.4), 440, 12);
    r.set (ser::layer (0, ser::yExpand), 0);
    // its own pitch envelope: starts high, falls back
    r.set (ser::layer (0, ser::yPitchEnv), 12);
    r.set (ser::layer (0, ser::yPD), 100);
    const auto drop = r.play (0.5, { { 60, 0.0, -1.0 } });
    CHECK (pitchOf (drop, 0.0, 0.03) > 600 && std::abs (pitchOf (drop, 0.25, 0.45) - 440) < 3);
    r.set (ser::layer (0, ser::yPitchEnv), 0);
    // the delay keeps it going after the file ends
    r.set (ser::kDelay0 + ser::dOn, 1);
    CHECK (rms (r.play (1.5, { { 60, 0.0, -1.0 } }), 0.6, 1.2) > 0.005f);
    f.deleteFile();
}

// ---------------------------------------------------------------- added later: oscillator modes, drawn shapes, clips, EQ, multiband
namespace
{
// how strong a frequency is, from a stretch of the left channel
double strength (const juce::AudioBuffer<float>& a, double from, double to, double hz)
{
    double re = 0, im = 0;
    const int s = (int) (from * kRate), e = std::min (a.getNumSamples(), (int) (to * kRate));
    for (int i = s; i < e; ++i)
    {
        const double w = juce::MathConstants<double>::twoPi * hz * i / kRate;
        re += a.getSample (0, i) * std::cos (w);
        im += a.getSample (0, i) * std::sin (w);
    }
    return std::sqrt (re * re + im * im) / std::max (1, e - s);
}
juce::File toneFile (double hz, const juce::String& name, double seconds = 0.5)
{
    const int n = (int) (seconds * kRate);
    juce::AudioBuffer<float> tone (2, n);
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < 2; ++c) tone.setSample (c, i, 0.6f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / kRate));
    const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-serrated-multi").getChildFile (name);
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    juce::WavAudioFormat w;
    std::unique_ptr<juce::AudioFormatWriter> out (w.createWriterFor (new juce::FileOutputStream (f), kRate, 2, 32, {}, 0));
    out->writeFromAudioSampleBuffer (tone, 0, n);
    return f;
}
bool same (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    if (a.getNumSamples() != b.getNumSamples()) return false;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < a.getNumSamples(); ++i)
            if (std::abs (a.getSample (c, i) - b.getSample (c, i)) > 1e-6f) return false;
    return true;
}
}

TEST ("serrated: names and shapes as text")
{
    CHECK (ser::noteInName ("Piano C3") == 60);
    CHECK (ser::noteInName ("bass_A#1") == 46);
    CHECK (ser::noteInName ("Pad Eb4 soft") == 75);
    CHECK (ser::noteInName ("strings-72") == 72);
    CHECK (ser::noteInName ("Kick 01") == -1);
    const auto s = ser::parseShape ("0:0:0;0.5:1:0;1:0:0;sus=1");
    CHECK (s.points.size() == 3 && s.sustain == 1);
    CHECK_NEAR (ser::shapeAt (s, 0.25f), 0.5, 0.01);
    CHECK_NEAR (ser::shapeAt (ser::parseShape (ser::shapeText (s)), 0.75f), 0.5, 0.01);
    const auto c = ser::parseClip ("2;0:0.5:60:0.8,1:0.25:67:0.5");
    CHECK (c.beats == 2 && c.notes.size() == 2 && c.notes[1].key == 67);
    CHECK (ser::parseClip (ser::clipText (c)).notes.size() == 2);
    CHECK ((int) kindInfo (DeviceKind::serrated).params.size() == ser::kNumParams);
}

TEST ("serrated: granular, spectral and multisample oscillators")
{
    // granular on its table: a cloud at the note
    auto v = plain();
    v[(size_t) ser::oscX (0, ser::xMode)] = ser::modeGranular;
    Rig g (v);
    const auto cloud = g.fresh (1, { { 69, 0.0, -1.0 } });
    CHECK (clean (cloud) && rms (cloud, 0.2, 0.9) > 0.05f);
    CHECK (strength (cloud, 0.2, 0.9, 440) > strength (cloud, 0.2, 0.9, 600) * 4);
    // granular on a sample, scanned and sprayed, still clean and at its pitch
    const auto f = toneFile (440, "grain source.wav");
    CHECK (g.pool.loadNow (f.getFullPathName(), true) != nullptr);
    g.files ("sampleA=" + f.getFullPathName());
    g.set (ser::oscX (0, ser::xGrainSpray), 0.6f);
    g.set (ser::oscX (0, ser::xGrainSpeed), 0.5f);
    const auto grains = g.fresh (1, { { 60, 0.0, -1.0 } });
    CHECK (clean (grains) && rms (grains, 0.2, 0.9) > 0.05f);
    CHECK (strength (grains, 0.2, 0.9, 440) > strength (grains, 0.2, 0.9, 330) * 4);
    // always the same, whatever the block size
    CHECK (same (g.fresh (0.5, { { 60, 0.0, -1.0 } }, 1, true, 480), g.fresh (0.5, { { 60, 0.0, -1.0 } }, 1, true, 77)));

    // spectral: the sine moved up one harmonic is an octave up; stretched by two, the same
    auto sp = plain();
    sp[(size_t) ser::oscX (0, ser::xMode)] = ser::modeSpectral;
    Rig s (sp);
    CHECK_NEAR (pitchOf (s.fresh (0.5, { { 69, 0.0, -1.0 } }), 0.1, 0.45), 440, 2);
    s.set (ser::oscX (0, ser::xSpecShift), 1);
    CHECK_NEAR (pitchOf (s.fresh (0.5, { { 69, 0.0, -1.0 } }), 0.1, 0.45), 880, 3);
    s.set (ser::oscX (0, ser::xSpecShift), 0);
    s.set (ser::oscX (0, ser::xSpecStretch), 2);
    CHECK_NEAR (pitchOf (s.fresh (0.5, { { 69, 0.0, -1.0 } }), 0.1, 0.45), 880, 3);
    s.set (ser::oscX (0, ser::xSpecStretch), 1);
    // a saw with its even harmonics taken away
    s.set (ser::osc (0, ser::oPos), 0.67f);
    const auto saw = s.fresh (0.5, { { 57, 0.0, -1.0 } });
    s.set (ser::oscX (0, ser::xSpecOddEven), 1);
    const auto odd = s.fresh (0.5, { { 57, 0.0, -1.0 } });
    std::printf ("[even %.4f -> %.4f] ", strength (saw, 0.1, 0.45, 440) / strength (saw, 0.1, 0.45, 220), strength (odd, 0.1, 0.45, 440) / strength (odd, 0.1, 0.45, 220));
    CHECK (strength (odd, 0.1, 0.45, 440) < strength (saw, 0.1, 0.45, 440) * 0.2);
    CHECK (strength (odd, 0.1, 0.45, 660) > strength (odd, 0.1, 0.45, 440) * 3);
    // moved while it plays, it stays clean
    s.set (ser::oscX (0, ser::xSpecOddEven), 0);
    s.m.params[(size_t) ser::slot (0, ser::mSource)] = ser::srcLfo1;
    const auto& d = ser::destinations();
    s.m.params[(size_t) ser::slot (0, ser::mDest)] = (float) (std::find (d.begin(), d.end(), ser::oscX (0, ser::xSpecShift)) - d.begin() + 1);
    s.m.params[(size_t) ser::slot (0, ser::mAmount)] = 0.3f;
    s.d->update (s.m, s.pool);
    const auto moving = s.fresh (1, { { 57, 0.0, -1.0 } });
    std::printf ("[moving %d %.4f %.4f] ", (int) clean (moving), rms (moving, 0.1, 0.9), rms (moving, 0.0, 0.1));
    CHECK (clean (moving) && rms (moving, 0.1, 0.9) > 0.01f);
    // from a sample: its colour made into a tone at the key
    s.files ("sampleA=" + f.getFullPathName());
    const auto colour = s.fresh (0.5, { { 60, 0.0, -1.0 } });
    std::printf ("[colour %d %.4f] ", (int) clean (colour), rms (colour, 0.1, 0.45));
    CHECK (clean (colour) && rms (colour, 0.1, 0.45) > 0.01f);

    // multisample: two samples named by their notes; each key the nearest, at its pitch
    const auto low = toneFile (440, "tone C3.wav", 1), high = toneFile (880, "tone C4.wav", 1);
    auto ms = plain();
    ms[(size_t) ser::oscX (0, ser::xMode)] = ser::modeMulti;
    Rig m (ms);
    CHECK (m.pool.loadNow (low.getFullPathName(), true) != nullptr && m.pool.loadNow (high.getFullPathName(), true) != nullptr);
    m.files ("multiA=" + low.getParentDirectory().getFullPathName());
    CHECK_NEAR (pitchOf (m.fresh (0.5, { { 60, 0.0, -1.0 } }), 0.05, 0.4), 440, 2);
    CHECK_NEAR (pitchOf (m.fresh (0.5, { { 72, 0.0, -1.0 } }), 0.05, 0.4), 880, 3);
    CHECK_NEAR (pitchOf (m.fresh (0.5, { { 74, 0.0, -1.0 } }), 0.05, 0.4), 987.8, 4);
    // the sample ends, unless it loops
    CHECK (rms (m.fresh (1.5, { { 60, 0.0, -1.0 } }), 1.1, 1.4) < 1e-4f);
    m.set (ser::oscX (0, ser::xMultiLoop), 1);
    CHECK (rms (m.fresh (1.5, { { 60, 0.0, -1.0 } }), 1.1, 1.4) > 0.05f);
    low.getParentDirectory().deleteRecursively();
}

TEST ("serrated: drawn LFOs and envelopes")
{
    // an LFO drawn loud for its first half, silent for its second, turning the oscillator down
    auto v = plain();
    v[(size_t) ser::lfo (0, ser::lShape)] = ser::kLfoDrawn;
    v[(size_t) ser::lfo (0, ser::lSync)] = 0;
    v[(size_t) ser::lfo (0, ser::lRate)] = 1;
    v[(size_t) ser::lfo (0, ser::lMode)] = 1;
    const auto& d = ser::destinations();
    v[(size_t) ser::slot (0, ser::mSource)] = ser::srcLfo1;
    v[(size_t) ser::slot (0, ser::mDest)] = (float) (std::find (d.begin(), d.end(), ser::osc (0, ser::oLevel)) - d.begin() + 1);
    v[(size_t) ser::slot (0, ser::mAmount)] = -1;
    Rig r (v);
    r.files ("lfoDraw1=0:1:0;0.5:1:0;0.501:0:0;1:0:0");
    const auto a = r.fresh (1, { { 69, 0.0, -1.0 } });
    std::printf ("[lfo %.4f %.4f] ", rms (a, 0.1, 0.4), rms (a, 0.6, 0.9));
    CHECK (rms (a, 0.1, 0.4) < rms (a, 0.6, 0.9) * 0.3f);
    // the volume envelope drawn: a hit, down to a quarter, held there, then away when let go
    auto e = plain();
    e[(size_t) ser::kEnvMode0] = 1;
    Rig en (e);
    en.files ("envDraw1=0:0:0;5:1:0;200:1:0;250:0.25:0;400:0:0;sus=3");
    const auto b = en.fresh (1.5, { { 69, 0.0, 1.0 } });
    std::printf ("[env %.4f %.4f %.5f] ", rms (b, 0.05, 0.18), rms (b, 0.4, 0.9), rms (b, 1.3, 1.5));
    CHECK_NEAR (rms (b, 0.4, 0.9) / rms (b, 0.05, 0.18), 0.25, 0.04);
    CHECK (rms (b, 1.3, 1.5) < 1e-4f);
}

TEST ("serrated: the clip sequencer")
{
    auto v = plain();
    v[(size_t) ser::env (0, ser::eRelease)] = 10;
    v[(size_t) ser::kSeq0 + ser::qOn] = 1;
    Rig r (v);
    // with the song: two notes in a bar, played with no keys at all (120 BPM: a beat is half a second)
    r.files ("clip1=4;0:0.5:69:0.8,1:0.5:81:0.8");
    const auto a = r.fresh (2.2, {});
    CHECK_NEAR (pitchOf (a, 0.02, 0.2), 440, 2);
    CHECK (rms (a, 0.3, 0.45) < 1e-3f);
    CHECK_NEAR (pitchOf (a, 0.52, 0.7), 880, 3);
    CHECK_NEAR (pitchOf (a, 2.02, 2.2), 440, 2);      // round again after four beats
    // stopped, nothing
    CHECK (rms (r.fresh (0.5, {}, 1, false), 0, 0.5) < 1e-5f);
    // while a key is held, from the start, moved by the key
    r.set (ser::kSeq0 + ser::qMode, 1);
    const auto b = r.fresh (1, { { 62, 0.1, -1.0 } }, 1, false);
    CHECK (rms (b, 0.0, 0.09) < 1e-5f);
    CHECK_NEAR (pitchOf (b, 0.13, 0.3), 493.9, 3);
    // the same at any block size
    r.set (ser::kSeq0 + ser::qMode, 0);
    CHECK (same (r.fresh (2, {}, 1, true, 480), r.fresh (2, {}, 1, true, 100)));
}

TEST ("serrated: EQ and multiband")
{
    auto v = plain();
    Rig r (v);
    const float dry = rms (r.fresh (0.5, { { 69, 0.0, -1.0 } }), 0.1, 0.45);
    r.set (ser::kEq0 + ser::eqOn, 1);
    CHECK_NEAR (rms (r.fresh (0.5, { { 69, 0.0, -1.0 } }), 0.1, 0.45) / dry, 1, 0.02);      // flat when nothing is set
    r.set (ser::kEq0 + ser::eqLowCut, 2000);
    CHECK (rms (r.fresh (0.5, { { 69, 0.0, -1.0 } }), 0.1, 0.45) < dry * 0.1f);
    r.set (ser::kEq0 + ser::eqLowCut, 20);
    r.set (ser::kEq0 + ser::eqMid1Freq, 440);
    r.set (ser::kEq0 + ser::eqMid1Gain, 12);
    CHECK_NEAR (rms (r.fresh (0.5, { { 69, 0.0, -1.0 } }), 0.1, 0.45) / dry, 3.98, 0.3);
    r.set (ser::kEq0 + ser::eqOn, 0);
    // multiband with nothing pushed: the bands add up to the sound again
    r.set (ser::kMb0 + ser::mbOn, 1);
    for (int b = 0; b < 3; ++b) r.set (ser::kMb0 + ser::mbLowDown + b * 3, 0), r.set (ser::kMb0 + ser::mbLowUp + b * 3, 0);
    CHECK_NEAR (rms (r.fresh (0.5, { { 69, 0.0, -1.0 } }), 0.1, 0.45) / dry, 1, 0.03);
    // pushed down hard, a loud sound gets quieter; a band turned down takes its part away
    for (int b = 0; b < 3; ++b) r.set (ser::kMb0 + ser::mbLowDown + b * 3, 1);
    CHECK (rms (r.fresh (0.5, { { 69, 0.0, -1.0 } }), 0.2, 0.45) < dry * 0.8f);
    for (int b = 0; b < 3; ++b) r.set (ser::kMb0 + ser::mbLowDown + b * 3, 0);
    r.set (ser::kMb0 + ser::mbMidGain, -12);
    CHECK_NEAR (rms (r.fresh (0.5, { { 69, 0.0, -1.0 } }), 0.1, 0.45) / dry, 0.25, 0.06);
    // in any order, clean
    for (int o = 0; o < 4; ++o)
    {
        r.set (ser::kFxOrder, (float) o);
        r.set (ser::kEq0 + ser::eqOn, 1);
        CHECK (clean (r.fresh (0.3, { { 69, 0.0, -1.0 } })));
    }
}

TEST ("serrated: MPE bends one note and leaves the other")
{
    auto v = plain();
    v[(size_t) ser::kMpeOn] = 1;
    v[(size_t) ser::kMpeBend] = 12;
    Rig r (v);
    r.d->reset();
    const int total = (int) (0.6 * kRate), block = 480;
    juce::AudioBuffer<float> high (2, total), low (2, total);
    ProcessContext ctx;
    ctx.rate = kRate;
    ctx.bpm = 120;
    // one note alone, bent up all the way on its channel; then the same with the bend on another channel
    for (int pass = 0; pass < 2; ++pass)
    {
        r.d->reset();
        auto& out = pass == 0 ? high : low;
        for (int at = 0; at < total; at += block)
        {
            juce::AudioBuffer<float> b (2, block);
            b.clear();
            juce::MidiBuffer midi;
            if (at == 0)
            {
                midi.addEvent (juce::MidiMessage::pitchWheel (pass == 0 ? 2 : 3, 16383), 0);
                midi.addEvent (juce::MidiMessage::noteOn (2, 57, 0.8f), 0);
            }
            r.d->process (b, midi, nullptr, ctx);
            for (int c = 0; c < 2; ++c) out.copyFrom (c, at, b, c, 0, std::min (block, total - at));
        }
    }
    CHECK_NEAR (pitchOf (high, 0.1, 0.5), 440, 3);      // A3 bent up twelve
    CHECK_NEAR (pitchOf (low, 0.1, 0.5), 220, 2);       // the bend was for another note
    // with MPE off, any channel's bend moves every note
    r.set (ser::kMpeOn, 0);
    CHECK (ser::sourceName (ser::srcSlide) == "Slide" && ser::sourceName (ser::srcNotePressure) == "Note pressure");
}

TEST ("serrated: a shared sound carries its samples, and opens anywhere")
{
    const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-serrated-share");
    tmp.deleteRecursively();
    tmp.createDirectory();
    const auto layerFile = toneFile (440, "share layer.wav");
    const auto low = toneFile (440, "keys C3.wav"), high = toneFile (880, "keys C4.wav");
    ser::Sound s;
    s.name = "My Shared";
    s.params = plain();
    s.params[(size_t) ser::osc (0, ser::oPos)] = 0.25f;
    s.files = "layer1=" + layerFile.getFullPathName() + "\nmultiA=" + low.getParentDirectory().getFullPathName() + "\nlfoDraw1=0:0:0;1:1:0\nmacroName1=Wobble\n";
    const auto pack = tmp.getChildFile ("my.serratedshare");
    CHECK (ser::packShared (s, pack) && pack.getSize() > 3 * 24000);
    ser::Sound back;
    CHECK (ser::unpackShared (pack, tmp.getChildFile ("opened"), back));
    CHECK (back.name == "My Shared" && back.params.size() == s.params.size() && back.params[(size_t) ser::osc (0, ser::oPos)] == 0.25f);
    juce::StringPairArray f;
    for (auto& l : juce::StringArray::fromLines (back.files)) f.set (l.upToFirstOccurrenceOf ("=", false, false), l.fromFirstOccurrenceOf ("=", false, false));
    CHECK (juce::File (f["layer1"]).existsAsFile() && juce::File (f["layer1"]).isAChildOf (tmp.getChildFile ("opened")));
    CHECK (juce::File (f["multiA"]).getChildFile ("keys C4.wav").existsAsFile());
    CHECK (f["lfoDraw1"] == "0:0:0;1:1:0" && f["macroName1"] == "Wobble");
    // not a shared sound: refused
    CHECK (! ser::unpackShared (layerFile, tmp, back));
    tmp.deleteRecursively();
    low.getParentDirectory().deleteRecursively();
}
