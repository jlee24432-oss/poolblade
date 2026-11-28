// Clip fades, crossfades, and automation between the samples.
#include "Check.h"
#include <juce_events/juce_events.h>

using namespace lb;
using namespace lbtest;

namespace
{
struct Files
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-fades-" + juce::Uuid().toString());
    Files() { dir.createDirectory(); }
    ~Files() { dir.deleteRecursively(); }
    // a constant, or a sine
    juce::File make (const char* name, float level, double hz = 0, double seconds = 8)
    {
        const auto f = dir.getChildFile (name);
        juce::AudioBuffer<float> b (2, (int) (seconds * 48000));
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, hz > 0 ? level * (float) std::sin (i * hz * 6.283185307 / 48000) : level);
        std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), 48000, 2, 24, {}, 0));
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        return f;
    }
};

Clip clipOf (Project& p, const juce::File& f, Tick start, Tick length)
{
    Clip c;
    c.id = p.newId();
    c.type = ClipType::audio;
    c.start = start;
    c.length = length;
    c.audio.file = f.getFullPathName();
    c.audio.warp = false;
    c.audio.markers = { { 0, 0 }, { 16, 8 } };
    return c;
}

juce::AudioBuffer<float> play (const Project& p, std::initializer_list<juce::File> files, int n, int block, double streamOver = 1000)
{
    Bench b;
    b.engine.assets.streamOver = streamOver;
    for (auto& f : files)
    {
        auto a = b.engine.assets.loadNow (f.getFullPathName());
        if (a && a->stream) a->stream->waitFor (0, a->length(), 3000);
    }
    b.engine.sync (p);
    b.engine.play();
    return b.run (n, block);
}

float biggestStep (const juce::AudioBuffer<float>& b, int from, int to)
{
    float s = 0;
    for (int i = from + 1; i < to; ++i) s = std::max (s, std::abs (b.getSample (0, i) - b.getSample (0, i - 1)));
    return s;
}

// Remembers what it was told and when.
struct Listener final : Device
{
    std::vector<std::pair<juce::int64, float>> heard;
    juce::int64 clock = 0;
    int calls = 0, biggest = 0;
    std::vector<int> notes;
    Listener()
    {
        heard.reserve (100000);
        notes.reserve (1000);
    }
    void prepare (double, int) override {}
    void reset() override {}
    void automate (int, float v) override { heard.emplace_back (clock, v); }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer& m, const juce::AudioBuffer<float>*, const ProcessContext&) override
    {
        for (const auto e : m)
            if (e.getMessage().isNoteOn()) notes.push_back ((int) clock + e.samplePosition);
        clock += a.getNumSamples();
        biggest = std::max (biggest, a.getNumSamples());
        ++calls;
    }
};
}

TEST ("fades: in and out follow their shape, whatever the block size")
{
    Files files;
    const auto f = files.make ("one.wav", 0.5f);
    auto p = emptyProject();
    p.bpm = 120;      // 24000 samples a beat
    auto c = clipOf (p, f, 0, kPpq * 4);
    c.fadeIn = kPpq;
    c.fadeOut = kPpq * 2;
    c.fadeOutBend = 0.5f;
    p.lanes[0].clips.push_back (c);
    validate (p);
    juce::AudioBuffer<float> first;
    for (int block : { 64, 480, 512, 999 })
    {
        const auto out = play (p, { f }, 100000, block);
        for (int i : { 500, 6000, 12000, 20000 }) CHECK_NEAR (out.getSample (0, i), 0.5f * fadeShape ((float) i / 24000, 0), 0.001);
        CHECK_NEAR (out.getSample (0, 40000), 0.5, 0.001);
        for (int i : { 50000, 72000, 90000, 95000 }) CHECK_NEAR (out.getSample (0, i), 0.5f * fadeShape ((float) (96000 - i) / 48000, 0.5f), 0.001);
        CHECK (out.getMagnitude (0, 96000, 4000) < 5e-3f);      // nothing jumps out after the end
        CHECK (biggestStep (out, 0, 100000) < 0.002f);
        if (first.getNumSamples() == 0)
            first = out;
        else
            for (int i = 0; i < 100000; ++i)
                if (std::abs (out.getSample (0, i) - first.getSample (0, i)) > 1e-6f)
                {
                    CHECK_NEAR (out.getSample (0, i), first.getSample (0, i), 1e-6);
                    break;
                }
    }
}

