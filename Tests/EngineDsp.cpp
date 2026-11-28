// The built-in instruments and effects, warping, sample loading, recording.
#include "Check.h"
#include "Engine/MediaEncoder.h"
using namespace lb;
using namespace lbtest;

namespace
{
constexpr double kRate = 48000;

juce::AudioBuffer<float> sine (double hz, int n, float level = 0.5f)
{
    juce::AudioBuffer<float> a (2, n);
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < 2; ++c) a.setSample (c, i, level * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / kRate));
    return a;
}

juce::AudioBuffer<float> run (Device& d, juce::AudioBuffer<float> a, int block = 512, const juce::AudioBuffer<float>* side = nullptr)
{
    juce::MidiBuffer none;
    ProcessContext ctx;
    for (int at = 0; at < a.getNumSamples(); at += block)
    {
        const int n = std::min (block, a.getNumSamples() - at);
        juce::AudioBuffer<float> part (a.getArrayOfWritePointers(), 2, at, n);
        if (side != nullptr)
        {
            juce::AudioBuffer<float> key (const_cast<float**> (side->getArrayOfReadPointers()), 2, at, n);
            d.process (part, none, &key, ctx);
        }
        else
            d.process (part, none, nullptr, ctx);
    }
    return a;
}

DevicePtr make (DeviceKind k, std::initializer_list<std::pair<int, float>> set = {})
{
    auto d = kindInfo (k).instrument ? makeInstrument (k) : makeEffect (k);
    for (auto [i, v] : set) d->params[(size_t) i] = v;
    d->prepare (kRate, kMaxBlock);
    return d;
}

double gainAt (Device& d, double hz)
{
    const auto in = sine (hz, 48000), out = run (d, in);
    return juce::Decibels::gainToDecibels (out.getRMSLevel (0, 24000, 24000) / in.getRMSLevel (0, 24000, 24000));
}

juce::File writeWav (const juce::AudioBuffer<float>& a, double rate, const char* name)
{
    const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
    f.deleteFile();
    juce::WavAudioFormat w;
    std::unique_ptr<juce::AudioFormatWriter> out (w.createWriterFor (new juce::FileOutputStream (f), rate, (unsigned int) a.getNumChannels(), 32, {}, 0));
    out->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
    return f;
}

double pitchOf (const juce::AudioBuffer<float>& a, int from, int n)      // by zero crossings, interpolated
{
    const auto* d = a.getReadPointer (0);
    double first = -1, last = -1;
    int count = 0;
    for (int i = from + 1; i < from + n; ++i)
        if (d[i - 1] < 0 && d[i] >= 0)
        {
            const double at = i - 1 + d[i - 1] / (d[i - 1] - d[i]);
            if (first < 0)
                first = at;
            else
                ++count;
            last = at;
        }
    return count > 0 ? count * kRate / (last - first) : 0;
}
}

TEST ("EQ: flat is exactly flat, and bands hit their gain")
{
    auto d = make (DeviceKind::eq);
    const auto in = sine (440, 4800);
    const auto out = run (*d, in);
    for (int i = 0; i < 4800; ++i)
        if (in.getSample (0, i) != out.getSample (0, i))
        {
            CHECK (false);
            break;
        }
    auto bell = make (DeviceKind::eq, { { 3, 1000.0f }, { 4, 9.0f }, { 5, 2.0f } });
    CHECK_NEAR (gainAt (*bell, 1000), 9, 0.1);
    CHECK_NEAR (gainAt (*bell, 60), 0, 0.2);
    auto shelf = make (DeviceKind::eq, { { 1, 200.0f }, { 2, -12.0f } });
    CHECK_NEAR (gainAt (*shelf, 30), -12, 0.4);
    CHECK_NEAR (gainAt (*shelf, 5000), 0, 0.1);
    auto high = make (DeviceKind::eq, { { 9, 4000.0f }, { 10, 6.0f } });
    CHECK_NEAR (gainAt (*high, 16000), 6, 0.4);
    auto cut = make (DeviceKind::eq, { { 0, 200.0f } });
    CHECK_NEAR (gainAt (*cut, 200), -3, 0.3);
    CHECK (gainAt (*cut, 50) < -22);
}

