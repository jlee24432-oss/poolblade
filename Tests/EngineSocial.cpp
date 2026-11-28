// Joining two people's edits, and the cryptography and network layer, attacked.
#include "Check.h"
#include "Core/Merge.h"
#include "Social/Link.h"
#include "Social/Voice.h"
#include <atomic>
using namespace lb;
using namespace lbtest;
using namespace lb::social;

// SHA-256 of a sealed message, as Windows' cryptography made it (see the test that uses it)
static const char* const kSealedByWindows = "e9895acb8626da071134e6027164f69251f4d3bc65b5b967d63bced8e5e9fdbb";

namespace
{
Project shape (const Project& p)      // without what is private to a person
{
    Project q = p;
    q.nextId = 2;
    q.idBase = 0;
    q.bindings.clear();
    return q;
}

void randomEdit (Project& p, juce::Random& r)
{
    const auto any = [&r] (auto& v) -> auto& { return v[(size_t) r.nextInt ((int) v.size())]; };
    switch (r.nextInt (14))
    {
        case 0: p.addChannel (DeviceKind::drums, "d" + juce::String (r.nextInt (1000))); break;
        case 1:
            if (p.channels.size() > 2) p.removeChannel (any (p.channels).id);
            break;
        case 2: p.addTrack ("t" + juce::String (r.nextInt (1000))); break;
        case 3:
            if (p.tracks.size() > 3) p.removeTrack (any (p.tracks).id);
            break;
        case 4: any (p.lanes).clips.push_back (p.makePatternClip (any (p.patterns)->id, r.nextInt (100) * kPpq)); break;
        case 5:
            if (auto& l = any (p.lanes); ! l.clips.empty()) any (l.clips).start = r.nextInt (100) * kPpq;
            break;
        case 6:
            if (auto& l = any (p.lanes); ! l.clips.empty()) l.clips.erase (l.clips.begin());
            break;
        case 7:
            if (! p.channels.empty()) toggleStep (*p.editPattern (any (p.patterns)->id), any (p.channels).id, r.nextInt (16), 60);
            break;
        case 8: p.bpm = 90 + r.nextInt (80); break;
        case 9: any (p.tracks).gain = r.nextFloat(); break;
        case 10: any (p.tracks).fx.push_back (p.makeDevice (DeviceKind::reverb)); break;
        case 11: p.addPattern ("p"); break;
        case 12: p.addScene(); break;
        default: any (any (p.lanes).slots) = p.makePatternClip (any (p.patterns)->id, 0);
    }
    validate (p);
}
}

TEST ("merge: nothing changed, one side changed, both changed different things")
{
    const auto base = Project::houseTemplate();
    CHECK (toText (merge (base, base, base)) == toText (base));
    auto mine = base, theirs = base;
    mine.bpm = 150;
    theirs.track (theirs.tracks[1].id)->gain = 0.3f;
    const Id pat = base.patterns[0]->id, ch = base.channels[0].id, other = base.channels[1].id;
    toggleStep (*mine.editPattern (pat), ch, 1, 60);
    toggleStep (*theirs.editPattern (pat), other, 2, 60);
    toggleStep (*theirs.editPattern (pat), ch, 0, 60);      // removes one
    const auto both = merge (base, mine, theirs);
    CHECK_NEAR (both.bpm, 150, 0);
    CHECK_NEAR (both.tracks[1].gain, 0.3, 1e-6);
    CHECK (hasStep (*both.pattern (pat), ch, 1) && hasStep (*both.pattern (pat), other, 2) && ! hasStep (*both.pattern (pat), ch, 0));
    // the same thing changed by both: theirs
    mine.channels[0].name = "A";
    theirs.channels[0].name = "B";
    CHECK (merge (base, mine, theirs).channels[0].name == "B");
    // deleted by one
    theirs.removeChannel (theirs.channels[2].id);
    CHECK_EQ ((int) merge (base, mine, theirs).channels.size(), (int) base.channels.size() - 1);
}

