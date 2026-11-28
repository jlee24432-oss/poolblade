// Long files: streamed from disk they must sound exactly as from memory, and a slow disk must never hold up the sound.
#include "Check.h"
#include <juce_events/juce_events.h>
#include <thread>

using namespace lb;
using namespace lbtest;

namespace
{
juce::File folder()
{
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-stream-" + juce::Uuid().toString());
    f.createDirectory();
    return f;
}

// Something with attacks, tone and noise, different left and right.
juce::File makeFile (const juce::File& f, double seconds, double rate, int channels = 2)
{
    juce::AudioBuffer<float> b (channels, (int) (seconds * rate));
    juce::Random r (7);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / rate, hit = std::exp (-30 * std::fmod (t, 0.5));
        for (int c = 0; c < channels; ++c) b.setSample (c, i, (float) (0.3 * std::sin (t * (500 + 70 * c) * 6.2831853) * (0.4 + 0.6 * hit) + 0.3 * hit * (r.nextFloat() - 0.5f)));
    }
    std::unique_ptr<juce::AudioFormatWriter> w;
    if (f.hasFileExtension ("flac"))
        w.reset (juce::FlacAudioFormat().createWriterFor (new juce::FileOutputStream (f), rate, (unsigned) channels, 24, {}, 5));
    else
        w.reset (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), rate, (unsigned) channels, 24, {}, 0));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return f;
}

float difference (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    float worst = 0;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < std::min (a.getNumSamples(), b.getNumSamples()); ++i) worst = std::max (worst, std::abs (a.getSample (c, i) - b.getSample (c, i)));
    return worst;
}

Clip audioClip (Project& p, const juce::File& f, double beats, double seconds)
{
    Clip c;
    c.id = p.newId();
    c.type = ClipType::audio;
    c.length = (Tick) (beats * kPpq);
    c.audio.file = f.getFullPathName();
    c.audio.markers = { { 0, 0 }, { seconds * 2, seconds } };
    return c;
}
}

TEST ("streaming: a long file reads back exactly as it does from memory")
{
    const auto dir = folder();
    for (auto [name, rate, ch] :
         { std::tuple ("a.wav", 48000.0, 2), { "b.wav", 48000.0, 1 }, { "c.wav", 44100.0, 2 }, { "d.flac", 48000.0, 2 }, { "e.wav", 96000.0, 2 }, { "f.flac", 44100.0, 1 } })
    {
        const auto f = makeFile (dir.getChildFile (name), 7.3, rate, ch);
        AssetPool pool;
        pool.setCacheFolder (dir.getChildFile ("cache"));
        const auto whole = pool.loadNow (f.getFullPathName(), true);
        pool.streamOver = 2;
        CHECK (pool.isLong (f));
        for (int again = 0; again < 2; ++again)
        {
            pool.forget (f.getFullPathName());      // the second time from what was kept
            const auto s = pool.loadNow (f.getFullPathName());
            CHECK (whole && s && s->stream && ! whole->stream);
            if (! whole || ! s || ! s->stream) continue;
            CHECK_EQ (s->length(), whole->length());
            CHECK_NEAR (s->bpm, whole->bpm, 0);
            CHECK (s->peaks == whole->peaks && s->coarse == whole->coarse);
            CHECK (s->onsets == whole->onsets);
            CHECK (s->stream->waitFor (0, s->length(), 5000));
            float worst = 0;
            for (int c = 0; c < 2; ++c)
                for (int i = -2; i < s->length() + 2; ++i) worst = std::max (worst, std::abs (s->get (c, i) - whole->get (c, i)));
            CHECK (worst == 0);
        }
        // a converted copy only when one is needed
        CHECK_EQ (dir.getChildFile ("cache").getNumberOfChildFiles (juce::File::findFiles, "*.lbcache"), juce::String (name) == "c.wav"    ? 1
                                                                                                         : juce::String (name) == "d.flac" ? 2
                                                                                                         : juce::String (name) == "e.wav"  ? 3
                                                                                                         : juce::String (name) == "f.flac" ? 4
                                                                                                                                           : 0);
    }
    dir.deleteRecursively();
}

