// Friends, parties, chat, shared songs and working on a song together. Message thread, except where said.
// Everything is person to person: there is no server, and nobody who has not been accepted as a friend can do more than ask.
#pragma once
#include "Core/Merge.h"
#include "Host/Pack.h"
#include "Social/Link.h"
#include "Social/Voice.h"
#include <map>
#include <set>

namespace lb
{
class SocialHub final : private juce::AsyncUpdater, private juce::Timer, private Document::Listener
{
public:
    static constexpr int kDefaultPort = 47360, kDiscoveryPort = 47361, kMaxParty = 8, kMaxFriends = 500, kMaxLinks = 40, kMaxPending = 8;
    static constexpr juce::int64 kMaxTransfer = 2LL * 1024 * 1024 * 1024;

    SocialHub (Studio&, juce::File folder);
    ~SocialHub() override;

    struct Watcher
    {
        virtual ~Watcher() = default;
        virtual void socialChanged() = 0;
    };
    void addListener (Watcher* w) { watchers.add (w); }
    void removeListener (Watcher* w) { watchers.remove (w); }

    // ---- me
    juce::String myCode() const { return identity ? identity->code() : juce::String(); }
    juce::String myName() const { return name; }
    void setMyName (const juce::String&);
    bool isOnline() const { return online; }
    juce::String goOnline (int port = kDefaultPort, bool localOnly = false);      // an error, or empty
    void goOffline();
    int getPort() const { return port; }

    // ---- people
    struct Person
    {
        juce::String code, name, address, status, song;
        int port = kDefaultPort;
        bool isFriend = false, asked = false, asking = false, blocked = false, online = false, nearby = false;
    };
    std::vector<Person> people() const;                                                                   // friends first, then who is asking, then who is near
    void addByCode (const juce::String& code, const juce::String& address, int port = kDefaultPort);      // sends a request
    void addByAddress (const juce::String& address, int port = kDefaultPort);
    void accept (const juce::String& code);
    void decline (juce::String code);
    void remove (juce::String code);
    void block (juce::String code);
    juce::String nameOf (const juce::String& code) const;

    // ---- messages
    struct Line
    {
        juce::String from, text;
        bool mine = false, system = false;
    };
    const std::vector<Line>& partyChat() const { return chat; }
    const std::vector<Line>& directChat (const juce::String& code) const;
    void sendParty (const juce::String& text);
    void sendDirect (const juce::String& code, const juce::String& text);

    // ---- party
    struct Member
    {
        juce::String code, name;
        bool inVoice = false;
    };
    bool inParty() const { return ! members.empty(); }
    bool isPartyHost() const { return inParty() && hostCode == myCode(); }
    juce::String hostCodeOf() const { return hostCode; }
    const std::vector<Member>& party() const { return members; }
    void startParty();
    void invite (const juce::String& code);
    const std::map<juce::String, juce::String>& invitations() const { return invites; }      // code -> song
    void joinParty (juce::String code);
    void refuse (juce::String code);
    void leaveParty();
    void kick (juce::String code);

    // ---- voice
    void joinVoice (bool);
    bool isInVoice() const { return inVoice; }
    void setMuted (bool);
    bool isMuted() const { return muted; }

    // ---- songs on the shelf
    struct Shared
    {
        juce::String id, title, note, owner;
        double bpm = 0;
        juce::StringArray plugins;
        juce::int64 size = 0;
        int likes = 0;
        bool likedByMe = false, favourite = false;
        juce::File file;      // mine, or saved
    };
    std::vector<Shared> shelfOf (const juce::String& code) const;      // my own code for mine
    void askShelf (const juce::String& code);
    void putOnShelf (const juce::File& pack, const Project&, const juce::String& note);
    void takeOffShelf (const juce::String& id);
    void like (const juce::String& code, const juce::String& id, bool);
    void favourite (const juce::String& code, const juce::String& id, bool);
    void fetch (const juce::String& code, const juce::String& id);
    float fetchProgress (const juce::String& id) const;      // < 0 = not being fetched
    std::function<void (const juce::File&)> onFetched;

    // ---- working together
    void startTogether();      // party host: share this song for editing
    bool togetherOffered() const { return together == Together::offered; }
    void joinTogether();
    void leaveTogether();
    bool isTogether() const { return together == Together::hosting || together == Together::joined; }
    int editors() const { return together == Together::hosting ? (int) remotes.size() : 0; }
    void shareSettings();      // sends every plug-in's settings
    void flushEdits();         // now rather than a moment later
    bool hasUnsentEdits() const;
    juce::String songText() { return textOf (studio.doc.get()); }      // the same for everyone once all edits have arrived
    juce::File saveFolder;
    void callTwice (const juce::String& code)      // tests: as two timers might
    {
        for (int i = 0; i < 2; ++i)
            if (const auto k = known.find (code); k != known.end()) dial (k->second.address, k->second.port, code, i == 1);
    }
    bool loopbackOnly = false;      // tests: never leaves this computer

private:
    using Link = social::Link;
    using Bytes = social::Bytes;
    using Kind = social::Kind;
    struct Peer
    {
        std::shared_ptr<Link> link;
        juce::String expect, code;      // code once safe
        bool ready = false, wantsRequest = false, greeted = false;
        double since = 0;
        int budget = 0;      // messages allowed this second
    };
    struct Event
    {
        enum class Type
        {
            socket,
            dialFailed,
            ready,
            message,
            closed,
            nearby
        };
        Type type = Type::message;
        int peer = 0;
        Kind kind = Kind::json;
        Bytes data;
        std::unique_ptr<juce::StreamingSocket> socket;
        juce::String text, code;
        bool client = false, request = false;
        int number = 0;
    };
    void post (Event&&);
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void projectChanged() override;
    void acceptMain();
    void discoverMain();
    void dial (const juce::String& address, int port, const juce::String& expect, bool request);
    void addLink (std::unique_ptr<juce::StreamingSocket>, bool client, const juce::String& expect, bool request);
    Peer* peerOf (const juce::String& code);
    bool sendTo (const juce::String& code, const juce::var&);
    bool sendBytes (const juce::String& code, Kind, const Bytes&);
    void greet (Peer&);
    void onReady (int id);
    void welcome (Peer&);
    void onJson (Peer&, const juce::var&);
    void onChunk (Peer&, const Bytes&);
    void onBlob (Peer&, const Bytes&);
    void dropPeer (int id, const juce::String& why);
    void changed();
    void load();
    void store();
    void say (const juce::String&);      // a line from the program in the party's chat

