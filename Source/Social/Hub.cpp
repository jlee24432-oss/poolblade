#include "Social/Hub.h"

namespace lb
{
using namespace social;

namespace
{
constexpr int kChunk = 256 * 1024;
constexpr size_t kMaxEvents = 4000, kMaxEventBytes = 256u << 20;

juce::var object (std::initializer_list<std::pair<const char*, juce::var>> items)
{
    auto* o = new juce::DynamicObject();
    for (auto& [k, v] : items) o->setProperty (k, v);
    return juce::var (o);
}

// text from someone else: one line, no control characters, not too long
juce::String clean (const juce::var& v, int most)
{
    if (! v.isString()) return {};
    juce::String out;
    const auto s = v.toString();
    for (auto p = s.getCharPointer(); ! p.isEmpty() && out.length() < most; ++p)
        if (const auto c = *p; c >= 32 && c != 127 && ! (c >= 0x200b && c <= 0x200f) && ! (c >= 0x202a && c <= 0x202e) && ! (c >= 0x2066 && c <= 0x2069))
            out << juce::String::charToString (c);
    return out.trim();
}

double number (const juce::var& v, double def)
{
    const double d = v.isInt() || v.isInt64() || v.isDouble() ? (double) v : def;
    return std::isfinite (d) ? d : def;
}

bool isHex (const juce::String& s, int length)
{
    return s.length() == length && s.containsOnly ("0123456789abcdef");
}

Bytes jsonBytes (const juce::var& v)
{
    const auto s = juce::JSON::toString (v, true);
    return { s.toRawUTF8(), s.getNumBytesAsUTF8() };
}

bool safeSampleName (const juce::String& n)
{
    static const juce::StringArray ok { "wav", "flac", "mp3", "ogg", "aif", "aiff", "m4a", "aac", "wma" };
    return n.length() < 120 && n == juce::File::createLegalFileName (n) && ok.contains (n.fromLastOccurrenceOf (".", false, false).toLowerCase());
}

template <typename F>
void eachPath (Project& p, F&& f)
{
    p.forEachDevice (
        [&] (DeviceModel& d)
        {
            if (d.sample.isNotEmpty()) f (d.sample);
        });
    for (auto& l : p.lanes)
    {
        for (auto& c : l.clips)
            if (c.type == ClipType::audio && c.audio.file.isNotEmpty()) f (c.audio.file);
        for (auto& s : l.slots)
            if (s && s->type == ClipType::audio && s->audio.file.isNotEmpty()) f (s->audio.file);
    }
}
}

SocialHub::SocialHub (Studio& s, juce::File f) : studio (s), folder (std::move (f))
{
    saveFolder = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Loopblade Songs");
    folder.createDirectory();
    identity = Identity::loadOrCreate (folder.getChildFile ("identity.key"));
    load();
    voice.onPacket = [this] (const Bytes& p)
    {
        // the voice thread: to the host, or from the host to everyone
        const std::lock_guard<std::mutex> l (voiceLock);
        if (voiceLinks.empty() || ! identity) return;
        Bytes b (myCode().toRawUTF8(), 19);
        b.append (p.getData(), p.getSize());
        for (auto& [code, weak] : voiceLinks)
            if (auto link = weak.lock()) link->send (Kind::voice, b);
    };
    studio.doc.addListener (this);
    studio.audio.setExtra (&voice);
    startTimer (100);
}

SocialHub::~SocialHub()
{
    stopTimer();
    studio.audio.setExtra (nullptr);
    {
        const juce::ScopedLock waitForCallback (studio.audio.devices.getAudioCallbackLock());
    }
    studio.doc.removeListener (this);
    alive->store (false);
    goOffline();
    voice.setMicrophone (false);
    cancelPendingUpdate();
}

void SocialHub::changed()
{
    watchers.call (&Watcher::socialChanged);
}

// ================================================================ what is remembered
void SocialHub::load()
{
    name = "New here";      // never the Windows account's name without being asked
    juce::MemoryBlock raw;
    juce::var v;
    const auto f = folder.getChildFile ("social.json");
    if (f.getSize() > 16 * 1024 * 1024 || ! f.loadFileAsData (raw) || ! parseSafely (raw, v) || v.getDynamicObject() == nullptr) return;
    if (const auto n = clean (v["name"], 24); n.isNotEmpty()) name = n;
    if (auto* a = v["people"].getArray())
        for (auto& x : *a)
        {
            if (x.getDynamicObject() == nullptr || known.size() >= (size_t) kMaxFriends) continue;
            Person p;
            p.code = cleanCode (x["code"].toString());
            p.name = clean (x["name"], 24);
            p.address = clean (x["address"], 100);
            p.port = juce::jlimit (1, 65535, (int) number (x["port"], kDefaultPort));
            p.isFriend = (bool) x["friend"];
            p.asked = (bool) x["asked"];
            p.blocked = (bool) x["blocked"];
            if (p.code.isNotEmpty()) known[p.code] = p;
        }
    if (auto* a = v["shelf"].getArray())
        for (auto& x : *a)
        {
            Shared s;
            if (x.getDynamicObject() == nullptr) continue;
            s.id = x["id"].toString();
            s.title = clean (x["title"], 80);
            s.note = clean (x["note"], 300);
            s.bpm = number (x["bpm"], 0);
            s.file = folder.getChildFile ("Shelf").getChildFile (s.id + ".loopbladepack");
            if (auto* pl = x["plugins"].getArray())
                for (auto& q : *pl) s.plugins.add (clean (q, 60));
            if (! isHex (s.id, 32) || ! s.file.existsAsFile()) continue;
            s.size = s.file.getSize();
            if (auto* l = x["likes"].getArray())
                for (auto& q : *l)
                    if (const auto c = cleanCode (q.toString()); c.isNotEmpty()) likesOfMine[s.id].insert (c);
            mine.push_back (s);
        }
    for (auto [key, set] : { std::pair ("favourites", &favourites) })
        if (auto* a = v[key].getArray())
            for (auto& x : *a) set->insert (x.toString().substring (0, 80));
    if (auto* a = v["saved"].getArray())
        for (auto& x : *a)
            if (x.getDynamicObject() != nullptr && juce::File::isAbsolutePath (x["file"].toString())) saved[x["key"].toString()] = juce::File (x["file"].toString());
}

void SocialHub::store()
{
    juce::Array<juce::var> ps, sh, fav, sv;
    for (auto& [c, p] : known)
        if (p.isFriend || p.asked || p.blocked)
            ps.add (object ({ { "code", p.code },
                              { "name", p.name },
                              { "address", p.address },
                              { "port", p.port },
                              { "friend", p.isFriend },
                              { "asked", p.asked },
                              { "blocked", p.blocked } }));
    for (auto& s : mine)
    {
        juce::Array<juce::var> pl, li;
        for (auto& q : s.plugins) pl.add (q);
        for (auto& q : likesOfMine[s.id]) li.add (q);
        sh.add (object ({ { "id", s.id }, { "title", s.title }, { "note", s.note }, { "bpm", s.bpm }, { "plugins", pl }, { "likes", li } }));
    }
    for (auto& x : favourites) fav.add (x);
    for (auto& [k, f] : saved) sv.add (object ({ { "key", k }, { "file", f.getFullPathName() } }));
    folder.getChildFile ("social.json")
        .replaceWithText (juce::JSON::toString (object ({ { "name", name }, { "people", ps }, { "shelf", sh }, { "favourites", fav }, { "saved", sv } })));
}

void SocialHub::setMyName (const juce::String& n)
{
    name = clean (n, 24);
    if (name.isEmpty()) name = "Someone";
    store();
    for (auto& [id, p] : peers)
        if (p.greeted) greet (p);
    for (auto& m : members)
        if (m.code == myCode()) m.name = name;
    if (isPartyHost()) broadcastParty();
    changed();
}

// ================================================================ coming and going
juce::String SocialHub::goOnline (int p, bool localOnly)
{
    if (online) return {};
    if (loopbackOnly)
    {
        p = p == kDefaultPort ? 0 : p;
        localOnly = true;
    }
    if (! identity) return "Windows would not make or open your identity key.";
    listener = std::make_unique<juce::StreamingSocket>();
    local = localOnly;
    if (! listener->createListener (p, localOnly ? juce::String ("127.0.0.1") : juce::String()))
    {
        listener.reset();
        return "Port " + juce::String (p) + " is already in use on this computer.";
    }
    port = listener->getBoundPort();
    netQuit = false;
    online = true;
    acceptThread = std::thread ([this] { acceptMain(); });
    if (! local) discoverThread = std::thread ([this] { discoverMain(); });
    changed();
    return {};
}

void SocialHub::goOffline()
{
    if (! online) return;
    leaveTogether();
    leaveParty();
    online = false;
    netQuit = true;
    listener->close();
    if (acceptThread.joinable()) acceptThread.join();
    if (discoverThread.joinable()) discoverThread.join();
    listener.reset();
    for (auto& [id, p] : peers) p.link->close();
    peers.clear();      // waits for their threads
    {
        const std::lock_guard<std::mutex> l (eventLock);
        events.clear();
        eventBytes = 0;
    }
    near_.clear();
    sending.clear();
    for (auto& [id, r] : receiving)
    {
        r.out.reset();
        r.temp.deleteFile();
    }
    receiving.clear();
    for (auto& [c, p] : known) p.online = p.nearby = false;
    changed();
}

void SocialHub::post (Event&& e)
{
    {
        const std::lock_guard<std::mutex> l (eventLock);
        if (events.size() > kMaxEvents || eventBytes + e.data.getSize() > kMaxEventBytes) return;      // they are sending faster than can be read
        eventBytes += e.data.getSize();
        events.push_back (std::move (e));
    }
    triggerAsyncUpdate();
}

void SocialHub::acceptMain()
{
    while (! netQuit)
    {
        const int r = listener->waitUntilReady (true, 200);
        if (netQuit) break;
        if (r < 0)
        {
            // a caller that changed its mind is no reason never to answer again
            juce::Thread::sleep (50);
            continue;
        }
        if (r == 0) continue;
        std::unique_ptr<juce::StreamingSocket> s (listener->waitForNextConnection());
        if (! s) continue;
        Event e;
        e.type = Event::Type::socket;
        e.socket = std::move (s);
        post (std::move (e));
    }
}

// Says "I am here" to this network and listens for others saying it. A hint only: the handshake decides who it really is.
void SocialHub::discoverMain()
{
    juce::DatagramSocket udp (true);
    udp.setEnablePortReuse (true);
    const bool bound = udp.bindToPort (kDiscoveryPort);
    const auto code = myCode();
    juce::uint32 last = 0;
    while (! netQuit)
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (last == 0 || now - last > 4000)
        {
            last = now;
            const auto text = "LBS1|" + code + "|" + juce::String (port) + "|";
            udp.write ("255.255.255.255", kDiscoveryPort, text.toRawUTF8(), (int) text.getNumBytesAsUTF8());
        }
        if (! bound)
        {
            juce::Thread::sleep (200);
            continue;
        }
        if (udp.waitUntilReady (true, 200) != 1) continue;
        char buffer[256];
        juce::String from;
        int fromPort = 0;
        const int n = udp.read (buffer, sizeof (buffer) - 1, false, from, fromPort);
        if (n < 10 || ! juce::CharPointer_UTF8::isValidString (buffer, n)) continue;
        const auto w = juce::StringArray::fromTokens (juce::String::fromUTF8 (buffer, n), "|", "");
        if (w.size() < 3 || w[0] != "LBS1") continue;
        Event e;
        e.type = Event::Type::nearby;
        e.code = cleanCode (w[1]);
        e.number = juce::jlimit (1, 65535, w[2].getIntValue());
        e.text = from;
        if (e.code.isNotEmpty() && e.code != code) post (std::move (e));
    }
}