TEST ("streaming: warped, pitched, reversed, looped and free clips are the same to the bit")
{
    const auto dir = folder();
    const auto f = makeFile (dir.getChildFile ("x.wav"), 12, 44100);
    for (int kind = 0; kind < 6; ++kind)
    {
        juce::AudioBuffer<float> out[2];
        for (int streamed = 0; streamed < 2; ++streamed)
        {
            Bench b;
            b.engine.assets.setCacheFolder (dir.getChildFile ("cache"));
            b.engine.assets.streamOver = streamed != 0 ? 2 : 1000;
            const auto a = b.engine.assets.loadNow (f.getFullPathName());
            CHECK (a && (a->stream != nullptr) == (streamed != 0));
            auto p = emptyProject();
            p.bpm = 133;
            auto c = audioClip (p, f, 20, 12);
            c.start = kPpq;
            c.offset = kind * kPpq / 3;
            c.audio.warp = kind != 1;
            c.audio.tonal = kind == 2;
            c.audio.reverse = kind == 3 || kind == 5;
            if (kind == 4) c.audio.semitones = 5;
            if (kind == 5) c.loopLength = kPpq * 3;
            p.lanes[0].clips.push_back (c);
            validate (p);
            b.engine.sync (p);
            out[streamed] = renderOffline (b.engine, 0, 20, 0.2, 512);
        }
        CHECK (out[0].getMagnitude (0, out[0].getNumSamples()) > 0.05f);
        CHECK_EQ (out[0].getNumSamples(), out[1].getNumSamples());
        CHECK (difference (out[0], out[1]) == 0);
    }
    dir.deleteRecursively();
}

TEST ("streaming: played live it is the same, and nothing is late")
{
    const auto dir = folder();
    const auto f = makeFile (dir.getChildFile ("x.wav"), 25, 48000);
    juce::AudioBuffer<float> out[2] { { 2, 48000 * 8 }, { 2, 48000 * 8 } };
    for (int streamed = 0; streamed < 2; ++streamed)
    {
        Bench b;
        b.engine.assets.setCacheFolder (dir.getChildFile ("cache"));
        b.engine.assets.streamOver = streamed != 0 ? 2 : 1000;
        b.engine.assets.loadNow (f.getFullPathName());
        auto p = emptyProject();
        p.bpm = 120;
        auto c = audioClip (p, f, 6, 25);
        c.start = kPpq;      // found ahead of time
        p.lanes[0].clips.push_back (c);
        auto d = audioClip (p, f, 6, 25);
        d.start = kPpq * 8;
        d.offset = kPpq * 20;
        p.lanes[1].clips.push_back (d);
        validate (p);
        b.engine.sync (p);
        juce::Thread::sleep (200);
        b.engine.play();
        for (int i = 0; i + 480 <= out[streamed].getNumSamples(); i += 480)
        {
            float* o[] = { out[streamed].getWritePointer (0, i), out[streamed].getWritePointer (1, i) };
            b.engine.process (nullptr, 0, o, 2, 480);
            juce::Thread::sleep (4);      // twice real time
        }
        CHECK_EQ (b.engine.getLatePieces(), 0);
        if (streamed != 0) CHECK (b.engine.assets.streamer->pagesInUse() < 40);      // of 73
    }
    CHECK (out[0].getMagnitude (0, out[0].getNumSamples()) > 0.05f);
    CHECK (difference (out[0], out[1]) == 0);
    dir.deleteRecursively();
}