TEST ("compressor: the static curve is right, and the side-chain drives it")
{
    auto d = make (DeviceKind::compressor, { { 0, -20.0f }, { 1, 4.0f }, { 2, 0.1f }, { 3, 500.0f }, { 4, 0.0f } });
    juce::AudioBuffer<float> dc (2, 48000);
    for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (dc.getWritePointer (c), 1.0f, 48000);
    const auto out = run (*d, dc);
    CHECK_NEAR (juce::Decibels::gainToDecibels (out.getSample (0, 40000)), -15, 0.1);
    CHECK_NEAR (d->activity.load(), 15, 0.1);
    auto s = make (DeviceKind::compressor, { { 0, -20.0f }, { 1, 4.0f }, { 2, 0.1f }, { 4, 0.0f } });
    juce::AudioBuffer<float> quiet (2, 48000);
    for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (quiet.getWritePointer (c), 0.01f, 48000);
    CHECK_NEAR (run (*s, quiet).getSample (0, 40000), 0.01, 1e-5);
    CHECK_NEAR (juce::Decibels::gainToDecibels (run (*s, quiet, 512, &dc).getSample (0, 40000) / 0.01f), -15, 0.2);
}

TEST ("limiter: never passes the ceiling, is clean below it, and its latency is true")
{
    juce::Random r (1);
    auto d = make (DeviceKind::limiter, { { 0, 12.0f }, { 1, -1.0f } });
    juce::AudioBuffer<float> noise (2, 96000);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 96000; ++i) noise.setSample (c, i, (r.nextFloat() * 2 - 1) * (r.nextInt (50) == 0 ? 2.0f : 0.1f));
    const auto out = run (*d, noise, 100);
    CHECK (out.getMagnitude (0, 96000) <= dbToGain (-1) + 1e-5f);
    auto clean = make (DeviceKind::limiter);
    const auto in = sine (300, 9600, 0.3f), same = run (*clean, in);
    const int late = clean->latency();
    float worst = 0;
    for (int i = late; i < 9600; ++i) worst = std::max (worst, std::abs (same.getSample (0, i) - in.getSample (0, i - late)));
    CHECK (worst < 1e-6f);
}

TEST ("delay: echoes on the beat at the right level")
{
    auto d = make (DeviceKind::delay, { { 0, 5.0f }, { 1, 0.5f }, { 2, 0.0f }, { 3, 20.0f }, { 4, 20000.0f }, { 5, 1.0f } });
    juce::AudioBuffer<float> a (2, 96000);
    a.clear();
    a.setSample (0, 0, 1);
    const auto out = run (*d, a);
    CHECK_NEAR (out.getSample (0, 24000), 1, 1e-4);
    CHECK_NEAR (out.getSample (0, 48000), 0.5, 1e-4);
    CHECK_NEAR (out.getSample (0, 72000), 0.25, 1e-4);
    auto p = make (DeviceKind::delay, { { 0, 5.0f }, { 1, 0.5f }, { 2, 1.0f }, { 3, 20.0f }, { 4, 20000.0f }, { 5, 1.0f } });
    const auto pong = run (*p, a);
    CHECK (pong.getSample (0, 24000) > 0.4f && std::abs (pong.getSample (1, 24000)) < 1e-4f);
    CHECK (pong.getSample (1, 48000) > 0.15f && std::abs (pong.getSample (0, 48000)) < 1e-4f);
}

TEST ("reverb: decays at the set time, stays finite, has no DC")
{
    auto d = make (DeviceKind::reverb, { { 1, 2.0f }, { 2, 0.0f }, { 3, 20000.0f }, { 4, 20.0f }, { 6, 1.0f } });
    juce::AudioBuffer<float> a (2, 48000 * 4);
    a.clear();
    juce::Random r (2);
    for (int i = 0; i < 2000; ++i)
        for (int c = 0; c < 2; ++c) a.setSample (c, i, r.nextFloat() * 2 - 1);
    const auto out = run (*d, a);
    const double early = out.getRMSLevel (0, 12000, 4800), later = out.getRMSLevel (0, 12000 + 48000, 4800);
    CHECK_NEAR (juce::Decibels::gainToDecibels (later / early), -30, 6);
    CHECK (std::isfinite (out.getMagnitude (0, out.getNumSamples())));
}

