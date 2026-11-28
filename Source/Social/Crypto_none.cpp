// Social/Crypto.h with no system behind it. SHA-256 and random bytes are real (the published algorithm; the standard
// library's own source of randomness). Signing, key agreement and encryption are not written by hand, on purpose: with
// no system to do them there is no identity, so Social stays off.
#include "Social/Crypto.h"
#include <cstring>
#include <random>

namespace lb::social
{
namespace
{
class Sha256
{
public:
    void add (const void* data, size_t n)
    {
        auto* p = static_cast<const juce::uint8*> (data);
        total += n;
        while (n > 0)
        {
            const size_t take = std::min (n, sizeof (block) - used);
            memcpy (block + used, p, take);
            used += take;
            p += take;
            n -= take;
            if (used == sizeof (block))
            {
                mix();
                used = 0;
            }
        }
    }
    Hash finish()
    {
        const juce::uint64 bits = total * 8;
        const juce::uint8 one = 0x80, zero = 0;
        add (&one, 1);
        while (used != 56) add (&zero, 1);
        juce::uint8 length[8];
        for (int i = 0; i < 8; ++i) length[i] = (juce::uint8) (bits >> (56 - 8 * i));
        add (length, 8);
        Hash out;
        for (int i = 0; i < 8; ++i)
            for (int j = 0; j < 4; ++j) out[(size_t) (i * 4 + j)] = (juce::uint8) (h[i] >> (24 - 8 * j));
        return out;
    }

private:
    static juce::uint32 turn (juce::uint32 x, int by) { return (x >> by) | (x << (32 - by)); }
    void mix()
    {
        static const juce::uint32 k[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
            0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
            0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
            0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
            0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
            0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
        };
        juce::uint32 w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (juce::uint32) block[i * 4] << 24 | (juce::uint32) block[i * 4 + 1] << 16 | (juce::uint32) block[i * 4 + 2] << 8 | (juce::uint32) block[i * 4 + 3];
        for (int i = 16; i < 64; ++i)
        {
            const auto s0 = turn (w[i - 15], 7) ^ turn (w[i - 15], 18) ^ (w[i - 15] >> 3);
            const auto s1 = turn (w[i - 2], 17) ^ turn (w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        juce::uint32 v[8];
        memcpy (v, h, sizeof (v));
        for (int i = 0; i < 64; ++i)
        {
            const auto s1 = turn (v[4], 6) ^ turn (v[4], 11) ^ turn (v[4], 25);
            const auto choose = (v[4] & v[5]) ^ (~v[4] & v[6]);
            const auto t1 = v[7] + s1 + choose + k[i] + w[i];
            const auto s0 = turn (v[0], 2) ^ turn (v[0], 13) ^ turn (v[0], 22);
            const auto most = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
            const auto t2 = s0 + most;
            v[7] = v[6];
            v[6] = v[5];
            v[5] = v[4];
            v[4] = v[3] + t1;
            v[3] = v[2];
            v[2] = v[1];
            v[1] = v[0];
            v[0] = t1 + t2;
        }
        for (int i = 0; i < 8; ++i) h[i] += v[i];
    }
    juce::uint32 h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    juce::uint8 block[64] = {};
    size_t used = 0;
    juce::uint64 total = 0;
};
}

Hash sha256 (std::initializer_list<const Bytes*> parts)
{
    Sha256 s;
    for (auto* p : parts)
        if (p != nullptr) s.add (p->getData(), p->getSize());
    return s.finish();
}

bool sha256File (const juce::File& f, Hash& out)
{
    juce::FileInputStream in (f);
    if (! in.openedOk()) return false;
    Sha256 s;
    juce::HeapBlock<char> piece (1 << 16);
    for (;;)
    {
        const int got = in.read (piece, 1 << 16);
        if (got <= 0) break;
        s.add (piece, (size_t) got);
    }
    out = s.finish();
    return true;
}

Bytes randomBytes (int n)
{
    Bytes b ((size_t) std::max (0, n));
    std::random_device system;
    auto* to = static_cast<juce::uint8*> (b.getData());
    for (size_t i = 0; i < b.getSize(); ++i) to[i] = (juce::uint8) system();
    return b;
}

Identity::~Identity() { key = nullptr; }
std::unique_ptr<Identity> Identity::create() { return nullptr; }
bool Identity::save (const juce::File&) const { return false; }
std::unique_ptr<Identity> Identity::load (const juce::File&) { return nullptr; }
std::unique_ptr<Identity> Identity::loadOrCreate (const juce::File&) { return nullptr; }
Bytes Identity::sign (const Hash&) const { return {}; }
bool Identity::verify (const Bytes&, const Hash&, const Bytes&) { return false; }

Ephemeral::Ephemeral() { key = nullptr; }
Ephemeral::~Ephemeral() = default;
bool Ephemeral::derive (const Bytes&, const Hash&, Hash&, Hash&) const { return false; }

Cipher::Cipher (const Hash&)
{
    key = nullptr;
    counter = 0;
}
Cipher::~Cipher() = default;
Bytes Cipher::seal (const Bytes&) { return {}; }
bool Cipher::open (const Bytes&, Bytes&) { return false; }
}