void SocialHub::dial (const juce::String& address, int p, const juce::String& expect, bool request)
{
    if (! online || address.isEmpty() || dialling > 8) return;
    if (expect.isNotEmpty())      // not twice at once
    {
        auto& c = calls[expect];
        c.at = juce::Time::getMillisecondCounter();
        c.tries = std::min (c.tries + 1, 8);
    }
    ++dialling;
    std::thread (
        [this, address, p, expect, request, ok = alive]
        {
            auto s = std::make_unique<juce::StreamingSocket>();
            const bool connected = s->connect (address, p, 4000);
            // the hub may be gone by now; it clears this flag before anything else
            juce::MessageManager::callAsync (
                [this, ok, connected, expect, request, address, sock = std::make_shared<std::unique_ptr<juce::StreamingSocket>> (std::move (s))]
                {
                    if (! ok->load()) return;
                    --dialling;
                    if (! online) return;
                    // somebody may have been taken off the list, or blocked, meanwhile
                    if (! request && expect.isNotEmpty())
                        if (const auto k = known.find (expect); k == known.end() || k->second.blocked || ! (k->second.isFriend || k->second.asked)) return;
                    if (connected)
                        addLink (std::move (*sock), true, expect, request);
                    else if (request)
                        studio.toast ("Nobody answered at " + address + ". They need to be online in Loopblade, and reachable", true);
                });
        })
        .detach();
}

void SocialHub::addLink (std::unique_ptr<juce::StreamingSocket> s, bool client, const juce::String& expect, bool request)
{
    if (! identity) return;      // nobody to be: no link is made, in or out
    int pending = 0, fromThere = 0;
    const auto address = s->getHostName();
    for (auto& [id, p] : peers)
        if (! p.link->isTrusted())
        {
            ++pending;
            fromThere += p.link->address() == address ? 1 : 0;
        }
    if ((int) peers.size() >= kMaxLinks || pending >= kMaxPending || (! client && ! local && fromThere >= 3)) return;
    const int id = nextPeer++;
    auto& p = peers[id];
    p.link = std::make_shared<Link> (std::move (s), *identity, client);
    p.expect = expect;
    p.wantsRequest = request;
    p.since = juce::Time::getMillisecondCounterHiRes();
    p.budget = 200;
    p.link->onReady = [this, id] (Link&)
    {
        Event e;
        e.type = Event::Type::ready;
        e.peer = id;
        post (std::move (e));
    };
    p.link->onMessage = [this, id] (Link& link, Kind kind, Bytes&& data)
    {
        if (kind == Kind::voice)
        {
            // speech does not wait for the window: straight to the speakers, and from the host to the others
            if (data.getSize() != 19 + kVoiceBytes) return;
            const auto from = link.code();
            const auto said = juce::CharPointer_UTF8::isValidString (static_cast<const char*> (data.getData()), 19)
                                  ? juce::String::fromUTF8 (static_cast<const char*> (data.getData()), 19)
                                  : juce::String();
            const std::lock_guard<std::mutex> l (voiceLock);
            if (! voiceLinks.contains (from)) return;
            const auto who = voiceHosting ? from : said;      // a member cannot speak as someone else
            if (! voicePeople.contains (who)) return;
            voice.receive (who, Bytes (static_cast<const char*> (data.getData()) + 19, kVoiceBytes));
            if (voiceHosting)
            {
                data.copyFrom (who.toRawUTF8(), 0, 19);
                for (auto& [code, weak] : voiceLinks)
                    if (code != from)
                        if (auto other = weak.lock()) other->send (Kind::voice, data);
            }
            return;
        }
        Event e;
        e.type = Event::Type::message;
        e.peer = id;
        e.kind = kind;
        e.data = std::move (data);
        post (std::move (e));
    };
    p.link->onClosed = [this, id] (Link&, const juce::String& why)
    {
        Event e;
        e.type = Event::Type::closed;
        e.peer = id;
        e.text = why;
        post (std::move (e));
    };
    p.link->start();
}

SocialHub::Peer* SocialHub::peerOf (const juce::String& code)
{
    for (auto& [id, p] : peers)
        if (p.ready && p.code == code && p.link->isOpen()) return &p;
    return nullptr;
}

bool SocialHub::sendTo (const juce::String& code, const juce::var& v)
{
    return sendBytes (code, Kind::json, jsonBytes (v));
}

bool SocialHub::sendBytes (const juce::String& code, Kind k, const Bytes& b)
{
    auto* p = peerOf (code);
    return p != nullptr && p->link->send (k, b);
}

