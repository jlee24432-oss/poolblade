#include "Core/Merge.h"
#include <algorithm>
#include <set>
#include <tuple>

namespace lb
{
namespace
{
template <typename T>
void pick (T& out, const T& base, const T& mine, const T& theirs)
{
    out = theirs != base ? theirs : mine;
}

bool same (const std::vector<Point>& a, const std::vector<Point>& b)
{
    return std::equal (a.begin(), a.end(), b.begin(), b.end(), [] (auto& x, auto& y) { return x.at == y.at && x.value == y.value && x.bend == y.bend; });
}
bool same (const std::vector<WarpMarker>& a, const std::vector<WarpMarker>& b)
{
    return std::equal (a.begin(), a.end(), b.begin(), b.end(), [] (auto& x, auto& y) { return x.beat == y.beat && x.seconds == y.seconds; });
}
bool same (const std::vector<Send>& a, const std::vector<Send>& b)
{
    return std::equal (a.begin(), a.end(), b.begin(), b.end(), [] (auto& x, auto& y) { return x.to == y.to && x.gain == y.gain; });
}

template <typename T>
const T* byId (const std::vector<T>& v, Id id)
{
    for (auto& x : v)
        if (x.id == id) return &x;
    return nullptr;
}

// Merges lists of things with ids. The order is theirs where they reordered, otherwise mine.
template <typename T, typename F>
std::vector<T> mergeList (const std::vector<T>& base, const std::vector<T>& mine, const std::vector<T>& theirs, F&& one)
{
    const auto order = [] (const std::vector<T>& v, const std::vector<T>& keep)
    {
        std::vector<Id> ids;
        for (auto& x : v)
            if (byId (keep, x.id) != nullptr) ids.push_back (x.id);
        return ids;
    };
    const bool theyMoved = order (base, theirs) != order (theirs, base);
    const auto& first = theyMoved ? theirs : mine;
    const auto& second = theyMoved ? mine : theirs;
    std::vector<T> out;
    std::set<Id> done;
    const auto add = [&] (Id id)
    {
        if (! done.insert (id).second) return;
        const T *b = byId (base, id), *m = byId (mine, id), *t = byId (theirs, id);
        if (m != nullptr && t != nullptr)
            out.push_back (b != nullptr ? one (*b, *m, *t) : *t);
        else if (b == nullptr)
            out.push_back (m != nullptr ? *m : *t);      // new on one side
        // otherwise it was deleted on one side: gone
    };
    for (auto& x : first) add (x.id);
    for (auto& x : second) add (x.id);
    return out;
}

DeviceModel mergeDevice (const DeviceModel& b, const DeviceModel& m, const DeviceModel& t)
{
    if (m.kind != t.kind || m.plugin != t.plugin) return t.kind != b.kind || t.plugin != b.plugin ? t : m;
    DeviceModel o = m;
    pick (o.bypass, b.bypass, m.bypass, t.bypass);
    pick (o.sidechain, b.sidechain, m.sidechain, t.sidechain);
    pick (o.sample, b.sample, m.sample, t.sample);
    pick (o.cuts, b.cuts, m.cuts, t.cuts);
    pick (o.rack, b.rack, m.rack, t.rack);
    pick (o.chain, b.chain, m.chain, t.chain);
    pick (o.maps, b.maps, m.maps, t.maps);
    pick (o.labels, b.labels, m.labels, t.labels);
    if (b.params.size() == m.params.size() && m.params.size() == t.params.size())
        for (size_t i = 0; i < o.params.size(); ++i) pick (o.params[i], b.params[i], m.params[i], t.params[i]);
    if (t.state && (! b.state || *t.state != *b.state)) o.state = t.state;
    return o;
}

Clip mergeClip (const Clip& b, const Clip& m, const Clip& t)
{
    Clip o = m;
    pick (o.type, b.type, m.type, t.type);
    pick (o.name, b.name, m.name, t.name);
    pick (o.start, b.start, m.start, t.start);
    pick (o.length, b.length, m.length, t.length);
    pick (o.offset, b.offset, m.offset, t.offset);
    pick (o.loopLength, b.loopLength, m.loopLength, t.loopLength);
    pick (o.fadeIn, b.fadeIn, m.fadeIn, t.fadeIn);
    pick (o.fadeOut, b.fadeOut, m.fadeOut, t.fadeOut);
    pick (o.fadeInBend, b.fadeInBend, m.fadeInBend, t.fadeInBend);
    pick (o.fadeOutBend, b.fadeOutBend, m.fadeOutBend, t.fadeOutBend);
    pick (o.mute, b.mute, m.mute, t.mute);
    pick (o.rating, b.rating, m.rating, t.rating);
    pick (o.followA, b.followA, m.followA, t.followA);
    pick (o.followB, b.followB, m.followB, t.followB);
    pick (o.followChance, b.followChance, m.followChance, t.followChance);
    pick (o.followAfter, b.followAfter, m.followAfter, t.followAfter);
    {
        const auto sameEnvelopes = [] (const std::vector<Envelope>& x, const std::vector<Envelope>& y)
        {
            if (x.size() != y.size()) return false;
            for (size_t i = 0; i < x.size(); ++i)
                if (x[i].target != y[i].target || ! same (x[i].points, y[i].points)) return false;
            return true;
        };
        if (! sameEnvelopes (b.envelopes, t.envelopes)) o.envelopes = t.envelopes;
    }
    pick (o.pattern, b.pattern, m.pattern, t.pattern);
    pick (o.target, b.target, m.target, t.target);
    if (! same (b.points, t.points)) o.points = t.points;
    pick (o.audio.file, b.audio.file, m.audio.file, t.audio.file);
    pick (o.audio.warp, b.audio.warp, m.audio.warp, t.audio.warp);
    pick (o.audio.tonal, b.audio.tonal, m.audio.tonal, t.audio.tonal);
    pick (o.audio.complex, b.audio.complex, m.audio.complex, t.audio.complex);
    pick (o.audio.reverse, b.audio.reverse, m.audio.reverse, t.audio.reverse);
    pick (o.audio.gain, b.audio.gain, m.audio.gain, t.audio.gain);
    pick (o.audio.semitones, b.audio.semitones, m.audio.semitones, t.audio.semitones);
    if (! same (b.audio.markers, t.audio.markers)) o.audio.markers = t.audio.markers;
    return o;
}

std::vector<Note> mergeNotes (const std::vector<Note>& b, const std::vector<Note>& m, const std::vector<Note>& t)
{
    if (b == t) return m;
    if (b == m) return t;
    const auto less = [] (const Note& x, const Note& y) { return std::tie (x.start, x.key, x.length, x.velocity, x.deviation, x.chance, x.release) < std::tie (y.start, y.key, y.length, y.velocity, y.deviation, y.chance, y.release); };
    const auto sorted = [&less] (std::vector<Note> v)
    {
        std::sort (v.begin(), v.end(), less);
        return v;
    };
    const auto sb = sorted (b), sm = sorted (m), st = sorted (t);
    const auto has = [&less] (const std::vector<Note>& v, const Note& n) { return std::binary_search (v.begin(), v.end(), n, less); };
    std::vector<Note> out;
    for (auto& n : m)
        if (has (st, n) || ! has (sb, n)) out.push_back (n);
    for (auto& n : t)
        if (! has (sb, n) && ! has (sm, n)) out.push_back (n);
    sortNotes (out);
    return out;
}

PatternPtr mergePattern (const PatternPtr& b, const PatternPtr& m, const PatternPtr& t)
{
    if (b == t || m == t) return m;      // shared and immutable: nothing to compare
    if (b == m) return t;
    auto o = std::make_shared<Pattern> (*m);
    pick (o->name, b->name, m->name, t->name);
    pick (o->colour, b->colour, m->colour, t->colour);
    pick (o->length, b->length, m->length, t->length);
    pick (o->swing, b->swing, m->swing, t->swing);
    pick (o->groove, b->groove, m->groove, t->groove);
    pick (o->grooveTiming, b->grooveTiming, m->grooveTiming, t->grooveTiming);
    pick (o->grooveVelocity, b->grooveVelocity, m->grooveVelocity, t->grooveVelocity);
    pick (o->grooveRandom, b->grooveRandom, m->grooveRandom, t->grooveRandom);
    static const std::vector<Note> none;
    const auto get = [] (const Pattern& p, Id id) -> const std::vector<Note>&
    {
        auto it = p.notes.find (id);
        return it == p.notes.end() ? none : it->second;
    };
    std::set<Id> ids;
    for (auto* p : { b.get(), m.get(), t.get() })
        for (auto& [id, n] : p->notes) ids.insert (id);
    o->notes.clear();
    for (Id id : ids)
        if (auto n = mergeNotes (get (*b, id), get (*m, id), get (*t, id)); ! n.empty()) o->notes[id] = std::move (n);
    return o;
}

Channel mergeChannel (const Channel& x, const Channel& y, const Channel& z)
{
    Channel c = y;
    pick (c.name, x.name, y.name, z.name);
    pick (c.colour, x.colour, y.colour, z.colour);
    pick (c.track, x.track, y.track, z.track);
    pick (c.velocity, x.velocity, y.velocity, z.velocity);
    pick (c.gain, x.gain, y.gain, z.gain);
    pick (c.pan, x.pan, y.pan, z.pan);
    pick (c.mute, x.mute, y.mute, z.mute);
    pick (c.solo, x.solo, y.solo, z.solo);
    pick (c.rootKey, x.rootKey, y.rootKey, z.rootKey);
    pick (c.bendRange, x.bendRange, y.bendRange, z.bendRange);
    pick (c.midiTo, x.midiTo, y.midiTo, z.midiTo);
    if (x.inst.id == y.inst.id && y.inst.id == z.inst.id)
        c.inst = mergeDevice (x.inst, y.inst, z.inst);
    else
        c.inst = z.inst.id != x.inst.id ? z.inst : y.inst;
    return c;
}

MixTrack mergeTrack (const MixTrack& x, const MixTrack& y, const MixTrack& z)
{
    MixTrack c = y;
    pick (c.name, x.name, y.name, z.name);
    pick (c.colour, x.colour, y.colour, z.colour);
    pick (c.gain, x.gain, y.gain, z.gain);
    pick (c.pan, x.pan, y.pan, z.pan);
    pick (c.mute, x.mute, y.mute, z.mute);
    pick (c.solo, x.solo, y.solo, z.solo);
    pick (c.isReturn, x.isReturn, y.isReturn, z.isReturn);
    pick (c.width, x.width, y.width, z.width);
    pick (c.mono, x.mono, y.mono, z.mono);
    pick (c.folded, x.folded, y.folded, z.folded);
    pick (c.frozen, x.frozen, y.frozen, z.frozen);
    pick (c.output, x.output, y.output, z.output);
    if (! same (x.sends, z.sends)) c.sends = z.sends;
    c.fx = mergeList (x.fx, y.fx, z.fx, mergeDevice);
    return c;
}

Lane mergeLane (const Lane& x, const Lane& y, const Lane& z)
{
    Lane c = y;
    pick (c.name, x.name, y.name, z.name);
    pick (c.colour, x.colour, y.colour, z.colour);
    pick (c.track, x.track, y.track, z.track);
    pick (c.input, x.input, y.input, z.input);
    pick (c.monitor, x.monitor, y.monitor, z.monitor);
    pick (c.role, x.role, y.role, z.role);
    pick (c.inputGain, x.inputGain, y.inputGain, z.inputGain);
    pick (c.mute, x.mute, y.mute, z.mute);
    pick (c.solo, x.solo, y.solo, z.solo);
    c.clips = mergeList (x.clips, y.clips, z.clips, mergeClip);
    c.slots.resize (std::max (y.slots.size(), z.slots.size()));
    const auto at = [] (const Lane& l, size_t i) { return i < l.slots.size() ? l.slots[i] : std::optional<Clip>(); };
    const auto id = [] (const std::optional<Clip>& s) { return s ? s->id : 0; };
    for (size_t i = 0; i < c.slots.size(); ++i)
    {
        const auto sx = at (x, i), sy = at (y, i), sz = at (z, i);
        if (sx && sy && sz && sx->id == sy->id && sy->id == sz->id)
            c.slots[i] = mergeClip (*sx, *sy, *sz);
        else
            c.slots[i] = id (sz) != id (sx) ? sz : sy;
    }
    return c;
}

template <typename F>
void eachId (const Project& p, F&& f)
{
    p.forEachDevice ([&] (const DeviceModel& d) { f (d.id); });
    for (auto& x : p.channels) f (x.id);
    for (auto& x : p.tracks) f (x.id);
    for (auto& x : p.patterns) f (x->id);
    for (auto& g : p.grooves) f (g.id);
    for (auto& k : p.modulators) f (k.id);
    for (auto& l : p.lanes)
    {
        f (l.id);
        for (auto& c : l.clips) f (c.id);
        for (auto& s : l.slots)
            if (s) f (s->id);
    }
}
}

Project merge (const Project& b, const Project& m, const Project& t)
{
    Project o = m;
    pick (o.title, b.title, m.title, t.title);
    pick (o.bpm, b.bpm, m.bpm, t.bpm);
    pick (o.beatsPerBar, b.beatsPerBar, m.beatsPerBar, t.beatsPerBar);
    pick (o.loopStart, b.loopStart, m.loopStart, t.loopStart);
    pick (o.loopEnd, b.loopEnd, m.loopEnd, t.loopEnd);
    pick (o.loop, b.loop, m.loop, t.loop);
    pick (o.lyrics, b.lyrics, m.lyrics, t.lyrics);
    pick (o.key, b.key, m.key, t.key);
    pick (o.minor, b.minor, m.minor, t.minor);
    pick (o.punchIn, b.punchIn, m.punchIn, t.punchIn);
    pick (o.punchOut, b.punchOut, m.punchOut, t.punchOut);
    pick (o.launchQuantum, b.launchQuantum, m.launchQuantum, t.launchQuantum);
    pick (o.scenes, b.scenes, m.scenes, t.scenes);
    o.locators = mergeList (b.locators, m.locators, t.locators,
                            [] (const Locator& x, const Locator& y, const Locator& z)
                            {
                                Locator l = y;
                                pick (l.at, x.at, y.at, z.at);
                                pick (l.name, x.name, y.name, z.name);
                                return l;
                            });
    o.grooves = mergeList (b.grooves, m.grooves, t.grooves,
                           [] (const Groove& x, const Groove& y, const Groove& z)
                           {
                               Groove g = y;
                               pick (g, x, y, z);
                               return g;
                           });
    o.modulators = mergeList (b.modulators, m.modulators, t.modulators,
                              [] (const Modulator& x, const Modulator& y, const Modulator& z)
                              {
                                  Modulator k = y;
                                  pick (k, x, y, z);
                                  return k;
                              });
    o.channels = mergeList (b.channels, m.channels, t.channels, mergeChannel);
    o.tracks = mergeList (b.tracks, m.tracks, t.tracks, mergeTrack);
    o.lanes = mergeList (b.lanes, m.lanes, t.lanes, mergeLane);

    struct Held
    {
        Id id;
        PatternPtr p;
    };
    const auto hold = [] (const Project& p)
    {
        std::vector<Held> v;
        v.reserve (p.patterns.size());
        for (auto& x : p.patterns) v.push_back ({ x->id, x });
        return v;
    };
    o.patterns.clear();
    for (auto& h : mergeList (hold (b), hold (m), hold (t), [] (auto& x, auto& y, auto& z) { return Held { y.id, mergePattern (x.p, y.p, z.p) }; })) o.patterns.push_back (h.p);
    // knob bindings belong to each person's own hardware, so mine stay; new ids stay in my own range
    validate (o);
    return o;
}

Id firstFreeRange (const Project& p)
{
    Id top = p.nextId;
    eachId (p, [&top] (Id id) { top = std::max (top, id); });
    return (top / kIdRange + 1) * kIdRange;
}

void useIdRange (Project& p, Id start)
{
    p.idBase = start;
    p.nextId = std::max<Id> (2, start);
    eachId (p, [&] (Id id)
            {
                if (start == 0 || (id >= start && id < start + kIdRange)) p.nextId = std::max (p.nextId, id + 1);
            });
}
}
