// Social/Crypto.h on a Mac, by Apple's own cryptography: Security for the keys (ECDSA and ECDH on P-256), CommonCrypto for
// SHA-256 and AES. Apple gives C++ no AES-GCM, so that one mode (counting blocks and the GHASH check, NIST SP 800-38D)
// is written out here on top of Apple's AES. The tests hold it to the published answers and to what Windows makes.
// The private key is kept in a file only this Mac user can read, where Windows uses DPAPI.
#include "Social/Crypto.h"
#include <CommonCrypto/CommonCryptor.h>
#include <CommonCrypto/CommonDigest.h>
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace lb::social
{
namespace
{
// what Apple hands out has to be given back
template <typename T>
struct Held
{
    T ref;
    explicit Held (T r) : ref (r) {}
    ~Held()
    {
        if (ref != nullptr) CFRelease (ref);
    }
    Held (const Held&) = delete;
    Held& operator= (const Held&) = delete;
};

CFDataRef dataOf (const void* d, size_t n) { return CFDataCreate (kCFAllocatorDefault, static_cast<const UInt8*> (d), (CFIndex) n); }

SecKeyRef asKey (void* k) { return static_cast<SecKeyRef> (k); }

// a new P-256 key, in memory only
SecKeyRef makeKey()
{
    int bits = 256;
    const Held<CFNumberRef> size (CFNumberCreate (kCFAllocatorDefault, kCFNumberIntType, &bits));
    const void* names[] = { kSecAttrKeyType, kSecAttrKeySizeInBits };
    const void* values[] = { kSecAttrKeyTypeECSECPrimeRandom, size.ref };
    const Held<CFDictionaryRef> wanted (CFDictionaryCreate (kCFAllocatorDefault, names, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    return SecKeyCreateRandomKey (wanted.ref, nullptr);
}

// from the standard form: 04, X, Y, and for a private key its number after them
SecKeyRef importKey (const void* d, size_t n, bool isPrivate)
{
    int bits = 256;
    const Held<CFNumberRef> size (CFNumberCreate (kCFAllocatorDefault, kCFNumberIntType, &bits));
    const void* names[] = { kSecAttrKeyType, kSecAttrKeyClass, kSecAttrKeySizeInBits };
    const void* values[] = { kSecAttrKeyTypeECSECPrimeRandom, isPrivate ? kSecAttrKeyClassPrivate : kSecAttrKeyClassPublic, size.ref };
    const Held<CFDictionaryRef> kind (CFDictionaryCreate (kCFAllocatorDefault, names, values, 3, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    const Held<CFDataRef> data (dataOf (d, n));
    return SecKeyCreateWithData (data.ref, kind.ref, nullptr);
}

// Apple refuses points that are not on the curve
SecKeyRef importPublic (const Bytes& pub)
{
    if (pub.getSize() != kPublicSize) return nullptr;
    juce::uint8 whole[1 + kPublicSize];
    whole[0] = 4;
    memcpy (whole + 1, pub.getData(), kPublicSize);
    return importKey (whole, sizeof (whole), false);
}

// the 64 bytes of X and Y, without the 04 in front
Bytes exportPublic (SecKeyRef k)
{
    if (k == nullptr) return {};
    const Held<SecKeyRef> open (SecKeyCopyPublicKey (k));
    if (open.ref == nullptr) return {};
    const Held<CFDataRef> d (SecKeyCopyExternalRepresentation (open.ref, nullptr));
    if (d.ref == nullptr || CFDataGetLength (d.ref) != (CFIndex) (1 + kPublicSize)) return {};
    return bytesOf (CFDataGetBytePtr (d.ref) + 1, kPublicSize);
}

// A signature is two numbers, r and s. Windows and the wire have them as 32 bytes each; Apple wraps them (DER).
Bytes wrapSignature (const juce::uint8* raw)
{
    std::vector<juce::uint8> out { 0x30, 0 };
    for (int part = 0; part < 2; ++part)
    {
        const juce::uint8* n = raw + part * 32;
        int skip = 0;
        while (skip < 31 && n[skip] == 0) ++skip;
        const bool pad = (n[skip] & 0x80) != 0;      // or it would read as a negative number
        out.push_back (0x02);
        out.push_back ((juce::uint8) (32 - skip + (pad ? 1 : 0)));
        if (pad) out.push_back (0);
        out.insert (out.end(), n + skip, n + 32);
    }
    out[1] = (juce::uint8) (out.size() - 2);
    return bytesOf (out.data(), out.size());
}

bool unwrapSignature (const juce::uint8* der, size_t size, juce::uint8* raw)
{
    memset (raw, 0, 64);
    if (size < 8 || size > 72 || der[0] != 0x30 || der[1] != size - 2) return false;
    size_t at = 2;
    for (int part = 0; part < 2; ++part)
    {
        if (at + 2 > size || der[at] != 0x02) return false;
        size_t n = der[at + 1];
        at += 2;
        if (n == 0 || n > 33 || at + n > size) return false;
        if (n == 33)
        {
            if (der[at] != 0) return false;
            ++at;
            --n;
        }
        memcpy (raw + part * 32 + (32 - n), der + at, n);
        at += n;
    }
    return at == size;
}

void hashParts (std::initializer_list<std::pair<const void*, size_t>> parts, Hash& out)
{
    CC_SHA256_CTX c;
    CC_SHA256_Init (&c);
    for (auto& [d, n] : parts)
        if (n > 0) CC_SHA256_Update (&c, d, (CC_LONG) n);
    CC_SHA256_Final (out.data(), &c);
}

// ------------------------------------------------------------ AES-GCM
juce::uint64 read64 (const juce::uint8* p)
{
    juce::uint64 v = 0;
    for (int i = 0; i < 8; ++i) v = (v << 8) | p[i];
    return v;
}

void write64 (juce::uint8* p, juce::uint64 v)
{
    for (int i = 0; i < 8; ++i) p[i] = (juce::uint8) (v >> (56 - 8 * i));
}

struct Gcm
{
    CCCryptorRef aes = nullptr;      // Apple's AES-256, one block at a time
    juce::uint64 h[2] {};            // the all-zero block, encrypted: what the check multiplies by

    bool blocks (const juce::uint8* in, juce::uint8* out, size_t bytes) const
    {
        size_t moved = 0;
        return CCCryptorUpdate (aes, in, bytes, out, bytes, &moved) == kCCSuccess && moved == bytes;
    }

    // y = (y xor x) times h, in the field GCM counts in. No step depends on the bits of the numbers.
    void mix (juce::uint64 y[2], const juce::uint8 x[16]) const
    {
        const juce::uint64 xh = y[0] ^ read64 (x), xl = y[1] ^ read64 (x + 8);
        juce::uint64 zh = 0, zl = 0, vh = h[0], vl = h[1];
        for (int i = 0; i < 128; ++i)
        {
            const juce::uint64 bit = i < 64 ? (xh >> (63 - i)) & 1 : (xl >> (127 - i)) & 1;
            const juce::uint64 take = 0 - bit;
            zh ^= vh & take;
            zl ^= vl & take;
            const juce::uint64 carry = 0 - (vl & 1);
            vl = (vl >> 1) | (vh << 63);
            vh = (vh >> 1) ^ (carry & 0xe100000000000000ULL);
        }
        y[0] = zh;
        y[1] = zl;
    }

    // the 16 bytes that prove nothing in the sealed bytes was changed
    bool tag (const juce::uint8 nonce[12], const juce::uint8* sealed, size_t n, juce::uint8 out[16]) const
    {
        juce::uint64 y[2] {};
        size_t at = 0;
        for (; at + 16 <= n; at += 16) mix (y, sealed + at);
        juce::uint8 last[16] {};
        if (at < n)
        {
            memcpy (last, sealed + at, n - at);
            mix (y, last);
        }
        memset (last, 0, 16);      // the lengths in bits: nothing said beside the message, then the message
        write64 (last + 8, (juce::uint64) n * 8);
        mix (y, last);
        juce::uint8 first[16] {}, mask[16];
        memcpy (first, nonce, 12);
        first[15] = 1;
        if (! blocks (first, mask, 16)) return false;
        write64 (out, y[0]);
        write64 (out + 8, y[1]);
        for (int i = 0; i < 16; ++i) out[i] ^= mask[i];
        return true;
    }

    // counting blocks, encrypted, laid over the message; the same going either way
    bool cover (const juce::uint8 nonce[12], const juce::uint8* in, juce::uint8* out, size_t n) const
    {
        constexpr size_t kAtOnce = 256;
        juce::uint8 counters[kAtOnce * 16], stream[kAtOnce * 16];
        juce::uint32 count = 2;      // one is the tag's
        for (size_t at = 0; at < n;)
        {
            const size_t bytes = std::min (n - at, sizeof (counters)), many = (bytes + 15) / 16;
            for (size_t b = 0; b < many; ++b, ++count)
            {
                memcpy (counters + b * 16, nonce, 12);
                for (int i = 0; i < 4; ++i) counters[b * 16 + 12 + (size_t) i] = (juce::uint8) (count >> (24 - 8 * i));
            }
            if (! blocks (counters, stream, many * 16)) return false;
            for (size_t i = 0; i < bytes; ++i) out[at + i] = in[at + i] ^ stream[i];
            at += bytes;
        }
        return true;
    }
};

Gcm* asGcm (void* k) { return static_cast<Gcm*> (k); }
}

Hash sha256 (std::initializer_list<const Bytes*> parts)
{
    Hash out {};
    CC_SHA256_CTX c;
    CC_SHA256_Init (&c);
    for (auto* p : parts)
        if (p != nullptr && p->getSize() > 0) CC_SHA256_Update (&c, p->getData(), (CC_LONG) p->getSize());
    CC_SHA256_Final (out.data(), &c);
    return out;
}

bool sha256File (const juce::File& f, Hash& out)
{
    juce::FileInputStream in (f);
    if (! in.openedOk()) return false;
    CC_SHA256_CTX c;
    CC_SHA256_Init (&c);
    std::vector<juce::uint8> buffer (1 << 16);
    for (;;)
    {
        const int n = in.read (buffer.data(), (int) buffer.size());
        if (n <= 0) break;
        CC_SHA256_Update (&c, buffer.data(), (CC_LONG) n);
    }
    CC_SHA256_Final (out.data(), &c);
    return true;
}

Bytes randomBytes (int n)
{
    Bytes b ((size_t) std::max (0, n));
    if (b.getSize() > 0 && SecRandomCopyBytes (kSecRandomDefault, b.getSize(), b.getData()) != errSecSuccess) arc4random_buf (b.getData(), b.getSize());
    return b;
}

// ------------------------------------------------------------ identity
Identity::~Identity()
{
    if (key != nullptr) CFRelease (asKey (key));
}

std::unique_ptr<Identity> Identity::create()
{
    std::unique_ptr<Identity> i (new Identity());
    i->key = makeKey();
    i->pub = exportPublic (asKey (i->key));
    if (i->pub.getSize() != kPublicSize) return nullptr;
    return i;
}

bool Identity::save (const juce::File& f) const
{
    const Held<CFDataRef> d (SecKeyCopyExternalRepresentation (asKey (key), nullptr));
    if (d.ref == nullptr) return false;
    f.getParentDirectory().createDirectory();
    // made readable by this user alone before anything is written to it
    const int file = ::open (f.getFullPathName().toRawUTF8(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (file < 0) return false;
    const auto size = (size_t) CFDataGetLength (d.ref);
    const bool written = ::fchmod (file, 0600) == 0 && ::write (file, CFDataGetBytePtr (d.ref), size) == (ssize_t) size;
    return ::close (file) == 0 && written;
}

std::unique_ptr<Identity> Identity::load (const juce::File& f)
{
    Bytes kept;
    if (f.getSize() > 10000 || ! f.loadFileAsData (kept) || kept.isEmpty()) return nullptr;
    std::unique_ptr<Identity> i (new Identity());
    i->key = importKey (kept.getData(), kept.getSize(), true);
    kept.fillWith (0);
    i->pub = exportPublic (asKey (i->key));
    if (i->pub.getSize() != kPublicSize) return nullptr;
    return i;
}

std::unique_ptr<Identity> Identity::loadOrCreate (const juce::File& f)
{
    if (auto i = load (f)) return i;
    // never overwrite a key that could not be read: friends know us by it
    if (f.existsAsFile()) f.moveFileTo (f.getNonexistentSibling());
    auto i = create();
    if (i && ! i->save (f)) return nullptr;
    return i;
}

Bytes Identity::sign (const Hash& h) const
{
    const Held<CFDataRef> hashed (dataOf (h.data(), h.size()));
    const Held<CFDataRef> wrapped (SecKeyCreateSignature (asKey (key), kSecKeyAlgorithmECDSASignatureDigestX962SHA256, hashed.ref, nullptr));
    Bytes s (64);
    if (wrapped.ref == nullptr || ! unwrapSignature (CFDataGetBytePtr (wrapped.ref), (size_t) CFDataGetLength (wrapped.ref), static_cast<juce::uint8*> (s.getData()))) return {};
    return s;
}

bool Identity::verify (const Bytes& pub, const Hash& h, const Bytes& sig)
{
    if (sig.getSize() != 64) return false;
    const Held<SecKeyRef> k (importPublic (pub));
    if (k.ref == nullptr) return false;
    const auto wrapped = wrapSignature (static_cast<const juce::uint8*> (sig.getData()));
    const Held<CFDataRef> hashed (dataOf (h.data(), h.size())), signature (dataOf (wrapped.getData(), wrapped.getSize()));
    return SecKeyVerifySignature (k.ref, kSecKeyAlgorithmECDSASignatureDigestX962SHA256, hashed.ref, signature.ref, nullptr) != 0;
}

// ------------------------------------------------------------ key agreement
Ephemeral::Ephemeral()
{
    key = makeKey();
    pub = exportPublic (asKey (key));
}

Ephemeral::~Ephemeral()
{
    if (key != nullptr) CFRelease (asKey (key));
}

bool Ephemeral::derive (const Bytes& other, const Hash& transcript, Hash& c2s, Hash& s2c) const
{
    const Held<SecKeyRef> peer (importPublic (other));
    if (key == nullptr || peer.ref == nullptr) return false;
    const Held<CFDictionaryRef> plain (CFDictionaryCreate (kCFAllocatorDefault, nullptr, nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    const Held<CFDataRef> secret (SecKeyCopyKeyExchangeResult (asKey (key), kSecKeyAlgorithmECDHKeyExchangeStandard, peer.ref, plain.ref, nullptr));
    if (secret.ref == nullptr || CFDataGetLength (secret.ref) != 32) return false;
    // SHA-256 (shared secret, transcript, label), as Windows' own derivation gives
    const auto make = [&] (const char* label, Hash& out)
    {
        hashParts ({ { CFDataGetBytePtr (secret.ref), 32 }, { transcript.data(), transcript.size() }, { label, strlen (label) } }, out);
    };
    make ("loopblade c2s", c2s);
    make ("loopblade s2c", s2c);
    return true;
}

// ------------------------------------------------------------ stream
Cipher::Cipher (const Hash& k)
{
    auto g = std::make_unique<Gcm>();
    if (CCCryptorCreate (kCCEncrypt, kCCAlgorithmAES, kCCOptionECBMode, k.data(), k.size(), nullptr, &g->aes) != kCCSuccess) return;
    const juce::uint8 zero[16] {};
    juce::uint8 h[16];
    if (g->blocks (zero, h, 16))
    {
        g->h[0] = read64 (h);
        g->h[1] = read64 (h + 8);
        key = g.release();
    }
    else
        CCCryptorRelease (g->aes);
}

Cipher::~Cipher()
{
    if (auto* g = asGcm (key))
    {
        CCCryptorRelease (g->aes);
        delete g;
    }
}

Bytes Cipher::seal (const Bytes& plain)
{
    if (key == nullptr) return {};
    juce::uint8 nonce[12] {};
    const auto c = counter++;
    memcpy (nonce, &c, 8);
    const auto size = plain.getSize();
    Bytes out (size + kTag);
    auto* to = static_cast<juce::uint8*> (out.getData());
    if (! asGcm (key)->cover (nonce, static_cast<const juce::uint8*> (plain.getData()), to, size)) return {};
    if (! asGcm (key)->tag (nonce, to, size, to + size)) return {};
    return out;
}

bool Cipher::open (const Bytes& sealed, Bytes& plain)
{
    if (key == nullptr || sealed.getSize() < kTag) return false;
    juce::uint8 nonce[12] {};
    const auto c = counter++;
    memcpy (nonce, &c, 8);
    const auto size = sealed.getSize() - kTag;
    auto* from = static_cast<const juce::uint8*> (sealed.getData());
    juce::uint8 expected[kTag];
    if (! asGcm (key)->tag (nonce, from, size, expected)) return false;
    juce::uint8 differ = 0;      // every byte looked at, however early they differ
    for (size_t i = 0; i < kTag; ++i) differ |= (juce::uint8) (expected[i] ^ from[size + i]);
    if (differ != 0) return false;
    plain.setSize (size);
    return asGcm (key)->cover (nonce, from, static_cast<juce::uint8*> (plain.getData()), size);
}
}