void SocialHub::handleAsyncUpdate()
{
    for (int i = 0; i < 400; ++i)
    {
        Event e;
        {
            const std::lock_guard<std::mutex> l (eventLock);
            if (events.empty()) return;
            e = std::move (events.front());
            events.pop_front();
            eventBytes -= e.data.getSize();
        }
        if (! online) continue;
        switch (e.type)
        {
            case Event::Type::socket: addLink (std::move (e.socket), false, {}, false); break;
            case Event::Type::ready: onReady (e.peer); break;
            case Event::Type::closed: dropPeer (e.peer, e.text); break;
            case Event::Type::dialFailed: break;
            case Event::Type::nearby:
            {
                if (near_.size() > 200 && ! near_.contains (e.code)) break;
                auto& n = near_[e.code];
                const bool news = n.seen == 0;
                n.address = e.text;
                n.port = e.number;
                n.seen = juce::Time::getMillisecondCounter();
                if (auto it = known.find (e.code); it != known.end() && it->second.isFriend)
                {
                    it->second.address = n.address;
                    it->second.port = n.port;
                }
                if (news) changed();
                break;
            }
            case Event::Type::message:
            {
                auto it = peers.find (e.peer);
                if (it == peers.end() || ! it->second.ready) break;
                auto& p = it->second;
                if (e.kind == Kind::json)
                {
                    if (--p.budget < 0)
                    {
                        dropPeer (e.peer, "They sent too many messages");
                        break;
                    }
                    juce::var v;
                    if (e.data.getSize() > (2u << 20) || ! parseSafely (e.data, v) || v.getDynamicObject() == nullptr) break;
                    onJson (p, v);
                }
                else if (p.link->isTrusted() && e.kind == Kind::chunk)
                    onChunk (p, e.data);
                else if (p.link->isTrusted() && e.kind == Kind::blob)
                    onBlob (p, e.data);
                break;
            }
        }
    }
    triggerAsyncUpdate();
}

void SocialHub::onReady (int id)
{
    auto it = peers.find (id);
    if (it == peers.end()) return;
    auto& p = it->second;
    p.code = p.link->code();
    p.ready = true;
    auto k = known.find (p.code);
    if ((k != known.end() && k->second.blocked) || (p.expect.isNotEmpty() && p.expect != p.code))
    {
        if (p.expect.isNotEmpty() && p.wantsRequest) studio.toast ("The person who answered is not the one with that code", true);
        dropPeer (id, {});
        return;
    }
    // closed again before it was looked at: what is open stays
    if (! p.link->isOpen())
    {
        dropPeer (id, {});
        return;
    }
    // One connection for two people. Two that were made in opposite directions: both sides keep the one of the lesser code.
    // Two in the same direction: whoever called keeps the older and closes the other; the one who was called waits for that,
    // because the two ends may see them in a different order.
    Peer* keep = &p;
    for (auto& [other, q] : peers)
        if (other != id && q.ready && q.code == p.code)
        {
            bool keepNew = true;
            if (q.link->isOpen())
            {
                if (p.link->isClient() == q.link->isClient())
                {
                    if (! p.link->isClient()) continue;
                    keepNew = false;
                }
                else
                    keepNew = p.link->isClient() == (myCode() < p.code);
            }
            keep = keepNew ? &p : &q;
            keep->wantsRequest = p.wantsRequest || q.wantsRequest;
            dropPeer (keepNew ? other : id, {});
            break;
        }
    welcome (*keep);
}

void SocialHub::welcome (Peer& p)
{
    if (p.wantsRequest)
    {
        auto& x = known[p.code];
        x.code = p.code;
        if (! x.isFriend) x.asked = true;
        x.address = p.link->address();
        store();
    }
    const auto k = known.find (p.code);
    if (k != known.end() && k->second.isFriend)
    {
        p.link->trust();
        greet (p);
        if (inParty()) updateVoice();
    }
    else if (k != known.end() && k->second.asked)
    {
        // once a friend too, what they send may be large, and their answer comes on this connection
        p.link->send (Kind::json, jsonBytes (object ({ { "t", "request" }, { "name", name }, { "port", port } })));
    }
    changed();
}

// Who and what friends see, in one line, to notice when it changes.
juce::String SocialHub::greeting() const
{
    const auto& f = studio.doc.getFile();
    return (f != juce::File() ? f.getFileNameWithoutExtension() : studio.doc.get().title) + "\n" + (inParty() ? "In a party" : studio.engine.isPlaying() ? "Playing" : "Online");
}

void SocialHub::greet (Peer& p)
{
    p.greeted = true;
    const auto g = greeting();
    p.link->send (Kind::json, jsonBytes (object ({ { "t", "hello" },
                                                   { "name", name },
                                                   { "port", port },
                                                   { "song", g.upToFirstOccurrenceOf ("\n", false, false) },
                                                   { "status", g.fromFirstOccurrenceOf ("\n", false, false) } })));
}

void SocialHub::dropPeer (int id, const juce::String& why)
{
    auto it = peers.find (id);
    if (it == peers.end()) return;
    const auto code = it->second.ready ? it->second.code : juce::String();
    auto link = it->second.link;
    peers.erase (it);
    {
        // nobody else may hold the last reference: closing waits for the link's threads, which may be waiting for this lock
        const std::lock_guard<std::mutex> l (voiceLock);
        voiceLinks.erase (code);
    }
    link->close();
    // another connection to the same person may remain
    if (code.isEmpty() || peerOf (code) != nullptr) return;
    lostTouch (code);
    if (auto k = known.find (code); k != known.end()) k->second.online = false;
    if (inParty())
    {
        if (code == hostCode)
            endParty (why.isEmpty() ? juce::String ("The party ended") : "The party ended: " + why);
        else if (isPartyHost() && std::erase_if (members, [&] (auto& m) { return m.code == code; }) > 0)
        {
            say (nameOf (code) + " left");
            voice.forget (code);
            remotes.erase (code);
            broadcastParty();
        }
    }
    std::erase_if (sending, [&] (auto& s) { return s.to == code; });
    std::vector<juce::String> lost;
    for (auto& [rid, r] : receiving)
        if (r.from == code) lost.push_back (rid);
    for (auto& r : lost) finishIncoming (r, false);
    changed();
}

// Soon after a connection was lost, and then less and less often.
bool SocialHub::mayCall (const juce::String& code, juce::uint32 now) const
{
    const auto it = calls.find (code);
    if (it == calls.end() || it->second.tries == 0) return true;
    // the clock goes round, and a call may be younger than the moment that was looked at
    const auto passed = (juce::int32) (now - it->second.at);
    return passed > std::min (20000, 1000 << std::min (it->second.tries, 5));
}

// Not called again this very moment: they may only be choosing between two connections.
void SocialHub::lostTouch (const juce::String& code)
{
    auto& c = calls[code];
    c.at = juce::Time::getMillisecondCounter();
    c.tries = std::max (1, c.tries);
}

void SocialHub::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounter();
    for (auto& [id, p] : peers) p.budget = std::min (200, p.budget + 20);
    if (online)
    {
        // strangers who connect and say nothing are not kept
        const double ms = juce::Time::getMillisecondCounterHiRes();
        std::vector<int> stale;
        for (auto& [id, p] : peers)
            if (! p.link->isTrusted() && ms - p.since > 120000 && ! (p.ready && known.contains (p.code) && (known[p.code].asked || known[p.code].asking))) stale.push_back (id);
        for (int id : stale) dropPeer (id, {});
        // friends are called again now and then
        for (auto& [code, p] : known)
            if ((p.isFriend || p.asked) && ! p.blocked && p.address.isNotEmpty() && peerOf (code) == nullptr)
                if (mayCall (code, now)) dial (p.address, p.port, code, false);
        for (auto it = near_.begin(); it != near_.end();)
            if (now - it->second.seen > 15000)
            {
                it = near_.erase (it);
                changed();
            }
            else
                ++it;
        if (now - lastNews > 3000)
        {
            lastNews = now;
            if (const auto g = greeting(); g != saidGreeting)
            {
                saidGreeting = g;
                for (auto& [id, p] : peers)
                    if (p.greeted) greet (p);
            }
        }
        for (auto& s : sending) pumpOutgoing (s);
        std::erase_if (sending, [] (auto& s) { return s.in == nullptr; });
        for (auto& [hash, t] : sampleAsked)
            if (isTogether() && ! samples.contains (hash) && now - t > 4000)
            {
                t = now;
                for (auto& m : members)
                    if (m.code != myCode() && (m.code == hostCode || isPartyHost())) requestSample (hash, m.code);
            }
    }
    if (isTogether() && editPending && now - changedAt > 200) flushEdits();
}

