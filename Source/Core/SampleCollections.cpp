#include "Core/SampleCollections.h"

namespace lb
{
namespace
{
juce::String clean (const juce::String& s)
{
    // a name is one line, without the tab that marks a sample
    return s.replaceCharacters ("\t\r\n", "   ").trim().substring (0, 80);
}
}

const SampleCollections::One* SampleCollections::find (const juce::String& n) const
{
    for (auto& c : all)
        if (c.name == n) return &c;
    return nullptr;
}

SampleCollections::One* SampleCollections::find (const juce::String& n)
{
    for (auto& c : all)
        if (c.name == n) return &c;
    return nullptr;
}

std::vector<juce::String> SampleCollections::names() const
{
    std::vector<juce::String> out;
    for (auto& c : all) out.push_back (c.name);
    return out;
}

bool SampleCollections::make (const juce::String& name)
{
    const auto n = clean (name);
    if (n.isEmpty() || has (n)) return false;
    all.push_back ({ n, {} });
    return true;
}

bool SampleCollections::remove (const juce::String& name)
{
    const auto before = all.size();
    std::erase_if (all, [&] (auto& c) { return c.name == name; });
    return all.size() != before;
}

bool SampleCollections::rename (const juce::String& from, const juce::String& to)
{
    const auto n = clean (to);
    auto* c = find (from);
    if (c == nullptr || n.isEmpty() || (n != from && has (n))) return false;
    c->name = n;
    return true;
}

void SampleCollections::add (const juce::String& name, const juce::String& path)
{
    make (name);
    if (auto* c = find (clean (name)); c != nullptr && path.isNotEmpty()) c->paths.insert (path);
}

void SampleCollections::take (const juce::String& name, const juce::String& path)
{
    if (auto* c = find (name)) c->paths.erase (path);
}

bool SampleCollections::toggle (const juce::String& name, const juce::String& path)
{
    if (contains (name, path))
    {
        take (name, path);
        return false;
    }
    add (name, path);
    return true;
}

bool SampleCollections::contains (const juce::String& name, const juce::String& path) const
{
    const auto* c = find (name);
    return c != nullptr && c->paths.contains (path);
}

std::vector<juce::String> SampleCollections::of (const juce::String& path) const
{
    std::vector<juce::String> out;
    for (auto& c : all)
        if (c.paths.contains (path)) out.push_back (c.name);
    return out;
}

const std::set<juce::String>* SampleCollections::members (const juce::String& name) const
{
    const auto* c = find (name);
    return c != nullptr ? &c->paths : nullptr;
}

juce::String SampleCollections::toText() const
{
    juce::String t;
    for (auto& c : all)
    {
        t << c.name << "\n";
        for (auto& p : c.paths) t << "\t" << p << "\n";
    }
    return t;
}

SampleCollections SampleCollections::fromText (const juce::String& text)
{
    SampleCollections s;
    juce::String now;
    for (auto& line : juce::StringArray::fromLines (text))
    {
        if (line.startsWithChar ('\t'))
        {
            if (now.isNotEmpty() && line.length() > 1) s.add (now, line.substring (1));
        }
        else if (const auto n = clean (line); n.isNotEmpty())
        {
            s.make (n);
            now = n;
        }
    }
    return s;
}
}