TEST ("streaming: a slow disk leaves gaps without clicks, never holds up the sound, and catches up")
{
    const auto dir = folder();
    // steady and smooth, so that any step is a fault
    const auto f = dir.getChildFile ("sine.wav");
    {
        juce::AudioBuffer<float> b (2, 48000 * 40);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, 0.5f * (float) std::sin (i * 0.02));
        std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), 48000, 2, 24, {}, 0));
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    Bench b;
    b.engine.assets.setCacheFolder (dir.getChildFile ("cache"));
    b.engine.assets.streamOver = 2;
    b.engine.assets.loadNow (f.getFullPathName());
    auto p = emptyProject();
    p.bpm = 120;
    auto c = audioClip (p, f, 80, 40);
    c.audio.warp = false;
    p.lanes[0].clips.push_back (c);
    validate (p);
    b.engine.sync (p);
    juce::Thread::sleep (100);
    b.engine.play();
    juce::Random r (2);
    float last = 0, step = 0;
    double slowest = 0;
    juce::AudioBuffer<float> out (2, 480);
    int silent = 0, sounding = 0;
    for (int i = 0; i < 900; ++i)
    {
        if (i == 100) b.engine.assets.streamer->slowDown = 450;      // a page lasts 341 ms: it cannot keep up
        if (i == 500) b.engine.assets.streamer->slowDown = 0;
        if (i > 100 && i < 500 && i % 90 == 0) b.engine.seek (r.nextInt (70));
        const double t = juce::Time::getMillisecondCounterHiRes();
        b.engine.process (nullptr, 0, out.getArrayOfWritePointers(), 2, 480);
        slowest = std::max (slowest, juce::Time::getMillisecondCounterHiRes() - t);
        for (int k = 0; k < 480; ++k)
        {
            step = std::max (step, std::abs (out.getSample (0, k) - last));
            last = out.getSample (0, k);
        }
        (out.getMagnitude (0, 480) > 0.1f ? sounding : silent)++;
        juce::Thread::sleep (5);
    }
    std::printf ("[late %d, silent blocks %d, sounding %d, largest step %.4f, slowest block %.2f ms] ", b.engine.getLatePieces(), silent, sounding, step, slowest);
    CHECK (b.engine.getLatePieces() > 0);
    CHECK (sounding > 300);
    CHECK (slowest < 5);
    CHECK (step < 0.03f);      // the tone itself moves by 0.01
    CHECK (out.getMagnitude (0, 480) > 0.1f);
    dir.deleteRecursively();
}

TEST ("streaming: files that vanish, change or are damaged")
{
    const auto dir = folder();
    AssetPool pool;
    pool.setCacheFolder (dir.getChildFile ("cache"));
    pool.streamOver = 2;
    const auto f = makeFile (dir.getChildFile ("x.flac"), 6, 48000);
    auto a = pool.loadNow (f.getFullPathName());
    CHECK (a && a->stream);
    // rubbish in what was kept is noticed and made again
    juce::Random r (3);
    for (int i = 0; i < 20; ++i)
    {
        a.reset();
        pool.forget (f.getFullPathName());
        for (auto& x : dir.getChildFile ("cache").findChildFiles (juce::File::findFiles, false, i % 2 == 0 ? "*.lbindex" : "*.lbcache"))
        {
            juce::MemoryBlock b;
            x.loadFileAsData (b);
            b.setSize ((size_t) r.nextInt ((int) b.getSize()));
            if (b.getSize() > 64 && i % 4 == 0) b.setSize (64);
            x.replaceWithData (b.getData(), b.getSize());
        }
        a = pool.loadNow (f.getFullPathName());
        CHECK (a && a->stream && a->length() == 288000);
        CHECK (a->stream->waitFor (0, 48000, 3000) && std::abs (a->get (0, 1000)) < 1);
    }
    // the copy is cut short while in use: silence, no harm
    for (auto& x : dir.getChildFile ("cache").findChildFiles (juce::File::findFiles, false, "*.lbcache")) x.replaceWithData ("x", 1);
    a->stream->waitFor (200000, 288000, 3000);
    float top = 0;
    for (int i = 0; i < a->length(); ++i) top = std::max (top, std::abs (a->get (0, i)));
    CHECK (std::isfinite (top) && top <= 1);
    // the original changed: another fingerprint, so it is read again
    a.reset();
    pool.forget (f.getFullPathName());
    f.deleteFile();
    makeFile (f, 9, 48000);
    a = pool.loadNow (f.getFullPathName());
    CHECK (a && a->length() == 9 * 48000);
    a.reset();
    pool.forget (f.getFullPathName());
    f.deleteFile();
    CHECK (pool.loadNow (f.getFullPathName()) == nullptr);
    dir.deleteRecursively();
}