// ================================================================ people
std::vector<SocialHub::Person> SocialHub::people() const
{
    std::vector<Person> out;
    for (auto& [c, p] : known)
    {
        auto q = p;
        q.online =
            std::any_of (peers.begin(), peers.end(), [&] (auto& x) { return x.second.ready && x.second.code == c && x.second.link->isOpen() && x.second.link->isTrusted(); });
        q.nearby = near_.contains (c);
        if (q.isFriend || q.asking || q.asked || q.blocked) out.push_back (q);
    }
    for (auto& [c, n] : near_)
        if (auto it = known.find (c); it == known.end() || (! it->second.isFriend && ! it->second.asking && ! it->second.asked && ! it->second.blocked))
        {
            Person p;
            p.code = c;
            p.name = "Someone nearby";
            p.address = n.address;
            p.port = n.port;
            p.nearby = true;
            out.push_back (p);
        }
    const auto rank = [] (const Person& p) { return p.asking ? 0 : p.isFriend && p.online ? 1 : p.isFriend ? 2 : p.asked ? 3 : p.nearby ? 4 : 5; };
    std::stable_sort (out.begin(), out.end(), [&] (auto& a, auto& b) { return rank (a) != rank (b) ? rank (a) < rank (b) : a.name.compareIgnoreCase (b.name) < 0; });
    return out;
}

juce::String SocialHub::nameOf (const juce::String& code) const
{
    if (code == myCode()) return name;
    if (auto it = known.find (code); it != known.end() && it->second.name.isNotEmpty()) return it->second.name;
    for (auto& m : members)
        if (m.code == code) return m.name;
    return code;
}

void SocialHub::addByCode (const juce::String& typed, const juce::String& address, int p)
{
    const auto code = cleanCode (typed);
    if (code.isEmpty() || code == myCode())
    {
        studio.toast (code.isEmpty() ? "A friend code looks like ABCD-EFGH-JKMN-PQRS" : "That is your own code", true);
        return;
    }
    if (known.size() >= (size_t) kMaxFriends) return;
    auto& k = known[code];
    k.code = code;
    k.blocked = false;
    if (! k.isFriend) k.asked = true;
    if (k.asking)
    {
        accept (code);
        return;
    }
    if (auto it = near_.find (code); address.isEmpty() && it != near_.end())
    {
        k.address = it->second.address;
        k.port = it->second.port;
    }
    else if (address.isNotEmpty())
    {
        k.address = address;
        k.port = p;
    }
    store();
    if (k.address.isEmpty())
        studio.toast ("Not on this network right now. Add their address too, or try when they are near", true);
    else
        dial (k.address, k.port, code, true);
    changed();
}

void SocialHub::addByAddress (const juce::String& address, int p)
{
    if (address.trim().isNotEmpty()) dial (address.trim(), p, {}, true);
}

void SocialHub::accept (const juce::String& code)
{
    auto it = known.find (code);
    if (it == known.end() || ! it->second.asking) return;
    it->second.asking = it->second.asked = false;
    it->second.isFriend = true;
    store();
    if (auto* p = peerOf (code))
    {
        // trust before the answer: their first words as a friend may be long
        p->link->trust();
        p->link->send (Kind::json, jsonBytes (object ({ { "t", "accept" }, { "name", name }, { "port", port } })));
        greet (*p);
    }
    studio.toast (it->second.name + " is now a friend");
    changed();
}

void SocialHub::decline (juce::String code)
{
    if (auto it = known.find (code); it != known.end() && ! it->second.isFriend && ! it->second.blocked) known.erase (it);
    for (auto& [id, p] : peers)
        if (p.ready && p.code == code)
        {
            dropPeer (id, {});
            break;
        }
    store();
    changed();
}

void SocialHub::remove (juce::String code)
{
    known.erase (code);
    direct.erase (code);
    shelves.erase (code);
    for (auto& [id, p] : peers)
        if (p.ready && p.code == code)
        {
            dropPeer (id, {});
            break;
        }
    store();
    changed();
}

void SocialHub::block (juce::String code)
{
    remove (code);
    auto& k = known[code];
    k.code = code;
    k.blocked = true;
    store();
    changed();
}

const std::vector<SocialHub::Line>& SocialHub::directChat (const juce::String& code) const
{
    static const std::vector<Line> none;
    auto it = direct.find (code);
    return it == direct.end() ? none : it->second;
}

namespace
{
template <typename V, typename L>
void addLine (V& v, L&& l)
{
    v.push_back (std::forward<L> (l));
    if (v.size() > 300) v.erase (v.begin());
}
}

void SocialHub::say (const juce::String& s)
{
    addLine (chat, Line { {}, s, false, true });
}

void SocialHub::sendParty (const juce::String& text)
{
    const auto t = clean (text, 500);
    if (t.isEmpty() || ! inParty()) return;
    addLine (chat, Line { name, t, true, false });
    if (isPartyHost())
    {
        for (auto& m : members)
            if (m.code != myCode()) sendTo (m.code, object ({ { "t", "chat" }, { "from", myCode() }, { "text", t } }));
    }
    else
        sendTo (hostCode, object ({ { "t", "chat" }, { "text", t } }));
    changed();
}

void SocialHub::sendDirect (const juce::String& code, const juce::String& text)
{
    const auto t = clean (text, 500);
    if (t.isEmpty()) return;
    if (sendTo (code, object ({ { "t", "dm" }, { "text", t } })))
        addLine (direct[code], Line { name, t, true, false });
    else
        studio.toast (nameOf (code) + " is not online", true);
    changed();
}

