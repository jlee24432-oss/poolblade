// Recording real instruments: inputs, monitoring, takes, the amplifier and the tuner.
#include "Check.h"
#include "Core/InputKind.h"
#include "Core/Merge.h"
#include "Core/ProjectIO.h"
#include "Engine/Transcribe.h"

using namespace lb;
using namespace lbtest;

TEST ("recording: what is played in is heard on its track, when it should be")
{
    Bench b;
    auto p = emptyProject();
    const Id track = p.addTrack ("Guitar").id;
    auto& lane = p.addLane ("Guitar");
    lane.track = track;
    lane.input = 2;
    const Id id = lane.id;
    p.lane (id)->inputGain = 6.0206f;
    b.engine.sync (p);
    std::vector<float> one (48000, 0.1f), two (48000, 0.2f), l (48000), r (48000);
    const float* in[2] = { one.data(), two.data() };
    float* out[2] = { l.data(), r.data() };
    const auto run = [&]
    {
        for (int at = 0; at < 48000; at += 480)
        {
            const float* i2[2] = { in[0] + at, in[1] + at };
            float* o2[2] = { out[0] + at, out[1] + at };
            b.engine.process (i2, 2, o2, 2, 480);
        }
        b.engine.pump();
        return l[40000];
    };
    CHECK_NEAR (run(), 0, 1e-6);      // not asked for
    p.lane (id)->monitor = 1;
    b.engine.sync (p);
    CHECK_NEAR (run(), 0, 1e-6);      // not armed
    b.engine.builder.lane (id)->armed = true;
    const float v = run();
    CHECK_NEAR (v, 0.4, 0.002);      // input 2, twice as loud
    CHECK_NEAR (r[40000], 0.4, 0.002);
    float step = 0;
    for (int i = 1; i < 48000; ++i) step = std::max (step, std::abs (l[(size_t) i] - l[(size_t) i - 1]));
    CHECK (step < 0.01f);         // it comes in without a click
    p.lane (id)->input = -1;      // both
    p.lane (id)->inputGain = 0;
    b.engine.sync (p);
    run();
    CHECK_NEAR (l[40000], 0.1, 0.002);
    CHECK_NEAR (r[40000], 0.2, 0.002);
    p.lane (id)->input = 31;      // there is no such input
    b.engine.sync (p);
    CHECK_NEAR (run(), 0, 1e-6);
    p.lane (id)->input = 1;
    p.lane (id)->mute = true;
    b.engine.sync (p);
    run();
    CHECK_NEAR (run(), 0, 1e-6);
    // and never in an export
    p.lane (id)->mute = false;
    p.lane (id)->monitor = 2;
    b.engine.sync (p);
    b.run (4800);
    CHECK (renderOffline (b.engine, 0, 4, 0, 512).getMagnitude (0, 1000) < 1e-6f);
}

TEST ("recording: lane settings are kept, mended and merged")
{
    auto p = emptyProject();
    const Id id = p.addLane ("x").id;
    p.lane (id)->input = -3;
    p.lane (id)->monitor = 2;
    p.lane (id)->inputGain = 4.5f;
    const auto t = toText (p);
    const auto r = fromText ({ t.toRawUTF8(), t.getNumBytesAsUTF8() });
    CHECK (r.ok && r.project.lane (id)->input == -3 && r.project.lane (id)->monitor == 2 && r.project.lane (id)->inputGain == 4.5f);
    auto bad = p;
    bad.lane (id)->input = 99999;
    bad.lane (id)->monitor = -4;
    bad.lane (id)->inputGain = NAN;
    validate (bad);
    CHECK (bad.lane (id)->input == 64 && bad.lane (id)->monitor == 0 && bad.lane (id)->inputGain == 0);
    auto mine = p, theirs = p;
    mine.lane (id)->monitor = 1;
    theirs.lane (id)->input = 5;
    const auto m = merge (p, mine, theirs);
    CHECK (m.lane (id)->monitor == 1 && m.lane (id)->input == 5);
}

