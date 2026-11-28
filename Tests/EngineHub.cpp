// Friends, parties, sharing and working together: several hubs in one process, over real sockets on this computer.
#include "Check.h"
#include "Social/Hub.h"
using namespace lbtest;
using namespace lb;

namespace
{
juce::File freshFolder()
{
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-hub-" + juce::Uuid().toString());
    f.createDirectory();
    return f;
}

struct Someone final : Studio::Watcher
{
    juce::File folder = freshFolder();
    Studio studio { folder, {}, false };
    std::unique_ptr<SocialHub> hub;
    juce::StringArray toasts;
    explicit Someone (const juce::String& name)
    {
        studio.addListener (this);
        hub = std::make_unique<SocialHub> (studio, folder.getChildFile ("Social"));
        hub->saveFolder = folder.getChildFile ("Songs");
        hub->setMyName (name);
        const auto error = hub->goOnline (0, true);
        CHECK (error.isEmpty());
    }
    ~Someone() override
    {
        hub.reset();
        studio.removeListener (this);
        folder.deleteRecursively();
    }
    void studioToast (const juce::String& s, bool) override { toasts.add (s); }
    juce::String code() const { return hub->myCode(); }
    SocialHub::Person person (const juce::String& c) const
    {
        for (auto& p : hub->people())
            if (p.code == c) return p;
        return {};
    }
};

bool until (const std::function<bool()>& f, int ms = 8000)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (juce::Time::getMillisecondCounter() < end)
    {
        if (f()) return true;
        juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
    }
    return f();
}
void pump (int ms)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (ms);
}

bool befriend (Someone& a, Someone& b)
{
    a.hub->addByCode (b.code(), "127.0.0.1", b.hub->getPort());
    if (! until ([&] { return b.person (a.code()).asking; })) return false;
    b.hub->accept (a.code());
    return until ([&] { return a.person (b.code()).online && b.person (a.code()).online; });
}

bool joinParty (Someone& host, Someone& guest)
{
    host.hub->invite (guest.code());
    if (! until ([&] { return guest.hub->invitations().contains (host.code()); })) return false;
    guest.hub->joinParty (host.code());
    return until ([&] { return guest.hub->inParty() && host.hub->isPartyHost(); });
}

bool worksTogether (Someone& host, Someone& guest)
{
    const int before = host.hub->editors();
    if (! until ([&] { return guest.hub->togetherOffered(); })) return false;
    guest.hub->joinTogether();
    return until ([&] { return host.hub->editors() == before + 1 && guest.hub->isTogether() && ! guest.hub->hasUnsentEdits() && guest.hub->songText() == host.hub->songText(); });
}

void writeWav (const juce::File& f, int seed)
{
    juce::AudioBuffer<float> b (1, 24000);
    juce::Random r (seed);
    for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, r.nextFloat() - 0.5f);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), 48000, 1, 16, {}, 0));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

void randomEdit (Document& doc, juce::Random& r)
{
    doc.edit ("random",
              [&] (Project& p)
              {
                  const auto pick = [&] (auto& v) -> auto& { return v[(size_t) r.nextInt ((int) v.size())]; };
                  switch (r.nextInt (12))
                  {
                      case 0: p.bpm = 60 + r.nextInt (120); break;
                      case 1:
                          if (p.channels.size() < 30) p.addChannel (DeviceKind::synth, "C" + juce::String (r.nextInt (1000)));
                          break;
                      case 2:
                          if (p.channels.size() > 1) p.removeChannel (pick (p.channels).id);
                          break;
                      case 3: pick (p.channels).gain = r.nextFloat(); break;
                      case 4:
                      case 5:
                      case 6:
                          if (! p.patterns.empty())
                              if (auto* pat = p.editPattern (pick (p.patterns)->id)) toggleStep (*pat, pick (p.channels).id, r.nextInt (16), 36 + r.nextInt (40));
                          break;
                      case 7:
                          if (p.patterns.size() < 20) p.addPattern ("P" + juce::String (r.nextInt (1000)));
                          break;
                      case 8:
                          if (p.patterns.size() > 1) p.removePattern (pick (p.patterns)->id);
                          break;
                      case 9:
                          if (! p.lanes.empty() && ! p.patterns.empty())
                          {
                              auto& l = pick (p.lanes);
                              if (l.clips.size() < 20) l.clips.push_back (p.makePatternClip (pick (p.patterns)->id, r.nextInt (32) * kPpq));
                          }
                          break;
                      case 10:
                          if (p.tracks.size() < 20)
                              p.addTrack ("T" + juce::String (r.nextInt (1000)));
                          else
                              p.removeTrack (p.tracks.back().id);
                          break;
                      default: pick (p.tracks).fx.push_back (p.makeDevice (DeviceKind::delay)); break;
                  }
              });
}
}