    void broadcastParty();
    void endParty (const juce::String& why);
    void updateVoice();

    // files
    struct Outgoing
    {
        juce::String to, id;
        std::unique_ptr<juce::FileInputStream> in;
        juce::int64 size = 0;
        int window = 8;
    };
    struct Incoming
    {
        juce::String from, id, title;
        juce::File temp, final;
        std::unique_ptr<juce::FileOutputStream> out;
        juce::int64 size = -1, got = 0;
        bool sample = false;
        juce::uint32 since = 0;
    };
    void pumpOutgoing (Outgoing&);
    void finishIncoming (const juce::String& id, bool good);
    void beginSend (const juce::String& to, const juce::String& id, const juce::File&);

    // songs being worked on
    enum class Together
    {
        no,
        offered,
        hosting,
        joined
    };
    struct Remote
    {
        juce::uint32 ack = 0;      // the last of their edits that is in the song
        bool needs = false;
        juce::uint32 range = 0;
    };
    Project outgoing (const Project&, bool settings);      // paths made portable, private things removed
    void incomingPaths (Project&, const juce::String& from);
    juce::String textOf (const Project&);
    Bytes packProject (const juce::var& head, const Project&, bool settings);
    bool unpackProject (const Bytes&, juce::var& head, Project&);
    void broadcastSong (bool settings);
    void sendEdit();
    void applySettings (const Project& before);
    void requestSample (const juce::String& hash, const juce::String& from);

    Studio& studio;
    const juce::File folder;
    std::unique_ptr<social::Identity> identity;
    juce::String name;
    bool online = false, local = false;
    int port = kDefaultPort;
    std::map<juce::String, Person> known;
    struct Near
    {
        juce::String name, address;
        int port = 0;
        juce::uint32 seen = 0;
    };
    std::map<juce::String, Near> near_;
    struct Call
    {
        juce::uint32 at = 0;
        int tries = 0;      // without an answer that stayed
    };
    std::map<juce::String, Call> calls;
    bool mayCall (const juce::String& code, juce::uint32 now) const;
    void lostTouch (const juce::String& code);
    std::map<int, Peer> peers;
    int nextPeer = 1;

    std::mutex eventLock;
    std::deque<Event> events;
    size_t eventBytes = 0;
    std::atomic<bool> netQuit { false };
    std::atomic<int> dialling { 0 };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::thread acceptThread, discoverThread;
    std::unique_ptr<juce::StreamingSocket> listener;

    std::vector<Member> members;
    juce::String hostCode;
    std::set<juce::String> invited;
    std::map<juce::String, juce::String> invites;
    std::vector<Line> chat;
    std::map<juce::String, std::vector<Line>> direct;
    bool inVoice = false, muted = false;

    // who may be heard, and who hears: used by the links' own threads
    std::mutex voiceLock;
    std::map<juce::String, std::weak_ptr<Link>> voiceLinks;      // host: members; member: the host
    std::set<juce::String> voicePeople;
    bool voiceHosting = false;

    std::vector<Shared> mine;
    std::map<juce::String, std::set<juce::String>> likesOfMine;      // song -> codes
    std::map<juce::String, std::vector<Shared>> shelves;
    std::set<juce::String> favourites;      // "code/id"
    std::map<juce::String, juce::File> saved;
    std::vector<Outgoing> sending;
    std::map<juce::String, Incoming> receiving;

    Together together = Together::no;
    juce::String offerTitle;
    juce::uint32 revision = 0, editNo = 0, ackedEdit = 0;
    std::map<juce::uint32, Project> history;      // host: what was sent, by revision
    std::map<juce::String, Remote> remotes;       // host: who is editing
    Project base, sent;                           // member: the host's song as last received; what was sent and is not yet acknowledged
    juce::String lastText;
    bool applying = false, editPending = false, songWanted = false;
    juce::uint32 changedAt = 0;
    std::map<juce::String, juce::File> samples;             // hash -> file here
    std::map<juce::String, juce::String> sampleHashes;      // file -> hash
    std::map<juce::String, juce::uint32> sampleAsked;
    std::set<juce::String> songSamples;      // what others may ask for
    juce::uint64 generation = 0;
    std::map<juce::String, juce::String> shareNames;        // hash -> the name everyone uses for it
    std::map<juce::String, juce::String> privatePaths;      // what others know it as -> a file here that is not sent
    juce::uint32 nextRange = 1, lastNews = 0;
    juce::String greeting() const;
    juce::String saidGreeting;
    juce::ListenerList<Watcher> watchers;

public:
    social::VoiceChat voice;      // last: its thread uses the rest
};
}
