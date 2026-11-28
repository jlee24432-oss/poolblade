// Friend codes: how a public key is written for people. The cryptography itself is the system's own: Crypto_win.cpp.
#include "Social/Crypto.h"

namespace lb::social
{
namespace
{
// no I, L, O or U, so that a code read aloud or copied by hand is hard to get wrong
const char* const kLetters = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
}

juce::String hex (const Hash& h) { return juce::String::toHexString (h.data(), (int) h.size(), 0); }

juce::String friendCode (const Bytes& pub)
{
    if (pub.getSize() != kPublicSize) return {};
    const auto h = sha256 ({ &pub });
    juce::String s;
    for (int i = 0; i < 16; ++i)
    {
        int v = 0;
        for (int b = 0; b < 5; ++b)
        {
            const int bit = i * 5 + b;
            v = v << 1 | (h[(size_t) (bit / 8)] >> (7 - bit % 8) & 1);
        }
        if (i > 0 && i % 4 == 0) s << "-";
        s << juce::String::charToString ((juce::juce_wchar) kLetters[v]);
    }
    return s;
}

juce::String cleanCode (const juce::String& typed)
{
    juce::String s;
    const auto upper = typed.toUpperCase();
    for (int i = 0; i < upper.length(); ++i)
    {
        auto c = upper[i];
        if (c == 'O') c = '0';
        if (c == 'I' || c == 'L') c = '1';
        if (juce::String (kLetters).containsChar (c))
            s << juce::String::charToString (c);
        else if (c != '-' && c != ' ')
            return {};
    }
    if (s.length() != 16) return {};
    return s.substring (0, 4) + "-" + s.substring (4, 8) + "-" + s.substring (8, 12) + "-" + s.substring (12);
}
}