// ================================================================ what people say
void SocialHub::onJson (Peer& p, const juce::var& v)
{
    const auto t = v["t"].toString();
    const auto code = p.code;
    auto k = known.find (code);

    // ---- anyone
    if (t == "request")
    {
        if (k != known.end() && (k->second.blocked || k->second.asking)) return;
        const auto who = clean (v["name"], 24);
        if (k != known.end() && (k->second.asked || k->second.isFriend))
        {
            // both asked, or they lost their list: that is an answer
            k->second.isFriend = true;
            k->second.asked = k->second.asking = false;
            if (who.isNotEmpty()) k->second.name = who;
            p.link->trust();
            p.link->send (Kind::json, jsonBytes (object ({ { "t", "accept" }, { "name", name }, { "port", port } })));
            greet (p);
            store();
            changed();
            return;
        }
        int asking = 0;
        for (auto& [c, x] : known) asking += x.asking ? 1 : 0;
        if (asking >= 20 || known.size() >= (size_t) kMaxFriends) return;
        auto& x = known[code];
        x.code = code;
        x.name = who.isEmpty() ? code : who;
        x.address = p.link->address();
        x.port = juce::jlimit (1, 65535, (int) number (v["port"], kDefaultPort));
        x.asking = true;
        studio.toast (x.name + " wants to be friends. Answer in the Social blade");
        changed();
        return;
    }
    if (t == "accept")
    {
        if (k == known.end() || ! k->second.asked) return;      // only an answer to a question
        k->second.isFriend = true;
        k->second.asked = k->second.asking = false;
        if (const auto who = clean (v["name"], 24); who.isNotEmpty()) k->second.name = who;
        k->second.port = juce::jlimit (1, 65535, (int) number (v["port"], k->second.port));
        p.link->trust();
        greet (p);
        store();
        studio.toast (k->second.name + " accepted");
        changed();
        return;
    }

    // ---- friends only from here
    if (k == known.end() || ! k->second.isFriend || ! p.link->isTrusted()) return;
    auto& person = k->second;
    if (t == "hello")
    {
        calls[code].tries = 0;
        const bool first = ! person.online;
        if (const auto who = clean (v["name"], 24); who.isNotEmpty()) person.name = who;
        person.status = clean (v["status"], 40);
        person.song = clean (v["song"], 80);
        person.online = true;
        person.address = p.link->address();
        person.port = juce::jlimit (1, 65535, (int) number (v["port"], person.port));
        if (! p.greeted) greet (p);
        if (first)
        {
            store();
            studio.toast (person.name + " is online");
        }
        changed();
    }
    else if (t == "dm")
    {
        if (const auto text = clean (v["text"], 500); text.isNotEmpty())
        {
            addLine (direct[code], Line { person.name, text, false, false });
            studio.toast (person.name + ": " + text.substring (0, 80));
            changed();
        }
    }
    // ---- party
    else if (t == "invite")
    {
        invites[code] = clean (v["song"], 80);
        studio.toast (person.name + " invites you to a party. Join in the Social blade");
        changed();
    }
    else if (t == "join")
    {
        if (! isPartyHost() || ! invited.contains (code) || (int) members.size() >= kMaxParty)
        {
            sendTo (code, object ({ { "t", "full" } }));
            return;
        }
        if (std::none_of (members.begin(), members.end(), [&] (auto& m) { return m.code == code; })) members.push_back ({ code, person.name, false });
        say (person.name + " joined");
        broadcastParty();
        if (together == Together::hosting) sendTo (code, object ({ { "t", "offer" }, { "title", studio.doc.get().title } }));
        changed();
    }
    else if (t == "party")
    {
        const bool asked = invites.contains (code) && invites[code] == "\x01joining";
        if (code != hostCode && ! asked) return;
        std::vector<Member> list;
        bool withMe = false;
        if (auto* a = v["members"].getArray())
            for (auto& x : *a)
                if (x.getDynamicObject() != nullptr && (int) list.size() < kMaxParty)
                {
                    Member m { cleanCode (x["code"].toString()), clean (x["name"], 24), (bool) x["voice"] };
                    if (m.code.isEmpty()) continue;
                    withMe = withMe || m.code == myCode();
                    list.push_back (m);
                }
        if (! withMe)
        {
            if (code == hostCode) endParty ("You were taken out of the party");
            return;
        }
        if (hostCode != code)
        {
            chat.clear();
            say ("You joined " + person.name + "'s party");
        }
        hostCode = code;
        invites.erase (code);
        members = list;
        updateVoice();
        changed();
    }
    else if (t == "full")
    {
        if (invites.erase (code) > 0) studio.toast ("That party is full, or over", true);
        changed();
    }
    else if (t == "leave")
    {
        if (isPartyHost() && std::erase_if (members, [&] (auto& m) { return m.code == code; }) > 0)
        {
            say (person.name + " left");
            voice.forget (code);
            remotes.erase (code);
            broadcastParty();
            changed();
        }
        else if (code == hostCode)
            endParty (person.name + " ended the party");
    }
    else if (t == "chat")
    {
        const auto text = clean (v["text"], 500);
        const bool member = std::any_of (members.begin(), members.end(), [&] (auto& m) { return m.code == code; });
        if (text.isEmpty() || ! member) return;
        if (isPartyHost())
        {
            addLine (chat, Line { person.name, text, false, false });
            for (auto& m : members)
                if (m.code != myCode() && m.code != code) sendTo (m.code, object ({ { "t", "chat" }, { "from", code }, { "text", text } }));
        }
        else if (code == hostCode)
            addLine (chat, Line { nameOf (cleanCode (v["from"].toString())), text, false, false });
        changed();
    }
    else if (t == "voice")
    {
        if (! isPartyHost()) return;
        for (auto& m : members)
            if (m.code == code) m.inVoice = (bool) v["on"];
        broadcastParty();
        changed();
    }
    // ---- shelf
    else if (t == "shelf?")
    {
        juce::Array<juce::var> a;
        for (auto& s : mine)
        {
            juce::Array<juce::var> pl;
            for (auto& q : s.plugins) pl.add (q);
            a.add (object ({ { "id", s.id },
                             { "title", s.title },
                             { "note", s.note },
                             { "bpm", s.bpm },
                             { "size", s.size },
                             { "plugins", pl },
                             { "likes", (int) likesOfMine[s.id].size() },
                             { "liked", likesOfMine[s.id].contains (code) } }));
        }
        sendTo (code, object ({ { "t", "shelf" }, { "songs", a } }));
    }
    else if (t == "shelf")
    {
        auto& list = shelves[code];
        list.clear();
        if (auto* a = v["songs"].getArray())
            for (auto& x : *a)
            {
                if (x.getDynamicObject() == nullptr || list.size() >= 200) continue;
                Shared s;
                s.id = x["id"].toString();
                s.owner = code;
                s.title = clean (x["title"], 80);
                s.note = clean (x["note"], 300);
                s.bpm = number (x["bpm"], 0);
                s.size = (juce::int64) juce::jlimit (0.0, 1e13, number (x["size"], 0));
                s.likes = juce::jlimit (0, 100000, (int) number (x["likes"], 0));
                s.likedByMe = (bool) x["liked"];
                if (auto* pl = x["plugins"].getArray())
                    for (auto& q : *pl)
                        if (s.plugins.size() < 60) s.plugins.add (clean (q, 60));
                if (isHex (s.id, 32)) list.push_back (s);
            }
        changed();
    }
    else if (t == "like")
    {
        const auto id = v["id"].toString();
        for (auto& s : mine)
            if (s.id == id)
            {
                auto& set = likesOfMine[id];
                const bool on = (bool) v["on"];
                const bool news = on ? set.insert (code).second : set.erase (code) > 0;
                if (! news) return;
                if (on) studio.toast (person.name + " likes " + s.title);
                store();
                for (auto& [c, q] : known)
                    if (q.isFriend && peerOf (c) != nullptr) sendTo (c, object ({ { "t", "shelfnews" } }));
                changed();
            }
    }
    else if (t == "shelfnews")
        askShelf (code);
    else if (t == "get")
    {
        const auto id = v["id"].toString();
        for (auto& s : mine)
            if (s.id == id)
            {
                beginSend (code, id, s.file);
                return;
            }
        sendTo (code, object ({ { "t", "nofile" }, { "id", id } }));
    }
    else if (t == "sample?")
    {
        // only what is in the song being worked on together, and only to those working on it
        const auto hash = v["hash"].toString();
        const bool allowed =
            isHex (hash, 64) && songSamples.contains (hash) && samples.contains (hash) && (remotes.contains (code) || (together == Together::joined && code == hostCode));
        if (allowed)
            beginSend (code, hash, samples[hash]);
        else
            sendTo (code, object ({ { "t", "nofile" }, { "id", hash } }));
    }
    else if (t == "file")
    {
        auto it = receiving.find (v["id"].toString());
        if (it == receiving.end() || it->second.from != code || it->second.size >= 0) return;
        const auto size = (juce::int64) number (v["size"], -1);
        if (size <= 0 || size > kMaxTransfer || size > folder.getBytesFreeOnVolume() - (1LL << 30))
        {
            studio.toast ("That file is too large for this disk", true);
            finishIncoming (it->first, false);
            return;
        }
        it->second.size = size;
    }
    else if (t == "nofile")
    {
        if (auto it = receiving.find (v["id"].toString()); it != receiving.end() && it->second.from == code)
        {
            if (! it->second.sample) studio.toast ("That song is not there any more", true);
            finishIncoming (it->first, false);
        }
    }
    else if (t == "ack")
    {
        for (auto& s : sending)
            if (s.to == code && s.id == v["id"].toString() && s.window < 8)
            {
                ++s.window;
                pumpOutgoing (s);
                break;
            }
        std::erase_if (sending, [] (auto& s) { return s.in == nullptr; });
    }
    // ---- working together
    else if (t == "offer")
    {
        if (code != hostCode || isPartyHost() || together == Together::joined) return;
        together = Together::offered;
        offerTitle = clean (v["title"], 80);
        say (person.name + " opened \"" + offerTitle + "\" for everyone to work on");
        changed();
    }
    else if (t == "working")
    {
        if (together != Together::hosting || std::none_of (members.begin(), members.end(), [&] (auto& m) { return m.code == code; })) return;
        remotes[code] = {};
        remotes[code].needs = true;
        remotes[code].range = nextRange++;      // never the same one again while this lasts
        say (person.name + " is working on the song");
        studio.gatherStates();
        broadcastSong (true);
        changed();
    }
    else if (t == "stopped")
    {
        if (remotes.erase (code) > 0) say (person.name + " stopped working on the song");
        if (together == Together::joined && code == hostCode) leaveTogether();
        if (together == Together::offered && code == hostCode) together = Together::no;
        changed();
    }
}

// ================================================================ party
void SocialHub::startParty()
{
    if (! online || inParty()) return;
    hostCode = myCode();
    members = { { myCode(), name, false } };
    chat.clear();
    say ("Your party. Invite friends from the list");
    changed();
}

void SocialHub::invite (const juce::String& code)
{
    if (! inParty()) startParty();
    if (! isPartyHost())
    {
        studio.toast ("Only the person who started the party can invite", true);
        return;
    }
    invited.insert (code);
    if (sendTo (code, object ({ { "t", "invite" }, { "song", studio.doc.get().title } })))
        say ("You invited " + nameOf (code));
    else
        studio.toast (nameOf (code) + " is not online", true);
    changed();
}

void SocialHub::joinParty (juce::String code)
{
    if (! invites.contains (code)) return;
    if (inParty()) leaveParty();
    if (sendTo (code, object ({ { "t", "join" } })))
        invites[code] = "\x01joining";
    else
        invites.erase (code);
    changed();
}

