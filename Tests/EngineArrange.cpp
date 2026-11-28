// From a loop to a song; how loud and how balanced a mix is.
#include "Check.h"
#include "Core/Arrange.h"
#include "Engine/Loudness.h"
#include <cmath>
#include <map>

using namespace lb;

TEST ("arrange: instruments are known for what they are")
{
    auto p = Project::houseTemplate();
    std::map<juce::String, SongRole> want { { "Kick", SongRole::kick },   { "Clap", SongRole::snare }, { "Closed hat", SongRole::hats },
                                            { "Shaker", SongRole::hats }, { "Bass", SongRole::bass },  { "Chords", SongRole::chords } };
    for (auto& c : p.channels)
        if (const auto it = want.find (c.name); it != want.end()) CHECK (roleOf (p, c.id) == it->second);
    // without a name that says it: by its notes
    auto* chords = &p.channels.back();
    for (auto& c : p.channels)
        if (c.name == "Chords") chords = &c;
    chords->name = "Thing";
    CHECK (roleOf (p, chords->id) == SongRole::chords);
    CHECK (roleOf (p, 987654) == SongRole::lead);
}

TEST ("arrange: every shape makes a whole song of what is there, in its place, and valid")
{
    for (int shape = 0; shape < (int) SongShape::count; ++shape)
        for (bool twice : { false, true })
        {
            auto p = Project::houseTemplate();
            const auto before = p.songLength();
            const auto parts = songShape ((SongShape) shape);
            CHECK (parts.size() >= 5);
            auto r = buildSong (p, 0, parts);
            CHECK (r.problem.isEmpty());
            if (! twice) CHECK_EQ (p.lanes.size(), Project::houseTemplate().lanes.size());      // on the lanes that are there
            CHECK_EQ (r.parts, (int) parts.size());
            CHECK (r.from >= before && r.from % p.barLength() == 0);
            int bars = 0;
            for (auto& x : parts) bars += x.bars;
            CHECK_EQ ((int) ((r.to - r.from) / p.barLength()), bars);
            CHECK (p.songLength() <= r.to);
            if (twice)
            {
                const auto first = r.to;
                r = buildSong (p, 0, parts);
                CHECK (r.problem.isEmpty() && r.from >= first - p.barLength() * 16);
            }
            // in every part something is heard, and no clip is without notes
            Tick at = r.from;
            for (auto& x : parts)
            {
                int clips = 0;
                for (auto& l : p.lanes)
                    for (auto& c : l.clips)
                        if (c.type == ClipType::pattern && c.start == at)
                        {
                            ++clips;
                            const auto pat = p.pattern (c.pattern);
                            CHECK (pat != nullptr);
                            size_t n = 0;
                            if (pat != nullptr)
                                for (auto& [ch, notes] : pat->notes) n += notes.size();
                            CHECK (n > 0);
                        }
                CHECK (clips > 0);
                bool marked = false;
                for (auto& l : p.locators) marked = marked || (l.at == at && l.name == x.name);
                CHECK (marked);
                at += p.barLength() * x.bars;
            }
            CHECK (validate (p).isEmpty());
        }
    // nothing to build from
    auto empty = Project::blank();
    for (auto& x : empty.patterns) CHECK (x->notes.empty());
    CHECK (buildSong (empty, 0, songShape (SongShape::club)).problem.isNotEmpty());
    CHECK (buildSong (empty, 0, {}).problem.isNotEmpty());
}

TEST ("arrange: an intro has no bass, a drop has it all")
{
    auto p = Project::houseTemplate();
    const auto r = buildSong (p, 0, songShape (SongShape::club));
    const auto rolesAt = [&] (const juce::String& name)
    {
        int roles = 0;
        for (auto& l : p.locators)
            if (l.name == name && l.at >= r.from)
                for (auto& lane : p.lanes)
                    for (auto& c : lane.clips)
                        if (c.start == l.at)
                            for (auto& [ch, n] : p.pattern (c.pattern)->notes)
                                if (! n.empty()) roles |= 1 << (int) roleOf (p, ch);
        return roles;
    };
    CHECK ((rolesAt ("Intro") & 1 << (int) SongRole::bass) == 0 && (rolesAt ("Intro") & 1 << (int) SongRole::kick) != 0);
    CHECK ((rolesAt ("Drop") & 1 << (int) SongRole::bass) != 0 && (rolesAt ("Drop") & 1 << (int) SongRole::chords) != 0);
    CHECK ((rolesAt ("Breakdown") & 1 << (int) SongRole::kick) == 0);
}

TEST ("arrange: the shape of another song is taken over, whatever it is")
{
    const auto a = shapeLike ({ 0, 30, 60, 120, 150, 210 }, { 0.1, 0.18, 0.4, 0.08, 0.42, 0.15 }, 240, 128, 4);
    CHECK_EQ ((int) a.size(), 6);
    if (a.size() == 6)
    {
        CHECK (a[0].name == "Intro" && a[2].name == "Drop" && a[3].name.startsWith ("Breakdown") && a[4].name == "Drop 2" && a[5].name == "Outro");
        CHECK_EQ (a[2].bars, 32);
        for (auto& x : a) CHECK (x.bars % 4 == 0 && x.roles != 0);
    }
    CHECK (shapeLike ({}, {}, 100, 120, 4).empty());
    CHECK (shapeLike ({ 1 }, { 1, 2 }, 100, 120, 4).empty());
    CHECK (shapeLike ({ 0 }, { 1 }, 100, 0, 4).empty());
    juce::Random r (3);
    for (int k = 0; k < 500; ++k)
    {
        std::vector<double> s, l;
        double t = r.nextDouble() * 20;
        for (int i = r.nextInt (20); i >= 0; --i)
        {
            s.push_back (t);
            l.push_back (r.nextDouble());
            t += r.nextDouble() * 60;
        }
        auto p = Project::houseTemplate();
        const auto parts = shapeLike (s, l, t, 60 + r.nextDouble() * 140, 1 + r.nextInt (8));
        for (auto& x : parts) CHECK (x.bars >= 4 && x.bars <= 64 && x.name.isNotEmpty());
        if (! parts.empty() && k % 25 == 0)
        {
            CHECK (buildSong (p, 0, parts).problem.isEmpty());
            CHECK (validate (p).isEmpty());
        }
    }
}

