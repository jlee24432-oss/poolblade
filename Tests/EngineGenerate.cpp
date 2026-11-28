// The growl synthesiser, and the dubstep and house generators.
#include "Check.h"
#include "Core/Generate.h"

using namespace lb;
using namespace lbtest;

namespace
{
bool sound (const std::vector<Note>& l, Tick length)
{
    std::array<Tick, 128> until {};
    Tick last = 0;
    for (auto& n : l)
    {
        if (n.start < last || n.start < 0 || n.start >= length || n.length < 1 || n.key < 0 || n.key > 127 || ! (n.velocity > 0 && n.velocity <= 1)) return false;
        if (n.start < until[(size_t) n.key]) return false;      // struck while it sounds
        until[(size_t) n.key] = n.start + n.length;
        last = n.start;
    }
    return true;
}
}

TEST ("generate: chords have the right names and stay in the key")
{
    using namespace gen;
    CHECK (chordOn (0, 9, Scale::minor, 3).name() == "Am");
    CHECK (chordOn (0, 9, Scale::minor, 4).name() == "Am7");
    CHECK (chordOn (0, 9, Scale::minor, 5).name() == "Am9");
    CHECK (chordOn (5, 9, Scale::minor, 4).name() == "Fmaj7");
    CHECK (chordOn (4, 0, Scale::major, 4).name() == "G7");
    CHECK (chordOn (1, 0, Scale::major, 5).name() == "Dm9");
    CHECK (chordOn (6, 0, Scale::major, 4).name() == "Bm7b5");
    CHECK_EQ (inScale (61, 0, Scale::major), 60);
    CHECK_EQ (inScale (64, 0, Scale::major), 64);
    std::vector<std::pair<int, double>> notes;
    for (int k : { 57, 60, 64, 69, 62, 65, 67, 57, 64 }) notes.push_back ({ k, 1 });
    const auto k = findKey (notes);
    CHECK_EQ (k.root, 9);
    CHECK (k.scale == Scale::minor);
    CHECK_EQ (findKey ({}).root, -1);
}

TEST ("generate: house, every style and setting, sound and the same again")
{
    using namespace gen;
    juce::Random r (5);
    for (int t = 0; t < 400; ++t)
    {
        HouseWish w;
        w.seed = (juce::uint32) r.nextInt();
        w.root = r.nextInt (12);
        w.scale = (Scale) r.nextInt ((int) Scale::count);
        w.style = (HouseStyle) r.nextInt ((int) HouseStyle::count);
        w.rhythm = (Rhythm) r.nextInt ((int) Rhythm::count);
        w.voicing = (Voicing) r.nextInt ((int) Voicing::count);
        w.bars = 1 + r.nextInt (16);
        w.size = 3 + r.nextInt (4);
        w.busy = r.nextFloat();
        w.surprise = r.nextFloat();
        w.beatsPerBar = r.nextInt (4) == 0 ? 3 : 4;
        const auto a = house (w), b = house (w);
        const Tick length = kPpq * w.beatsPerBar * w.bars;
        CHECK_EQ ((int) a.chords.size(), w.bars);
        for (auto* l : { &a.chordNotes, &a.bass, &a.melody, &a.arp, &a.kick, &a.clap, &a.hat, &a.open }) CHECK (sound (*l, length));
        CHECK (a.chordNotes == b.chordNotes && a.bass == b.bass && a.melody == b.melody && a.kick == b.kick);
        CHECK (! a.chordNotes.empty() && ! a.bass.empty());
        for (auto& n : a.chordNotes) CHECK (n.key >= 36 && n.key <= 96);
        for (auto& n : a.bass) CHECK (n.key >= 20 && n.key <= 64);
        // every note of a chord belongs to it
        for (auto& n : a.chordNotes)
        {
            const auto& c = a.chords[(size_t) (n.start / (kPpq * w.beatsPerBar))];
            bool in = false;
            for (int x : c.above) in = in || (c.root + x) % 12 == n.key % 12;
            CHECK (in);
        }
    }
    // chords move little: the mean step of a voice
    HouseWish w;
    w.bars = 8;
    double moved = 0;
    int count = 0;
    for (juce::uint32 s = 1; s < 40; ++s)
    {
        w.seed = s;
        const auto v = voice (houseChords (w), Voicing::close);
        for (size_t i = 1; i < v.size(); ++i)
            for (int key : v[i])
            {
                int near_ = 99;
                for (int b : v[i - 1]) near_ = std::min (near_, std::abs (b - key));
                moved += near_;
                ++count;
            }
    }
    CHECK (moved / count < 2.2);
}

