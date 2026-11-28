// Identity and encryption, using the system's own cryptography: Windows' CNG in Crypto_win.cpp, Apple's Security and
// CommonCrypto in Crypto_mac.cpp. Nothing is invented here: ECDSA and ECDH on P-256, SHA-256, AES-256-GCM, and the
// private key readable only by this user (DPAPI on Windows, a file of the user's own on a Mac). Both make the same bytes.
#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <memory>

namespace lb::social
{
using Bytes = juce::MemoryBlock;
using Hash = std::array<juce::uint8, 32>;
constexpr size_t kPublicSize = 64;

Hash sha256 (std::initializer_list<const Bytes*> parts);
bool sha256File (const juce::File&, Hash&);
juce::String hex (const Hash&);
Bytes randomBytes (int n);
inline Bytes bytesOf (const void* d, size_t n) { return { d, n }; }

// "ABCD-EFGH-JKMN-PQRS": the first 80 bits of the hash of a public key, in base 32.
juce::String friendCode (const Bytes& publicKey);
juce::String cleanCode (const juce::String& typed);      // canonical form, or empty

// A long-lived signing key.
class Identity
{
public:
    ~Identity();
    static std::unique_ptr<Identity> loadOrCreate (const juce::File&);
    static std::unique_ptr<Identity> create();
    const Bytes& publicKey() const { return pub; }
    juce::String code() const { return friendCode (pub); }
    Bytes sign (const Hash&) const;
    static bool verify (const Bytes& publicKey, const Hash&, const Bytes& signature);

private:
    Identity() = default;
    bool save (const juce::File&) const;
    static std::unique_ptr<Identity> load (const juce::File&);
    void* key = nullptr;
    Bytes pub;
};

// A key pair for one connection.
class Ephemeral
{
public:
    Ephemeral();
    ~Ephemeral();
    const Bytes& publicKey() const { return pub; }
    // false when the other side's point is not on the curve
    bool derive (const Bytes& other, const Hash& transcript, Hash& clientToServer, Hash& serverToClient) const;

private:
    void* key = nullptr;
    Bytes pub;
};

// One direction of an encrypted stream. Every message has its own nonce, counted up, so replays and reordering fail.
class Cipher
{
public:
    explicit Cipher (const Hash& key);
    ~Cipher();
    Bytes seal (const Bytes& plain);
    bool open (const Bytes& sealed, Bytes& plain);
    static constexpr size_t kTag = 16;

private:
    void* key = nullptr;
    juce::uint64 counter = 0;
};
}