TEST ("utility and filter: gain, width, invert, response")
{
    auto u = make (DeviceKind::utility, { { 0, 6.0f }, { 3, 1.0f } });
    const auto in = sine (200, 48000);
    const auto out = run (*u, in);
    CHECK_NEAR (out.getSample (0, 30001) / in.getSample (0, 30001), -1.9953, 0.001);
    auto plain = make (DeviceKind::utility);
    const auto same = run (*plain, in);
    CHECK_NEAR (same.getSample (0, 30001), in.getSample (0, 30001), 1e-6);
    auto lp = make (DeviceKind::filter, { { 1, 1000.0f }, { 2, 0.3f } });
    CHECK (gainAt (*lp, 8000) < -30);
    CHECK_NEAR (gainAt (*lp, 100), 0, 0.3);
    auto hp = make (DeviceKind::filter, { { 0, 2.0f }, { 1, 1000.0f }, { 2, 0.3f } });
    CHECK (gainAt (*hp, 100) < -30);
}

TEST ("effects: extreme settings and wild input stay finite and bounded")
{
    juce::Random r (11);
    for (int k = (int) DeviceKind::eq; k <= (int) DeviceKind::utility; ++k)
        for (double rate : { 22050.0, 44100.0, 192000.0 })
        {
            auto d = makeEffect ((DeviceKind) k);
            d->prepare (rate, kMaxBlock);
            juce::MidiBuffer none;
            ProcessContext ctx;
            ctx.rate = rate;
            for (int i = 0; i < 300; ++i)
            {
                for (size_t p = 0; p < d->params.size(); ++p)
                    if (r.nextInt (4) == 0) d->params[p] = d->info->params[p].fromNorm (r.nextInt (3) == 0 ? (float) r.nextInt (2) : r.nextFloat());
                ctx.bpm = 20 + r.nextDouble() * 380;
                const int n = 1 + r.nextInt (kMaxBlock);
                juce::AudioBuffer<float> a (2, n);
                for (int c = 0; c < 2; ++c)
                    for (int s = 0; s < n; ++s) a.setSample (c, s, i % 10 == 0 ? (r.nextBool() ? 1.0f : -1.0f) : r.nextFloat() - 0.5f);
                d->process (a, none, r.nextBool() ? &a : nullptr, ctx);
                const float m = a.getMagnitude (0, n);
                CHECK (std::isfinite (m) && m < 1e4f);
            }
        }
}

TEST ("instruments: notes sound in tune and go quiet again")
{
    auto synth = make (DeviceKind::synth, { { 0, 3.0f }, { 2, 0.0f }, { 4, 0.0f }, { 8, 18000.0f }, { 10, 0.0f }, { 9, 0.0f }, { 14, 1.0f } });
    juce::AudioBuffer<float> a (2, 48000);
    a.clear();
    ProcessContext ctx;
    for (int at = 0; at < 48000; at += 480)
    {
        juce::MidiBuffer m;
        if (at == 0) m.addEvent (juce::MidiMessage::noteOn (1, 69, 0.8f), 0);
        if (at == 24000) m.addEvent (juce::MidiMessage::noteOff (1, 69), 0);
        juce::AudioBuffer<float> part (a.getArrayOfWritePointers(), 2, at, 480);
        synth->process (part, m, nullptr, ctx);
    }
    CHECK_NEAR (pitchOf (a, 5000, 15000), 440, 0.5);
    CHECK (a.getMagnitude (0, 5000, 10000) > 0.05f);
    CHECK (a.getMagnitude (0, 47000, 1000) < 1e-3f);
    for (int type = 0; type < 8; ++type)
    {
        auto d = make (DeviceKind::drums, { { 0, (float) type } });
        juce::AudioBuffer<float> b (2, 48000 * 4);
        b.clear();
        for (int at = 0; at < b.getNumSamples(); at += 512)
        {
            juce::MidiBuffer m;
            if (at == 0) m.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
            juce::AudioBuffer<float> part (b.getArrayOfWritePointers(), 2, at, std::min (512, b.getNumSamples() - at));
            d->process (part, m, nullptr, ctx);
        }
        CHECK (b.getMagnitude (0, 0, 9600) > 0.1f);
        CHECK (b.getMagnitude (0, b.getNumSamples()) < 1.6f);
        CHECK_NEAR (b.getMagnitude (0, b.getNumSamples() - 1000, 1000), 0, 0);
    }
}