TEST ("tuner: within a cent, from a low bass to a high guitar, and silent on noise")
{
    for (double rate : { 44100.0, 48000.0 })
        for (float key : { 28.0f, 33.1f, 40.0f, 45.25f, 50.0f, 55.0f, 59.5f, 64.0f, 76.0f })
        {
            std::vector<float> x (4096);
            const double hz = 440 * std::exp2 ((key - 69) / 12.0);
            for (size_t i = 0; i < x.size(); ++i)
                for (int h = 1; h <= 6; ++h) x[i] += 0.1f / (float) h * (float) std::sin (juce::MathConstants<double>::twoPi * hz * h * (double) i / rate + h);
            CHECK_NEAR (detectPitch (x.data(), 4096, rate).key, key, 0.02);
        }
    juce::Random r (2);
    std::vector<float> noise (4096);
    for (auto& v : noise) v = r.nextFloat() - 0.5f;
    CHECK_NEAR (detectPitch (noise.data(), 4096, 48000).key, 0, 0);
    std::vector<float> none (4096);
    CHECK_NEAR (detectPitch (none.data(), 4096, 48000).key, 0, 0);
    CHECK_NEAR (detectPitch (none.data(), 100, 48000).key, 0, 0);
}

TEST ("amp: every model, loud and quiet, gate, and nothing strange")
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (int model = 0; model < 4; ++model)
        {
            auto d = makeEffect (DeviceKind::amp);
            d->prepare (rate, kMaxBlock);
            d->params[0] = (float) model;
            d->params[1] = 0.8f;
            d->params[7] = -90;
            ProcessContext ctx;
            ctx.rate = rate;
            juce::MidiBuffer midi;
            float peak = 0, low = 0, high = 0;
            const auto run = [&] (float level, double hz, int blocks)
            {
                float m = 0;
                for (int k = 0; k < blocks; ++k)
                {
                    juce::AudioBuffer<float> a (2, 480);
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < 480; ++i) a.setSample (c, i, level * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (k * 480 + i) / rate));
                    d->process (a, midi, nullptr, ctx);
                    if (k > blocks / 2) m = std::max (m, a.getMagnitude (0, 480));
                    for (int i = 0; i < 480; ++i) CHECK (std::isfinite (a.getSample (0, i)));
                }
                return m;
            };
            peak = run (0.5f, 220, 60);
            CHECK (peak > 0.05f && peak < 2);
            low = run (0.02f, 220, 60);
            CHECK (low < peak && low > 0.0005f);
            // the loudspeaker takes the top off
            d->params[1] = 0.02f;
            const float a = run (0.1f, 300, 60);
            high = run (0.1f, 12000, 60);
            CHECK (high < a * 0.2f);
            // the gate
            d->params[7] = -30;
            CHECK (run (0.003f, 220, 120) < run (0.3f, 220, 120) * 0.005f);
            d->reset();
        }
    juce::Random r (7);
    auto d = makeEffect (DeviceKind::amp);
    d->prepare (48000, kMaxBlock);
    ProcessContext ctx;
    juce::MidiBuffer midi;
    for (int k = 0; k < 2000; ++k)
    {
        for (size_t i = 0; i < d->params.size(); ++i)
            if (r.nextInt (10) == 0) d->params[i] = d->info->params[i].fromNorm (r.nextFloat());
        juce::AudioBuffer<float> a (2, 1 + r.nextInt (kMaxBlock));
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < a.getNumSamples(); ++i) a.setSample (c, i, (r.nextFloat() - 0.5f) * 4);
        d->process (a, midi, nullptr, ctx);
        CHECK (a.getMagnitude (0, a.getNumSamples()) < 40);
    }
}