TEST ("merge: ids made by two people at once stay apart")
{
    auto a = Project::houseTemplate();
    const Id range = firstFreeRange (a);
    auto b = a;
    useIdRange (a, range);
    useIdRange (b, range + kIdRange);
    const auto base = a;
    for (int i = 0; i < 50; ++i)
    {
        a.addChannel (DeviceKind::drums, "a");
        b.addTrack ("b");
        validate (a);
        validate (b);
    }
    const auto m = merge (base, a, b);
    CHECK_EQ ((int) m.channels.size(), (int) base.channels.size() + 50);
    CHECK_EQ ((int) m.tracks.size(), (int) base.tracks.size() + 50);
    CHECK (m.nextId >= range && m.nextId < range + kIdRange);
    auto copy = m;
    CHECK (validate (copy).isEmpty());
    useIdRange (copy, 0);
    CHECK (copy.newId() > range + kIdRange);
}

TEST ("merge: 300 random pairs of edits are always valid, and one side alone is exact")
{
    juce::Random r (6);
    for (int i = 0; i < 300; ++i)
    {
        auto base = i % 2 == 0 ? Project::houseTemplate() : Project::bassTemplate();
        const Id range = firstFreeRange (base);
        auto a = base, b = base;
        useIdRange (a, range);
        useIdRange (b, range + kIdRange);
        for (int k = r.nextInt (8); --k >= 0;) randomEdit (a, r);
        for (int k = r.nextInt (8); --k >= 0;) randomEdit (b, r);
        auto m = merge (base, a, b);
        CHECK (validate (m).isEmpty());
        CHECK (! m.hasRoutingCycle());
        CHECK (toText (shape (merge (base, a, base))) == toText (shape (a)));
        CHECK (toText (shape (merge (base, base, b))) == toText (shape (b)));
    }
}

TEST ("merge: undoing one's own work leaves a friend's alone")
{
    Document doc (Project::houseTemplate());
    const auto base = doc.get();
    doc.edit ("mine", [] (Project& p) { p.bpm = 99; });
    auto theirs = base;
    theirs.channels[0].name = "Theirs";
    doc.remote (base, theirs);
    CHECK (doc.get().channels[0].name == "Theirs" && doc.get().bpm == 99);
    doc.undo();
    CHECK (doc.get().channels[0].name == "Theirs" && doc.get().bpm == base.bpm);
    doc.redo();
    CHECK (doc.get().channels[0].name == "Theirs" && doc.get().bpm == 99);
}