void SocialHub::refuse (juce::String code)
{
    invites.erase (code);
    changed();
}

void SocialHub::broadcastParty()
{
    juce::Array<juce::var> a;
    for (auto& m : members) a.add (object ({ { "code", m.code }, { "name", m.name }, { "voice", m.inVoice } }));
    for (auto& m : members)
        if (m.code != myCode()) sendTo (m.code, object ({ { "t", "party" }, { "members", a } }));
    updateVoice();
}

void SocialHub::leaveParty()
{
    if (! inParty()) return;
    for (auto& m : members)
        if (m.code != myCode() && (isPartyHost() || m.code == hostCode)) sendTo (m.code, object ({ { "t", "leave" } }));
    endParty ({});
}

void SocialHub::kick (juce::String code)
{
    if (! isPartyHost() || code == myCode()) return;
    invited.erase (code);
    if (std::erase_if (members, [&] (auto& m) { return m.code == code; }) == 0) return;
    remotes.erase (code);
    voice.forget (code);
    // a list without them in it tells them
    sendTo (code, object ({ { "t", "party" }, { "members", juce::Array<juce::var>() } }));
    say (nameOf (code) + " was taken out of the party");
    broadcastParty();
    changed();
}

void SocialHub::endParty (const juce::String& why)
{
    leaveTogether();
    if (together == Together::offered) together = Together::no;
    for (auto& m : members) voice.forget (m.code);
    members.clear();
    hostCode.clear();
    invited.clear();
    inVoice = false;
    updateVoice();
    if (why.isNotEmpty()) studio.toast (why);
    changed();
}

void SocialHub::joinVoice (bool on)
{
    if (! inParty()) return;
    inVoice = on;
    for (auto& m : members)
        if (m.code == myCode()) m.inVoice = on;
    if (isPartyHost())
        broadcastParty();
    else
        sendTo (hostCode, object ({ { "t", "voice" }, { "on", on } }));
    updateVoice();
    changed();
}

void SocialHub::setMuted (bool m)
{
    muted = m;
    updateVoice();
    changed();
}

void SocialHub::updateVoice()
{
    {
        const std::lock_guard<std::mutex> l (voiceLock);
        voiceLinks.clear();
        voicePeople.clear();
        voiceHosting = isPartyHost();
        if (inVoice || voiceHosting)      // a host passes speech on even when not listening
            for (auto& m : members)
            {
                if (m.code == myCode() || ! m.inVoice) continue;
                voicePeople.insert (m.code);
                if (voiceHosting)
                    if (auto* p = peerOf (m.code)) voiceLinks[m.code] = p->link;
            }
        if (inVoice && ! voiceHosting)
            if (auto* p = peerOf (hostCode)) voiceLinks[hostCode] = p->link;
    }
    voice.setListening (inVoice);
    voice.setMicrophone (inVoice && ! muted);
}

// ================================================================ shelf
std::vector<SocialHub::Shared> SocialHub::shelfOf (const juce::String& code) const
{
    std::vector<Shared> out;
    if (code == myCode())
        out = mine;
    else if (auto it = shelves.find (code); it != shelves.end())
        out = it->second;
    for (auto& s : out)
    {
        const auto key = code + "/" + s.id;
        s.owner = code;
        s.favourite = favourites.contains (key);
        if (code == myCode())
        {
            auto it = likesOfMine.find (s.id);
            s.likes = it == likesOfMine.end() ? 0 : (int) it->second.size();
        }
        if (auto it = saved.find (key); it != saved.end() && it->second.existsAsFile()) s.file = it->second;
    }
    std::stable_sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.favourite > b.favourite; });
    return out;
}

void SocialHub::askShelf (const juce::String& code)
{
    sendTo (code, object ({ { "t", "shelf?" } }));
}

void SocialHub::putOnShelf (const juce::File& pack, const Project& p, const juce::String& note)
{
    Shared s;
    const auto r = randomBytes (16);
    s.id = juce::String::toHexString (r.getData(), 16, 0);
    s.title = clean (p.title, 80);
    if (studio.doc.getFile() != juce::File()) s.title = clean (studio.doc.getFile().getFileNameWithoutExtension(), 80);
    s.note = clean (note, 300);
    s.bpm = p.bpm;
    for (auto& q : pluginsOf (p, studio.library)) s.plugins.add (q.ref.name);
    s.file = folder.getChildFile ("Shelf").getChildFile (s.id + ".loopbladepack");
    s.file.getParentDirectory().createDirectory();
    if (! pack.copyFileTo (s.file))
    {
        studio.toast ("The song could not be put on your shelf", true);
        return;
    }
    s.size = s.file.getSize();
    mine.push_back (s);
    store();
    for (auto& [c, q] : known)
        if (q.isFriend) sendTo (c, object ({ { "t", "shelfnews" } }));
    studio.toast (s.title + " is on your shelf for friends");
    changed();
}

void SocialHub::takeOffShelf (const juce::String& id)
{
    for (auto& s : mine)
        if (s.id == id) s.file.deleteFile();
    std::erase_if (mine, [&] (auto& s) { return s.id == id; });
    likesOfMine.erase (id);
    store();
    for (auto& [c, q] : known)
        if (q.isFriend) sendTo (c, object ({ { "t", "shelfnews" } }));
    changed();
}

void SocialHub::like (const juce::String& code, const juce::String& id, bool on)
{
    if (! sendTo (code, object ({ { "t", "like" }, { "id", id }, { "on", on } })))
    {
        studio.toast (nameOf (code) + " is not online", true);
        return;
    }
    for (auto& s : shelves[code])
        if (s.id == id && s.likedByMe != on)
        {
            s.likedByMe = on;
            s.likes += on ? 1 : -1;
        }
    changed();
}

void SocialHub::favourite (const juce::String& code, const juce::String& id, bool on)
{
    if (on)
        favourites.insert (code + "/" + id);
    else
        favourites.erase (code + "/" + id);
    store();
    changed();
}

void SocialHub::fetch (const juce::String& code, const juce::String& id)
{
    if (receiving.contains (id) || receiving.size() > 8) return;
    Incoming r;
    r.from = code;
    r.id = id;
    r.since = juce::Time::getMillisecondCounter();
    for (auto& s : shelfOf (code))
        if (s.id == id) r.title = s.title;
    auto file = juce::File::createLegalFileName (r.title).trim();
    if (file.isEmpty()) file = "Song";
    auto who = juce::File::createLegalFileName (nameOf (code)).trim().trimCharactersAtEnd (".");
    if (who.isEmpty()) who = "Friend";
    r.final = saveFolder.getChildFile ("From " + who).getChildFile (file + ".loopbladepack");
    r.temp = folder.getChildFile ("Incoming").getChildFile (id + ".part");
    r.temp.getParentDirectory().createDirectory();
    r.temp.deleteFile();
    r.out = std::make_unique<juce::FileOutputStream> (r.temp);
    if (! r.out->openedOk() || ! sendTo (code, object ({ { "t", "get" }, { "id", id } })))
    {
        studio.toast (nameOf (code) + " is not online", true);
        r.out.reset();
        r.temp.deleteFile();
        return;
    }
    receiving[id] = std::move (r);
    changed();
}

float SocialHub::fetchProgress (const juce::String& id) const
{
    auto it = receiving.find (id);
    if (it == receiving.end()) return -1;
    return it->second.size > 0 ? (float) ((double) it->second.got / (double) it->second.size) : 0.0f;
}

void SocialHub::beginSend (const juce::String& to, const juce::String& id, const juce::File& f)
{
    if (sending.size() >= 8 || std::any_of (sending.begin(), sending.end(), [&] (auto& s) { return s.to == to && s.id == id; })) return;
    Outgoing s;
    s.to = to;
    s.id = id;
    s.in = std::make_unique<juce::FileInputStream> (f);
    if (! s.in->openedOk())
    {
        sendTo (to, object ({ { "t", "nofile" }, { "id", id } }));
        return;
    }
    s.size = s.in->getTotalLength();
    sendTo (to, object ({ { "t", "file" }, { "id", id }, { "size", s.size } }));
    sending.push_back (std::move (s));
    pumpOutgoing (sending.back());
}

