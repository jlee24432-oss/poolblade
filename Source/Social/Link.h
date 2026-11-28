// One encrypted connection to one person. Callbacks come on the link's own threads.
#pragma once
#include "Social/Crypto.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace lb::social
{
enum class Kind : juce::uint8
{
    json = 1,
    voice = 2,
    chunk = 3,      // a piece of a file
    blob = 4,       // a project, compressed
    ping = 5
};

class Link
{
public:
    // A stranger may send very little; someone accepted may send projects.
    static constexpr size_t kStrangerFrame = 4096, kFriendFrame = 64u << 20, kMaxQueued = 96u << 20;
    static constexpr int kHandshakeMs = 8000, kPingMs = 8000, kSilenceMs = 30000, kStrangerMessages = 6;

    Link (std::unique_ptr<juce::StreamingSocket>, const Identity&, bool isClient);
    ~Link();      // closes, and waits for its threads
    Link (const Link&) = delete;
    Link& operator= (const Link&) = delete;

    std::function<void (Link&)> onReady;
    std::function<void (Link&, Kind, Bytes&&)> onMessage;
    std::function<void (Link&, juce::String why)> onClosed;      // once
    void start();

    bool send (Kind, const Bytes&);      // any thread; false when closed or the other side is not keeping up
    void close();
    void trust() { trusted = true; }
    bool isTrusted() const { return trusted; }
    bool isClient() const { return client; }
    bool isOpen() const { return ready && ! stop; }
    const juce::String& code() const { return peerCode; }      // after onReady
    juce::String address() const { return peerAddress; }
    size_t queued() const { return queuedBytes; }

private:
    void readerMain();
    void writerMain();
    bool handshake();
    bool readAll (void*, size_t, juce::int64 deadline);
    bool writeAll (const void*, size_t);
    bool writeFrame (const Bytes& plain);
    bool readFrame (Bytes& plain, juce::int64 deadline);
    void finish (const juce::String& why);

    std::unique_ptr<juce::StreamingSocket> socket;
    const Identity& me;
    const bool client;
    std::unique_ptr<Cipher> out, in;
    juce::String peerCode, peerAddress;
    std::atomic<bool> stop { false }, ready { false }, trusted { false }, told { false };
    std::atomic<size_t> queuedBytes { 0 };
    std::mutex lock;
    std::condition_variable wake;
    std::deque<Bytes> queue;
    std::thread reader, writer;
};
}
