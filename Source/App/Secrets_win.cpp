// Windows Credential Manager.
#include "App/Secrets.h"
#ifndef NOMINMAX
    #define NOMINMAX
#endif
#include <windows.h>
#include <wincred.h>
#pragma comment(lib, "Advapi32.lib")

namespace lb::secrets
{
bool store (const juce::String& name, const juce::String& value)
{
    const auto blob = value.toStdString();      // UTF-8 bytes
    if (blob.empty() || blob.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE) return false;
    CREDENTIALW c {};
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = const_cast<LPWSTR> (name.toWideCharPointer());
    c.CredentialBlobSize = (DWORD) blob.size();
    c.CredentialBlob = reinterpret_cast<LPBYTE> (const_cast<char*> (blob.data()));
    c.Persist = CRED_PERSIST_LOCAL_MACHINE;      // this computer, this Windows user; not roamed
    c.UserName = const_cast<LPWSTR> (L"Loopblade");
    return CredWriteW (&c, 0) != FALSE;
}

juce::String read (const juce::String& name)
{
    PCREDENTIALW c = nullptr;
    if (CredReadW (name.toWideCharPointer(), CRED_TYPE_GENERIC, 0, &c) == FALSE || c == nullptr) return {};
    const auto value = juce::String::fromUTF8 (reinterpret_cast<const char*> (c->CredentialBlob), (int) c->CredentialBlobSize);
    CredFree (c);
    return value;
}

bool forget (const juce::String& name)
{
    return CredDeleteW (name.toWideCharPointer(), CRED_TYPE_GENERIC, 0) != FALSE;
}
}