TEST ("connect: what an input is, from its name")
{
    const std::pair<const char*, InputKind> names[] = { { "Analogue 1 + 2 (Focusrite USB Audio)", InputKind::interface_ },
                                                        { "IN 1-2 (BEHRINGER UMC 202HD 192k)", InputKind::interface_ },
                                                        { "Line (Steinberg UR22mkII)", InputKind::interface_ },
                                                        { "Microphone (Rocksmith USB Guitar Adapter)", InputKind::guitarCable },
                                                        { "Line (BOSS KATANA)", InputKind::guitarCable },
                                                        { "Microphone (Yeti Stereo Microphone)", InputKind::usbMic },
                                                        { "Microphone (HyperX QuadCast)", InputKind::usbMic },
                                                        { "Headset (Razer Kaira HyperSpeed (BT) Hands-Free AG Audio)", InputKind::bluetooth },
                                                        { "Headset (AirPods Pro)", InputKind::bluetooth },
                                                        { "Microphone (Razer Kraken V3)", InputKind::headset },
                                                        { "Microphone (HD Pro Webcam C920)", InputKind::webcam },
                                                        { "Microphone (Realtek(R) Audio)", InputKind::builtIn },
                                                        { "Stereo Mix (Realtek(R) Audio)", InputKind::virtual_ },
                                                        { "CABLE Output (VB-Audio Virtual Cable)", InputKind::virtual_ },
                                                        { "Something Else", InputKind::unknown },
                                                        { "", InputKind::unknown } };
    for (auto& [n, k] : names) CHECK_EQ ((int) inputKind (n), (int) k);
    for (int k = 0; k <= (int) InputKind::unknown; ++k)
        for (bool v : { false, true })
        {
            CHECK (adviceFor ((InputKind) k, v).length() > 20);
            CHECK (inputKindName ((InputKind) k).isNotEmpty());
        }
    CHECK (suitsGuitar (InputKind::interface_) == 3 && suitsGuitar (InputKind::bluetooth) == 0 && suitsVoice (InputKind::usbMic) == 3 && suitsVoice (InputKind::guitarCable) == 0);
    CHECK (judgeLevel (0) == LevelVerdict::nothing && judgeLevel (0.05f) == LevelVerdict::tooQuiet && judgeLevel (0.4f) == LevelVerdict::good);
    CHECK (judgeLevel (0.9f) == LevelVerdict::hot && judgeLevel (1.0f) == LevelVerdict::clipped);
    for (int v = 0; v <= (int) LevelVerdict::clipped; ++v) CHECK (levelWords ((LevelVerdict) v, InputKind::interface_).isNotEmpty());
}

