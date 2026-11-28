#include "Core/ProjectIO.h"
#include <array>
#include <functional>

namespace lb
{
namespace
{
using juce::String;
using juce::var;
constexpr int kMaxDepth = 24;
constexpr juce::int64 kMaxFileSize = 512LL * 1024 * 1024;

juce::uint32 crc32 (const void* data, size_t n)
{
    static const auto table = []
    {
        std::array<juce::uint32, 256> t {};
        for (juce::uint32 i = 0; i < 256; ++i)
        {
            auto c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1u) != 0 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    juce::uint32 c = 0xffffffffu;
    auto* p = static_cast<const juce::uint8*> (data);
    for (size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

// ---------------------------------------------------------------- writing
struct Obj
{
    juce::DynamicObject::Ptr o { new juce::DynamicObject() };
    template <typename T>
    Obj& set (const char* k, const T& v)
    {
        if constexpr (std::is_same_v<T, Id>)
            o->setProperty (k, (int) v);
        else if constexpr (std::is_same_v<T, float>)
            o->setProperty (k, (double) v);
        else if constexpr (std::is_same_v<T, Obj>)
            o->setProperty (k, var (v));
        else
            o->setProperty (k, var (v));
        return *this;
    }
    operator var() const { return var (o.get()); }
};

template <typename V, typename F>
var list (const V& v, F&& f)
{
    juce::Array<var> a;
    a.ensureStorageAllocated ((int) v.size());
    for (auto& x : v) a.add (f (x));
    return a;
}

struct Paths
{
    juce::File base;
    String write (const String& p) const
    {
        if (base == juce::File() || ! juce::File::isAbsolutePath (p)) return p;
        const juce::File f (p);
        return f.isAChildOf (base) ? f.getRelativePathFrom (base).replaceCharacter ('\\', '/') : p;
    }
    String read (const String& p) const
    {
        if (p.isEmpty() || juce::File::isAbsolutePath (p) || base == juce::File()) return p;
        // a relative path may not climb out of the project folder
        const auto f = base.getChildFile (p);
        return f.isAChildOf (base) ? f.getFullPathName() : String();
    }
};

var write (const Target& t)
{
    return Obj().set ("kind", (int) t.kind).set ("id", t.id).set ("param", t.param);
}

var write (const Groove& g)
{
    Obj o;
    if (g.id != 0) o.set ("id", g.id);
    juce::Array<var> steps;
    for (auto& s : g.steps) steps.add (juce::Array<var> { (double) s.shift, (double) s.velocity });
    return o.set ("name", g.name).set ("perBeat", g.perBeat).set ("steps", var (steps));
}

var writeFrozen (const Frozen& z, const Paths& paths)
{
    if (! z.on()) return {};
    juce::Array<var> m;
    for (auto& k : z.markers)
    {
        m.add (k.beat);
        m.add (k.seconds);
    }
    return Obj().set ("file", paths.write (z.file)).set ("length", z.length).set ("markers", var (m));
}

var write (const DeviceModel& d, const Paths& paths)
{
    Obj o;
    o.set ("id", d.id).set ("kind", kindInfo (d.kind).id);
    if (d.bypass) o.set ("bypass", true);
    if (d.sidechain != 0) o.set ("sidechain", d.sidechain);
    if (d.sample.isNotEmpty()) o.set ("sample", paths.write (d.sample));
    if (! d.cuts.empty())
    {
        juce::Array<var> cuts;
        for (double t : d.cuts) cuts.add (t);
        o.set ("cuts", var (cuts));
    }
    if (d.rack != 0) o.set ("rack", d.rack).set ("chain", d.chain);
    if (! d.maps.empty())
        o.set ("maps", list (d.maps, [] (auto& m) { return var (juce::Array<var> { m.macro, (juce::int64) m.device, m.param, (double) m.from, (double) m.to }); }));
    if (! d.labels.empty()) o.set ("labels", list (d.labels, [] (auto& s) { return var (s); }));
    if (d.kind == DeviceKind::plugin)
    {
        o.set ("plugin", Obj()
                             .set ("identifier", d.plugin.identifier)
                             .set ("name", d.plugin.name)
                             .set ("vendor", d.plugin.vendor)
                             .set ("file", d.plugin.file)
                             .set ("uid", d.plugin.uid)
                             .set ("instrument", d.plugin.instrument));
        if (d.state && ! d.state->isEmpty()) o.set ("state", juce::Base64::toBase64 (d.state->getData(), d.state->getSize()));
    }
    else
    {
        Obj p;
        auto& info = kindInfo (d.kind).params;
        for (size_t i = 0; i < info.size() && i < d.params.size(); ++i) p.set (info[i].id, (double) d.params[i]);
        o.set ("params", p);
    }
    return o;
}

var write (const Clip& c, const Paths& paths)
{
    Obj o;
    o.set ("id", c.id).set ("type", (int) c.type).set ("name", c.name).set ("start", c.start).set ("length", c.length);
    if (c.offset != 0) o.set ("offset", c.offset);
    if (c.loopLength != 0) o.set ("loop", c.loopLength);
    if (c.fadeIn != 0) o.set ("fadeIn", c.fadeIn);
    if (c.fadeOut != 0) o.set ("fadeOut", c.fadeOut);
    if (c.fadeInBend != 0) o.set ("fadeInBend", c.fadeInBend);
    if (c.fadeOutBend != 0) o.set ("fadeOutBend", c.fadeOutBend);
    if (c.mute) o.set ("mute", true);
    if (c.rating != 0) o.set ("rating", c.rating);
    if (c.followA != Follow::none || c.followB != Follow::none)
        o.set ("follow", var (juce::Array<var> { (int) c.followA, (int) c.followB, (double) c.followChance, c.followAfter }));
    if (! c.envelopes.empty())
        o.set ("envelopes", list (c.envelopes,
                                  [] (auto& e)
                                  {
                                      return var (Obj()
                                                      .set ("target", write (e.target))
                                                      .set ("points", list (e.points, [] (auto& p) { return var (juce::Array<var> { p.at, (double) p.value, (double) p.bend }); })));
                                  }));
    switch (c.type)
    {
        case ClipType::pattern: o.set ("pattern", c.pattern); break;
        case ClipType::audio:
        {
            auto& a = c.audio;
            o.set ("audio", Obj()
                                .set ("file", paths.write (a.file))
                                .set ("warp", a.warp)
                                .set ("tonal", a.tonal)
                                .set ("complex", a.complex)
                                .set ("reverse", a.reverse)
                                .set ("gain", a.gain)
                                .set ("semitones", a.semitones)
                                .set ("markers", list (a.markers, [] (auto& m) { return var (juce::Array<var> { m.beat, m.seconds }); })));
            break;
        }
        case ClipType::automation:
            o.set ("target", write (c.target));
            o.set ("points", list (c.points, [] (auto& p) { return var (juce::Array<var> { p.at, (double) p.value, (double) p.bend }); }));
            break;
    }
    return o;
}

// ---------------------------------------------------------------- reading
struct In
{
    const var& v;
    var get (const char* k) const { return v.getDynamicObject() != nullptr ? v[k] : var(); }
    bool has (const char* k) const { return v.getDynamicObject() != nullptr && v.hasProperty (k); }
    static bool number (const var& x) { return x.isInt() || x.isInt64() || x.isDouble() || x.isBool(); }
    static double toDouble (const var& x, double def)
    {
        const double d = number (x) ? (double) x : def;
        return std::isfinite (d) ? d : def;
    }
    static Tick toTick (const var& x, Tick def)
    {
        if (x.isInt() || x.isInt64()) return (juce::int64) x;
        return (Tick) juce::jlimit (-1e15, 1e15, toDouble (x, (double) def));
    }
    double num (const char* k, double def) const { return toDouble (get (k), def); }
    float flt (const char* k, float def) const { return (float) num (k, def); }
    Tick tick (const char* k, Tick def) const { return toTick (get (k), def); }
    int integer (const char* k, int def) const { return (int) juce::jlimit<Tick> (-0x7fffffff, 0x7fffffff, tick (k, def)); }
    Id id (const char* k) const { return (Id) juce::jlimit<Tick> (0, 0x7fffffff, tick (k, 0)); }
    bool flag (const char* k, bool def = false) const
    {
        const auto x = get (k);
        return number (x) ? (bool) x : def;
    }
    String str (const char* k) const
    {
        const auto x = get (k);
        return x.isString() ? x.toString() : String();
    }
    template <typename F>
    void each (const char* k, F&& f) const
    {
        const auto held = get (k);
        if (auto* a = held.getArray())
            for (auto& x : *a) f (In { x });
    }
};

Target readTarget (const In& in)
{
    Target t;
    t.kind = (Target::Kind) juce::jlimit (0, (int) Target::Kind::clipGain, in.integer ("kind", 0));
    t.id = in.id ("id");
    t.param = in.integer ("param", 0);
    return t;
}

Groove readGroove (const In& in)
{
    Groove g;
    g.id = in.id ("id");
    g.name = in.str ("name");
    g.perBeat = in.integer ("perBeat", 4);
    in.each ("steps",
             [&] (const In& s)
             {
                 if (g.steps.size() < 1000 && s.v.size() >= 2) g.steps.push_back ({ (float) In::toDouble (s.v[0], 0), (float) In::toDouble (s.v[1], 1) });
             });
    return g;
}

DeviceModel readDevice (const In& in, const Paths& paths, juce::StringArray& warnings)
{
    DeviceModel d;
    d.id = in.id ("id");
    const auto kind = in.str ("kind");
    bool known = false;
    for (auto& k : allKinds())
        if (kind == k.id)
        {
            d.kind = k.kind;
            known = true;
        }
    if (! known) warnings.add ("Unknown device \"" + kind.substring (0, 40) + "\" was left empty");
    d.bypass = in.flag ("bypass");
    d.sidechain = in.id ("sidechain");
    d.sample = paths.read (in.str ("sample"));
    in.each ("cuts",
             [&] (const In& t)
             {
                 if (d.cuts.size() < 200) d.cuts.push_back (In::toDouble (t.v, -1));
             });
    d.rack = in.id ("rack");
    d.chain = in.integer ("chain", 0);
    in.each ("maps",
             [&] (const In& m)
             {
                 if (d.maps.size() < 200 && m.v.size() >= 5)
                     d.maps.push_back ({ (int) In::toDouble (m.v[0], 0), (Id) juce::jlimit<Tick> (0, 0x7fffffff, In::toTick (m.v[1], 0)), (int) In::toDouble (m.v[2], 0),
                                         (float) In::toDouble (m.v[3], 0), (float) In::toDouble (m.v[4], 1) });
             });
    in.each ("labels",
             [&] (const In& s)
             {
                 if (d.labels.size() < 16) d.labels.push_back (s.v.isString() ? s.v.toString() : String());
             });
    if (d.kind == DeviceKind::plugin)
    {
        const auto held = in.get ("plugin");
        const In p { held };
        d.plugin = { p.str ("identifier"), p.str ("name"), p.str ("vendor"), p.str ("file"), p.integer ("uid", 0), p.flag ("instrument") };
        const auto state = in.str ("state");
        if (state.isNotEmpty())
        {
            juce::MemoryOutputStream out;
            if (juce::Base64::convertFromBase64 (out, state))
                d.state = std::make_shared<juce::MemoryBlock> (out.getMemoryBlock());
            else
                warnings.add ("The saved settings of " + d.plugin.name + " were damaged");
        }
    }
    else
    {
        const auto held = in.get ("params");
        const In p { held };
        for (auto& i : kindInfo (d.kind).params) d.params.push_back (p.flt (i.id, i.def));
    }
    return d;
}

Clip readClip (const In& in, const Paths& paths)
{
    Clip c;
    c.id = in.id ("id");
    c.type = (ClipType) juce::jlimit (0, 2, in.integer ("type", 0));
    c.name = in.str ("name");
    c.start = in.tick ("start", 0);
    c.length = in.tick ("length", kPpq * 4);
    c.offset = in.tick ("offset", 0);
    c.loopLength = in.tick ("loop", 0);
    c.fadeIn = in.tick ("fadeIn", 0);
    c.fadeOut = in.tick ("fadeOut", 0);
    c.fadeInBend = in.flt ("fadeInBend", 0);
    c.fadeOutBend = in.flt ("fadeOutBend", 0);
    c.rating = (int) in.num ("rating", 0);
    c.mute = in.flag ("mute");
    c.pattern = in.id ("pattern");
    if (const auto f = in.get ("follow"); f.size() >= 4)
    {
        c.followA = (Follow) juce::jlimit (0, (int) Follow::stop, (int) In::toDouble (f[0], 0));
        c.followB = (Follow) juce::jlimit (0, (int) Follow::stop, (int) In::toDouble (f[1], 0));
        c.followChance = (float) In::toDouble (f[2], 1);
        c.followAfter = In::toTick (f[3], 0);
    }
    in.each ("envelopes",
             [&] (const In& e)
             {
                 if (c.envelopes.size() >= 64) return;
                 Envelope env;
                 const auto held = e.get ("target");
                 env.target = readTarget ({ held });
                 e.each ("points",
                         [&] (const In& p)
                         {
                             if (p.v.size() >= 2 && env.points.size() < 10000)
                                 env.points.push_back ({ In::toTick (p.v[0], 0), (float) In::toDouble (p.v[1], 0.5), p.v.size() > 2 ? (float) In::toDouble (p.v[2], 0) : 0.0f });
                         });
                 c.envelopes.push_back (std::move (env));
             });
    if (c.type == ClipType::audio)
    {
        const auto held = in.get ("audio");
        const In a { held };
        c.audio.file = paths.read (a.str ("file"));
        c.audio.warp = a.flag ("warp", true);
        c.audio.tonal = a.flag ("tonal");
        c.audio.complex = a.flag ("complex");
        c.audio.reverse = a.flag ("reverse");
        c.audio.gain = a.flt ("gain", 1);
        c.audio.semitones = a.flt ("semitones", 0);
        a.each ("markers",
                [&] (const In& m)
                {
                    if (m.v.size() >= 2) c.audio.markers.push_back ({ In::toDouble (m.v[0], 0), In::toDouble (m.v[1], 0) });
                });
    }
    if (c.type == ClipType::automation)
    {
        const auto held = in.get ("target");
        c.target = readTarget ({ held });
        in.each ("points",
                 [&] (const In& p)
                 {
                     if (p.v.size() >= 2)
                         c.points.push_back ({ In::toTick (p.v[0], 0), (float) In::toDouble (p.v[1], 0.5), p.v.size() > 2 ? (float) In::toDouble (p.v[2], 0) : 0.0f });
                 });
    }
    return c;
}

// JUCE's parser is recursive, so a hostile file could exhaust the stack.
bool tooDeep (const char* s, size_t n)
{
    int depth = 0;
    bool quoted = false;
    for (size_t i = 0; i < n; ++i)
    {
        const char c = s[i];
        if (quoted)
        {
            if (c == '\\')
                ++i;
            else if (c == '"')
                quoted = false;
        }
        else if (c == '"')
            quoted = true;
        else if (c == '{' || c == '[')
        {
            if (++depth > kMaxDepth) return true;
        }
        else if (c == '}' || c == ']')
            --depth;
    }
    return false;
}
}

String toText (const Project& p, const juce::File& base)
{
    const Paths paths { base };
    Obj root;
    root.set ("title", p.title).set ("bpm", p.bpm).set ("beatsPerBar", p.beatsPerBar).set ("loopStart", p.loopStart).set ("loopEnd", p.loopEnd);
    root.set ("loop", p.loop).set ("launchQuantum", p.launchQuantum).set ("nextId", p.nextId);
    root.set ("scenes", list (p.scenes, [] (auto& s) { return var (s); }));
    if (! p.modulators.empty())
        root.set ("modulators", list (p.modulators,
                                      [] (auto& m) -> var
                                      {
                                          juce::Array<var> steps;
                                          for (float v : m.steps) steps.add ((double) v);
                                          return Obj()
                                              .set ("id", m.id)
                                              .set ("name", m.name)
                                              .set ("kind", (int) m.kind)
                                              .set ("on", m.on)
                                              .set ("sync", m.sync)
                                              .set ("bipolar", m.bipolar)
                                              .set ("rate", m.rate)
                                              .set ("shape", m.shape)
                                              .set ("hz", m.hz)
                                              .set ("phase", m.phase)
                                              .set ("smooth", m.smooth)
                                              .set ("attack", m.attack)
                                              .set ("release", m.release)
                                              .set ("source", m.source)
                                              .set ("steps", var (steps))
                                              .set ("routes", list (m.routes, [] (auto& r) -> var
                                                                    { return Obj().set ("target", write (r.target)).set ("amount", r.amount).set ("base", r.base); }));
                                      }));
    if (p.lyrics.isNotEmpty()) root.set ("lyrics", p.lyrics);
    if (p.key >= 0) root.set ("key", p.key).set ("minor", p.minor ? 1 : 0);
    if (p.punchIn) root.set ("punchIn", true);
    if (p.punchOut) root.set ("punchOut", true);
    if (! p.grooves.empty()) root.set ("grooves", list (p.grooves, [] (auto& g) -> var { return write (g); }));
    if (! p.locators.empty()) root.set ("locators", list (p.locators, [] (auto& l) -> var { return Obj().set ("id", l.id).set ("at", l.at).set ("name", l.name); }));
    root.set ("channels", list (p.channels,
                                [&] (auto& c) -> var
                                {
                                    auto o = Obj();
                                    if (const auto& v = c.velocity; ! (v == VelocityShape()))
                                        o.set ("velocity", var (juce::Array<var> { (int) v.on, v.mode, (double) v.drive, (double) v.compand, (double) v.outHigh, (double) v.outLow,
                                                                                   (double) v.lowest, (double) v.range, (double) v.random }));
                                    return o.set ("id", c.id)
                                        .set ("name", c.name)
                                        .set ("colour", (juce::int64) c.colour)
                                        .set ("device", write (c.inst, paths))
                                        .set ("track", c.track)
                                        .set ("gain", c.gain)
                                        .set ("pan", c.pan)
                                        .set ("mute", c.mute)
                                        .set ("solo", c.solo)
                                        .set ("root", c.rootKey)
                                        .set ("bendRange", c.bendRange)
                                        .set ("midiTo", c.midiTo);
                                }));
    root.set ("tracks", list (p.tracks,
                              [&] (auto& t) -> var
                              {
                                  return Obj()
                                      .set ("id", t.id)
                                      .set ("name", t.name)
                                      .set ("colour", (juce::int64) t.colour)
                                      .set ("gain", t.gain)
                                      .set ("pan", t.pan)
                                      .set ("mute", t.mute)
                                      .set ("solo", t.solo)
                                      .set ("return", t.isReturn)
                                      .set ("width", (double) t.width)
                                      .set ("mono", t.mono)
                                      .set ("folded", t.folded)
                                      .set ("frozen", writeFrozen (t.frozen, paths))
                                      .set ("output", t.output)
                                      .set ("fx", list (t.fx, [&] (auto& d) { return write (d, paths); }))
                                      .set ("sends", list (t.sends, [] (auto& s) -> var { return Obj().set ("to", s.to).set ("gain", s.gain); }));
                              }));
    root.set ("patterns", list (p.patterns,
                                [] (auto& pat) -> var
                                {
                                    juce::Array<var> parts;
                                    for (auto& [ch, notes] : pat->notes)
                                        if (! notes.empty())
                                            parts.add (Obj()
                                                           .set ("channel", ch)
                                                           .set ("notes", list (notes,
                                                                                [] (auto& n)
                                                                                {
                                                                                    juce::Array<var> v { n.start, n.length, n.key, (double) n.velocity };
                                                                                    const bool more = n.pan != 0 || n.slide != 0;
                                                                                    if (more || n.deviation != 0 || n.chance != 1 || n.release != 0.5f)
                                                                                        for (float x : { n.deviation, n.chance, n.release }) v.add ((double) x);
                                                                                    if (more)
                                                                                        for (float x : { n.pan, n.slide }) v.add ((double) x);
                                                                                    return var (v);
                                                                                })));
                                    auto o = Obj()
                                                 .set ("id", pat->id)
                                                 .set ("name", pat->name)
                                                 .set ("colour", (juce::int64) pat->colour)
                                                 .set ("length", pat->length)
                                                 .set ("swing", pat->swing)
                                                 .set ("parts", parts);
                                    if (! pat->groove.steps.empty()) o.set ("groove", write (pat->groove));
                                    if (pat->grooveTiming != 1) o.set ("grooveTiming", pat->grooveTiming);
                                    if (pat->grooveVelocity != 0.5f) o.set ("grooveVelocity", pat->grooveVelocity);
                                    if (pat->grooveRandom != 0) o.set ("grooveRandom", pat->grooveRandom);
                                    return o;
                                }));
    root.set ("lanes", list (p.lanes,
                             [&] (auto& l) -> var
                             {
                                 return Obj()
                                     .set ("id", l.id)
                                     .set ("name", l.name)
                                     .set ("colour", (juce::int64) l.colour)
                                     .set ("track", l.track)
                                     .set ("input", l.input)
                                     .set ("monitor", l.monitor)
                                     .set ("role", l.role)
                                     .set ("inputGain", l.inputGain)
                                     .set ("mute", l.mute)
                                     .set ("solo", l.solo)
                                     .set ("clips", list (l.clips, [&] (auto& c) { return write (c, paths); }))
                                     .set ("slots", list (l.slots, [&] (auto& s) { return s ? write (*s, paths) : var(); }));
                             }));
    root.set ("bindings", list (p.bindings, [] (auto& b) -> var { return Obj().set ("cc", b.cc).set ("target", write (b.target)); }));
    {
        // where the plug-in windows were, and which were pinned
        juce::Array<var> places;
        for (auto& [id, e] : p.editors)
            if (e.placed || e.pinned) places.add (Obj().set ("id", id).set ("x", e.x).set ("y", e.y).set ("placed", e.placed).set ("pinned", e.pinned));
        if (! places.isEmpty()) root.set ("editors", places);
    }
    if (! p.layout.empty())
        root.set ("layout", list (p.layout, [] (auto& w) -> var { return Obj().set ("what", w.what).set ("page", w.page).set ("x", w.x).set ("y", w.y).set ("w", w.w).set ("h", w.h); }));

    const String json = juce::JSON::toString (var (root), true, 15);
    const auto utf8 = json.toUTF8();
    const size_t n = utf8.sizeInBytes() - 1;
    return "LOOPBLADE " + String (kFileVersion) + " " + String ((juce::int64) n) + " " + String::toHexString ((int) crc32 (utf8.getAddress(), n)) + "\n" + json;
}

// ---------------------------------------------------------------- older files
const std::vector<Migration>& migrations()
{
    // none yet: version 1 is the first. Add the step from 1 to 2 here when the format first changes.
    static const std::vector<Migration> steps;
    jassert ((int) steps.size() == kFileVersion - 1);
    return steps;
}

juce::Result migrate (var& root, int from, juce::StringArray& notes, const std::vector<Migration>& steps)
{
    const int newest = (int) steps.size() + 1;
    if (from < 1) return juce::Result::fail ("The file's header is damaged.");
    if (from > newest) return juce::Result::fail ("This project was made by a newer version of Loopblade.");
    for (int v = from; v < newest; ++v)
    {
        juce::StringArray said;
        steps[(size_t) v - 1] (root, said);
        if (root.getDynamicObject() == nullptr) return juce::Result::fail ("The file could not be brought up to date from version " + String (v) + ".");
        for (auto& s : said) notes.add ("Version " + String (v) + " to " + String (v + 1) + ": " + s);
    }
    return juce::Result::ok();
}

bool parseSafely (const juce::MemoryBlock& b, var& v)
{
    const auto* s = static_cast<const char*> (b.getData());
    const auto n = b.getSize();
    if (n == 0 || n > (size_t) kMaxFileSize || memchr (s, 0, n) != nullptr || ! juce::CharPointer_UTF8::isValidString (s, (int) n) || tooDeep (s, n)) return false;
    return juce::JSON::parse (String::fromUTF8 (s, (int) n), v).wasOk();
}

LoadResult fromText (const juce::MemoryBlock& raw, const juce::File& base)
{
    LoadResult r;
    auto fail = [&r] (const String& why)
    {
        r.ok = false;
        r.error = why;
        return r;
    };
    auto* data = static_cast<const char*> (raw.getData());
    const size_t size = raw.getSize();
    const void* nl = size > 0 ? memchr (data, '\n', std::min<size_t> (size, 200)) : nullptr;
    if (nl == nullptr || size < 10 || memcmp (data, "LOOPBLADE ", 10) != 0) return fail ("This is not a Loopblade project.");
    const size_t head = (size_t) (static_cast<const char*> (nl) - data) + 1;
    if (! juce::CharPointer_UTF8::isValidString (data, (int) head)) return fail ("The file's header is damaged.");
    const auto words = juce::StringArray::fromTokens (String::fromUTF8 (data, (int) head - 1).trim(), " ", "");
    if (words.size() < 4) return fail ("The file's header is damaged.");
    if (words[1].getIntValue() > kFileVersion) return fail ("This project was made by a newer version of Loopblade.");
    if (words[1].getIntValue() < 1) return fail ("The file's header is damaged.");
    const size_t n = size - head;
    if ((juce::int64) n > kMaxFileSize) return fail ("The file is too large.");
    if (words[2].getLargeIntValue() != (juce::int64) n) r.warnings.add ("The file is not the length it should be");
    if ((juce::uint32) words[3].getHexValue32() != crc32 (data + head, n)) r.warnings.add ("The checksum does not match: the file was damaged or edited");
    if (memchr (data + head, 0, n) != nullptr || ! juce::CharPointer_UTF8::isValidString (data + head, (int) n)) return fail ("The file is damaged: it contains invalid text.");
    if (tooDeep (data + head, n)) return fail ("The file is damaged: it is nested too deeply.");

    var v;
    const auto parsed = juce::JSON::parse (String::fromUTF8 (data + head, (int) n), v);
    if (parsed.failed() || v.getDynamicObject() == nullptr)
        return fail ("The file is damaged and cannot be read" + (parsed.failed() ? ": " + parsed.getErrorMessage().substring (0, 120) : String (".")));
    // an older file is brought up to date before anything is read from it
    if (const auto up = migrate (v, words[1].getIntValue(), r.upgraded); up.failed()) return fail (up.getErrorMessage());

    const Paths paths { base };
    const In in { v };
    auto& p = r.project;
    p.title = in.str ("title");
    p.bpm = in.num ("bpm", 120);
    p.beatsPerBar = in.integer ("beatsPerBar", 4);
    p.loopStart = in.tick ("loopStart", 0);
    p.loopEnd = in.tick ("loopEnd", kPpq * 16);
    p.loop = in.flag ("loop");
    p.launchQuantum = in.tick ("launchQuantum", kPpq * 4);
    p.nextId = in.id ("nextId");
    in.each ("scenes", [&] (const In& s) { p.scenes.push_back (s.v.toString().substring (0, 200)); });
    in.each ("locators", [&] (const In& l) { p.locators.push_back ({ l.id ("id"), l.tick ("at", 0), l.str ("name") }); });
    in.each ("modulators",
             [&] (const In& m)
             {
                 Modulator x;
                 x.id = m.id ("id");
                 x.name = m.str ("name");
                 x.kind = (Modulator::Kind) juce::jlimit (0, 3, m.integer ("kind", 0));
                 x.on = m.flag ("on", true);
                 x.sync = m.flag ("sync", true);
                 x.bipolar = m.flag ("bipolar", true);
                 x.rate = m.integer ("rate", 7);
                 x.shape = m.integer ("shape", 0);
                 x.hz = m.flt ("hz", 1);
                 x.phase = m.flt ("phase", 0);
                 x.smooth = m.flt ("smooth", 0);
                 x.attack = m.flt ("attack", 5);
                 x.release = m.flt ("release", 120);
                 x.source = m.id ("source");
                 m.each ("steps",
                         [&] (const In& v)
                         {
                             if (x.steps.size() < 200) x.steps.push_back ((float) In::toDouble (v.v, 0.5));
                         });
                 m.each ("routes",
                         [&] (const In& r)
                         {
                             const auto t = r.get ("target");
                             if (x.routes.size() < 200) x.routes.push_back ({ readTarget ({ t }), r.flt ("amount", 0), r.flt ("base", 0.5f) });
                         });
                 p.modulators.push_back (std::move (x));
             });
    p.lyrics = in.str ("lyrics");
    p.key = in.integer ("key", -1);
    p.minor = in.integer ("minor", 1) != 0;
    p.punchIn = in.flag ("punchIn");
    p.punchOut = in.flag ("punchOut");
    in.each ("grooves", [&] (const In& g) { p.grooves.push_back (readGroove (g)); });
    in.each ("channels",
             [&] (const In& c)
             {
                 Channel ch;
                 ch.id = c.id ("id");
                 ch.name = c.str ("name");
                 ch.colour = (juce::uint32) c.tick ("colour", 0xff888888);
                 const auto dev = c.get ("device");
                 ch.inst = readDevice ({ dev }, paths, r.warnings);
                 ch.track = c.id ("track");
                 if (const auto held = c.get ("velocity"); held.size() >= 9)
                 {
                     const auto f = [&] (int i) { return (float) In::toDouble (held[i], 0); };
                     ch.velocity = { f (0) > 0.5f, (int) juce::jlimit (0.0f, 2.0f, f (1)), f (2), f (3), f (4), f (5), f (6), f (7), f (8) };
                 }
                 ch.gain = c.flt ("gain", 0.8f);
                 ch.pan = c.flt ("pan", 0);
                 ch.mute = c.flag ("mute");
                 ch.solo = c.flag ("solo");
                 ch.rootKey = c.integer ("root", 60);
                 ch.bendRange = c.integer ("bendRange", 2);
                 ch.midiTo = c.id ("midiTo");
                 p.channels.push_back (std::move (ch));
             });
    in.each ("tracks",
             [&] (const In& t)
             {
                 MixTrack tr;
                 tr.id = t.id ("id");
                 tr.name = t.str ("name");
                 tr.colour = (juce::uint32) t.tick ("colour", 0xff888888);
                 tr.gain = t.flt ("gain", 1);
                 tr.pan = t.flt ("pan", 0);
                 tr.mute = t.flag ("mute");
                 tr.solo = t.flag ("solo");
                 tr.isReturn = t.flag ("return");
                 tr.width = t.flt ("width", 1);
                 tr.mono = t.flag ("mono");
                 tr.folded = t.flag ("folded");
                 if (const auto held = t.get ("frozen"); held.isObject())
                 {
                     const In z { held };
                     tr.frozen.file = paths.read (z.str ("file"));
                     tr.frozen.length = z.tick ("length", 0);
                     std::vector<double> v;
                     z.each ("markers",
                             [&] (const In& m)
                             {
                                 if (v.size() < 40000) v.push_back (In::toDouble (m.v, -1));
                             });
                     for (size_t k = 0; k + 1 < v.size(); k += 2) tr.frozen.markers.push_back ({ v[k], v[k + 1] });
                 }
                 tr.output = t.id ("output");
                 t.each ("fx", [&] (const In& d) { tr.fx.push_back (readDevice (d, paths, r.warnings)); });
                 t.each ("sends", [&] (const In& s) { tr.sends.push_back ({ s.id ("to"), s.flt ("gain", 0) }); });
                 p.tracks.push_back (std::move (tr));
             });
    in.each ("patterns",
             [&] (const In& x)
             {
                 auto pat = std::make_shared<Pattern>();
                 pat->id = x.id ("id");
                 pat->name = x.str ("name");
                 pat->colour = (juce::uint32) x.tick ("colour", 0xff888888);
                 pat->length = x.tick ("length", kPpq * 4);
                 pat->swing = x.flt ("swing", 0);
                 if (const auto g = x.get ("groove"); g.isObject()) pat->groove = readGroove (In { g });
                 pat->grooveTiming = x.flt ("grooveTiming", 1);
                 pat->grooveVelocity = x.flt ("grooveVelocity", 0.5f);
                 pat->grooveRandom = x.flt ("grooveRandom", 0);
                 x.each ("parts",
                         [&] (const In& part)
                         {
                             auto& notes = pat->notes[part.id ("channel")];
                             part.each ("notes",
                                        [&] (const In& nn)
                                        {
                                            if (nn.v.size() >= 4)
                                                notes.push_back ({ In::toTick (nn.v[0], 0), In::toTick (nn.v[1], kStep),
                                                                   (int) juce::jlimit<Tick> (0, 127, In::toTick (nn.v[2], 60)), (float) In::toDouble (nn.v[3], 0.8) });
                                            if (nn.v.size() >= 7)
                                            {
                                                notes.back().deviation = (float) In::toDouble (nn.v[4], 0);
                                                notes.back().chance = (float) In::toDouble (nn.v[5], 1);
                                                notes.back().release = (float) In::toDouble (nn.v[6], 0.5);
                                            }
                                            if (nn.v.size() >= 9)
                                            {
                                                notes.back().pan = (float) In::toDouble (nn.v[7], 0);
                                                notes.back().slide = (float) In::toDouble (nn.v[8], 0);
                                            }
                                        });
                             sortNotes (notes);
                         });
                 p.patterns.push_back (std::move (pat));
             });
    in.each ("lanes",
             [&] (const In& x)
             {
                 Lane l;
                 l.id = x.id ("id");
                 l.name = x.str ("name");
                 l.colour = (juce::uint32) x.tick ("colour", 0xff888888);
                 l.track = x.id ("track");
                 l.input = x.integer ("input", 0);
                 l.monitor = x.integer ("monitor", 0);
                 l.role = x.integer ("role", 0);
                 l.inputGain = x.flt ("inputGain", 0);
                 l.mute = x.flag ("mute");
                 l.solo = x.flag ("solo");
                 x.each ("clips", [&] (const In& c) { l.clips.push_back (readClip (c, paths)); });
                 x.each ("slots",
                         [&] (const In& c)
                         {
                             if (c.v.getDynamicObject() != nullptr)
                                 l.slots.emplace_back (readClip (c, paths));
                             else
                                 l.slots.emplace_back();
                         });
                 p.lanes.push_back (std::move (l));
             });
    in.each ("bindings",
             [&] (const In& b)
             {
                 const auto t = b.get ("target");
                 p.bindings.push_back ({ b.integer ("cc", 0), readTarget ({ t }) });
             });
    in.each ("editors",
             [&] (const In& e)
             {
                 EditorPlace x;
                 x.x = juce::jlimit (-100000, 100000, e.integer ("x", 0));
                 x.y = juce::jlimit (-100000, 100000, e.integer ("y", 0));
                 x.placed = e.flag ("placed");
                 x.pinned = e.flag ("pinned");
                 if (p.editors.size() < 4096) p.editors[e.id ("id")] = x;
             });
    in.each ("layout",
             [&] (const In& w)
             {
                 if (p.layout.size() >= 32) return;
                 WindowPlace x;
                 x.what = w.str ("what");
                 x.page = w.str ("page");
                 x.x = juce::jlimit (-100000, 100000, w.integer ("x", 0));
                 x.y = juce::jlimit (-100000, 100000, w.integer ("y", 0));
                 x.w = juce::jlimit (0, 100000, w.integer ("w", 0));
                 x.h = juce::jlimit (0, 100000, w.integer ("h", 0));
                 p.layout.push_back (x);
             });
    r.warnings.addArray (validate (p));
    if (p.patterns.empty()) p.addPattern ("Pattern 1");
    r.ok = true;
    return r;
}

juce::Result saveProject (const Project& p, const juce::File& file)
{
    const auto text = toText (p, file.getParentDirectory());
    if (const auto made = file.getParentDirectory().createDirectory(); made.failed()) return made;
    juce::TemporaryFile temp (file, juce::TemporaryFile::useHiddenFile);
    {
        juce::FileOutputStream out (temp.getFile());
        if (! out.openedOk()) return juce::Result::fail ("The folder cannot be written to.");
        out.writeText (text, false, false, nullptr);
        out.flush();
        if (out.getStatus().failed()) return out.getStatus();
    }
    if (file.existsAsFile()) file.copyFileTo (file.withFileExtension (".bak"));
    return temp.overwriteTargetFileWithTemporary() ? juce::Result::ok() : juce::Result::fail ("The project file could not be replaced.");
}

LoadResult loadProject (const juce::File& file)
{
    juce::MemoryBlock data;
    LoadResult r;
    if (file.getSize() > kMaxFileSize || ! file.loadFileAsData (data))
    {
        r.error = "The file could not be opened.";
        return r;
    }
    return fromText (data, file.getParentDirectory());
}
}