TEST ("loudness: as the standard says, at any rate")
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        // a sine of 997 Hz at -23 dBFS in both channels is -23 LUFS
        LoudnessMeter m;
        m.prepare (rate);
        std::vector<float> x ((size_t) (rate * 6));
        const float a = std::pow (10.0f, -23.0f / 20);
        for (size_t i = 0; i < x.size(); ++i) x[i] = a * (float) std::sin (6.283185307179586 * 997 * (double) i / rate);
        m.add (x.data(), x.data(), (int) x.size());
        CHECK_NEAR (m.integrated(), -23, 0.1);
        CHECK_NEAR (m.momentary(), -23, 0.1);
        CHECK_NEAR (m.shortTerm(), -23, 0.1);
        CHECK_NEAR (m.peakDb(), -23, 0.1);
        CHECK_NEAR (m.correlation(), 1, 1e-4);
        // quiet places are left out: five seconds nearly silent change nothing
        std::vector<float> q ((size_t) (rate * 5));
        for (size_t i = 0; i < q.size(); ++i) q[i] = x[i] * 0.01f;
        m.add (q.data(), q.data(), (int) q.size());
        CHECK_NEAR (m.integrated(), -23, 0.35);
        // one side only is three decibels less, and against each other is the opposite
        m.reset();
        std::vector<float> no (x.size(), 0.0f);
        m.add (x.data(), no.data(), (int) x.size());
        CHECK_NEAR (m.integrated(), -26.01, 0.1);
        m.reset();
        auto neg = x;
        for (auto& v : neg) v = -v;
        m.add (x.data(), neg.data(), (int) x.size());
        CHECK_NEAR (m.correlation(), -1, 1e-3);
        m.reset();
        CHECK (m.integrated() < -90 && m.momentary() < -90);
    }
}

TEST ("loudness: a tone is in its own band, and the words say what is so")
{
    const double tones[kMixBands] = { 35, 90, 180, 360, 1000, 3200, 7200, 14000 };
    for (int b = 0; b < kMixBands; ++b)
    {
        LoudnessMeter m;
        m.prepare (48000);
        std::vector<float> x (48000 * 2);
        for (size_t i = 0; i < x.size(); ++i) x[i] = 0.2f * (float) std::sin (6.283185307179586 * tones[b] * (double) i / 48000);
        m.add (x.data(), x.data(), (int) x.size());
        const auto v = m.bands();
        int top = 0;
        for (int i = 1; i < kMixBands; ++i)
            if (v[(size_t) i] > v[(size_t) top]) top = i;
        CHECK_EQ (top, b);
    }
    MixFactsHeard mine, ref;
    CHECK (mixAdvice (mine, nullptr)[0].startsWith ("Nothing was heard"));
    mine.lufs = -14;
    mine.peak = 0;
    mine.width = 0.8f;
    CHECK (mixAdvice (mine, nullptr).joinIntoString (" ").contains ("very top"));
    mine.peak = -2;
    mine.lowWidth = 0.1f;
    CHECK (mixAdvice (mine, nullptr).joinIntoString (" ").contains ("bass is wide"));
    mine.lowWidth = 1;
    ref = mine;
    ref.lufs = -9;
    ref.bands[1] += 6;
    const auto words = mixAdvice (mine, &ref).joinIntoString (" ");
    CHECK (words.contains ("5.0 dB quieter") && words.contains ("Bass is 6.0 dB less"));
    ref = mine;
    CHECK (mixAdvice (mine, &ref)[0].startsWith ("Nothing stands out"));
}

TEST ("loudness: the loudest half minute of a song is found, and odd sounds do no harm")
{
    AudioAsset a;
    a.rate = 44100;
    a.audio.setSize (2, 44100 * 90);
    for (int i = 0; i < a.audio.getNumSamples(); ++i)
    {
        const float g = i > 44100 * 50 && i < 44100 * 85 ? 0.5f : 0.05f;
        for (int c = 0; c < 2; ++c) a.audio.setSample (c, i, g * std::sin ((float) i * 0.1f));
    }
    const auto f = hearMix (a);
    CHECK (f.loudest >= 48 && f.loudest <= 56);
    LoudnessMeter m;
    m.prepare (22050);
    juce::Random r (1);
    std::vector<float> x (5000);
    for (int k = 0; k < 50; ++k)
    {
        for (auto& v : x) v = r.nextInt (500) == 0 ? std::numeric_limits<float>::quiet_NaN() : (r.nextFloat() - 0.5f) * 8;
        m.add (x.data(), x.data(), r.nextInt (5000));
        CHECK (std::isfinite (m.integrated()) && std::isfinite (m.correlation()));
    }
}