TEST ("hub: friends ask, accept, chat, come back, and are blocked")
{
    Someone a ("Anna"), b ("Ben");
    a.hub->addByCode (b.code(), "127.0.0.1", b.hub->getPort());
    CHECK (until ([&] { return b.person (a.code()).asking; }));
    CHECK (b.person (a.code()).name == "Anna");
    CHECK (! a.person (b.code()).isFriend);      // not before the answer
    a.hub->sendDirect (b.code(), "not yet");
    pump (300);
    CHECK (b.hub->directChat (a.code()).empty());
    b.hub->accept (a.code());
    CHECK (until ([&] { return a.person (b.code()).online && b.person (a.code()).online; }));
    CHECK (a.person (b.code()).name == "Ben");
    a.hub->sendDirect (b.code(), juce::String (juce::CharPointer_UTF8 ("hi \xe2\x80\xae there\n!")));
    CHECK (until ([&] { return b.hub->directChat (a.code()).size() == 1; }));
    CHECK (b.hub->directChat (a.code())[0].text == "hi  there!");
    // away and back
    b.hub->goOffline();
    CHECK (until ([&] { return ! a.person (b.code()).online; }));
    CHECK (b.hub->goOnline (b.hub->getPort(), true).isEmpty());
    CHECK (until ([&] { return a.person (b.code()).online; }, 30000));
    // blocked
    b.hub->block (a.code());
    CHECK (until ([&] { return ! a.person (b.code()).online; }));
    a.hub->sendDirect (b.code(), "hello?");
    a.hub->addByCode (b.code(), "127.0.0.1", b.hub->getPort());
    pump (800);
    CHECK (! b.person (a.code()).asking);
    CHECK (b.hub->directChat (a.code()).empty());
}

TEST ("hub: many pairs in a row")
{
    int bad = 0;
    for (int i = 0; i < 60; ++i)
    {
        Someone a ("Anna"), b ("Ben");
        if (social::cleanCode (a.code()) != a.code()) std::printf ("code %s\n", a.code().toRawUTF8());
        if (! befriend (a, b))
        {
            ++bad;
            std::printf ("[%d asked %d asking %d: %s|%s] ", i, (int) a.person (b.code()).asked, (int) b.person (a.code()).asking, a.toasts.joinIntoString (";").toRawUTF8(),
                         b.toasts.joinIntoString (";").toRawUTF8());
        }
    }
    CHECK_EQ (bad, 0);
}

TEST ("hub: called twice at once, one connection stays and nobody goes offline")
{
    for (int i = 0; i < 25; ++i)
    {
        Someone a ("Anna"), b ("Ben");
        CHECK (befriend (a, b));
        b.hub->goOffline();
        CHECK (until ([&] { return ! a.person (b.code()).online; }));
        CHECK (b.hub->goOnline (b.hub->getPort(), true).isEmpty());
        a.hub->callTwice (b.code());
        if (i % 2 == 1) b.hub->callTwice (a.code());
        CHECK (until ([&] { return a.person (b.code()).online && b.person (a.code()).online; }, 6000));
        // and stays so
        // but for the moment in which two calls become one
        double away = 0, longest = 0, before = juce::Time::getMillisecondCounterHiRes();
        const auto end = juce::Time::getMillisecondCounter() + 700;
        while (juce::Time::getMillisecondCounter() < end)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            const double now = juce::Time::getMillisecondCounterHiRes();
            away = a.person (b.code()).online && b.person (a.code()).online ? 0 : away + now - before;
            longest = std::max (longest, away);
            before = now;
        }
        if (longest > 0) std::printf ("[away %.0f ms] ", longest);
        CHECK (longest < 400 && away == 0);
        a.hub->sendDirect (b.code(), "hello");
        b.hub->sendDirect (a.code(), "hello back");
        CHECK (until ([&] { return b.hub->directChat (a.code()).size() == 2 && a.hub->directChat (b.code()).size() == 2; }));
    }
}

TEST ("hub: both ask at once")
{
    for (int i = 0; i < 5; ++i)
    {
        Someone a ("Anna"), b ("Ben");
        a.hub->addByCode (b.code(), "127.0.0.1", b.hub->getPort());
        b.hub->addByCode (a.code(), "127.0.0.1", a.hub->getPort());
        CHECK (until ([&] { return a.person (b.code()).online && b.person (a.code()).online; }, 30000));
    }
}

