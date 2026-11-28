#include "Social/Link.h"
#if JUCE_WINDOWS
#include <winsock2.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <sys/select.h>
#include <sys/socket.h>
using SOCKET = int;
constexpr SOCKET INVALID_SOCKET = -1;
#endif

namespace lb::social
{
namespace
{
const char kMagic[] = "LBSOCIAL1";
constexpr size_t kHello = sizeof (kMagic) - 1 + kPublicSize * 2 + 32;
// JUCE's own waiting cannot be used by two threads at once, and reading and writing here are two threads
int waitFor (juce::StreamingSocket& s, bool reading, int ms)
{
    const auto h = (SOCKET) s.getRawSocketHandle();
    if (h == INVALID_SOCKET) return -1;
    fd_set set, error;
    FD_ZERO (&set);
    FD_SET (h, &set);
    error = set;
    timeval t { 0, ms * 1000 };      // not const: off Windows, select may change it
    const int n = select ((int) h + 1, reading ? &set : nullptr, reading ? nullptr : &set, &error, &t);
    return n < 0 || FD_ISSET (h, &error) ? -1 : n;
}

juce::int64 nowMs() { return (juce::int64) juce::Time::getMillisecondCounterHiRes(); }
}

Link::Link (std::unique_ptr<juce::StreamingSocket> s, const Identity& i, bool c) : socket (std::move (s)), me (i), client (c), peerAddress (socket->getHostName()) {}

Link::~Link()
{
    close();
    if (reader.joinable()) reader.join();
    if (writer.joinable()) writer.join();
}

void Link::start() { reader = std::thread ([this] { readerMain(); }); }

void Link::close()
{
    stop = true;
    wake.notify_all();
}

void Link::finish (const juce::String& why)
{
    stop = true;
    wake.notify_all();
    if (! told.exchange (true) && onClosed) onClosed (*this, why);
}

bool Link::readAll (void* to, size_t n, juce::int64 deadline)
{
    auto* p = static_cast<char*> (to);
    while (n > 0)
    {
        if (stop || nowMs() > deadline) return false;
        const int ready_ = waitFor (*socket, true, 100);
        if (ready_ < 0) return false;
        if (ready_ == 0) continue;
        const int got = ::recv ((SOCKET) socket->getRawSocketHandle(), p, (int) std::min<size_t> (n, 1 << 20), 0);
        if (got <= 0) return false;
        p += got;
        n -= (size_t) got;
    }
    return true;
}

bool Link::writeAll (const void* from, size_t n)
{
    const auto* p = static_cast<const char*> (from);
    const auto deadline = nowMs() + kSilenceMs;
    while (n > 0)
    {
        if (stop || nowMs() > deadline) return false;
        const int ready_ = waitFor (*socket, false, 100);
        if (ready_ < 0) return false;
        if (ready_ == 0) continue;
        const int sent = ::send ((SOCKET) socket->getRawSocketHandle(), p, (int) std::min<size_t> (n, 1 << 16), 0);
        if (sent <= 0) return false;
        p += sent;
        n -= (size_t) sent;
    }
    return true;
}

bool Link::writeFrame (const Bytes& plain)
{
    const auto sealed = out->seal (plain);
    if (sealed.isEmpty()) return false;
    const auto size = juce::ByteOrder::swapIfBigEndian ((juce::uint32) sealed.getSize());
    return writeAll (&size, 4) && writeAll (sealed.getData(), sealed.getSize());
}

bool Link::readFrame (Bytes& plain, juce::int64 deadline)
{
    juce::uint32 size = 0;
    if (! readAll (&size, 4, deadline)) return false;
    size = juce::ByteOrder::swapIfBigEndian (size);
    if (size < Cipher::kTag || size > (trusted ? kFriendFrame : kStrangerFrame)) return false;
    Bytes sealed ((size_t) size);
    return readAll (sealed.getData(), size, deadline) && in->open (sealed, plain);
}

// Each side sends its long-lived key, a fresh key and a random number; then, already encrypted, proves with a signature
// over everything said so far that the long-lived key is its own. A man in the middle changes what was said, so fails.
bool Link::handshake()
{
    const auto deadline = nowMs() + kHandshakeMs;
    const Ephemeral fresh;
    if (fresh.publicKey().getSize() != kPublicSize) return false;
    Bytes mine (kMagic, sizeof (kMagic) - 1);
    mine.append (me.publicKey().getData(), kPublicSize);
    mine.append (fresh.publicKey().getData(), kPublicSize);
    const auto nonce = randomBytes (32);
    mine.append (nonce.getData(), 32);
    Bytes theirs (kHello);
    if (! writeAll (mine.getData(), mine.getSize()) || ! readAll (theirs.getData(), kHello, deadline)) return false;
    const auto* t = static_cast<const char*> (theirs.getData());
    if (memcmp (t, kMagic, sizeof (kMagic) - 1) != 0) return false;
    const auto theirKey = bytesOf (t + sizeof (kMagic) - 1, kPublicSize);
    const auto theirFresh = bytesOf (t + sizeof (kMagic) - 1 + kPublicSize, kPublicSize);
    if (theirKey == me.publicKey()) return false;      // talking to ourselves, or a reflection
    const auto& first = client ? mine : theirs;
    const auto& second = client ? theirs : mine;
    const auto transcript = sha256 ({ &first, &second });
    Hash c2s {}, s2c {};
    if (! fresh.derive (theirFresh, transcript, c2s, s2c)) return false;
    out = std::make_unique<Cipher> (client ? c2s : s2c);
    in = std::make_unique<Cipher> (client ? s2c : c2s);
    const Bytes said (transcript.data(), transcript.size()), asClient ("client", 6), asServer ("server", 6);
    const auto sig = me.sign (sha256 ({ &said, client ? &asClient : &asServer }));
    if (sig.isEmpty() || ! writeFrame (sig)) return false;
    Bytes proof;
    if (! readFrame (proof, deadline) || ! Identity::verify (theirKey, sha256 ({ &said, client ? &asServer : &asClient }), proof)) return false;
    peerCode = friendCode (theirKey);
    return true;
}

void Link::readerMain()
{
    if (! handshake())
    {
        finish ("The connection could not be made safe");
        socket->close();
        return;
    }
    ready = true;
    writer = std::thread ([this] { writerMain(); });
    if (onReady) onReady (*this);
    int strangerMessages = 0;
    juce::String why = "The connection ended";
    while (! stop)
    {
        Bytes plain;
        if (! readFrame (plain, nowMs() + kSilenceMs) || plain.isEmpty()) break;
        const auto kind = (Kind) static_cast<const juce::uint8*> (plain.getData())[0];
        if (kind == Kind::ping) continue;
        if (! trusted && (kind != Kind::json || ++strangerMessages > kStrangerMessages))
        {
            why = "They sent more than a stranger may";
            break;
        }
        plain.removeSection (0, 1);
        if (onMessage) onMessage (*this, kind, std::move (plain));
    }
    finish (why);
    wake.notify_all();
    // not while the other thread may still write: the number of a closed socket may already be that of another connection
    if (writer.joinable()) writer.join();
    socket->close();
}

void Link::writerMain()
{
    while (! stop)
    {
        Bytes next;
        {
            std::unique_lock<std::mutex> l (lock);
            wake.wait_for (l, std::chrono::milliseconds (kPingMs), [this] { return stop || ! queue.empty(); });
            if (stop) break;
            if (! queue.empty())
            {
                next = std::move (queue.front());
                queue.pop_front();
                queuedBytes -= next.getSize();
            }
        }
        if (next.isEmpty())
        {
            const auto k = (juce::uint8) Kind::ping;
            next.append (&k, 1);
        }
        if (! writeFrame (next))
        {
            finish ("The connection ended");
            break;
        }
    }
}

bool Link::send (Kind kind, const Bytes& data)
{
    if (! isOpen()) return false;
    Bytes b (data.getSize() + 1);
    auto* raw = static_cast<juce::uint8*> (b.getData());
    raw[0] = (juce::uint8) kind;
    if (! data.isEmpty()) memcpy (raw + 1, data.getData(), data.getSize());
    if (b.getSize() + Cipher::kTag > kFriendFrame) return false;
    {
        const std::lock_guard<std::mutex> l (lock);
        if (queuedBytes + b.getSize() > kMaxQueued) return false;
        // late speech is worse than none
        if (kind == Kind::voice && queue.size() > 40) return false;
        queuedBytes += b.getSize();
        queue.push_back (std::move (b));
    }
    wake.notify_one();
    return true;
}
}