TEST ("crypto: known answer, codes, signatures, keys on disk")
{
    const Bytes abc ("abc", 3);
    CHECK (hex (sha256 ({ &abc })) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    auto a = Identity::create(), b = Identity::create();
    CHECK (a && b);
    if (! a || ! b) return;
    CHECK (a->code() != b->code() && a->code().length() == 19);
    CHECK (cleanCode (a->code().toLowerCase().replace ("-", " ")) == a->code());
    CHECK (cleanCode ("hello").isEmpty() && cleanCode ("ABCD-EFGH-JKMN-PQR!").isEmpty());
    auto h = sha256 ({ &abc });
    auto s = a->sign (h);
    CHECK (Identity::verify (a->publicKey(), h, s));
    CHECK (! Identity::verify (b->publicKey(), h, s));
    static_cast<char*> (s.getData())[5] ^= 1;
    CHECK (! Identity::verify (a->publicKey(), h, s));
    CHECK (! Identity::verify (randomBytes (64), h, s) && ! Identity::verify ({}, h, s));
    const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-identity.key");
    f.deleteFile();
    const auto code = Identity::loadOrCreate (f)->code();
    CHECK (Identity::loadOrCreate (f)->code() == code);
    juce::MemoryBlock raw;
    f.loadFileAsData (raw);
    f.replaceWithText ("rubbish");
    const auto fresh = Identity::loadOrCreate (f);
    CHECK (fresh != nullptr && fresh->code() != code);
    for (auto& x : f.getParentDirectory().findChildFiles (juce::File::findFiles, false, "lb-identity*")) x.deleteFile();
}

TEST ("crypto: streams refuse tampering, replay, reordering and the wrong key")
{
    Ephemeral x, y, z;
    const Bytes abc ("abc", 3);
    const auto t = sha256 ({ &abc });
    Hash c1 {}, s1 {}, c2 {}, s2 {}, c3 {}, s3 {};
    CHECK (x.derive (y.publicKey(), t, c1, s1) && y.derive (x.publicKey(), t, c2, s2));
    CHECK (c1 == c2 && s1 == s2 && c1 != s1);
    CHECK (z.derive (x.publicKey(), t, c3, s3) && c3 != c1);
    CHECK (! x.derive (randomBytes (64), t, c3, s3));      // almost surely not on the curve
    CHECK (! x.derive ({}, t, c3, s3));
    Bytes out;
    {
        Cipher a (c1), b (c1);
        const auto one = a.seal (abc), two = a.seal (abc);
        CHECK (one != two);
        CHECK (b.open (one, out) && out == abc);
        CHECK (! b.open (one, out));      // replay
    }
    {
        Cipher a (c1), b (c1);
        a.seal (abc);
        CHECK (! b.open (a.seal (abc), out));      // one was dropped
    }
    for (int i = 0; i < 19; ++i)
    {
        Cipher a (c1), b (c1);
        auto m = a.seal (abc);
        static_cast<char*> (m.getData())[i] ^= 4;
        CHECK (! b.open (m, out));
    }
    Cipher a (c1), b (s1);
    CHECK (! b.open (a.seal (abc), out));
}

// Each system has its own cryptography under Social/Crypto.h. These answers do not come from either: they are the
// published ones, and a signature and a sealed message that Windows made, so two systems that pass understand each other.
TEST ("crypto: the published answers for AES-GCM, and what Windows signed and sealed")
{
    const auto bytes = [] (const char* hexText)
    {
        Bytes b;
        b.loadFromHexString (hexText);
        return b;
    };
    const auto text = [] (const Bytes& b) { return juce::String::toHexString (b.getData(), (int) b.getSize(), 0); };
    // NIST's test cases 13 and 14 for AES-256-GCM: a key of zeros, a nonce of zeros, nothing and then sixteen zeros
    const Hash zeros {};
    Bytes out;
    {
        Cipher a (zeros), b (zeros);
        const auto sealed = a.seal ({});
        CHECK (text (sealed) == "530f8afbc74536b9a963b4f1c4cb738b");
        CHECK (b.open (sealed, out) && out.isEmpty());
    }
    {
        Cipher a (zeros), b (zeros);
        const Bytes sixteen (16, true);
        const auto sealed = a.seal (sixteen);
        CHECK (text (sealed) == "cea7403d4d606b6e074ec5d3baf39d18d0d1c8a799996bf0265b98b5d48ab919");
        CHECK (b.open (sealed, out) && out == sixteen);
    }
    // many blocks and a part of one, under a key that is not zeros, as the third message of a stream: sealed by Windows
    {
        Hash k {};
        for (size_t i = 0; i < k.size(); ++i) k[i] = (juce::uint8) (i * 7 + 3);
        Bytes long1 (5003);
        for (size_t i = 0; i < long1.getSize(); ++i) long1[i] = (char) (i * 31 + i / 251);
        Cipher a (k), b (k);
        a.seal ({});
        a.seal ({});
        const auto sealed = a.seal (long1);
        const auto print = hex (sha256 ({ &sealed }));
        if (print != kSealedByWindows) std::printf ("    sealed: %s\n", print.toRawUTF8());
        CHECK (print == kSealedByWindows);
        CHECK (! b.open (sealed, out));      // it is the third, not the first
    }
    // a signature made by Windows' own ECDSA, with a key made for this and thrown away
    const auto pub = bytes ("441fb209dc44b658519cb691b8994ac5c931c741b96e4fa2433cddca31e18db0ab7cb38dc5e47d89c95ae3fe7ab0d12e9655c5e0e5acaec60c90c232fb0f2eb6");
    auto sig = bytes ("9b3771ac65c129ad444d1558206f86e0e0a8f5731bad0f30d5d99530daed7f03dc8a50e3ae85afeab4788e6c5e74cb9aa7eea4c560f863c45bc785168f1239b2");
    const Bytes abc ("abc", 3);
    const auto h = sha256 ({ &abc });
    CHECK (Identity::verify (pub, h, sig));
    static_cast<char*> (sig.getData())[40] ^= 1;
    CHECK (! Identity::verify (pub, h, sig));
}

namespace
{
struct Listener
{
    juce::StreamingSocket server;
    int port = 0;
    Listener()
    {
        server.createListener (0, "127.0.0.1");
        port = server.getBoundPort();
    }
    std::unique_ptr<juce::StreamingSocket> accept()
    {
        if (server.waitUntilReady (true, 2000) != 1) return nullptr;
        return std::unique_ptr<juce::StreamingSocket> (server.waitForNextConnection());
    }
};

std::unique_ptr<juce::StreamingSocket> dial (int port)
{
    auto s = std::make_unique<juce::StreamingSocket>();
    s->connect ("127.0.0.1", port, 2000);
    return s;
}

template <typename F>
bool within (int ms, F&& f)
{
    for (int t = 0; t < ms; t += 5)
    {
        if (f()) return true;
        juce::Thread::sleep (5);
    }
    return f();
}
}

TEST ("link: two people meet, talk, and know each other")
{
    auto a = Identity::create(), b = Identity::create();
    Listener l;
    auto cs = dial (l.port);
    Link client (std::move (cs), *a, true), server (l.accept(), *b, false);
    std::atomic<int> ready { 0 }, got { 0 }, closed { 0 };
    std::atomic<size_t> bytes { 0 };
    std::mutex m;
    juce::String text;
    for (auto* k : { &client, &server })
    {
        k->onReady = [&] (Link&) { ++ready; };
        k->onMessage = [&] (Link&, Kind kind, Bytes&& d)
        {
            const std::lock_guard<std::mutex> g (m);
            if (kind == Kind::json) text = d.toString();
            bytes += d.getSize();
            ++got;
        };
        k->onClosed = [&] (Link& x, const juce::String& why)
        {
            if (closed++ == 0 && got < 5) std::printf ("[%s: %s] ", x.isClient() ? "client" : "server", why.toRawUTF8());
        };
    }
    client.start();
    server.start();
    CHECK (within (4000, [&] { return ready == 2; }));
    CHECK (client.code() == b->code() && server.code() == a->code());
    const Bytes hi ("{\"t\":\"hi\"}", 10);
    CHECK (client.send (Kind::json, hi));
    CHECK (within (2000, [&] { return got == 1; }));
    CHECK (text == "{\"t\":\"hi\"}");
    client.trust();
    server.trust();
    const auto big = randomBytes (5 << 20);
    for (int i = 0; i < 4; ++i) CHECK (server.send (Kind::blob, big));
    CHECK (within (6000, [&] { return got == 5; }));
    CHECK (bytes == 10 + 4 * (size_t (5) << 20));
    client.close();
    CHECK (within (3000, [&] { return closed == 2; }));
    CHECK (! server.send (Kind::json, hi));
}

TEST ("link: strangers cannot send much, or files, or lies")
{
    auto a = Identity::create(), b = Identity::create();
    const auto attempt = [&] (const std::function<void (Link&)>& attack, int expected)
    {
        Listener l;
        auto cs = dial (l.port);
        Link client (std::move (cs), *a, true), server (l.accept(), *b, false);
        std::atomic<int> ready { 0 }, got { 0 }, closed { 0 };
        client.onReady = server.onReady = [&] (Link&) { ++ready; };
        server.onMessage = [&] (Link&, Kind, Bytes&&) { ++got; };
        server.onClosed = [&] (Link&, const juce::String&) { ++closed; };
        client.trust();      // the attacker follows no rules
        client.start();
        server.start();
        if (! within (4000, [&] { return ready == 2; }))
        {
            CHECK (false);
            return;
        }
        attack (client);
        CHECK (within (4000, [&] { return closed == 1; }));
        CHECK (got <= expected);
    };
    attempt ([] (Link& c) { c.send (Kind::json, randomBytes (10000)); }, 0);
    attempt ([] (Link& c) { c.send (Kind::blob, randomBytes (10)); }, 0);
    attempt ([] (Link& c) { c.send (Kind::voice, randomBytes (kVoiceBytes)); }, 0);
    attempt ([] (Link& c)
             {
                 for (int i = 0; i < 100; ++i) c.send (Kind::json, Bytes ("{}", 2));
             },
             Link::kStrangerMessages);
}

TEST ("link: 200 hostile connections are dropped and nothing gets through")
{
    auto me = Identity::create();
    juce::Random r (4);
    Listener l;
    std::atomic<int> got { 0 }, ready { 0 };
    for (int i = 0; i < 200; ++i)
    {
        auto s = dial (l.port);
        Link server (l.accept(), *me, false);
        std::atomic<int> closed { 0 };
        server.onReady = [&] (Link&) { ++ready; };
        server.onMessage = [&] (Link&, Kind, Bytes&&) { ++got; };
        server.onClosed = [&] (Link&, const juce::String&) { ++closed; };
        server.start();
        Bytes b;
        if (i % 3 != 0) b.append ("LBSOCIAL1", 9);
        // a reflection of our own key, or rubbish
        if (i % 5 == 0)
            b.append (me->publicKey().getData(), kPublicSize);
        else
            b.append (randomBytes (64).getData(), 64);
        b.append (randomBytes (64 + r.nextInt (4000)).getData(), 64);
        b.append (randomBytes (300).getData(), (size_t) r.nextInt (300));
        s->write (b.getData(), (int) b.getSize());
        if (i % 4 != 0) s->close();
        juce::Thread::sleep (3);
        s->close();
        CHECK (within (3000, [&] { return closed == 1; }));
    }
    CHECK_EQ (got.load(), 0);
    CHECK_EQ (ready.load(), 0);
}

TEST ("link: a man in the middle who swaps keys is caught")
{
    auto a = Identity::create(), b = Identity::create();
    Listener l, middle;
    auto cs = dial (middle.port);
    auto fromA = middle.accept();
    auto toB = dial (l.port);
    Link client (std::move (cs), *a, true), server (l.accept(), *b, false);
    std::atomic<int> ready { 0 }, closed { 0 };
    client.onReady = server.onReady = [&] (Link&) { ++ready; };
    client.onClosed = server.onClosed = [&] (Link&, const juce::String&) { ++closed; };
    client.start();
    server.start();
    // passes the hellos on, but with its own fresh keys so that it could read everything
    const Ephemeral evil;
    char hello[9 + 64 + 64 + 32];
    for (auto [from, to] : { std::pair (fromA.get(), toB.get()), { toB.get(), fromA.get() } })
    {
        from->read (hello, sizeof (hello), true);
        memcpy (hello + 9 + 64, evil.publicKey().getData(), 64);
        to->write (hello, sizeof (hello));
    }
    for (int i = 0; i < 100; ++i)
        for (auto [from, to] : { std::pair (fromA.get(), toB.get()), { toB.get(), fromA.get() } })
            if (from->waitUntilReady (true, 2) == 1)
            {
                char x[2000];
                const int n = from->read (x, sizeof (x), false);
                if (n > 0) to->write (x, n);
            }
    CHECK (within (9000, [&] { return closed == 2; }));
    CHECK_EQ (ready.load(), 0);
}

TEST ("voice: speech survives the codec, and lost packets do no lasting harm")
{
    AdpcmState st;
    std::vector<float> in (kVoiceFrame * 100), out (in.size());
    for (size_t i = 0; i < in.size(); ++i) in[i] = 0.3f * (float) std::sin (2 * 3.14159265 * 220 * (double) i / kVoiceRate) + 0.15f * (float) std::sin (2 * 3.14159265 * 1300 * (double) i / kVoiceRate);
    double err = 0, sig = 0;
    for (int f = 0; f < 100; ++f)
    {
        const auto p = encodeVoice (&in[(size_t) (f * kVoiceFrame)], st);
        CHECK_EQ ((int) p.getSize(), (int) kVoiceBytes);
        if (f % 7 == 3) continue;      // lost
        CHECK (decodeVoice (p.getData(), p.getSize(), &out[(size_t) (f * kVoiceFrame)]));
        for (int i = 0; i < kVoiceFrame; ++i)
        {
            const size_t k = (size_t) (f * kVoiceFrame + i);
            err += (in[k] - out[k]) * (in[k] - out[k]);
            sig += in[k] * in[k];
        }
    }
    const double snr = 10 * std::log10 (sig / err);
    std::printf ("[%.1f dB] ", snr);
    CHECK (snr > 22);
    float x[kVoiceFrame];
    juce::Random r (5);
    for (int i = 0; i < 2000; ++i)
    {
        const auto junk = randomBytes (r.nextInt (400));
        decodeVoice (junk.getData(), junk.getSize(), x);
    }
    const auto junk = randomBytes ((int) kVoiceBytes);
    CHECK (decodeVoice (junk.getData(), junk.getSize(), x));
    for (float v : x) CHECK (std::abs (v) <= 1.0f);
}

TEST ("voice: from one person's microphone to another's speakers")
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        const auto pa = std::make_unique<VoiceChat>(), pb = std::make_unique<VoiceChat>();      // too big for the stack
        auto &a = *pa, &b = *pb;
        a.setMicrophone (true);
        b.setListening (true);
        a.onPacket = [&b] (const Bytes& p) { b.receive ("a", p); };
        std::vector<float> heard;
        const int n = (int) (rate / 100);
        std::vector<float> mic ((size_t) n), out ((size_t) n);
        double phase = 0;
        for (int i = 0; i < 100; ++i)
        {
            for (auto& m : mic)
            {
                m = 0.4f * (float) std::sin (phase);
                phase += 2 * 3.14159265 * 500 / rate;
            }
            const float* in[1] = { mic.data() };
            float* o[1] = { out.data() };
            a.extra (in, 1, o, 1, n, rate);
            std::fill (out.begin(), out.end(), 0.0f);
            b.extra (nullptr, 0, o, 1, n, rate);
            heard.insert (heard.end(), out.begin(), out.end());
            juce::Thread::sleep (10);
        }
        CHECK (a.isTalking() && a.level() > 0.1f && b.speakerLevel ("a") > 0.1f);
        int crossings = 0, first = -1, last = 0;
        float top = 0;
        for (size_t i = heard.size() / 2; i + 1 < heard.size(); ++i)
        {
            top = std::max (top, std::abs (heard[i]));
            if (heard[i] < 0 && heard[i + 1] >= 0)
            {
                if (first < 0)
                    first = (int) i;
                else
                    ++crossings;
                last = (int) i;
            }
        }
        CHECK_NEAR (top, 0.4, 0.06);
        CHECK (crossings > 0);
        CHECK_NEAR (crossings * rate / std::max (1, last - first), 500, 8);
        b.forget ("a");
        a.setMicrophone (false);
        juce::Thread::sleep (30);
        // nine people: eight are heard, none crash it
        for (int k = 0; k < 9; ++k) b.receive ("p" + juce::String (k), Bytes (kVoiceBytes, true));
    }
}