TEST ("hub: the wrong person at the address is not believed, and friends survive a restart")
{
    Someone a ("Anna"), b ("Ben"), c ("Cleo");
    a.hub->addByCode (c.code(), "127.0.0.1", b.hub->getPort());
    pump (800);
    CHECK (! b.person (a.code()).asking);
    CHECK (! a.person (b.code()).isFriend && ! a.person (b.code()).asked);
    CHECK (befriend (a, b));
    const auto code = a.code();
    a.hub.reset();
    a.hub = std::make_unique<SocialHub> (a.studio, a.folder.getChildFile ("Social"));
    CHECK (a.code() == code);
    CHECK (a.person (b.code()).isFriend);
    a.hub->goOnline (0, true);
    CHECK (until ([&] { return a.person (b.code()).online && b.person (code).online; }, 30000));
}

TEST ("hub: a party of three: chat, kick, host leaves")
{
    Someone a ("Anna"), b ("Ben"), c ("Cleo");
    CHECK (befriend (a, b) && befriend (a, c));
    CHECK (joinParty (a, b) && joinParty (a, c));
    CHECK (until ([&] { return b.hub->party().size() == 3 && c.hub->party().size() == 3; }));
    b.hub->sendParty ("from Ben");
    // c and b are not friends with each other, but hear each other through a
    CHECK (until ([&] { return ! c.hub->partyChat().empty() && c.hub->partyChat().back().text == "from Ben"; }));
    CHECK (! c.hub->partyChat().empty() && c.hub->partyChat().back().from == "Ben");
    CHECK (! a.hub->partyChat().empty() && a.hub->partyChat().back().text == "from Ben");
    a.hub->kick (c.code());
    CHECK (until ([&] { return ! c.hub->inParty() && b.hub->party().size() == 2; }));
    // not invited any more
    c.hub->sendParty ("still here");
    pump (300);
    CHECK (a.hub->partyChat().empty() || a.hub->partyChat().back().text != "still here");
    a.hub->leaveParty();
    CHECK (until ([&] { return ! b.hub->inParty(); }));
    CHECK (! a.hub->inParty());
}

TEST ("hub: speech reaches the others and nobody else")
{
    Someone a ("Anna"), b ("Ben"), c ("Cleo");
    CHECK (befriend (a, b) && befriend (a, c));
    CHECK (joinParty (a, b) && joinParty (a, c));
    CHECK (until ([&] { return b.hub->party().size() == 3 && c.hub->party().size() == 3; }));
    CHECK (! b.hub->voice.isMicrophoneOn());
    b.hub->joinVoice (true);
    c.hub->joinVoice (true);
    CHECK (b.hub->voice.isMicrophoneOn());
    CHECK (until (
        [&]
        {
            int n = 0;
            for (auto& m : c.hub->party()) n += m.inVoice ? 1 : 0;
            int k = 0;
            for (auto& m : b.hub->party()) k += m.inVoice ? 1 : 0;
            return n == 2 && k == 2;
        }));
    // b speaks: a tone into the microphone
    std::vector<float> in (480), out (480);
    float phase = 0;
    bool heardC = false, heardA = false;
    float loudest = 0;
    for (int i = 0; i < 150; ++i)
    {
        for (auto& x : in)
        {
            x = 0.4f * std::sin (phase);
            phase += 0.06f;
        }
        const float* ins[] = { in.data() };
        b.hub->voice.extra (ins, 1, nullptr, 0, 480, 48000);
        std::fill (out.begin(), out.end(), 0.0f);
        float* outs[] = { out.data() };
        c.hub->voice.extra (nullptr, 0, outs, 1, 480, 48000);
        for (float x : out) loudest = std::max (loudest, std::abs (x));
        heardC = heardC || c.hub->voice.speakerLevel (b.code()) > 0.1f;
        heardA = heardA || a.hub->voice.speakerLevel (b.code()) > 0.1f;
        juce::Thread::sleep (8);
        pump (1);
    }
    CHECK (heardC);
    juce::ignoreUnused (heardA);      // a passes it on; a has not joined, so it is not played
    CHECK (loudest > 0.2f && loudest < 0.6f);
    b.hub->setMuted (true);
    CHECK (! b.hub->voice.isMicrophoneOn());
    b.hub->leaveParty();
    CHECK (! b.hub->voice.isMicrophoneOn());
}