TEST ("generate: chords that go with what is there, and kept ones stay")
{
    using namespace gen;
    HouseWish w;
    w.root = 0;
    w.scale = Scale::major;
    w.bars = 4;
    w.size = 4;
    w.surprise = 0;
    // a tune that spells F, G, Am, C
    w.around = { { { 65, 1 }, { 69, 1 }, { 72, 1 } }, { { 67, 1 }, { 71, 1 }, { 74, 1 } }, { { 69, 1 }, { 72, 1 }, { 76, 1 } }, { { 60, 1 }, { 64, 1 }, { 67, 1 } } };
    for (juce::uint32 s = 1; s < 60; ++s)
    {
        w.seed = s;
        const auto c = houseChords (w);
        CHECK (c.size() == 4);
        // each is the chord, or one that has all three of its notes
        for (size_t b = 0; b < 4; ++b)
            for (auto& [key, len] : w.around[b])
            {
                bool in = false;
                for (int x : c[b].above) in = in || (c[b].root + x) % 12 == key % 12;
                CHECK (in);
            }
    }
    Chord mine { 3, { 0, 4, 7 } };
    w.kept = { {}, mine };
    CHECK (houseChords (w)[1] == mine);
}

TEST ("generate: dubstep, every style, with the snare on the third beat; and parts thrown alone")
{
    using namespace gen;
    juce::Random r (9);
    for (int t = 0; t < 400; ++t)
    {
        DubWish w;
        for (auto& s : w.seeds) s = (juce::uint32) r.nextInt();
        w.root = r.nextInt (12);
        w.scale = (Scale) r.nextInt ((int) Scale::count);
        w.style = (DubStyle) r.nextInt ((int) DubStyle::count);
        w.bars = 1 + r.nextInt (16);
        w.busy = r.nextFloat();
        w.wild = r.nextFloat();
        const auto a = dubstep (w);
        const Tick bar = kPpq * 4, length = bar * w.bars;
        for (auto& l : a) CHECK (sound (l, length));
        for (int b = 0; b < w.bars; ++b)
        {
            bool snare = false, kick = false;
            for (auto& n : a[(size_t) DubPart::snare]) snare = snare || n.start == b * bar + kPpq * 2;
            for (auto& n : a[(size_t) DubPart::kick]) kick = kick || n.start == b * bar;
            CHECK (snare && kick);
        }
        // somebody speaks, and the sub is with them every time
        const auto voices = a[(size_t) DubPart::bassA].size() + a[(size_t) DubPart::bassB].size() + a[(size_t) DubPart::bassC].size();
        CHECK (voices >= 1);
        for (auto p : { DubPart::bassA, DubPart::bassB, DubPart::bassC })
            for (auto& n : a[(size_t) p])
            {
                bool with = false;
                for (auto& s : a[(size_t) DubPart::sub]) with = with || (s.start <= n.start && s.start + s.length + kStep >= n.start && s.key + 12 == n.key);
                CHECK (with);
            }
        for (auto& n : a[(size_t) DubPart::sub]) CHECK (n.key >= 12 && n.key <= 60);
        auto again = w;
        again.seeds[(size_t) DubPart::hat] += 1;
        const auto c = dubstep (again);
        for (size_t p = 0; p < a.size(); ++p)
            if (p != (size_t) DubPart::hat) CHECK (a[p] == c[p]);
    }
    const auto& info = kindInfo (DeviceKind::growl).params;
    for (int s = 0; s < 300; ++s)
        for (auto p : { DubPart::sub, DubPart::bassA, DubPart::bassB, DubPart::bassC })
            for (auto& [id, v] : growlSound (p, (DubStyle) (s % 6), (juce::uint32) s, (float) (s % 10) / 10))
            {
                bool found = false;
                for (auto& q : info)
                    if (id == q.id)
                    {
                        found = true;
                        CHECK (v >= q.min && v <= q.max);
                    }
                CHECK (found);
            }
}