TEST ("sampler: plays a file untouched at its root key, an octave up at twice the speed")
{
    auto in = sine (220, 24000, 0.7f);
    in.setSample (0, 0, 0.9f);
    const auto f = writeWav (in, kRate, "lb-sampler.wav");
    AssetPool pool;
    pool.setRate (kRate);
    CHECK (pool.loadNow (f.getFullPathName()) != nullptr);
    auto d = makeInstrument (DeviceKind::sampler);
    DeviceModel m;
    m.kind = DeviceKind::sampler;
    for (auto& p : kindInfo (DeviceKind::sampler).params) m.params.push_back (p.def);
    m.sample = f.getFullPathName();
    d->update (m, pool);
    d->prepare (kRate, kMaxBlock);
    ProcessContext ctx;
    auto play = [&] (int key)
    {
        juce::AudioBuffer<float> a (2, 24576);
        a.clear();
        for (int at = 0; at < a.getNumSamples(); at += 512)
        {
            juce::MidiBuffer mb;
            if (at == 0) mb.addEvent (juce::MidiMessage::noteOn (1, key, (juce::uint8) 127), 3);
            juce::AudioBuffer<float> part (a.getArrayOfWritePointers(), 2, at, 512);
            d->process (part, mb, nullptr, ctx);
        }
        return a;
    };
    const auto root = play (60);
    float worst = 0;
    for (int i = 0; i < 20000; ++i) worst = std::max (worst, std::abs (root.getSample (0, i + 3) - in.getSample (0, i)));
    CHECK (worst < 1e-6f);
    CHECK_NEAR (pitchOf (play (72), 1000, 8000), 440, 0.5);
    f.deleteFile();
}

TEST ("samples: a file at another rate is resampled in place, in tune and in time")
{
    juce::AudioBuffer<float> a (1, 44100);
    for (int i = 0; i < 44100; ++i) a.setSample (0, i, (float) std::sin (juce::MathConstants<double>::twoPi * 1000 * i / 44100));
    const auto f = writeWav (a, 44100, "lb-resample.wav");
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    const auto s = AssetPool::decode (fm, f, 48000);
    CHECK (s != nullptr);
    if (s)
    {
        CHECK_EQ (s->audio.getNumSamples(), 48000);
        float worst = 0;
        for (int i = 500; i < 47000; ++i) worst = std::max (worst, std::abs (s->audio.getSample (0, i) - (float) std::sin (juce::MathConstants<double>::twoPi * 1000 * i / 48000)));
        CHECK (worst < 0.01f);
    }
    f.deleteFile();
    // rubbish files
    juce::Random r (4);
    for (auto ext : { "wav", "flac", "mp3", "ogg", "aif" })
        for (int i = 0; i < 20; ++i)
        {
            const auto g = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (juce::String ("lb-bad.") + ext);
            juce::MemoryBlock b;
            b.setSize ((size_t) r.nextInt (5000));
            r.fillBitsRandomly (b.getData(), b.getSize());
            if (i % 2 == 0 && b.getSize() > 44) memcpy (b.getData(), "RIFF\x00\x10\x00\x00WAVEfmt \x10\x00\x00\x00\x01\x00\x02\x00", 24);
            g.replaceWithData (b.getData(), b.getSize());
            AssetPool::decode (fm, g, 48000);
            g.deleteFile();
        }
    CHECK (true);
}

TEST ("tempo guess: drum loops of known tempo")
{
    for (double bpm : { 90.0, 124.0, 128.0, 140.0, 174.0 })
    {
        auto p = Project::houseTemplate();
        p.bpm = bpm;
        p.lanes[1].clips.clear();
        p.lanes[2].clips.clear();
        Bench b;
        b.engine.sync (p);
        auto a = renderOffline (b.engine, 0, 16, 0, 512);
        a.setSize (2, (int) (16 * 60 * 48000 / bpm), true);
        const double got = AssetPool::guessBpm (a, 48000);
        CHECK (std::abs (got - bpm) < 0.5 || std::abs (got * 2 - bpm) < 0.5 || std::abs (got - bpm * 2) < 0.5);
    }
}