TEST ("hub: shelf, likes, favourites and saving a song")
{
    Someone a ("Anna"), b ("Ben"), c ("Cleo");
    CHECK (befriend (a, b) && befriend (a, c));
    juce::MemoryBlock data;
    juce::Random r (5);
    for (int i = 0; i < 1500000; ++i) data.append (std::array<int, 1> { r.nextInt() }.data(), 4);
    const auto pack = a.folder.getChildFile ("x.loopbladepack");
    pack.replaceWithData (data.getData(), data.getSize());
    auto p = Project::houseTemplate();
    p.title = "Tune";
    a.hub->putOnShelf (pack, p, "have a listen");
    b.hub->askShelf (a.code());
    CHECK (until ([&] { return b.hub->shelfOf (a.code()).size() == 1; }));
    const auto song = b.hub->shelfOf (a.code())[0];
    CHECK (song.title == "Tune" && song.note == "have a listen");
    b.hub->like (a.code(), song.id, true);
    CHECK (until ([&] { return a.hub->shelfOf (a.code())[0].likes == 1; }));
    b.hub->like (a.code(), song.id, true);      // twice counts once
    c.hub->askShelf (a.code());
    CHECK (until ([&] { return c.hub->shelfOf (a.code()).size() == 1; }));
    CHECK (until ([&] { return c.hub->shelfOf (a.code())[0].likes == 1; }));
    b.hub->favourite (a.code(), song.id, true);
    CHECK (b.hub->shelfOf (a.code())[0].favourite);
    juce::File got;
    b.hub->onFetched = [&] (const juce::File& f) { got = f; };
    b.hub->fetch (a.code(), song.id);
    CHECK (until ([&] { return got.existsAsFile(); }, 15000));
    juce::MemoryBlock back;
    got.loadFileAsData (back);
    CHECK (back == data);
    CHECK (got.isAChildOf (b.hub->saveFolder));
    CHECK (b.hub->fetchProgress (song.id) < 0);
    // never asked for by name of a file, never anything off the shelf
    b.hub->fetch (a.code(), "../../identity.key");
    b.hub->fetch (a.code(), juce::String::repeatedString ("0", 32));
    pump (500);
    CHECK (b.hub->fetchProgress ("../../identity.key") < 0);
    a.hub->takeOffShelf (song.id);
    CHECK (until ([&] { return b.hub->shelfOf (a.code()).empty(); }));
    // the likes are remembered, the pack is not touched
    CHECK (pack.existsAsFile());
}

TEST ("hub: two people edit the same song at once")
{
    Someone a ("Anna"), b ("Ben");
    CHECK (befriend (a, b));
    a.studio.newProject (Project::houseTemplate());
    CHECK (joinParty (a, b));
    a.hub->startTogether();
    CHECK (worksTogether (a, b));
    const auto pa = a.studio.doc.get().patterns[0]->id;
    const auto ch = a.studio.doc.get().channels[0].id;
    a.studio.doc.edit ("bpm", [] (Project& p) { p.bpm = 141; });
    b.studio.doc.edit ("new", [] (Project& p) { p.addChannel (DeviceKind::synth, "Ben's"); });
    a.studio.doc.edit ("new", [] (Project& p) { p.addChannel (DeviceKind::synth, "Anna's"); });
    b.studio.doc.edit ("step", [&] (Project& p) { toggleStep (*p.editPattern (pa), ch, 3, 60); });
    CHECK (until ([&] { return a.hub->songText() == b.hub->songText() && ! a.hub->hasUnsentEdits() && ! b.hub->hasUnsentEdits(); }));
    const auto& q = b.studio.doc.get();
    CHECK_NEAR (q.bpm, 141, 0);
    int found = 0;
    for (auto& x : q.channels) found += x.name == "Ben's" || x.name == "Anna's" ? 1 : 0;
    CHECK_EQ (found, 2);
    // undo takes back one's own work only
    b.studio.doc.undo();
    CHECK (until ([&] { return a.hub->songText() == b.hub->songText() && ! b.hub->hasUnsentEdits(); }));
    CHECK_NEAR (b.studio.doc.get().bpm, 141, 0);
    // nothing goes back and forth once all is quiet
    const auto ra = a.studio.doc.getRevision(), rb = b.studio.doc.getRevision();
    pump (1500);
    CHECK (a.studio.doc.getRevision() == ra && b.studio.doc.getRevision() == rb);
    // another song is not for everyone
    a.studio.newProject (Project::bassTemplate());
    pump (600);
    CHECK (! a.hub->isTogether());
    CHECK (b.studio.doc.get().channels.size() == q.channels.size());
    CHECK (until ([&] { return ! b.hub->isTogether(); }));
}

