// Collections of samples: as many as wanted, each with a name, and a sample can be in any number of them. Favourites is
// one of them. Kept as text: a line with a collection's name, then a line for each of its samples, starting with a tab.
#pragma once
#include <juce_core/juce_core.h>
#include <set>
#include <vector>

namespace lb
{
class SampleCollections
{
public:
    static constexpr const char* kFavourites = "Favourites";
    std::vector<juce::String> names() const;      // in the order they were made
    bool has (const juce::String& name) const { return find (name) != nullptr; }
    bool make (const juce::String& name);          // false when the name is empty or taken
    bool remove (const juce::String& name);
    bool rename (const juce::String& from, const juce::String& to);
    void add (const juce::String& name, const juce::String& path);      // makes the collection when there is none
    void take (const juce::String& name, const juce::String& path);
    bool toggle (const juce::String& name, const juce::String& path);    // true when it is in it now
    bool contains (const juce::String& name, const juce::String& path) const;
    std::vector<juce::String> of (const juce::String& path) const;       // the collections a sample is in
    const std::set<juce::String>* members (const juce::String& name) const;
    juce::String toText() const;
    static SampleCollections fromText (const juce::String&);

private:
    struct One
    {
        juce::String name;
        std::set<juce::String> paths;
    };
    std::vector<One> all;
    const One* find (const juce::String&) const;
    One* find (const juce::String&);
};
}
