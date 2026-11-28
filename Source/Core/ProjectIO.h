// Project files: a header with a checksum, then JSON. Reading never trusts the file.
#pragma once
#include "Core/Model.h"

namespace lb
{
inline constexpr int kFileVersion = 1;

struct LoadResult
{
    bool ok = false;
    juce::String error;              // when not ok
    juce::StringArray warnings;      // when ok but something was repaired
    juce::StringArray upgraded;      // what was changed to bring an older file up to this version
    Project project;
};

// Bringing an older file up to date, one version at a time, on its JSON before it is read. When the file format changes,
// kFileVersion goes up by one and a step is added to migrations(): step i takes version i + 1 to i + 2. A step says what
// it changed in 'notes'.
using Migration = std::function<void (juce::var& root, juce::StringArray& notes)>;
const std::vector<Migration>& migrations();
juce::Result migrate (juce::var& root, int fromVersion, juce::StringArray& notes, const std::vector<Migration>& steps = migrations());

juce::String toText (const Project&, const juce::File& relativeTo = {});
bool parseSafely (const juce::MemoryBlock& utf8, juce::var&);      // JSON from a stranger: refuses bad text and deep nesting
LoadResult fromText (const juce::MemoryBlock&, const juce::File& relativeTo = {});

juce::Result saveProject (const Project&, const juce::File&);      // atomic, keeps a .bak
LoadResult loadProject (const juce::File&);
}
