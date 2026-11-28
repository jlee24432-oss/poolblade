// App/Secrets.h on a Mac: the user's own Keychain, as a password of the kind any program may keep. Asked of the Mac
// itself; nothing is written anywhere else. A copy of Loopblade that has been rebuilt is a different program to the
// Keychain, which then asks the person before handing a kept secret over.
#include "App/Secrets.h"
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

namespace lb::secrets
{
namespace
{
// which password is meant: this program's, under the secret's name. To be given back with CFRelease.
CFMutableDictionaryRef named (const juce::String& name)
{
    auto d = CFDictionaryCreateMutable (kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    const auto service = CFStringCreateWithCString (kCFAllocatorDefault, name.toRawUTF8(), kCFStringEncodingUTF8);
    CFDictionarySetValue (d, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue (d, kSecAttrAccount, CFSTR ("Loopblade"));
    if (service != nullptr)
    {
        CFDictionarySetValue (d, kSecAttrService, service);
        CFRelease (service);
    }
    return d;
}
}

bool store (const juce::String& name, const juce::String& value)
{
    const auto text = value.toStdString();      // UTF-8 bytes
    if (name.isEmpty() || text.empty() || text.size() > 2560) return false;
    auto item = named (name);
    SecItemDelete (item);      // one kept under a name: a new one takes the old one's place
    const auto data = CFDataCreate (kCFAllocatorDefault, reinterpret_cast<const UInt8*> (text.data()), (CFIndex) text.size());
    CFDictionarySetValue (item, kSecValueData, data);
    const bool kept = SecItemAdd (item, nullptr) == errSecSuccess;
    CFRelease (data);
    CFRelease (item);
    return kept;
}

juce::String read (const juce::String& name)
{
    if (name.isEmpty()) return {};
    auto item = named (name);
    CFDictionarySetValue (item, kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue (item, kSecMatchLimit, kSecMatchLimitOne);
    CFTypeRef found = nullptr;
    juce::String value;
    if (SecItemCopyMatching (item, &found) == errSecSuccess && found != nullptr && CFGetTypeID (found) == CFDataGetTypeID())
    {
        const auto data = static_cast<CFDataRef> (found);
        value = juce::String::fromUTF8 (reinterpret_cast<const char*> (CFDataGetBytePtr (data)), (int) CFDataGetLength (data));
    }
    if (found != nullptr) CFRelease (found);
    CFRelease (item);
    return value;
}

bool forget (const juce::String& name)
{
    if (name.isEmpty()) return false;
    auto item = named (name);
    const bool gone = SecItemDelete (item) == errSecSuccess;
    CFRelease (item);
    return gone;
}
}