// A few pieces at a time, so that talk and edits are not stuck behind a large file.
void SocialHub::pumpOutgoing (Outgoing& s)
{
    while (s.in && s.window > 0)
    {
        Bytes b (s.id.toRawUTF8(), s.id.getNumBytesAsUTF8());
        const size_t head = b.getSize();
        b.setSize (head + kChunk);
        const int n = s.in->read (static_cast<char*> (b.getData()) + head, kChunk);
        if (n <= 0)
        {
            s.in.reset();
            return;
        }
        b.setSize (head + (size_t) n);
        if (! sendBytes (s.to, Kind::chunk, b))
        {
            s.in.reset();
            return;
        }
        --s.window;
    }
}

void SocialHub::onChunk (Peer& p, const Bytes& b)
{
    // an id of 32 letters is a song, one of 64 a sample: the shorter is tried first
    const auto* d = static_cast<const char*> (b.getData());
    for (const int n : { 32, 64 })
    {
        if (b.getSize() <= (size_t) n || ! juce::CharPointer_UTF8::isValidString (d, n)) continue;
        const auto id = juce::String::fromUTF8 (d, n);
        auto it = isHex (id, n) ? receiving.find (id) : receiving.end();
        if (it == receiving.end() || it->second.from != p.code || it->second.size < 0) continue;
        auto& r = it->second;
        const auto size = b.getSize() - (size_t) n;
        if (r.got + (juce::int64) size > r.size || ! r.out->write (d + n, size))
        {
            finishIncoming (id, false);
            return;
        }
        r.got += (juce::int64) size;
        sendTo (p.code, object ({ { "t", "ack" }, { "id", id } }));
        if (r.got == r.size) finishIncoming (id, true);
        changed();
        return;
    }
}

void SocialHub::finishIncoming (const juce::String& id, bool good)
{
    auto it = receiving.find (id);
    if (it == receiving.end()) return;
    auto r = std::move (it->second);
    receiving.erase (it);
    r.out.reset();
    if (good && r.sample)
    {
        // a sample is named by what it contains, so it cannot be anything else
        Hash h {};
        good = sha256File (r.temp, h) && hex (h) == id && r.temp.moveFileTo (r.final);
        if (good)
        {
            samples[id] = r.final;
            sampleHashes[r.final.getFullPathName()] = id;
            sampleAsked.erase (id);
            songSamples.insert (id);
            applying = true;
            const auto arrived = [&] (Project& p)
            {
                eachPath (p,
                          [&] (juce::String& path)
                          {
                              if (path.startsWith ("share:" + id)) path = r.final.getFullPathName();
                          });
            };
            auto with = studio.doc.get();
            arrived (with);
            arrived (base);
            studio.doc.remote (Project (studio.doc.get()), with);      // in the undo history as well
            studio.loadMissingAudio();
            applying = false;
        }
    }
    else if (good)
    {
        r.final.getParentDirectory().createDirectory();
        r.final = r.final.getNonexistentSibling();
        good = r.temp.moveFileTo (r.final);
        if (good)
        {
            saved[r.from + "/" + id] = r.final;
            store();
            studio.toast ("Saved " + r.title);
            if (onFetched) onFetched (r.final);
        }
    }
    if (! good)
    {
        r.temp.deleteFile();
        if (! r.sample) studio.toast ("The song did not arrive whole", true);
    }
    changed();
}

// ================================================================ working together
Project SocialHub::outgoing (const Project& p, bool settings)
{
    Project q = p;
    q.bindings.clear();
    q.idBase = 0;
    q.forEachDevice (
        [settings] (DeviceModel& d)
        {
            if (! settings) d.state.reset();
            d.plugin.file.clear();      // says who uses this computer, and is of no use elsewhere
        });
    eachPath (q,
              [&] (juce::String& path)
              {
                  if (path.startsWith ("share:") || path.startsWith ("missing:")) return;
                  const auto keepPrivate = [&]
                  {
                      const Bytes b (path.toRawUTF8(), path.getNumBytesAsUTF8());
                      const auto token = "missing:" + hex (sha256 ({ &b })).substring (0, 16) + "/" + path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
                      privatePaths[token] = path;
                      path = token;
                  };
                  if (! juce::File::isAbsolutePath (path)) return keepPrivate();
                  const juce::File f (path);
                  auto& h = sampleHashes[path];
                  if (h.isEmpty())
                  {
                      Hash x {};
                      if (! f.existsAsFile() || f.getSize() > (200LL << 20) || ! safeSampleName (f.getFileName()) || ! sha256File (f, x)) return keepPrivate();
                      h = hex (x);
                  }
                  samples[h] = f;
                  songSamples.insert (h);
                  auto& shown = shareNames[h];
                  if (shown.isEmpty()) shown = f.getFileName();
                  path = "share:" + h + "/" + shown;
              });
    return q;
}

juce::String SocialHub::textOf (const Project& p)
{
    auto q = outgoing (p, false);
    q.nextId = 2;
    return toText (q);
}

void SocialHub::incomingPaths (Project& p, const juce::String& from)
{
    eachPath (p,
              [&] (juce::String& path)
              {
                  if (path.startsWith ("missing:"))
                  {
                      if (auto it = privatePaths.find (path); it != privatePaths.end()) path = it->second;
                      return;
                  }
                  if (! path.startsWith ("share:"))
                  {
                      path.clear();      // nobody else may point into this computer
                      return;
                  }
                  const auto hash = path.substring (6, 70);
                  const auto file = path.substring (71);
                  if (! isHex (hash, 64) || ! safeSampleName (file))
                  {
                      path.clear();
                      return;
                  }
                  auto& shown = shareNames[hash];
                  if (shown.isEmpty() || together == Together::joined) shown = file;      // the host's word for it
                  path = "share:" + hash + "/" + shown;
                  if (auto it = samples.find (hash); it != samples.end() && it->second.existsAsFile())
                  {
                      path = it->second.getFullPathName();
                      return;
                  }
                  if (const auto cached = folder.getChildFile ("Samples").getChildFile (hash + "-" + file); cached.existsAsFile())
                  {
                      samples[hash] = cached;
                      path = cached.getFullPathName();
                      return;
                  }
                  if (! sampleAsked.contains (hash))
                  {
                      sampleAsked[hash] = juce::Time::getMillisecondCounter();
                      Incoming r;
                      r.from = from;
                      r.id = hash;
                      r.sample = true;
                      r.title = file;
                      r.final = folder.getChildFile ("Samples").getChildFile (hash + "-" + file);
                      r.final.getParentDirectory().createDirectory();
                      r.temp = r.final.withFileExtension (".part");
                      receiving[hash] = std::move (r);
                      requestSample (hash, from);
                  }
              });
}

void SocialHub::requestSample (const juce::String& hash, const juce::String& from)
{
    auto it = receiving.find (hash);
    if (it == receiving.end())
    {
        // an earlier try failed: start again with whoever is asked now
        Incoming r;
        r.id = hash;
        r.sample = true;
        juce::String file;
        Project copy = studio.doc.get();
        eachPath (copy,
                  [&] (juce::String& path)
                  {
                      if (path.startsWith ("share:" + hash + "/")) file = path.substring (71);
                  });
        if (! safeSampleName (file)) return;
        r.final = folder.getChildFile ("Samples").getChildFile (hash + "-" + file);
        r.temp = r.final.withFileExtension (".part");
        it = receiving.emplace (hash, std::move (r)).first;
    }
    auto& r = it->second;
    if (r.out && r.got > 0) return;      // it is already coming
    r.from = from;
    r.size = -1;
    r.got = 0;
    r.out.reset();
    r.temp.deleteFile();
    r.out = std::make_unique<juce::FileOutputStream> (r.temp);
    if (! r.out->openedOk() || ! sendTo (from, object ({ { "t", "sample?" }, { "hash", hash } })))
    {
        r.out.reset();
        r.temp.deleteFile();
        receiving.erase (it);
    }
}

Bytes SocialHub::packProject (const juce::var& head, const Project& p, bool settings)
{
    const auto text = toText (outgoing (p, settings));
    const auto h = jsonBytes (head);
    juce::MemoryOutputStream out;
    out.writeInt ((int) h.getSize());
    out.write (h.getData(), h.getSize());
    {
        juce::GZIPCompressorOutputStream zip (out, 4);
        zip.write (text.toRawUTF8(), text.getNumBytesAsUTF8());
    }
    return out.getMemoryBlock();
}

