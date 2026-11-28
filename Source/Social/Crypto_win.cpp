#include "Social/Crypto.h"
#include <windows.h>
#include <bcrypt.h>
#include <dpapi.h>
#include <vector>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")

namespace lb::social
{
namespace
{
bool ok (NTSTATUS s) { return s >= 0; }

BCRYPT_ALG_HANDLE algorithm (LPCWSTR name)
{
    BCRYPT_ALG_HANDLE h = nullptr;
    BCryptOpenAlgorithmProvider (&h, name, nullptr, 0);
    return h;
}
BCRYPT_ALG_HANDLE ecdsa()
{
    static const auto h = algorithm (BCRYPT_ECDSA_P256_ALGORITHM);
    return h;
}
BCRYPT_ALG_HANDLE ecdh()
{
    static const auto h = algorithm (BCRYPT_ECDH_P256_ALGORITHM);
    return h;
}
BCRYPT_ALG_HANDLE shaAlg()
{
    static const auto h = algorithm (BCRYPT_SHA256_ALGORITHM);
    return h;
}
BCRYPT_ALG_HANDLE aes()
{
    static const auto h = []
    {
        auto a = algorithm (BCRYPT_AES_ALGORITHM);
        BCryptSetProperty (a, BCRYPT_CHAINING_MODE, reinterpret_cast<PUCHAR> (const_cast<wchar_t*> (BCRYPT_CHAIN_MODE_GCM)), sizeof (BCRYPT_CHAIN_MODE_GCM), 0);
        return a;
    }();
    return h;
}

PUCHAR raw (const Bytes& b) { return static_cast<PUCHAR> (const_cast<void*> (b.getData())); }
ULONG len (const Bytes& b) { return (ULONG) b.getSize(); }

// the 64 bytes of X and Y, without Windows' header
Bytes exportPublic (BCRYPT_KEY_HANDLE k)
{
    UCHAR blob[sizeof (BCRYPT_ECCKEY_BLOB) + kPublicSize] {};
    ULONG n = 0;
    if (! ok (BCryptExportKey (k, nullptr, BCRYPT_ECCPUBLIC_BLOB, blob, sizeof (blob), &n, 0)) || n != sizeof (blob)) return {};
    return bytesOf (blob + sizeof (BCRYPT_ECCKEY_BLOB), kPublicSize);
}

BCRYPT_KEY_HANDLE importPublic (BCRYPT_ALG_HANDLE alg, ULONG magic, const Bytes& pub)
{
    if (pub.getSize() != kPublicSize) return nullptr;
    UCHAR blob[sizeof (BCRYPT_ECCKEY_BLOB) + kPublicSize] {};
    const BCRYPT_ECCKEY_BLOB head { magic, 32 };
    memcpy (blob, &head, sizeof (head));
    memcpy (blob + sizeof (head), pub.getData(), kPublicSize);
    BCRYPT_KEY_HANDLE k = nullptr;
    // Windows refuses points that are not on the curve
    return ok (BCryptImportKeyPair (alg, nullptr, BCRYPT_ECCPUBLIC_BLOB, &k, blob, sizeof (blob), 0)) ? k : nullptr;
}
}

Hash sha256 (std::initializer_list<const Bytes*> parts)
{
    Hash out {};
    BCRYPT_HASH_HANDLE h = nullptr;
    if (ok (BCryptCreateHash (shaAlg(), &h, nullptr, 0, nullptr, 0, 0)))
    {
        for (auto* p : parts)
            if (p->getSize() > 0) BCryptHashData (h, raw (*p), len (*p), 0);
        BCryptFinishHash (h, out.data(), (ULONG) out.size(), 0);
        BCryptDestroyHash (h);
    }
    return out;
}

bool sha256File (const juce::File& f, Hash& out)
{
    juce::FileInputStream in (f);
    BCRYPT_HASH_HANDLE h = nullptr;
    if (! in.openedOk() || ! ok (BCryptCreateHash (shaAlg(), &h, nullptr, 0, nullptr, 0, 0))) return false;
    std::vector<UCHAR> buffer (1 << 16);
    for (;;)
    {
        const int n = in.read (buffer.data(), (int) buffer.size());
        if (n <= 0) break;
        BCryptHashData (h, buffer.data(), (ULONG) n, 0);
    }
    const bool good = ok (BCryptFinishHash (h, out.data(), (ULONG) out.size(), 0));
    BCryptDestroyHash (h);
    return good;
}

Bytes randomBytes (int n)
{
    Bytes b ((size_t) n);
    BCryptGenRandom (nullptr, static_cast<PUCHAR> (b.getData()), (ULONG) n, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    return b;
}

// ------------------------------------------------------------ identity
Identity::~Identity()
{
    if (key != nullptr) BCryptDestroyKey (key);
}

std::unique_ptr<Identity> Identity::create()
{
    std::unique_ptr<Identity> i (new Identity());
    BCRYPT_KEY_HANDLE k = nullptr;
    if (! ok (BCryptGenerateKeyPair (ecdsa(), &k, 256, 0))) return nullptr;
    i->key = k;
    if (! ok (BCryptFinalizeKeyPair (k, 0))) return nullptr;
    i->pub = exportPublic (k);
    if (i->pub.getSize() != kPublicSize) return nullptr;
    return i;
}

bool Identity::save (const juce::File& f) const
{
    ULONG n = 0;
    if (! ok (BCryptExportKey (key, nullptr, BCRYPT_ECCPRIVATE_BLOB, nullptr, 0, &n, 0))) return false;
    std::vector<UCHAR> blob (n);
    if (! ok (BCryptExportKey (key, nullptr, BCRYPT_ECCPRIVATE_BLOB, blob.data(), n, &n, 0))) return false;
    DATA_BLOB in { n, blob.data() }, out {};
    const bool sealed = CryptProtectData (&in, L"Loopblade identity", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out) != 0;
    SecureZeroMemory (blob.data(), blob.size());
    if (! sealed) return false;
    f.getParentDirectory().createDirectory();
    const bool written = f.replaceWithData (out.pbData, out.cbData);
    LocalFree (out.pbData);
    return written;
}

std::unique_ptr<Identity> Identity::load (const juce::File& f)
{
    Bytes sealed;
    if (f.getSize() > 10000 || ! f.loadFileAsData (sealed) || sealed.isEmpty()) return nullptr;
    DATA_BLOB in { len (sealed), raw (sealed) }, out {};
    if (CryptUnprotectData (&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out) == 0) return nullptr;
    std::unique_ptr<Identity> i (new Identity());
    BCRYPT_KEY_HANDLE k = nullptr;
    const bool good = ok (BCryptImportKeyPair (ecdsa(), nullptr, BCRYPT_ECCPRIVATE_BLOB, &k, out.pbData, out.cbData, 0));
    SecureZeroMemory (out.pbData, out.cbData);
    LocalFree (out.pbData);
    if (! good) return nullptr;
    i->key = k;
    i->pub = exportPublic (k);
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
    Bytes s (64);
    ULONG n = 0;
    if (! ok (BCryptSignHash (key, nullptr, const_cast<PUCHAR> (h.data()), (ULONG) h.size(), raw (s), len (s), &n, 0))) return {};
    return s;
}

bool Identity::verify (const Bytes& pub, const Hash& h, const Bytes& sig)
{
    if (sig.getSize() != 64) return false;
    auto k = importPublic (ecdsa(), BCRYPT_ECDSA_PUBLIC_P256_MAGIC, pub);
    if (k == nullptr) return false;
    const bool good = ok (BCryptVerifySignature (k, nullptr, const_cast<PUCHAR> (h.data()), (ULONG) h.size(), raw (sig), len (sig), 0));
    BCryptDestroyKey (k);
    return good;
}

// ------------------------------------------------------------ key agreement
Ephemeral::Ephemeral()
{
    BCRYPT_KEY_HANDLE k = nullptr;
    if (ok (BCryptGenerateKeyPair (ecdh(), &k, 256, 0)) && ok (BCryptFinalizeKeyPair (k, 0)))
    {
        key = k;
        pub = exportPublic (k);
    }
}

Ephemeral::~Ephemeral()
{
    if (key != nullptr) BCryptDestroyKey (key);
}

bool Ephemeral::derive (const Bytes& other, const Hash& transcript, Hash& c2s, Hash& s2c) const
{
    auto peer = importPublic (ecdh(), BCRYPT_ECDH_PUBLIC_P256_MAGIC, other);
    if (key == nullptr || peer == nullptr) return false;
    BCRYPT_SECRET_HANDLE secret = nullptr;
    bool good = ok (BCryptSecretAgreement (key, peer, &secret, 0));
    const auto make = [&] (const char* label, Hash& out)
    {
        // SHA-256 (shared secret, transcript, label)
        Bytes tail (transcript.data(), transcript.size());
        tail.append (label, strlen (label));
        BCryptBuffer buffers[] = { { sizeof (BCRYPT_SHA256_ALGORITHM), KDF_HASH_ALGORITHM, const_cast<wchar_t*> (BCRYPT_SHA256_ALGORITHM) }, { len (tail), KDF_SECRET_APPEND, tail.getData() } };
        BCryptBufferDesc desc { BCRYPTBUFFER_VERSION, 2, buffers };
        ULONG n = 0;
        return ok (BCryptDeriveKey (secret, BCRYPT_KDF_HASH, &desc, out.data(), (ULONG) out.size(), &n, 0)) && n == out.size();
    };
    good = good && make ("loopblade c2s", c2s) && make ("loopblade s2c", s2c);
    if (secret != nullptr) BCryptDestroySecret (secret);
    BCryptDestroyKey (peer);
    return good;
}

// ------------------------------------------------------------ stream
Cipher::Cipher (const Hash& k)
{
    BCRYPT_KEY_HANDLE h = nullptr;
    if (ok (BCryptGenerateSymmetricKey (aes(), &h, nullptr, 0, const_cast<PUCHAR> (k.data()), (ULONG) k.size(), 0))) key = h;
}

Cipher::~Cipher()
{
    if (key != nullptr) BCryptDestroyKey (key);
}

Bytes Cipher::seal (const Bytes& plain)
{
    if (key == nullptr) return {};
    UCHAR nonce[12] {};
    const auto c = counter++;
    memcpy (nonce, &c, 8);
    Bytes out (plain.getSize() + kTag);
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO (info);
    info.pbNonce = nonce;
    info.cbNonce = sizeof (nonce);
    info.pbTag = static_cast<PUCHAR> (out.getData()) + plain.getSize();
    info.cbTag = (ULONG) kTag;
    ULONG n = 0;
    if (! ok (BCryptEncrypt (key, raw (plain), len (plain), &info, nullptr, 0, static_cast<PUCHAR> (out.getData()), len (plain), &n, 0))) return {};
    return out;
}

bool Cipher::open (const Bytes& sealed, Bytes& plain)
{
    if (key == nullptr || sealed.getSize() < kTag) return false;
    UCHAR nonce[12] {};
    const auto c = counter++;
    memcpy (nonce, &c, 8);
    const auto size = sealed.getSize() - kTag;
    plain.setSize (size);
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO (info);
    info.pbNonce = nonce;
    info.cbNonce = sizeof (nonce);
    info.pbTag = raw (sealed) + size;
    info.cbTag = (ULONG) kTag;
    ULONG n = 0;
    return ok (BCryptDecrypt (key, raw (sealed), (ULONG) size, &info, nullptr, 0, static_cast<PUCHAR> (plain.getData()), (ULONG) size, &n, 0));
}
}
