// Secrets (an API key) kept by the system for this user alone (Windows Credential Manager, the Mac's Keychain): never in
// a song, the settings or a log. Read when needed, written only when the person types one in. The keeping is the
// system's own: Secrets_win.cpp, Secrets_mac.cpp.
#pragma once
#include <juce_core/juce_core.h>

namespace lb::secrets
{
constexpr const char* kAnthropicKey = "Loopblade/Anthropic API key";
bool store (const juce::String& name, const juce::String& value);
juce::String read (const juce::String& name);      // empty when there is none
bool forget (const juce::String& name);
bool has (const juce::String& name);
}
