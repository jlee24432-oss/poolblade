// The keyboard shortcuts: every action has its own key, which can be changed, kept, exported and read back in.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace lb
{
class ShortcutMap
{
public:
    struct Entry
    {
        juce::String id, name;
        juce::KeyPress standard, key;      // key is invalid when it has none
        std::function<void()> run;
    };
    void add (const juce::String& id, const juce::String& name, juce::KeyPress standard, std::function<void()> run);
    bool handle (const juce::KeyPress&) const;      // runs the action that has this key
    const std::vector<Entry>& all() const { return entries; }
    const Entry* find (const juce::String& id) const;
    // A key for an action; one that had it before has none now, and its name is returned (or nothing).
    juce::String set (const juce::String& id, const juce::KeyPress&);
    void clear (const juce::String& id);
    void reset (const juce::String& id);
    void resetAll();
    // Kept as JSON, an action's id to its key ("ctrl + Z", or "" for none). Only changed ones unless all.
    juce::String toText (bool all = false) const;
    bool fromText (const juce::String&);      // false when it cannot be read; nothing changes then
    static juce::String describe (const juce::KeyPress&);
    std::function<void()> onChanged;

private:
    std::vector<Entry> entries;
    void changed()
    {
        if (onChanged) onChanged();
    }
};
}