TEST ("fades: a crossfade keeps the one below going, without a break, at equal power")
{
    Files files;
    const auto f = files.make ("a.wav", 0.4f, 200), g = files.make ("b.wav", 0.4f, 331);
    for (int kind = 0; kind < 4; ++kind)
    {
        auto p = emptyProject();
        p.bpm = 120;
        auto a = clipOf (p, f, 0, kPpq * 4), b = clipOf (p, g, kPpq * 3, kPpq * 4);
        b.fadeIn = kPpq;
        if (kind == 1) a.audio.warp = b.audio.warp = true;
        if (kind == 2) a.loopLength = kPpq * 2;
        p.lanes[0].clips = { a, b };
        validate (p);
        const auto out = play (p, { f, g }, 170000, 480, kind == 3 ? 2 : 1000);
        // the clips alone, for comparison
        auto only = [&] (const Clip& c)
        {
            auto q = emptyProject();
            q.bpm = 120;
            q.lanes[0].clips = { c };
            validate (q);
            return play (q, { f, g }, 170000, 480, kind == 3 ? 2 : 1000);
        };
        auto plain = b;
        plain.fadeIn = 0;
        const auto below = only (a), above = only (plain);
        float worst = 0;
        for (int i = 72200; i < 95900; ++i)
        {
            const float x = fadeShape ((float) (i - 72000) / 24000, 0);
            worst = std::max (worst, std::abs (out.getSample (0, i) - (below.getSample (0, i) * std::sqrt (1 - x * x) + above.getSample (0, i) * x)));
        }
        std::printf ("[%.5f] ", worst);
        CHECK (worst < (kind == 1 ? 0.05f : 0.002f));      // warped grains may slide differently
        CHECK (biggestStep (out, 60000, 100000) < 0.04f);
        CHECK_NEAR (out.getSample (0, 120000), above.getSample (0, 120000), 0.001);
        CHECK_NEAR (out.getSample (0, 60000), below.getSample (0, 60000), 0.001);
    }
}

TEST ("fades: seeking into them, saving, splitting hairs, and bad values")
{
    Files files;
    const auto f = files.make ("a.wav", 0.4f, 200), g = files.make ("b.wav", 0.4f, 331);
    auto p = emptyProject();
    auto a = clipOf (p, f, 0, kPpq * 8), b = clipOf (p, g, kPpq * 4, kPpq * 4);
    b.fadeIn = kPpq * 2;
    b.fadeOut = kPpq;
    b.fadeInBend = -0.3f;
    p.lanes[0].clips = { a, b };
    validate (p);
    const auto text = toText (p);
    const auto back = fromText ({ text.toRawUTF8(), text.getNumBytesAsUTF8() });
    CHECK (back.ok && toText (back.project) == text);
    CHECK_EQ ((int) back.project.lanes[0].clips[1].fadeIn, (int) kPpq * 2);
    {
        Bench bench;
        bench.engine.assets.loadNow (f.getFullPathName());
        bench.engine.assets.loadNow (g.getFullPathName());
        bench.engine.sync (p);
        bench.engine.play();
        juce::Random r (4);
        float top = 0;
        for (int i = 0; i < 200; ++i)
        {
            if (i % 3 == 0) bench.engine.seek (r.nextDouble() * 9);
            const auto o = bench.run (700, 1 + r.nextInt (512));
            top = std::max (top, o.getMagnitude (0, o.getNumSamples()));
            if (i % 20 == 10)
            {
                // edited while it plays
                p.lanes[0].clips[1].fadeIn = r.nextInt ((int) kPpq * 4);
                validate (p);
                bench.engine.sync (p);
            }
        }
        CHECK (top > 0.2f && top < 0.81f);
    }
    auto q = p;
    q.lanes[0].clips[0].fadeIn = -5;
    q.lanes[0].clips[0].fadeOut = kPpq * 100;
    q.lanes[0].clips[1].fadeIn = kPpq * 3;
    q.lanes[0].clips[1].fadeOut = kPpq * 3;
    q.lanes[0].clips[1].fadeInBend = std::numeric_limits<float>::quiet_NaN();
    validate (q);
    for (auto& c : q.lanes[0].clips) CHECK (c.fadeIn >= 0 && c.fadeOut >= 0 && c.fadeIn + c.fadeOut <= c.length && std::isfinite (c.fadeInBend));
}