TEST ("hub: three people edit at random and end with the same song")
{
    for (int seed = 1; seed <= 4; ++seed)
    {
        Someone a ("Anna"), b ("Ben"), c ("Cleo");
        Someone* all[] = { &a, &b, &c };
        CHECK (befriend (a, b) && befriend (a, c));
        a.studio.newProject (Project::houseTemplate());
        CHECK (joinParty (a, b) && joinParty (a, c));
        a.hub->startTogether();
        CHECK (worksTogether (a, b));
        CHECK (worksTogether (a, c));
        juce::Random r (seed);
        for (int i = 0; i < 150; ++i)
        {
            auto& who = *all[r.nextInt (3)];
            if (r.nextInt (10) == 0 && who.studio.doc.canUndo())
                who.studio.doc.undo();
            else if (r.nextInt (20) == 0 && who.studio.doc.canRedo())
                who.studio.doc.redo();
            else
                randomEdit (who.studio.doc, r);
            if (r.nextInt (3) == 0) who.hub->flushEdits();
            if (r.nextInt (2) == 0) pump (r.nextInt (40));
        }
        CHECK (until (
            [&]
            {
                return ! a.hub->hasUnsentEdits() && ! b.hub->hasUnsentEdits() && ! c.hub->hasUnsentEdits() && a.hub->songText() == b.hub->songText() &&
                       a.hub->songText() == c.hub->songText();
            },
            15000));
        for (auto* s : all)
        {
            auto p = s->studio.doc.get();
            CHECK (validate (p).isEmpty());
            CHECK (! p.hasRoutingCycle());
        }
        const auto ra = a.studio.doc.getRevision();
        pump (700);
        CHECK (a.studio.doc.getRevision() == ra);
        // someone leaves and comes back
        b.hub->leaveTogether();
        CHECK (until ([&] { return a.hub->editors() == 1; }));
        randomEdit (b.studio.doc, r);
        pump (500);
        CHECK (a.studio.doc.getRevision() == ra);
        CHECK (worksTogether (a, b));
    }
}

TEST ("hub: samples follow the song, both ways, and private paths stay private")
{
    Someone a ("Anna"), b ("Ben"), c ("Cleo");
    CHECK (befriend (a, b) && befriend (a, c));
    const auto wavA = a.folder.getChildFile ("kick.wav"), wavB = b.folder.getChildFile ("snare.wav"), gone = a.folder.getChildFile ("not there.wav");
    writeWav (wavA, 1);
    writeWav (wavB, 2);
    a.studio.newProject (Project::houseTemplate());
    a.studio.doc.edit ("s",
                       [&] (Project& p)
                       {
                           auto& ch = p.addChannel (DeviceKind::sampler, "OwnKick");
                           ch.inst.sample = wavA.getFullPathName();
                           p.addChannel (DeviceKind::sampler, "OwnLost").inst.sample = gone.getFullPathName();
                       });
    CHECK (joinParty (a, b) && joinParty (a, c));
    a.hub->startTogether();
    CHECK (worksTogether (a, b));
    CHECK (worksTogether (a, c));
    const auto path = [] (Someone& s, const char* name)
    {
        for (auto& ch : s.studio.doc.get().channels)
            if (ch.name == name) return ch.inst.sample;
        return juce::String();
    };
    const auto arrived = [&] (Someone& s, const char* name, const juce::File& original)
    {
        const auto f = path (s, name);
        return juce::File::isAbsolutePath (f) && juce::File (f).hasIdenticalContentTo (original);
    };
    CHECK (until ([&] { return arrived (b, "OwnKick", wavA) && arrived (c, "OwnKick", wavA); }));
    CHECK (! path (b, "OwnLost").contains (a.folder.getFileName()));
    b.studio.doc.edit ("s", [&] (Project& p) { p.addChannel (DeviceKind::sampler, "OwnSnare").inst.sample = wavB.getFullPathName(); });
    CHECK (until ([&] { return arrived (a, "OwnSnare", wavB) && arrived (c, "OwnSnare", wavB); }, 20000));
    CHECK (until ([&] { return a.hub->songText() == b.hub->songText() && a.hub->songText() == c.hub->songText(); }));
    CHECK (path (a, "OwnLost") == gone.getFullPathName());
    CHECK (path (a, "OwnKick") == wavA.getFullPathName());
    const auto ra = a.studio.doc.getRevision(), rb = b.studio.doc.getRevision();
    pump (1200);
    CHECK (a.studio.doc.getRevision() == ra && b.studio.doc.getRevision() == rb);
    CHECK (! a.hub->songText().contains (a.folder.getFileName()));
}