TEST ("streaming: an hour and a half costs little memory, opens at once and seeks")
{
    const auto dir = folder();
    const auto f = dir.getChildFile ("long.wav");
    constexpr int kSeconds = 5400;
    {
        // the sample says where it is
        std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), 48000, 2, 16, {}, 0));
        juce::AudioBuffer<float> b (2, 48000);
        for (int s = 0; s < kSeconds; ++s)
        {
            for (int i = 0; i < 48000; ++i)
            {
                b.setSample (0, i, (float) s / 8192.0f);
                b.setSample (1, i, (float) (i / 48) / 2048.0f);
            }
            w->writeFromAudioSampleBuffer (b, 0, 48000);
        }
    }
    AssetPool pool;
    pool.setCacheFolder (dir.getChildFile ("cache"));
    double t = juce::Time::getMillisecondCounterHiRes();
    const auto facts = pool.facts (f.getFullPathName());
    const double quick = juce::Time::getMillisecondCounterHiRes() - t;
    CHECK_NEAR (facts.seconds, kSeconds, 0.01);
    t = juce::Time::getMillisecondCounterHiRes();
    auto a = pool.loadNow (f.getFullPathName());
    const double first = juce::Time::getMillisecondCounterHiRes() - t;
    CHECK (a && a->stream);
    a.reset();
    pool.forget (f.getFullPathName());
    t = juce::Time::getMillisecondCounterHiRes();
    a = pool.loadNow (f.getFullPathName());
    const double second = juce::Time::getMillisecondCounterHiRes() - t;
    double slowest = 0;
    juce::Random r (1);
    for (int i = 0; i < 60; ++i)
    {
        const int at = r.nextInt (kSeconds - 2) * 48000 + r.nextInt (48000);
        t = juce::Time::getMillisecondCounterHiRes();
        CHECK (a->stream->waitFor (at, at + 48000, 5000));
        slowest = std::max (slowest, juce::Time::getMillisecondCounterHiRes() - t);
        CHECK_NEAR (a->get (0, at), (float) (at / 48000) / 8192.0f, 0.0001);
        CHECK_NEAR (a->get (1, at), (float) (at % 48000 / 48) / 2048.0f, 0.0001);
    }
    const int pages = pool.streamer->pagesInUse();
    std::printf ("[facts %.0f ms, first look %.0f ms, again %.0f ms, slowest seek %.1f ms, %d pages of %d] ", quick, first, second, slowest, pages, a->length() / Stream::kPage);
    CHECK (quick < 3000 && second < 2000);
    juce::Thread::sleep (6000);
    CHECK_EQ (pool.streamer->pagesInUse(), 0);      // given back when nobody wants them
    dir.deleteRecursively();
}

TEST ("streaming: plans come and go while it plays")
{
    const auto dir = folder();
    const auto f = makeFile (dir.getChildFile ("x.wav"), 20, 48000), g = makeFile (dir.getChildFile ("y.flac"), 20, 44100);
    Bench b;
    b.engine.assets.setCacheFolder (dir.getChildFile ("cache"));
    b.engine.assets.streamOver = 2;
    std::atomic<bool> quit { false };
    std::atomic<int> bad { 0 };
    std::thread audio (
        [&]
        {
            juce::AudioBuffer<float> o (2, 256);
            while (! quit)
            {
                b.engine.process (nullptr, 0, o.getArrayOfWritePointers(), 2, 256);
                const float m = o.getMagnitude (0, 256);
                if (! std::isfinite (m) || m > 2.01f) ++bad;
                juce::Thread::sleep (1);
            }
        });
    b.engine.play();
    juce::Random r (5);
    for (int i = 0; i < 250; ++i)
    {
        auto p = emptyProject();
        for (int k = r.nextInt (4); --k >= 0;)
        {
            auto c = audioClip (p, r.nextBool() ? f : g, 1 + r.nextInt (30), 20);
            c.start = r.nextInt (16) * kPpq;
            c.offset = r.nextInt (20) * kPpq;
            c.audio.reverse = r.nextInt (4) == 0;
            if (r.nextInt (3) == 0) c.loopLength = kPpq;
            p.lanes[(size_t) k].clips.push_back (c);
            c.id = p.newId();
            p.lanes[(size_t) k].slots[0] = c;
        }
        validate (p);
        b.engine.sync (p);
        if (i % 5 == 0) b.engine.seek (r.nextInt (30));
        if (i % 17 == 0) b.engine.launchNow (p.lanes[0].id, p.lanes[0].slots[0] ? p.lanes[0].slots[0]->id : 0);
        if (i % 23 == 0)
        {
            b.engine.assets.forget (f.getFullPathName());
            b.engine.assets.forget (g.getFullPathName());
        }
        juce::MessageManager::getInstance()->runDispatchLoopUntil (8);
        b.engine.pump();
    }
    quit = true;
    audio.join();
    CHECK_EQ (bad.load(), 0);
    dir.deleteRecursively();
}
