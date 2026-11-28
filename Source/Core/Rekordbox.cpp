#include "Core/Rekordbox.h"
#include <juce_core/juce_core.h>
#include <cmath>

namespace lb
{
namespace
{
double number (const juce::XmlElement& e, const char* name, double lo, double hi, double other)
{
    if (! e.hasAttribute (name)) return other;
    const double v = e.getDoubleAttribute (name, other);
    return std::isfinite (v) && v >= lo && v <= hi ? v : other;
}
}

juce::String rekordboxPath (const juce::String& location)
{
    auto s = juce::URL::removeEscapeChars (location.replace ("+", "%2B"));
    bool local = false;
    for (auto* start : { "file://localhost/", "file:///" })
        if (s.startsWithIgnoreCase (start))
        {
            s = s.substring (juce::String (start).length());
            local = true;
        }
#if JUCE_WINDOWS
    juce::ignoreUnused (local);
    s = s.replaceCharacter ('/', '\\');
    return juce::File::isAbsolutePath (s) && ! s.startsWith ("\\") ? s : juce::String();
#else
    // what is left of a location begins at the top of the disk: Users/...
    if (local && ! s.startsWithChar ('/')) s = "/" + s;
    return juce::File::isAbsolutePath (s) ? s : juce::String();
#endif
}

bool readKeyName (juce::String t, int& key, bool& minor)
{
    t = t.trim().trimCharactersAtStart ("0123456789");
    if (t.isEmpty()) return false;
    static constexpr int of[] = { 9, 11, 0, 2, 4, 5, 7 };
    const auto c = juce::CharacterFunctions::toUpperCase (t[0]);
    if (c < 'A' || c > 'G') return false;
    int k = of[c - 'A'];
    t = t.substring (1);
    if (t.startsWithChar ('#'))
    {
        ++k;
        t = t.substring (1);
    }
    else if (t.startsWithChar ('b'))
    {
        --k;
        t = t.substring (1);
    }
    t = t.trim();
    if (t.isNotEmpty() && t != "m" && ! t.equalsIgnoreCase ("min") && ! t.equalsIgnoreCase ("minor") && ! t.equalsIgnoreCase ("maj") && ! t.equalsIgnoreCase ("major"))
        return false;
    key = (k + 12) % 12;
    minor = t == "m" || t.startsWithIgnoreCase ("min");
    return true;
}

std::vector<RekordboxSong> readRekordbox (const juce::File& f)
{
    std::vector<RekordboxSong> out;
    if (f.getSize() > 400 * 1024 * 1024) return out;
    const auto xml = juce::parseXML (f);
    if (xml == nullptr || ! xml->hasTagName ("DJ_PLAYLISTS")) return out;
    const auto* all = xml->getChildByName ("COLLECTION");
    if (all == nullptr) return out;
    for (auto* t : all->getChildWithTagNameIterator ("TRACK"))
    {
        RekordboxSong s;
        s.path = rekordboxPath (t->getStringAttribute ("Location"));
        if (s.path.isEmpty()) continue;
        s.bpm = number (*t, "AverageBpm", 20, 400, 0);
        readKeyName (t->getStringAttribute ("Tonality"), s.key, s.minor);
        const auto note = t->getStringAttribute ("Comments").fromLastOccurrenceOf ("-", false, false).trim();
        if (note.isNotEmpty() && note.length() <= 2 && note.containsOnly ("0123456789") && note.getIntValue() >= 1 && note.getIntValue() <= 10) s.energy = note.getIntValue();
        double lo = 1e9, hi = 0;
        bool any = false;
        for (auto* p : t->getChildWithTagNameIterator ("TEMPO"))
        {
            const double bpm = number (*p, "Bpm", 20, 400, 0);
            if (bpm <= 0) continue;
            lo = std::min (lo, bpm);
            hi = std::max (hi, bpm);
            if (any) continue;
            any = true;
            s.bpm = bpm;
            const double beat = 60 / bpm, at = number (*p, "Inizio", 0, 1e5, 0);
            s.first = std::fmod (at - (number (*p, "Battito", 1, 16, 1) - 1) * beat + 64 * beat, 4 * beat);
        }
        s.steady = any && hi - lo < 0.011;
        if (! s.steady)
            if (const double average = number (*t, "AverageBpm", 20, 400, 0); average > 0) s.bpm = average;
        for (auto* p : t->getChildWithTagNameIterator ("POSITION_MARK"))
        {
            const int n = p->getIntAttribute ("Num", -1);
            if (n >= 0 && n < 8) s.cues[n] = number (*p, "Start", 0, 1e5, -1);
        }
        out.push_back (s);
    }
    return out;
}

juce::File newestRekordbox (const juce::Array<juce::File>& folders)
{
    juce::File best;
    for (auto& d : folders)
        for (auto& f : d.findChildFiles (juce::File::findFiles, false, "*.xml"))
        {
            if (best != juce::File() && f.getLastModificationTime() <= best.getLastModificationTime()) continue;
            juce::FileInputStream in (f);
            if (! in.openedOk()) continue;
            juce::MemoryBlock head;
            in.readIntoMemoryBlock (head, 400);
            if (head.toString().contains ("<DJ_PLAYLISTS") && f.loadFileAsString().contains ("<TEMPO ")) best = f;
        }
    return best;
}
}