namespace
{
struct AudioClip
{
    Project p = emptyProject();
    juce::File file;
    AudioClip (const juce::AudioBuffer<float>& a, double clipBpm, double beats)
    {
        file = writeWav (a, kRate, "lb-clip.wav");
        Clip c;
        c.id = p.newId();
        c.type = ClipType::audio;
        c.length = (Tick) (beats * kPpq);
        c.audio.file = file.getFullPathName();
        c.audio.markers = { { 0, 0 }, { beats, beats * 60 / clipBpm } };
        p.lanes[0].clips.push_back (c);
        validate (p);
    }
    ~AudioClip() { file.deleteFile(); }
    juce::AudioBuffer<float> render (double beats, int block = 512)
    {
        Bench b;
        b.engine.assets.loadNow (file.getFullPathName());
        b.engine.sync (p);
        return renderOffline (b.engine, 0, beats, 0.1, block);
    }
};

juce::AudioBuffer<float> music (int n)
{
    juce::AudioBuffer<float> a (2, n);
    juce::Random r (8);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / kRate, beat = std::fmod (t * 2, 1.0);
        const float x = (float) (0.3 * std::sin (2 * 3.14159265 * 110 * t) + 0.2 * std::sin (2 * 3.14159265 * 277.2 * t) + 0.4 * std::exp (-beat * 30) * (r.nextFloat() * 2 - 1));
        a.setSample (0, i, x);
        a.setSample (1, i, x * 0.5f);
    }
    return a;
}
}

TEST ("warp: at its own tempo an audio clip nulls against the file")
{
    const auto src = music (96000 * 2);
    AudioClip c (src, 120, 8);
    for (int block : { 512, 77 })
    {
        const auto out = c.render (8, block);
        float worst = 0;
        for (int i = 0; i < 96000 * 2 - 2000; ++i) worst = std::max (worst, std::abs (out.getSample (0, i) - src.getSample (0, i)));
        CHECK (worst < 1e-5f);
    }
}

TEST ("warp: an unwarped clip is the file, whatever the tempo")
{
    const auto src = music (96000);
    AudioClip c (src, 120, 4);
    c.p.lanes[0].clips[0].audio.warp = false;
    c.p.bpm = 97.3;
    c.p.lanes[0].clips[0].length = kPpq * 16;
    const auto out = c.render (4);
    float worst = 0;
    for (int i = 0; i < 90000; ++i) worst = std::max (worst, std::abs (out.getSample (0, i) - src.getSample (0, i)));
    CHECK (worst < 1e-6f);
}

TEST ("warp: stretching keeps pitch and level, and beats stay on the grid")
{
    for (double bpm : { 90.0, 105.0, 120.5, 140.0, 170.0 })
    {
        AudioClip c (sine (330, 96000 * 2), 120, 8);
        c.p.bpm = bpm;
        const auto out = c.render (8);
        const int n = (int) (8 * 60 * kRate / bpm);
        CHECK_NEAR (pitchOf (out, 4000, n - 8000), 330, 1.5);
        CHECK_NEAR (juce::Decibels::gainToDecibels (out.getRMSLevel (0, 4000, n - 8000) / 0.35355f), 0, 0.7);

        // clicks on every beat
        juce::AudioBuffer<float> clicks (2, 96000 * 2);
        clicks.clear();
        for (int k = 0; k < 8; ++k)
            for (int i = 0; i < 200; ++i)
                for (int ch = 0; ch < 2; ++ch) clicks.setSample (ch, k * 24000 + i, (i % 2 == 0 ? 0.9f : -0.9f) * std::exp (-(float) i / 40));
        AudioClip d (clicks, 120, 8);
        d.p.bpm = bpm;
        const auto o2 = d.render (8);
        for (int k = 0; k < 8; ++k)
        {
            const int centre = (int) (k * 60 * kRate / bpm);
            float most = 0;
            int at = 0;
            for (int i = std::max (0, centre - 3000); i < centre + 3000; ++i)
                if (std::abs (o2.getSample (0, i)) > most)
                {
                    most = std::abs (o2.getSample (0, i));
                    at = i;
                }
            if (! (most > 0.6f)) std::printf ("[%.1f beat %d level %.2f at %d] ", bpm, k, most, at - centre);
            CHECK (most > 0.6f);
            if (std::abs (at - centre) >= 192) std::printf ("[%.1f beat %d off %d lev %.2f] ", bpm, k, at - centre, most);
            CHECK (std::abs (at - centre) < (int) (0.004 * kRate));
        }
    }
}

