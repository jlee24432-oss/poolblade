#include "Core/Arrange.h"
#include <cmath>
#include <map>
#include <set>

namespace lb
{
namespace
{
constexpr int bit (SongRole r)
{
    return 1 << (int) r;
}
constexpr int kKick = bit (SongRole::kick), kSnare = bit (SongRole::snare), kHats = bit (SongRole::hats), kDrums = bit (SongRole::drums), kBass = bit (SongRole::bass),
              kChords = bit (SongRole::chords), kLead = bit (SongRole::lead), kAll = (1 << (int) SongRole::count) - 1;
}

const char* songRoleName (SongRole r)
{
    static const char* const n[] = { "Kick", "Snare", "Hats", "Drums", "Bass", "Chords", "Lead" };
    return n[juce::jlimit (0, (int) SongRole::count - 1, (int) r)];
}

SongRole roleOf (const Project& p, Id channel)
{
    const auto* c = p.channel (channel);
    if (c == nullptr) return SongRole::lead;
    auto name = c->name.toLowerCase();
    if (c->inst.kind == DeviceKind::plugin) name << " " << c->inst.plugin.name.toLowerCase();
    // the Homebrew ones by what they are
    if (name.contains ("ac3d") || name.contains ("acid")) return SongRole::bass;
    if (name.contains ("scrapcat")) return SongRole::chords;
    if (name.contains ("beat-8") || name.contains ("punch-12")) return SongRole::drums;
    if (name.contains ("grain-6")) return SongRole::lead;
    if (c->inst.sample.isNotEmpty()) name << " " << juce::File::createFileWithoutCheckingPath (c->inst.sample).getFileNameWithoutExtension().toLowerCase();
    const auto has = [&name] (std::initializer_list<const char*> words)
    {
        for (auto* w : words)
            if (name.contains (w)) return true;
        return false;
    };
    if (has ({ "kick", "808 bd" })) return SongRole::kick;
    if (has ({ "snare", "clap", "rim" })) return SongRole::snare;
    if (has ({ "hat", "shaker", "ride", "cymbal" })) return SongRole::hats;
    if (has ({ "bass", "sub", "growl", "reese", "wobble" })) return SongRole::bass;
    if (has ({ "chord", "stab", "pad", "keys", "piano", "organ", "rhodes" })) return SongRole::chords;
    if (has ({ "lead", "tune", "melody", "arp", "pluck", "vocal", "vox" })) return SongRole::lead;
    if (c->inst.kind == DeviceKind::drums || c->inst.kind == DeviceKind::slicer || has ({ "perc", "tom", "conga", "drum", "break", "kit" })) return SongRole::drums;
    // by what it plays
    double keys = 0, notes = 0, together = 0;
    std::set<int> different;
    for (auto& pat : p.patterns)
        if (const auto it = pat->notes.find (channel); it != pat->notes.end())
            for (size_t i = 0; i < it->second.size(); ++i)
            {
                const auto& n = it->second[i];
                keys += n.key;
                ++notes;
                different.insert (n.key);
                if (i > 0 && it->second[i - 1].start == n.start) ++together;
            }
    if (notes == 0) return SongRole::lead;
    if (different.size() == 1 && notes > 3) return SongRole::drums;
    if (keys / notes < 47) return SongRole::bass;
    return together > notes * 0.35 ? SongRole::chords : SongRole::lead;
}

const char* songShapeName (SongShape s)
{
    static const char* const n[] = { "Club: long intro and outro, two drops", "Dubstep and bass: builds and drops", "Pop: verses and choruses", "Short: under a minute" };
    return n[juce::jlimit (0, (int) SongShape::count - 1, (int) s)];
}

std::vector<SongPart> songShape (SongShape s)
{
    switch (s)
    {
        case SongShape::club:
            return { { "Intro", 16, kKick | kHats | kDrums },
                     { "Groove", 16, kAll & ~(kChords | kLead) },
                     { "Breakdown", 8, kChords | kLead | kHats },
                     { "Build", 8, kChords | kLead | kSnare | kHats },
                     { "Drop", 16, kAll },
                     { "Breakdown 2", 8, kChords | kDrums },
                     { "Build 2", 8, kChords | kSnare | kHats | kLead },
                     { "Drop 2", 16, kAll },
                     { "Outro", 16, kKick | kSnare | kHats | kDrums } };
        case SongShape::drops:
            return { { "Intro", 8, kChords | kHats },
                     { "Build", 8, kChords | kLead | kSnare },
                     { "Drop", 16, kAll },
                     { "Breakdown", 8, kChords | kLead },
                     { "Build 2", 8, kChords | kSnare | kHats },
                     { "Drop 2", 16, kAll },
                     { "Outro", 8, kKick | kSnare | kHats | kBass } };
        case SongShape::pop:
            return { { "Intro", 4, kChords }, { "Verse", 8, kKick | kSnare | kBass | kChords },
                     { "Chorus", 8, kAll },   { "Verse 2", 8, kKick | kSnare | kHats | kBass | kChords },
                     { "Chorus 2", 8, kAll }, { "Bridge", 8, kChords | kLead },
                     { "Chorus 3", 8, kAll }, { "Outro", 4, kChords | kHats } };
        case SongShape::brief:
        case SongShape::count: break;
    }
    return { { "Intro", 2, kChords | kHats }, { "Build", 2, kChords | kSnare | kLead }, { "Drop", 8, kAll }, { "Break", 4, kChords | kLead }, { "Drop 2", 8, kAll },
             { "End", 2, kKick | kHats } };
}

std::vector<SongPart> shapeLike (const std::vector<double>& starts, const std::vector<double>& loud, double seconds, double bpm, int beatsPerBar)
{
    std::vector<SongPart> out;
    if (bpm <= 0 || seconds <= 0 || starts.empty() || loud.size() != starts.size()) return out;
    const double bar = 60 / bpm * std::max (1, beatsPerBar);
    double lo = 1e9, hi = -1e9;
    for (double l : loud)
    {
        lo = std::min (lo, l);
        hi = std::max (hi, l);
    }
    int loudParts = 0, quietParts = 0;
    const auto bars = [&] (double s)
    {
        // whole phrases of four
        return juce::jlimit (4, 64, (int) std::lround (s / bar / 4) * 4);
    };
    if (starts.front() > bar * 3) out.push_back ({ "Intro", bars (starts.front()), kKick | kHats | kDrums });
    for (size_t i = 0; i < starts.size() && out.size() < 32; ++i)
    {
        const double to = i + 1 < starts.size() ? starts[i + 1] : seconds;
        if (to - starts[i] < bar * 1.5) continue;
        const double level = hi - lo < 0.02 ? 1 : (loud[i] - lo) / (hi - lo);
        SongPart p;
        p.bars = bars (to - starts[i]);
        const bool first = out.empty(), last = i + 1 == starts.size();
        if (level > 0.75 && ! last)
        {
            p.name = loudParts++ == 0 ? juce::String ("Drop") : "Drop " + juce::String (loudParts);
            p.roles = kAll;
        }
        else if (first)
        {
            p.name = "Intro";
            p.roles = level > 0.4 ? kKick | kHats | kDrums : kChords | kHats;
        }
        else if (last)
        {
            p.name = "Outro";
            p.roles = level > 0.6 ? kAll & ~kLead : kKick | kHats | kDrums;
        }
        else if (level > 0.45)
        {
            p.name = "Groove";
            p.roles = kAll & ~kLead;
        }
        else
        {
            p.name = quietParts++ == 0 ? juce::String ("Breakdown") : "Breakdown " + juce::String (quietParts);
            p.roles = level > 0.2 ? kChords | kLead | kHats : kChords | kLead;
        }
        out.push_back (p);
    }
    return out;
}

SongBuilt buildSong (Project& p, Id pattern, const std::vector<SongPart>& parts)
{
    SongBuilt r;
    if (parts.empty())
    {
        r.problem = "There are no parts to build from";
        return r;
    }
    std::vector<PatternPtr> sources;
    for (auto& x : p.patterns)
    {
        if (pattern != 0 && x->id != pattern) continue;
        bool any = false;
        for (auto& [c, n] : x->notes) any = any || (! n.empty() && p.channel (c) != nullptr);
        if (any && sources.size() < 12) sources.push_back (x);
    }
    if (sources.empty())
    {
        r.problem = "There are no notes yet. Make a beat or an idea first";
        return r;
    }
    std::map<Id, int> roles;
    int have = 0;
    for (auto& s : sources)
        for (auto& [c, n] : s->notes)
            if (! n.empty() && p.channel (c) != nullptr)
            {
                roles[c] = bit (roleOf (p, c));
                have |= roles[c];
            }
    const Tick bar = p.barLength();
    r.from = (p.songLength() + bar - 1) / bar * bar;
    std::vector<Id> lanes;
    {
        // where the pattern is already, or a lane with nothing on it; a new one only when there is neither
        std::set<Id> taken;
        for (auto& s : sources)
        {
            Id lane = 0;
            for (int pass = 0; pass < 2 && lane == 0; ++pass)
                for (auto& l : p.lanes)
                {
                    if (taken.count (l.id) != 0 || l.role != 0) continue;
                    bool mine = false;
                    for (auto& c : l.clips) mine = mine || (c.type == ClipType::pattern && c.pattern == s->id);
                    bool later = false;
                    for (auto& c : l.clips) later = later || c.start + c.length > r.from;
                    if (! later && (pass == 0 ? mine : l.clips.empty()))
                    {
                        lane = l.id;
                        break;
                    }
                }
            if (lane == 0) lane = p.addLane (sources.size() == 1 ? juce::String ("Song") : s->name.substring (0, 40)).id;
            taken.insert (lane);
            lanes.push_back (lane);
        }
    }
    std::map<std::pair<Id, int>, Id> made;
    Tick at = r.from;
    for (auto& part : parts)
    {
        const Tick length = bar * juce::jlimit (1, 128, part.bars);
        // a part none of these sounds belong in has them all: silence is not a part
        const int want = (have & part.roles) != 0 ? part.roles : kAll;
        p.locators.push_back ({ p.newId(), at, part.name });
        for (size_t i = 0; i < sources.size(); ++i)
        {
            const auto& s = sources[i];
            int mine = 0, all = 0;
            for (auto& [c, n] : s->notes)
                if (const auto it = roles.find (c); it != roles.end() && ! n.empty())
                {
                    all |= it->second;
                    if ((it->second & want) != 0) mine |= it->second;
                }
            if (mine == 0) continue;
            Id id = s->id;
            if (mine != all)
            {
                auto& known = made[{ s->id, mine }];
                if (known == 0)
                {
                    auto& x = p.addPattern (s->name + " (" + part.name + ")");
                    x.length = s->length;
                    x.swing = s->swing;
                    x.groove = s->groove;
                    x.grooveTiming = s->grooveTiming;
                    x.grooveVelocity = s->grooveVelocity;
                    x.grooveRandom = s->grooveRandom;
                    for (auto& [c, n] : s->notes)
                        if (const auto it = roles.find (c); it != roles.end() && (it->second & want) != 0) x.notes[c] = n;
                    known = x.id;
                    ++r.patterns;
                }
                id = known;
            }
            auto c = p.makePatternClip (id, at);
            c.length = length;
            p.lane (lanes[i])->clips.push_back (c);
        }
        at += length;
        ++r.parts;
    }
    std::stable_sort (p.locators.begin(), p.locators.end(), [] (auto& a, auto& b) { return a.at < b.at; });
    r.to = at;
    return r;
}
}
