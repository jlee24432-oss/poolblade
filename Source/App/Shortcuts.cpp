#include "App/Shortcuts.h"

namespace lb
{
void ShortcutMap::add (const juce::String& id, const juce::String& name, juce::KeyPress standard, std::function<void()> run)
{
    entries.push_back ({ id, name, standard, standard, std::move (run) });
}

bool ShortcutMap::handle (const juce::KeyPress& k) const
{
    for (auto& e : entries)
        if (e.key.isValid() && e.key == k && e.run)
        {
            e.run();
            return true;
        }
    return false;
}

const ShortcutMap::Entry* ShortcutMap::find (const juce::String& id) const
{
    for (auto& e : entries)
        if (e.id == id) return &e;
    return nullptr;
}

juce::String ShortcutMap::set (const juce::String& id, const juce::KeyPress& k)
{
    juce::String took;
    for (auto& e : entries)
        if (e.id != id && k.isValid() && e.key == k)
        {
            e.key = {};
            took = e.name;
        }
    for (auto& e : entries)
        if (e.id == id) e.key = k;
    changed();
    return took;
}

void ShortcutMap::clear (const juce::String& id)
{
    set (id, {});
}

void ShortcutMap::reset (const juce::String& id)
{
    if (const auto* e = find (id)) set (id, e->standard);
}

void ShortcutMap::resetAll()
{
    for (auto& e : entries) e.key = e.standard;
    changed();
}

juce::String ShortcutMap::describe (const juce::KeyPress& k)
{
    return k.isValid() ? k.getTextDescription() : juce::String();
}

juce::String ShortcutMap::toText (bool all) const
{
    auto* o = new juce::DynamicObject();
    for (auto& e : entries)
        if (all || ! (e.key == e.standard)) o->setProperty (e.id, describe (e.key));
    return juce::JSON::toString (juce::var (o), false);
}

bool ShortcutMap::fromText (const juce::String& text)
{
    const auto v = juce::JSON::parse (text);
    auto* o = v.getDynamicObject();
    if (o == nullptr) return text.trim().isEmpty();
    // read all of it first: a file that is half wrong changes nothing
    std::vector<std::pair<juce::String, juce::KeyPress>> wanted;
    for (auto& p : o->getProperties())
    {
        if (! p.value.isString()) return false;
        const auto id = p.name.toString();
        if (find (id) == nullptr) continue;      // an action this Loopblade does not have
        const auto d = p.value.toString();
        const auto k = d.isEmpty() ? juce::KeyPress() : juce::KeyPress::createFromDescription (d);
        if (d.isNotEmpty() && ! k.isValid()) return false;
        wanted.push_back ({ id, k });
    }
    for (auto& e : entries)
        for (auto& [id, k] : wanted)
            if (e.id == id) e.key = k;
    // two that ended up with the same key: the later one in the list keeps it
    for (size_t i = 0; i < entries.size(); ++i)
        for (size_t j = i + 1; j < entries.size(); ++j)
            if (entries[i].key.isValid() && entries[i].key == entries[j].key) entries[i].key = {};
    changed();
    return true;
}
}