bool SocialHub::unpackProject (const Bytes& b, juce::var& head, Project& p)
{
    juce::MemoryInputStream in (b, false);
    const int n = in.readInt();
    if (n <= 0 || n > 4096 || (size_t) n + 4 >= b.getSize()) return false;
    Bytes h;
    in.readIntoMemoryBlock (h, n);
    if (! parseSafely (h, head) || head.getDynamicObject() == nullptr) return false;
    juce::GZIPDecompressorInputStream zip (&in, false, juce::GZIPDecompressorInputStream::zlibFormat);
    Bytes text;
    char buffer[65536];
    for (;;)
    {
        const int got = zip.read (buffer, (int) sizeof (buffer));
        if (got <= 0) break;
        text.append (buffer, (size_t) got);
        if (text.getSize() > (256u << 20)) return false;      // a small packet that unfolds without end
    }
    auto r = fromText (text);
    if (! r.ok) return false;
    p = std::move (r.project);
    return true;
}

void SocialHub::startTogether()
{
    if (! isPartyHost() || isTogether()) return;
    together = Together::hosting;
    remotes.clear();
    history.clear();
    revision = 0;
    nextRange = 1;
    generation = studio.doc.getGeneration();
    applying = true;
    const Id range = firstFreeRange (studio.doc.get());
    studio.doc.amend ([range] (Project& p) { useIdRange (p, range); });
    applying = false;
    lastText = textOf (studio.doc.get());
    for (auto& m : members)
        if (m.code != myCode()) sendTo (m.code, object ({ { "t", "offer" }, { "title", studio.doc.get().title } }));
    say ("You opened this song for everyone to work on");
    changed();
}

void SocialHub::joinTogether()
{
    if (together != Together::offered) return;
    if (sendTo (hostCode, object ({ { "t", "working" } })))
    {
        together = Together::joined;
        revision = editNo = ackedEdit = 0;
        base = {};
        sent = {};
        editPending = false;
        songWanted = true;
        changed();
    }
}

void SocialHub::leaveTogether()
{
    if (together == Together::no) return;
    if (together == Together::hosting)
    {
        for (auto& m : members)
            if (m.code != myCode()) sendTo (m.code, object ({ { "t", "stopped" } }));
    }
    else if (together == Together::joined)
        sendTo (hostCode, object ({ { "t", "stopped" } }));
    if (isTogether())
    {
        applying = true;
        studio.doc.amend ([] (Project& p) { useIdRange (p, 0); });
        applying = false;
        studio.toast ("You are working on your own copy of the song now");
    }
    together = together == Together::joined && inParty() ? Together::offered : Together::no;
    remotes.clear();
    history.clear();
    sampleAsked.clear();
    songSamples.clear();
    editPending = songWanted = false;
    changed();
}

void SocialHub::projectChanged()
{
    if (! isTogether() || applying || songWanted) return;
    if (generation != studio.doc.getGeneration())
    {
        leaveTogether();      // another song was opened: that one is not for everyone
        return;
    }
    editPending = true;
    changedAt = juce::Time::getMillisecondCounter();
}

bool SocialHub::hasUnsentEdits() const
{
    return isTogether() && (editPending || editNo != ackedEdit || songWanted);
}

void SocialHub::flushEdits()
{
    if (! isTogether() || songWanted) return;
    editPending = false;
    const auto text = textOf (studio.doc.get());
    if (text == lastText) return;
    if (together == Together::hosting)
        broadcastSong (false);
    else if (editNo == ackedEdit)      // one at a time: the next carries everything since
        sendEdit();
    else
        editPending = true;
}

// Host: everyone gets the song as it now is.
void SocialHub::broadcastSong (bool settings)
{
    ++revision;
    const auto& p = studio.doc.get();
    history[revision] = outgoing (p, false);
    while (history.size() > 256) history.erase (history.begin());
    lastText = textOf (p);
    for (auto& [code, r] : remotes)
    {
        const auto head = object ({ { "t", "song" },
                                    { "rev", (int) revision },
                                    { "ack", (int) r.ack },
                                    { "first", r.needs },
                                    { "range", (int) (p.idBase + r.range * kIdRange) },
                                    { "settings", settings } });
        sendBytes (code, Kind::blob, packProject (head, p, settings || r.needs));
        r.needs = false;
    }
}

// Member: what has changed here since the host's song was received.
void SocialHub::sendEdit()
{
    sent = outgoing (studio.doc.get(), false);
    lastText = textOf (studio.doc.get());
    ++editNo;
    const auto head = object ({ { "t", "edit" }, { "base", (int) revision }, { "no", (int) editNo } });
    if (! sendBytes (hostCode, Kind::blob, packProject (head, studio.doc.get(), false)))
    {
        --editNo;
        editPending = true;
    }
}

void SocialHub::shareSettings()
{
    if (! isTogether()) return;
    studio.gatherStates();
    if (together == Together::hosting)
        broadcastSong (true);
    else
    {
        sent = outgoing (studio.doc.get(), false);
        lastText = textOf (studio.doc.get());
        ++editNo;
        sendBytes (hostCode, Kind::blob,
                   packProject (object ({ { "t", "edit" }, { "base", (int) revision }, { "no", (int) editNo }, { "settings", true } }), studio.doc.get(), true));
    }
    studio.toast ("Plug-in settings sent");
}

// New settings for plug-ins that are already open have to be handed to them.
void SocialHub::applySettings (const Project& before)
{
    studio.doc.get().forEachDevice (
        [&] (const DeviceModel& d)
        {
            if (d.kind != DeviceKind::plugin || ! d.state) return;
            const auto* old = before.device (d.id);
            if (old != nullptr && old->state && *old->state == *d.state) return;
            if (auto* p = studio.pluginDevice (d.id); p != nullptr && old != nullptr) p->setState (*d.state);
        });
}

void SocialHub::onBlob (Peer& p, const Bytes& b)
{
    juce::var head;
    Project theirs;
    const bool fromHost = together == Together::joined && p.code == hostCode;
    const bool fromEditor = together == Together::hosting && remotes.contains (p.code);
    if ((! fromHost && ! fromEditor) || ! unpackProject (b, head, theirs)) return;
    const auto t = head["t"].toString();
    const auto rev = (juce::uint32) juce::jlimit (0.0, 4e9, number (head["rev"], 0));
    incomingPaths (theirs, p.code);
    const Project before = studio.doc.get();
    applying = true;
    if (t == "song" && fromHost)
    {
        if (songWanted)
        {
            // the first time: their song replaces mine, in a range of ids of my own
            songWanted = false;
            studio.newProject (theirs);
            generation = studio.doc.getGeneration();
            const auto range = (Id) juce::jlimit (0.0, (double) 0x7f000000, number (head["range"], 0));
            studio.doc.amend ([range] (Project& q) { useIdRange (q, range); });
            base = studio.doc.get();
            base.forEachDevice ([] (DeviceModel& d) { d.state.reset(); });      // settings are only compared when they are sent
            revision = rev;
            say ("You are working on \"" + studio.doc.get().title + "\" together");
        }
        else if (rev > revision)
        {
            const auto ack = (juce::uint32) juce::jlimit (0.0, 4e9, number (head["ack"], 0));
            Project local_ = theirs;
            if (ack >= editNo && editNo != ackedEdit)
            {
                // it includes what I sent; only the others' part is new to me
                Project mineSent = sent;
                incomingPaths (mineSent, p.code);
                studio.doc.remote (mineSent, local_);
            }
            else
            {
                studio.doc.remote (base, local_);
                if (editNo != ackedEdit)
                {
                    Project mineSent = sent;
                    incomingPaths (mineSent, p.code);
                    sent = outgoing (merge (base, mineSent, local_), false);
                }
            }
            if (ack >= editNo) ackedEdit = editNo;
            base = theirs;
            base.forEachDevice ([] (DeviceModel& d) { d.state.reset(); });
            revision = rev;
            if ((bool) head["settings"]) applySettings (before);
        }
        lastText = textOf (base);
        if (textOf (studio.doc.get()) != lastText)
        {
            editPending = true;
            changedAt = juce::Time::getMillisecondCounter();
        }
    }
    else if (t == "edit" && fromEditor)
    {
        const auto from = (juce::uint32) juce::jlimit (0.0, 4e9, number (head["base"], 0));
        auto& r = remotes[p.code];
        if (auto it = history.find (from); it != history.end())
        {
            Project start = it->second;
            incomingPaths (start, p.code);
            studio.doc.remote (start, theirs);
            if ((bool) head["settings"]) applySettings (before);
        }
        else
            studio.toast ("An edit from " + nameOf (p.code) + " came too late to be used", true);
        r.ack = (juce::uint32) juce::jlimit (0.0, 4e9, number (head["no"], 0));
        broadcastSong ((bool) head["settings"]);
    }
    applying = false;
    changed();
}
}