TEST ("de-esser: softens what is sharp, and nothing else")
{
    auto d = makeEffect (DeviceKind::deesser);
    d->prepare (48000, kMaxBlock);
    d->params[1] = 0.8f;
    ProcessContext ctx;
    juce::MidiBuffer midi;
    const auto level = [&] (double hz)
    {
        float m = 0;
        for (int k = 0; k < 60; ++k)
        {
            juce::AudioBuffer<float> a (2, 480);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 480; ++i) a.setSample (c, i, 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (k * 480 + i) / 48000));
            d->process (a, midi, nullptr, ctx);
            if (k > 30) m = std::max (m, a.getMagnitude (0, 480));
        }
        return m;
    };
    CHECK_NEAR (level (300), 0.3, 0.01);
    CHECK (level (9000) < 0.17f);
    auto p = emptyProject();
    p.lyrics = "one\ntwo";
    const Id id = p.addLane ("v").id;
    p.lane (id)->role = 2;
    const auto t = toText (p);
    const auto r = fromText ({ t.toRawUTF8(), t.getNumBytesAsUTF8() });
    CHECK (r.ok && r.project.lyrics == "one\ntwo" && r.project.lane (id)->role == 2);
}
TEST ("vocals: what a singer hears is theirs alone")
{
    Bench b;
    auto p = emptyProject();
    const Id voice = p.addTrack ("Voice").id, music = p.addTrack ("Music").id;
    const Id vl = p.addLane ("Voice").id, ml = p.addLane ("Music").id;
    p.lane (vl)->track = voice;
    p.lane (vl)->role = 2;
    p.lane (vl)->input = 1;
    p.lane (vl)->monitor = 2;
    // something steady stands in for the music: an instrument lane that is always heard
    p.lane (ml)->track = music;
    p.lane (ml)->role = 1;
    p.lane (ml)->input = 2;
    p.lane (ml)->monitor = 2;
    b.engine.sync (p);
    std::vector<float> one (48000, 0.1f), two (48000, 0.2f), l (48000), r (48000);
    const auto run = [&]
    {
        for (int at = 0; at < 48000; at += 480)
        {
            const float* i2[2] = { one.data() + at, two.data() + at };
            float* o2[2] = { l.data() + at, r.data() + at };
            b.engine.process (i2, 2, o2, 2, 480);
        }
        b.engine.pump();
        return l[47000];
    };
    CHECK_NEAR (run(), 0.3, 0.002);
    b.engine.booth.music = 0.5f;
    CHECK_NEAR (run(), 0.2, 0.002);
    b.engine.booth.me = 2;
    CHECK_NEAR (run(), 0.3, 0.002);
    b.engine.booth.me = 0;
    CHECK_NEAR (run(), 0.1, 0.002);
    float step = 0;
    for (int i = 1; i < 48000; ++i) step = std::max (step, std::abs (l[(size_t) i] - l[(size_t) i - 1]));
    CHECK (step < 0.01f);
    b.engine.booth.me = 1;
    // the room rings on after the voice has stopped, and then is quite gone
    b.engine.booth.music = 0;
    b.engine.booth.room = 1;
    for (int i = 0; i < 48000; ++i) one[(size_t) i] = 0.3f * std::sin ((float) i * 0.05f);
    run();
    std::fill (one.begin(), one.end(), 0.0f);
    run();
    float tail = 0;
    for (int i = 2000; i < 12000; ++i) tail = std::max (tail, std::abs (l[(size_t) i]));
    CHECK (tail > 0.001f && tail < 1.0f);
    for (int k = 0; k < 8; ++k) run();
    tail = 0;
    for (float x : l) tail = std::max (tail, std::abs (x));
    CHECK (tail < 0.0005f);
    // nobody sings: the music is as it is mixed
    p.lane (vl)->monitor = 0;
    b.engine.sync (p);
    run();
    CHECK_NEAR (run(), 0.2, 0.002);
    p.lane (vl)->monitor = 2;
    b.engine.sync (p);
    b.run (4800);
    CHECK (renderOffline (b.engine, 0, 4, 0, 512).getMagnitude (0, 1000) < 1e-6f);
}

TEST ("vocals: stars, words and the level")
{
    auto p = emptyProject();
    const Id id = p.addLane ("x").id;
    Clip c;
    c.id = p.newId();
    c.type = ClipType::audio;
    c.name = "x take 1";
    c.rating = 2;
    p.lane (id)->clips.push_back (c);
    const auto t = toText (p);
    const auto r = fromText ({ t.toRawUTF8(), t.getNumBytesAsUTF8() });
    CHECK (r.ok && r.project.clip (c.id) != nullptr && r.project.clip (c.id)->rating == 2);
    auto bad = p;
    bad.clip (c.id)->rating = -7;
    validate (bad);
    CHECK_EQ (bad.clip (c.id)->rating, 0);
    auto mine = p, theirs = p;
    mine.clip (c.id)->rating = 3;
    theirs.clip (c.id)->mute = true;
    const auto m = merge (p, mine, theirs);
    CHECK (m.clip (c.id)->rating == 3 && m.clip (c.id)->mute);
    const juce::String words = "[Verse 1]\none\ntwo\n\n[Chorus]\nthree\n[Verse 2]\nfour";
    CHECK (lyricsFor (words, "chorus") == "three");
    CHECK (lyricsFor (words, "Verse 1") == "one\ntwo");
    CHECK (lyricsFor (words, "Bridge") == words);
    CHECK (lyricsFor ({}, "x").isEmpty());
    CHECK_NEAR (gainFor (0.3548f, 0), 0, 0.01);
    CHECK_NEAR (gainFor (0.1f, 3), 11, 0.01);
    CHECK_NEAR (gainFor (0, 3), 3, 0);
    CHECK_NEAR (gainFor (0.002f, 0), 24, 0);
}