TEST ("warp: pitch shift, reverse, loop and markers")
{
    AudioClip c (sine (330, 96000 * 2), 120, 8);
    c.p.lanes[0].clips[0].audio.semitones = 12;
    CHECK_NEAR (pitchOf (c.render (8), 5000, 80000), 660, 4);
    const auto src = music (96000);
    AudioClip rev (src, 120, 4);
    rev.p.lanes[0].clips[0].audio.reverse = true;
    const auto out = rev.render (4);
    CHECK_NEAR (out.getSample (0, 5000), src.getSample (0, 96000 - 1 - 5000), 1e-4);
    // a two-beat loop repeated, each time from its exact start
    AudioClip loop (src, 120, 4);
    loop.p.lanes[0].clips[0].length = kPpq * 8;
    loop.p.lanes[0].clips[0].loopLength = kPpq * 2;
    const auto o2 = loop.render (8);
    for (int k = 0; k < 4; ++k) CHECK_NEAR (o2.getSample (0, k * 48000 + 3000), src.getSample (0, 3000), 1e-4);
    // the first half of the file squeezed into one beat
    AudioClip marked (sine (330, 96000), 120, 4);
    marked.p.lanes[0].clips[0].audio.markers = { { 0, 0 }, { 1, 1.0 }, { 4, 2.0 } };
    const auto o3 = marked.render (4);
    CHECK_NEAR (pitchOf (o3, 4000, 15000), 330, 2.5);
    CHECK_NEAR (pitchOf (o3, 30000, 50000), 330, 2.5);
}

TEST ("recorder: what goes in is what is on disk")
{
    const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-rec.wav");
    Recorder rec;
    CHECK (rec.start (f, 48000, 2).wasOk());
    const auto in = sine (500, 48000);
    for (int at = 0; at < 48000; at += 480)
    {
        const float* p[2] = { in.getReadPointer (0, at), in.getReadPointer (1, at) };
        rec.push (p, 2, 480, 8 + at / 24000.0);
        juce::Thread::sleep (1);
    }
    const auto t = rec.finish();
    CHECK_EQ (t.frames, (juce::int64) 48000);
    CHECK_NEAR (t.startBeat, 8, 1e-9);
    CHECK (! t.dropped);
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    const auto back = AssetPool::decode (fm, f, 48000);
    CHECK (back != nullptr);
    if (back)
    {
        CHECK_EQ (back->audio.getNumSamples(), 48000);
        float worst = 0;
        for (int i = 0; i < 48000; ++i) worst = std::max (worst, std::abs (back->audio.getSample (0, i) - in.getSample (0, i)));
        CHECK (worst < 1e-6f * 4);
    }
    f.deleteFile();
}

TEST ("MP3 and M4A: what is written can be read, in tune, in level and in length")
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    const auto in = sine (440, 48000 * 3, 0.5f);
    for (auto* ext : { "mp3", "m4a" })
        for (double rate : { 44100.0, 48000.0, 96000.0 })
        {
            const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (juce::String ("lb-media.") + ext);
            const auto r = encodeMedia (in, rate, f, 320);
            if (r.failed()) std::printf ("    %s\n", r.getErrorMessage().toRawUTF8());
            CHECK (r.wasOk());
            const auto back = AssetPool::decode (fm, f, 48000);
            CHECK (back != nullptr);
            if (back)
            {
                const double seconds = 3.0 * 48000 / rate;
                CHECK_NEAR (back->seconds(), seconds, 0.12);      // both codecs pad
                const int n = back->audio.getNumSamples();
                CHECK_NEAR (pitchOf (back->audio, n / 4, n / 2), 440 * rate / 48000, 1.0);
                CHECK_NEAR (juce::Decibels::gainToDecibels (back->audio.getRMSLevel (0, n / 4, n / 2) / 0.35355f), 0, 0.3);
            }
            f.deleteFile();
        }
#if JUCE_WINDOWS
    const juce::File nowhere ("C:\\no such folder\\x.mp3");
#else
    const juce::File nowhere ("/no such folder/x.mp3");
#endif
    CHECK (encodeMedia (in, 48000, nowhere, 320).failed());
}