TEST ("growl: plays the note, wobbles in time, stops, and nothing strange")
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        auto d = makeInstrument (DeviceKind::growl);
        d->prepare (rate, kMaxBlock);
        ProcessContext ctx;
        ctx.rate = rate;
        ctx.bpm = 140;
        const auto run = [&] (double seconds, int on, int off)
        {
            juce::AudioBuffer<float> all (2, (int) (seconds * rate));
            all.clear();
            bool first = true;
            for (int at = 0; at < all.getNumSamples();)
            {
                const int n = std::min (480, all.getNumSamples() - at);
                juce::AudioBuffer<float> b (2, n);
                b.clear();
                juce::MidiBuffer m;
                if (first && on >= 0) m.addEvent (juce::MidiMessage::noteOn (1, on, 1.0f), 0);
                if (first && off >= 0) m.addEvent (juce::MidiMessage::noteOff (1, off), 0);
                first = false;
                d->process (b, m, nullptr, ctx);
                for (int c = 0; c < 2; ++c) all.copyFrom (c, at, b, c, 0, n);
                at += n;
            }
            return all;
        };
        // quarters at 140: a little over two a second
        d->params[3] = 3;
        d->params[4] = 1;
        d->params[14] = 0;
        const auto a = run (2, 41, -1);
        CHECK (a.getMagnitude (0, a.getNumSamples()) > 0.1f && a.getMagnitude (0, a.getNumSamples()) < 3);
        const int beat = (int) (rate * 60 / 140);
        // closed at the beginning of a beat, open in the middle
        const auto level = [&] (double beats) { return a.getRMSLevel (0, (int) (beats * beat) - 400, 800); };
        for (int k = 1; k < 4; ++k) CHECK (level (k + 0.5) > level (k) * 1.5f);
        CHECK (run (1, -1, 41).getMagnitude ((int) (rate * 0.6), (int) (rate * 0.3)) < 0.001f);
        // only the sub: a clean low note at the right pitch
        d->reset();
        d->params[15] = 0;
        d->params[14] = 1;
        const auto s = run (1, 45, -1);      // 110 Hz
        int crossings = 0;
        for (int i = (int) (rate * 0.2); i < (int) (rate * 0.7); ++i) crossings += s.getSample (0, i - 1) < 0 && s.getSample (0, i) >= 0;
        CHECK (std::abs (crossings - 55) <= 1);
    }
    juce::Random r (3);
    auto d = makeInstrument (DeviceKind::growl);
    d->prepare (48000, kMaxBlock);
    ProcessContext ctx;
    for (int t = 0; t < 3000; ++t)
    {
        for (size_t i = 0; i < d->params.size(); ++i)
            if (r.nextInt (12) == 0) d->params[i] = d->info->params[i].fromNorm (r.nextFloat());
        ctx.bpm = 60 + r.nextFloat() * 140;
        juce::AudioBuffer<float> b (2, 1 + r.nextInt (kMaxBlock));
        b.clear();
        juce::MidiBuffer m;
        for (int k = r.nextInt (3); --k >= 0;)
        {
            const int key = r.nextInt (128);
            m.addEvent (r.nextBool() ? juce::MidiMessage::noteOn (1, key, r.nextFloat() * 0.9f + 0.1f) : juce::MidiMessage::noteOff (1, key), r.nextInt (b.getNumSamples()));
        }
        d->process (b, m, nullptr, ctx);
        CHECK (b.getMagnitude (0, b.getNumSamples()) < 20);
        CHECK (std::isfinite (b.getSample (0, b.getNumSamples() - 1)));
        if (t % 300 == 0) d->reset();
    }
}