TEST ("automation: a device hears every point at its sample and the way between in 32-sample steps")
{
    juce::AudioBuffer<float> none;
    std::vector<std::pair<juce::int64, float>> reference;
    for (int block : { 64, 333, 480, 512 })
    {
        Bench b;
        std::shared_ptr<Listener> ear;
        b.engine.builder.makePlugin = [&] (const DeviceModel&) -> DevicePtr { return ear = std::make_shared<Listener>(); };
        auto p = emptyProject();
        p.bpm = 120;
        auto& ch = p.addPluginChannel ({ "x", "x", "x", "", 1, true });
        const Id dev = ch.inst.id, chan = ch.id;
        auto* pat = p.editPattern (p.patterns[0]->id);
        for (int i = 0; i < 8; ++i) pat->notes[chan].push_back ({ i * 240 + 7, 100, 60, 0.8f });
        p.lanes[0].clips.push_back (p.makePatternClip (p.patterns[0]->id, 0));
        Clip c;
        c.id = p.newId();
        c.type = ClipType::automation;
        c.length = kPpq * 4;
        c.target = { Target::Kind::device, dev, 3 };
        // level, a jump at an odd place, a slope, level
        c.points = { { 0, 0.2f, 0 }, { 481, 0.2f, 0 }, { 482, 0.9f, 0 }, { 960, 0.9f, 0 }, { 1920, 0.1f, 0 } };
        p.lanes[1].clips.push_back (c);
        validate (p);
        b.engine.sync (p);
        b.engine.play();
        b.run (96000, block);
        CHECK (ear != nullptr);
        if (! ear) continue;
        // 25 samples a tick: the jump arrives at tick 482
        auto jump = std::find_if (ear->heard.begin(), ear->heard.end(), [] (auto& h) { return h.second > 0.85f; });
        CHECK (jump != ear->heard.end() && jump->first == 482 * 25);
        // on the slope
        int slope = 0;
        float worst = 0;
        for (auto& [at, v] : ear->heard)
            if (at > 24000 && at < 48000)
            {
                ++slope;
                worst = std::max (worst, std::abs (v - (0.9f - 0.8f * (float) (at - 24000) / 24000)));
            }
        CHECK_NEAR (slope, 750, 4);
        CHECK (worst < 1e-4f);
        CHECK_NEAR (ear->heard.back().second, 0.1, 1e-4);
        // nothing is sent while nothing moves
        for (auto& [at, v] : ear->heard) CHECK (at <= 48001);
        CHECK (! ear->heard.empty() && ear->heard.front().first == 0);
        // notes stay at their samples though the block is cut
        CHECK_EQ ((int) ear->notes.size(), 8);
        for (int i = 0; i < (int) ear->notes.size(); ++i) CHECK_EQ (ear->notes[(size_t) i], (i * 240 + 7) * 25);
        if (reference.empty())
            reference = ear->heard;
        else
        {
            CHECK_EQ ((int) reference.size(), (int) ear->heard.size());
            for (size_t i = 0; i < std::min (reference.size(), ear->heard.size()); ++i)
                if (reference[i].first != ear->heard[i].first || std::abs (reference[i].second - ear->heard[i].second) > 1e-5f)
                {
                    CHECK_EQ ((int) reference[i].first, (int) ear->heard[i].first);
                    CHECK_NEAR (reference[i].second, ear->heard[i].second, 1e-5);
                    break;
                }
        }
    }
    juce::ignoreUnused (none);
}