TEST ("hub: hostile messages from a stranger and from a friend")
{
    Someone a ("Anna");
    const auto song = toText (a.studio.doc.get());
    // a hand-made peer with its own identity
    const auto me = social::Identity::create();
    juce::Random r (9);
    for (int round = 0; round < 2; ++round)
    {
        auto s = std::make_unique<juce::StreamingSocket>();
        CHECK (s->connect ("127.0.0.1", a.hub->getPort(), 2000));
        social::Link link (std::move (s), *me, true);
        std::atomic<bool> ready { false };
        link.onReady = [&] (social::Link&) { ready = true; };
        link.start();
        CHECK (until ([&] { return ready.load(); }));
        const auto say = [&] (const juce::String& t) { link.send (social::Kind::json, { t.toRawUTF8(), t.getNumBytesAsUTF8() }); };
        if (round == 0)
        {
            say (R"({"t":"accept","name":"x"})");      // nobody asked
            say (R"({"t":"dm","text":"hi"})");
            say (R"({"t":"get","id":"../x"})");
            say (R"({"t":"request","name":"Mallory"})");
            CHECK (until ([&] { return a.person (me->code()).asking; }));
            CHECK (! a.person (me->code()).isFriend);
            CHECK (a.hub->directChat (me->code()).empty());
            a.hub->accept (me->code());
            CHECK (a.person (me->code()).isFriend);
            link.trust();
        }
        // a friend gone bad
        const char* kinds[] = { "hello",     "dm",  "invite",  "join", "party",  "leave", "full",  "chat",    "voice",   "shelf?",  "shelf",  "like",
                                "shelfnews", "get", "sample?", "file", "nofile", "ack",   "offer", "working", "stopped", "request", "accept", "zzz" };
        const char* values[] = { "null", "true", "-1", "1e308", "[]", "{}", "[[[]]]", "\"\"", "\"..\\\\..\\\\x\"", "[{\"id\":5,\"code\":{},\"title\":[]}]", "[null,1,\"x\"]" };
        const char* keys[] = { "id", "name", "members", "songs", "size", "hash", "text", "on", "port", "song", "code", "title", "from" };
        for (int i = 0; i < 180; ++i)
        {
            juce::String m ("{\"t\":\"" + juce::String (kinds[r.nextInt (24)]) + "\"");
            for (auto* k : keys)
                if (r.nextInt (2) == 0) m << ",\"" << k << "\":" << values[r.nextInt (11)];
            say (m + "}");
            if (i % 60 == 59) pump (200);
        }
        for (int i = 0; i < 200; ++i)
        {
            auto b = social::randomBytes (1 + r.nextInt (400));
            link.send (i % 3 == 0 ? social::Kind::chunk : i % 3 == 1 ? social::Kind::blob : social::Kind::voice, b);
        }
        pump (600);
        CHECK (toText (a.studio.doc.get()) == song);
        CHECK (! a.hub->isTogether());
        CHECK (! a.hub->voice.isMicrophoneOn());
        CHECK_EQ (a.folder.getChildFile ("Songs").getNumberOfChildFiles (juce::File::findFilesAndDirectories), 0);
        // and a flood ends the connection
        for (int i = 0; i < 2000 && link.isOpen(); ++i) say (R"({"t":"shelf?"})");
        CHECK (until ([&] { return ! link.isOpen(); }));
        a.hub->leaveParty();
        if (! a.person (me->code()).isFriend) break;
    }
    // still usable
    Someone b ("Ben");
    CHECK (befriend (a, b));
}

TEST ("hub: strangers cannot fill it")
{
    Someone a ("Anna");
    std::vector<std::unique_ptr<juce::StreamingSocket>> many;
    for (int i = 0; i < 60; ++i)
    {
        many.push_back (std::make_unique<juce::StreamingSocket>());
        many.back()->connect ("127.0.0.1", a.hub->getPort(), 500);
        if (i % 10 == 0) pump (5);
    }
    pump (300);
    many.clear();
    Someone b ("Ben");
    CHECK (until ([&] { return a.person (b.code()).isFriend || befriend (a, b); }, 30000));
}