TEST ("automation: one moving device does not cut the blocks of the others")
{
    Bench b;
    std::vector<std::shared_ptr<Listener>> ears;
    b.engine.builder.makePlugin = [&] (const DeviceModel&) -> DevicePtr
    {
        ears.push_back (std::make_shared<Listener>());
        return ears.back();
    };
    auto p = emptyProject();
    const Id dev = p.addPluginChannel ({ "x", "x", "x", "", 1, true }).inst.id;
    p.addPluginChannel ({ "y", "y", "y", "", 2, true });
    Clip c;
    c.id = p.newId();
    c.type = ClipType::automation;
    c.length = kPpq * 8;
    c.target = { Target::Kind::device, dev, 0 };
    c.points = { { 0, 0, 0 }, { kPpq * 8, 1, 0 } };
    p.lanes[1].clips.push_back (c);
    validate (p);
    b.engine.sync (p);
    b.engine.play();
    b.run (48000, 480);
    CHECK_EQ ((int) ears.size(), 2);
    std::printf ("[%d %d, %d %d] ", ears[0]->biggest, ears[0]->calls, ears[1]->biggest, ears[1]->calls);
    if (ears[0]->biggest > ears[1]->biggest) std::swap (ears[0], ears[1]);
    CHECK (ears[0]->biggest <= 32 && ears[0]->calls > 1400);
    CHECK (ears[1]->biggest == 480 && ears[1]->calls <= 101);
}

TEST ("automation: a fader moves smoothly and exactly, and a jump does not click")
{
    Files files;
    const auto f = files.make ("one.wav", 0.5f);
    for (bool channelFader : { false })
    {
        juce::ignoreUnused (channelFader);
        auto p = emptyProject();
        p.bpm = 120;
        p.lanes[0].clips.push_back (clipOf (p, f, 0, kPpq * 8));
        Clip c;
        c.id = p.newId();
        c.type = ClipType::automation;
        c.length = kPpq * 8;
        c.target = { Target::Kind::trackGain, 1, 0 };
        c.points = { { 0, 0.2f, 0 }, { kPpq * 2, 0.8f, 0 }, { kPpq * 3, 0.8f, 0 }, { kPpq * 3 + 1, 0.1f, 0 } };
        p.lanes[1].clips.push_back (c);
        validate (p);
        juce::AudioBuffer<float> first;
        for (int block : { 64, 480, 999 })
        {
            const auto out = play (p, { f }, 100000, block);
            for (int i : { 5000, 12345, 24000, 40000 }) CHECK_NEAR (out.getSample (0, i), 0.5f * faderToGain (0.2f + 0.6f * (float) (i - 24) / 48000), 0.0015);
            for (int i = 0; i < 100000; i += 7)
                if (out.getSample (1, i) != out.getSample (0, i))
                {
                    CHECK_NEAR (out.getSample (1, i), out.getSample (0, i), 0);      // no pan: both sides alike, from the first sample
                    break;
                }
            // every step of the slope is small: no staircase
            float step = 0, wobble = 0;
            for (int i = 3000; i < 47000; ++i)
            {
                const float d = out.getSample (0, i) - out.getSample (0, i - 1), e = out.getSample (0, i + 1) - out.getSample (0, i);
                step = std::max (step, std::abs (d));
                wobble = std::max (wobble, std::abs (e - d));
            }
            CHECK (step < 5e-5f && wobble < 2e-5f);
            CHECK (biggestStep (out, 70000, 76000) < 0.02f);      // 0.5 down to almost nothing
            CHECK_NEAR (out.getSample (0, 72300), 0.5f * faderToGain (0.1f), 0.003);
            if (first.getNumSamples() == 0)
                first = out;
            else
                for (int i = 0; i < 100000; ++i)
                    if (std::abs (out.getSample (0, i) - first.getSample (0, i)) > 1e-5f)
                    {
                        CHECK_NEAR (out.getSample (0, i), first.getSample (0, i), 1e-5);
                        break;
                    }
        }
    }
}
