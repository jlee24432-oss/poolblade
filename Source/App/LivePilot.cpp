// A LivePilot track is a lane here, with its instrument (a channel) and its mixer track; a clip slot is a session slot.
#include "App/LivePilot.h"
#include "Engine/Freeze.h"
#include "Host/PluginDevice.h"

namespace lb
{
namespace
{
using juce::String;
using juce::var;

struct Bad
{
    String code, text;
};
[[noreturn]] void fail (const char* code, const String& text)
{
    throw Bad { code, text };
}

// ---- small helpers for JSON
struct Obj
{
    juce::DynamicObject::Ptr o = new juce::DynamicObject();
    Obj& set (const char* k, const var& v)
    {
        o->setProperty (k, v);
        return *this;
    }
    operator var() const { return var (o.get()); }
};
var need (const var& p, const char* k)
{
    if (! p.hasProperty (k)) fail ("INVALID_PARAM", "Missing required parameter: '" + String (k) + "'");
    return p[k];
}
int whole (const var& p, const char* k)
{
    const auto v = need (p, k);
    if (v.isArray() || v.isObject() || v.isVoid()) fail ("INVALID_PARAM", String (k) + " must be a number");
    const double d = (double) v;
    if (! std::isfinite (d) || std::abs (d) > 2e9) fail ("INVALID_PARAM", String (k) + " is out of range");
    return (int) d;
}
double number (const var& p, const char* k, double lo, double hi)
{
    const auto v = need (p, k);
    const double d = v.isArray() || v.isObject() || v.isVoid() ? NAN : (double) v;
    if (! (d >= lo && d <= hi)) fail ("INVALID_PARAM", String (k) + " must be between " + String (lo) + " and " + String (hi));
    return d;
}
double number (const var& p, const char* k, double lo, double hi, double otherwise)
{
    return p.hasProperty (k) && ! p[k].isVoid() ? number (p, k, lo, hi) : otherwise;
}
String words (const var& p, const char* k)
{
    return need (p, k).toString().substring (0, 200);
}

constexpr double kMostBeats = (double) kMaxTick / kPpq;
Tick ticks (double beats)
{
    return (Tick) std::llround (beats * kPpq);
}
double beats (Tick t)
{
    return (double) t / kPpq;
}

// Live's fader: 0.85 is 0 dB, 1 is +6, and 40 dB to one down to 0.4
double toGain (double v)
{
    if (v <= 0.0001) return 0;
    const double db = v >= 0.4 ? (v - 0.85) * 40 : -18 - 52 * std::pow ((0.4 - v) / 0.4, 1.6);
    return std::min ((double) kMaxGain, std::pow (10.0, db / 20));
}
double fromGain (double g)
{
    if (g <= 0.0004) return 0;
    const double db = 20 * std::log10 (g);
    return db >= -18 ? db / 40 + 0.85 : std::max (0.0, 0.4 - 0.4 * std::pow (std::min (1.0, (-18 - db) / 52), 1 / 1.6));
}

// ---- which things of the song belong to a lane
const Channel* mainChannel (const Project& p, const Lane& l)
{
    for (auto& c : p.channels)
        if (c.name == l.name) return &c;
    std::map<Id, size_t> count;
    const auto add = [&] (const Clip& c)
    {
        if (c.type != ClipType::pattern) return;
        if (const auto pat = p.pattern (c.pattern))
            for (auto& [ch, notes] : pat->notes) count[ch] += notes.size();
    };
    for (auto& c : l.clips) add (c);
    for (auto& s : l.slots)
        if (s) add (*s);
    Id best = 0;
    size_t most = 0;
    for (auto& [ch, n] : count)
        if (n > most)
        {
            best = ch;
            most = n;
        }
    return p.channel (best);
}
Id mixOf (const Project& p, const Lane& l)
{
    const auto* c = mainChannel (p, l);
    return c != nullptr ? c->track : l.track;
}
// a mixer track that others play through too is not this lane's to turn
bool ownsMix (const Project& p, const Lane& l)
{
    const Id m = mixOf (p, l);
    if (m == 1) return false;
    const auto* mine = mainChannel (p, l);
    for (auto& c : p.channels)
        if (c.track == m && &c != mine) return false;
    return true;
}
std::vector<const MixTrack*> returns (const Project& p)
{
    std::vector<const MixTrack*> r;
    for (auto& t : p.tracks)
        if (t.isReturn) r.push_back (&t);
    return r;
}

struct Place
{
    Id lane = 0, mix = 0, channel = 0;      // lane 0: a return, or the master
    bool own = true;
};
Place placeOf (const Project& p, int index)
{
    if (index == -1000) return { 0, 1, 0, true };
    if (index < 0)
    {
        const auto r = returns (p);
        const size_t i = (size_t) (-(juce::int64) index - 1);
        if (i >= r.size()) fail ("INDEX_ERROR", "Return track index " + String ((int) i) + " out of range - " + String ((int) r.size()) + " return tracks available");
        return { 0, r[i]->id, 0, true };
    }
    if (index >= (int) p.lanes.size()) fail ("INDEX_ERROR", "Track index " + String (index) + " out of range (0.." + String ((int) p.lanes.size() - 1) + ")");
    const auto& l = p.lanes[(size_t) index];
    const auto* c = mainChannel (p, l);
    return { l.id, mixOf (p, l), c != nullptr ? c->id : 0, ownsMix (p, l) };
}
const Lane& laneAt (const Project& p, int index)
{
    const auto w = placeOf (p, index);
    if (w.lane == 0) fail ("INVALID_PARAM", "That is not a track with clips");
    return *p.lane (w.lane);
}
const Clip& slotAt (const Project& p, int track, int slot)
{
    const auto& l = laneAt (p, track);
    if (slot < 0 || slot >= (int) l.slots.size()) fail ("INDEX_ERROR", "Clip slot index " + String (slot) + " out of range (0.." + String ((int) l.slots.size() - 1) + ")");
    if (! l.slots[(size_t) slot]) fail ("INVALID_PARAM", "No clip in track " + String (track) + ", slot " + String (slot));
    return *l.slots[(size_t) slot];
}
// pattern and audio clips of a lane in the playlist, in order
std::vector<const Clip*> arranged (const Lane& l)
{
    std::vector<const Clip*> v;
    for (auto& c : l.clips)
        if (c.type != ClipType::automation) v.push_back (&c);
    std::stable_sort (v.begin(), v.end(), [] (auto* a, auto* b) { return a->start < b->start; });
    return v;
}
const Clip& arrangedAt (const Project& p, int track, int index)
{
    const auto v = arranged (laneAt (p, track));
    if (index < 0 || index >= (int) v.size()) fail ("INDEX_ERROR", "Arrangement clip index " + String (index) + " out of range");
    return *v[(size_t) index];
}

// ---- notes: numbers that stay the same while other notes come and go
std::vector<int> idsOf (const std::vector<Note>& notes)
{
    std::vector<int> ids;
    std::map<int, int> used;
    for (auto& n : notes)
    {
        const auto h = (juce::uint64) n.start * 1000003u + (juce::uint64) n.key * 7919u;
        int id = (int) ((h ^ (h >> 29)) % 2000000000u) + 1;
        while (used[id]++ > 0) id = id % 2000000000 + 1;
        ids.push_back (id);
    }
    return ids;
}
Note noteFrom (const var& v)
{
    Note n;
    n.key = juce::jlimit (0, 127, whole (v, "pitch"));
    n.start = ticks (number (v, "start_time", 0, kMostBeats));
    n.length = std::max<Tick> (1, ticks (number (v, "duration", 0, kMostBeats)));
    n.velocity = (float) juce::jlimit (1.0 / 127, 1.0, number (v, "velocity", 0, 127, 100) / 127);
    n.chance = (float) number (v, "probability", 0, 1, 1);
    n.deviation = (float) (std::abs (number (v, "velocity_deviation", -127, 127, 0)) / 127);
    n.release = (float) (number (v, "release_velocity", 0, 127, 64) / 127);
    if ((bool) v.getProperty ("mute", false)) n.chance = 0;
    return n;
}
var noteTo (const Note& n, int id)
{
    return Obj()
        .set ("note_id", id)
        .set ("pitch", n.key)
        .set ("start_time", beats (n.start))
        .set ("duration", beats (n.length))
        .set ("velocity", n.velocity * 127)
        .set ("mute", n.chance <= 0)
        .set ("probability", n.chance)
        .set ("velocity_deviation", n.deviation * 127)
        .set ("release_velocity", n.release * 127);
}

int colourIndex (juce::uint32 c)
{
    for (int i = 0; i < 70; ++i)
        if (paletteColour (i) == c) return i;
    return 0;
}
}

// ================================================================ the commands
namespace
{
class Commands
{
public:
    Commands (Studio& s, const String& t) : studio (s), token (t) {}
    var run (const String& type, const var& p)
    {
        const auto& all = table();
        const auto it = all.find (type);
        if (it == all.end())
            fail ("NOT_FOUND",
                  "Loopblade does not have the command " + type.substring (0, 60) + ". It answers " + String ((int) all.size()) + " of LivePilot's commands; ping lists them");
        return (this->*(it->second)) (p);
    }

private:
    using Fn = var (Commands::*) (const var&);
    const Project& song() const { return studio.doc.get(); }
    void edit (const char* what, const std::function<void (Project&)>& f) { studio.doc.edit ("LivePilot: " + String (what), f); }

    // ---------------------------------------------------------- song
    var ping (const var&)
    {
        juce::Array<var> names;
        for (auto& [n, f] : table()) names.add (n);
        return Obj().set ("pong", true).set ("remote_script_version", "1.30.0").set ("host", "Loopblade").set ("commands", names);
    }
    var sessionInfo (const var&)
    {
        const auto& p = song();
        juce::Array<var> tracks, rets, scenes;
        for (int i = 0; i < (int) p.lanes.size(); ++i)
        {
            const auto& l = p.lanes[(size_t) i];
            const bool midi = mainChannel (p, l) != nullptr;
            tracks.add (Obj()
                            .set ("index", i)
                            .set ("name", l.name)
                            .set ("color_index", colourIndex (l.colour))
                            .set ("mute", l.mute)
                            .set ("solo", l.solo)
                            .set ("arm", studio.isArmed (l.id))
                            .set ("has_midi_input", midi)
                            .set ("has_audio_input", ! midi)
                            .set ("volume", volumeOf (i)));
        }
        const auto r = returns (p);
        for (int i = 0; i < (int) r.size(); ++i)
            rets.add (Obj()
                          .set ("index", i)
                          .set ("name", r[(size_t) i]->name)
                          .set ("color_index", colourIndex (r[(size_t) i]->colour))
                          .set ("mute", r[(size_t) i]->mute)
                          .set ("solo", r[(size_t) i]->solo));
        for (int i = 0; i < (int) p.scenes.size(); ++i) scenes.add (Obj().set ("index", i).set ("name", p.scenes[(size_t) i]).set ("color_index", 0).set ("tempo", var()));
        return Obj()
            .set ("session_instance_id", token + "-" + String (studio.songNumber))
            .set ("file_path", studio.doc.getFile() == juce::File() ? String() : studio.doc.getFile().getFullPathName())
            .set ("host", "Loopblade")
            .set ("tempo", p.bpm)
            .set ("signature_numerator", p.beatsPerBar)
            .set ("signature_denominator", 4)
            .set ("is_playing", studio.engine.isPlaying())
            .set ("song_length", beats (p.songLength()))
            .set ("current_song_time", studio.engine.getBeat())
            .set ("loop", p.loop)
            .set ("loop_start", beats (p.loopStart))
            .set ("loop_length", beats (p.loopEnd - p.loopStart))
            .set ("metronome", studio.engine.getMetronome())
            .set ("record_mode", studio.isRecording())
            .set ("session_record", false)
            .set ("track_count", (int) p.lanes.size())
            .set ("return_track_count", (int) r.size())
            .set ("scene_count", (int) p.scenes.size())
            .set ("tracks", tracks)
            .set ("return_tracks", rets)
            .set ("scenes", scenes)
            .set ("live_version", "12.0.0")
            .set ("api_features", Obj());
    }
    var setTempo (const var& a)
    {
        const double t = number (a, "tempo", kMinBpm, kMaxBpm);
        edit ("tempo", [t] (Project& p) { p.bpm = t; });
        return Obj().set ("tempo", song().bpm);
    }
    var setSignature (const var& a)
    {
        const int n = (int) number (a, "numerator", 1, 16), d = whole (a, "denominator");
        if (d != 4) fail ("INVALID_PARAM", "Loopblade counts in quarter notes: the denominator is always 4");
        edit ("time signature", [n] (Project& p) { p.beatsPerBar = n; });
        return Obj().set ("signature_numerator", song().beatsPerBar).set ("signature_denominator", 4);
    }
    void begin (bool fromStart)
    {
        if (fromStart)
        {
            if (studio.engine.isPlaying()) studio.stop();
            studio.engine.seek (song().loop ? beats (song().loopStart) : 0.0);
        }
        else if (studio.engine.isPlaying())
            return;
        studio.setSongMode (true);
        studio.engine.play (0);
    }
    var play (const var&)
    {
        begin (true);
        return Obj().set ("is_playing", true);
    }
    var resume (const var&)
    {
        begin (false);
        return Obj().set ("is_playing", true);
    }
    var halt (const var&)
    {
        if (studio.engine.isPlaying() || studio.engine.isCountingIn()) studio.stop();
        return Obj().set ("is_playing", false);
    }
    var metronome (const var& a)
    {
        studio.setMetronome ((bool) need (a, "enabled"));
        return Obj().set ("metronome", studio.engine.getMetronome());
    }
    var loop (const var& a)
    {
        const bool on = (bool) need (a, "enabled");
        const double from = number (a, "loop_start", 0, kMostBeats, beats (song().loopStart)),
                     len = number (a, "loop_length", 0.25, kMostBeats, beats (song().loopEnd - song().loopStart));
        edit ("loop",
              [&] (Project& p)
              {
                  p.loopStart = ticks (from);
                  p.loopEnd = p.loopStart + ticks (len);
                  p.loop = on;
              });
        return Obj().set ("loop", song().loop).set ("loop_start", beats (song().loopStart)).set ("loop_length", beats (song().loopEnd - song().loopStart));
    }
    var undo (const var&)
    {
        studio.doc.undo();
        return Obj().set ("undone", true);
    }
    var redo (const var&)
    {
        studio.doc.redo();
        return Obj().set ("redone", true);
    }
    var jump (const var& a)
    {
        const double b = number (a, "beat_time", 0, kMostBeats);
        studio.engine.seek (b);
        return Obj().set ("current_song_time", b);
    }
    var backToArranger (const var&)
    {
        studio.engine.backToArrangement();
        return Obj().set ("back_to_arranger", true);
    }
    var forceArrangement (const var& a)
    {
        studio.engine.backToArrangement();
        const double at = number (a, "beat_time", 0, kMostBeats, 0);
        if (studio.engine.isPlaying()) studio.stop();
        if (a.hasProperty ("loop_length"))
        {
            auto o = Obj().set ("enabled", true).set ("loop_start", number (a, "loop_start", 0, kMostBeats, 0)).set ("loop_length", need (a, "loop_length"));
            loop (o);
        }
        studio.setSongMode (true);
        studio.engine.seek (at);
        const bool go = (bool) a.getProperty ("play", true);
        if (go) studio.engine.play (0);
        return Obj().set ("arrangement_active", true).set ("position", at).set ("is_playing", go).set ("loop", song().loop).set ("stop_errors", juce::Array<var>());
    }
    var record (const var& a)
    {
        if (studio.armedLanes().empty()) fail ("STATE_ERROR", "No track is armed");
        const bool arrangement = (bool) a.getProperty ("arrangement", false);
        if (! studio.isSongMode()) studio.setSongMode (true);
        if (studio.engine.isPlaying()) studio.stop();
        studio.setRecording (true);
        studio.togglePlay();
        return Obj().set ("record_mode", arrangement).set ("session_record", ! arrangement);
    }
    var recordStop (const var&)
    {
        if (studio.isRecording())
        {
            studio.stop();
            studio.setRecording (false);
        }
        return Obj().set ("record_mode", false).set ("session_record", false);
    }
    var cues (const var&)
    {
        juce::Array<var> v;
        for (int i = 0; i < (int) song().locators.size(); ++i)
            v.add (Obj().set ("index", i).set ("name", song().locators[(size_t) i].name).set ("time", beats (song().locators[(size_t) i].at)));
        return Obj().set ("cue_points", v);
    }
    int cueIndex (const var& a) const
    {
        const int i = whole (a, "cue_index");
        if (i < 0 || i >= (int) song().locators.size()) fail ("INDEX_ERROR", "Cue point index out of range");
        return i;
    }
    var jumpCue (const var& a)
    {
        const int i = cueIndex (a);
        studio.engine.seek (beats (song().locators[(size_t) i].at));
        return Obj().set ("cue_index", i).set ("jumped", true);
    }
    var toggleCue (const var&)
    {
        const Tick at = ticks (studio.engine.getBeat());
        edit ("marker",
              [at] (Project& p)
              {
                  if (std::erase_if (p.locators, [at] (auto& l) { return std::abs (l.at - at) < kStep / 4; }) == 0) p.locators.push_back ({ p.newId(), at, "Marker" });
              });
        return Obj().set ("toggled", true);
    }
    var cueName (const var& a)
    {
        const int i = cueIndex (a);
        const auto n = words (a, "name");
        edit ("marker", [&] (Project& p) { p.locators[(size_t) i].name = n; });
        return Obj().set ("cue_index", i).set ("name", n).set ("time", beats (song().locators[(size_t) i].at));
    }

    // ---------------------------------------------------------- tracks
    double volumeOf (int index) const
    {
        const auto w = placeOf (song(), index);
        const auto* c = song().channel (w.channel);
        const auto* t = song().track (w.mix);
        return fromGain (! w.own && c != nullptr ? c->gain : t != nullptr ? t->gain : 1);
    }
    double panOf (int index) const
    {
        const auto w = placeOf (song(), index);
        const auto* c = song().channel (w.channel);
        const auto* t = song().track (w.mix);
        return ! w.own && c != nullptr ? c->pan : t != nullptr ? t->pan : 0;
    }
    std::vector<Id> devicesOf (int index) const
    {
        const auto w = placeOf (song(), index);
        std::vector<Id> v;
        if (const auto* c = song().channel (w.channel)) v.push_back (c->inst.id);
        // the master's effects belong to the master, not to whoever plays through it
        if (w.lane == 0 || w.mix != 1)
            if (const auto* t = song().track (w.mix))
                for (auto& d : t->fx) v.push_back (d.id);
        return v;
    }
    Id deviceAt (const var& a) const
    {
        const auto v = devicesOf (whole (a, "track_index"));
        const int i = whole (a, "device_index");
        if (i < 0 || i >= (int) v.size()) fail ("INDEX_ERROR", "Device index " + String (i) + " out of range (0.." + String ((int) v.size() - 1) + ")");
        return v[(size_t) i];
    }
    var deviceSummary (Id id, int index, bool withParams) const
    {
        const auto* d = song().device (id);
        Obj o;
        o.set ("index", index).set ("name", d->label()).set ("class_name", d->kind == DeviceKind::plugin ? "PluginDevice" : kindInfo (d->kind).name).set ("is_active", ! d->bypass);
        if (withParams) o.set ("parameters", paramsOf (id));
        return o;
    }
    var paramsOf (Id id) const
    {
        juce::Array<var> v;
        const auto* d = song().device (id);
        if (d->kind == DeviceKind::plugin)
        {
            auto* dev = studio.pluginDevice (id);
            if (dev == nullptr) return v;
            const auto& all = dev->plugin().getParameters();
            for (auto& [i, name] : studio.usefulParams (id))
            {
                if (v.size() >= 500 || i >= all.size()) break;
                const auto text = all[i]->getCurrentValueAsText();
                v.add (Obj()
                           .set ("index", i)
                           .set ("name", name)
                           .set ("value", all[i]->getValue())
                           .set ("min", 0)
                           .set ("max", 1)
                           .set ("is_quantized", all[i]->isDiscrete())
                           .set ("value_string", text)
                           .set ("display_value", text));
            }
            return v;
        }
        const auto& info = kindInfo (d->kind).params;
        for (size_t i = 0; i < info.size() && i < d->params.size(); ++i)
            v.add (Obj()
                       .set ("index", (int) i)
                       .set ("name", info[i].name)
                       .set ("value", d->params[i])
                       .set ("min", info[i].min)
                       .set ("max", info[i].max)
                       .set ("is_quantized", info[i].curve == ParamInfo::Curve::choice || info[i].curve == ParamInfo::Curve::toggle)
                       .set ("value_string", info[i].text (d->params[i]))
                       .set ("display_value", info[i].text (d->params[i])));
        return v;
    }
    var trackInfo (const var& a)
    {
        const int index = whole (a, "track_index");
        const auto& p = song();
        const auto w = placeOf (p, index);
        juce::Array<var> clips, devices, sends;
        const auto* l = p.lane (w.lane);
        if (l != nullptr)
            for (int i = 0; i < (int) l->slots.size(); ++i)
            {
                Obj o;
                o.set ("index", i).set ("has_clip", l->slots[(size_t) i].has_value());
                if (l->slots[(size_t) i]) fillClip (o, *l, *l->slots[(size_t) i]);
                clips.add (o);
            }
        const auto ids = devicesOf (index);
        for (int i = 0; i < (int) ids.size(); ++i) devices.add (deviceSummary (ids[(size_t) i], i, true));
        const auto* t = p.track (w.mix);
        const auto rets = returns (p);
        for (int i = 0; i < (int) rets.size(); ++i)
        {
            double g = 0;
            if (t != nullptr)
                for (auto& s : t->sends)
                    if (s.to == rets[(size_t) i]->id) g = fromGain (s.gain);
            sends.add (Obj().set ("index", i).set ("name", rets[(size_t) i]->name).set ("value", g).set ("min", 0).set ("max", 1));
        }
        Obj o;
        o.set ("index", index)
            .set ("name", l != nullptr ? l->name : t->name)
            .set ("color_index", colourIndex (l != nullptr ? l->colour : t->colour))
            .set ("mute", l != nullptr ? l->mute : t->mute)
            .set ("solo", l != nullptr ? l->solo : t->solo)
            .set ("is_foldable", false)
            .set ("is_grouped", false)
            .set ("clip_slots", clips)
            .set ("devices", devices)
            .set ("mixer", Obj().set ("volume", volumeOf (index)).set ("panning", panOf (index)))
            .set ("sends", sends);
        if (l != nullptr)
            o.set ("arm", studio.isArmed (l->id))
                .set ("has_midi_input", w.channel != 0)
                .set ("has_audio_input", w.channel == 0)
                .set ("current_monitoring_state", l->monitor == 2   ? 0
                                                  : l->monitor == 1 ? 1
                                                                    : 2);
        else
            o.set ("arm", var()).set ("has_midi_input", var()).set ("has_audio_input", var()).set ("is_return_track", index != -1000).set ("is_master_track", index == -1000);
        if (l != nullptr && ! w.own) o.set ("note", "Other tracks share its mixer track, so volume and pan are its instrument's own");
        return o;
    }
    var addTrack (const var& a, bool midi)
    {
        const int at = (int) number (a, "index", -1, 1000, -1);
        auto name = a.getProperty ("name", "").toString().trim().substring (0, 60);
        int made = -1;
        edit ("add track",
              [&] (Project& p)
              {
                  if (p.lanes.size() >= (size_t) kMaxLanes || p.tracks.size() >= (size_t) kMaxTracks || p.channels.size() >= (size_t) kMaxChannels) return;
                  if (name.isEmpty()) name = midi ? "MIDI" : "Audio";
                  const auto base = name;
                  const auto taken = [&]
                  {
                      return std::any_of (p.lanes.begin(), p.lanes.end(), [&] (auto& l) { return l.name == name; }) ||
                             std::any_of (p.channels.begin(), p.channels.end(), [&] (auto& c) { return c.name == name; });
                  };
                  for (int n = 2; taken(); ++n) name = base + " " + String (n);
                  const Id mix = p.addTrack (name).id;
                  auto& l = p.addLane (name);
                  l.track = mix;
                  if (a.hasProperty ("color_index") || a.hasProperty ("color")) l.colour = paletteColour (whole (a, a.hasProperty ("color_index") ? "color_index" : "color"));
                  const Id lane = l.id;
                  if (midi) p.addChannel (DeviceKind::synth, name).track = mix;
                  made = (int) p.lanes.size() - 1;
                  if (at >= 0 && at < made)
                  {
                      std::rotate (p.lanes.begin() + at, p.lanes.end() - 1, p.lanes.end());
                      made = at;
                  }
                  juce::ignoreUnused (lane);
              });
        if (made < 0) fail ("STATE_ERROR", "The song has as many tracks as it can hold");
        return Obj().set ("index", made).set ("name", name);
    }
    var addMidi (const var& a) { return addTrack (a, true); }
    var addAudio (const var& a) { return addTrack (a, false); }
    var addReturn (const var&)
    {
        edit ("add return", [] (Project& p) { p.addTrack ("Return", true); });
        const auto r = returns (song());
        return Obj().set ("index", (int) r.size() - 1).set ("name", r.back()->name);
    }
    var removeTrack (const var& a)
    {
        const int index = whole (a, "track_index");
        const auto w = placeOf (song(), index);
        if (w.mix == 1 && w.lane == 0) fail ("INVALID_PARAM", "The master cannot be deleted");
        if (w.lane != 0 && song().lanes.size() <= 1) fail ("STATE_ERROR", "The last track cannot be deleted");
        edit ("delete track",
              [&] (Project& p)
              {
                  std::erase_if (p.lanes, [&] (auto& l) { return l.id == w.lane; });
                  // what only it used goes with it
                  const bool others = std::any_of (p.lanes.begin(), p.lanes.end(), [&] (auto& l) { return l.track == w.mix || mainChannel (p, l) == p.channel (w.channel); });
                  if (w.lane == 0 || (w.own && ! others))
                  {
                      if (w.channel != 0) p.removeChannel (w.channel);
                      p.removeTrack (w.mix);
                  }
              });
        return Obj().set ("deleted", index);
    }
    var renameTrack (const var& a)
    {
        const int index = whole (a, "track_index");
        const auto n = words (a, "name");
        const auto w = placeOf (song(), index);
        edit ("name",
              [&] (Project& p)
              {
                  auto* l = p.lane (w.lane);
                  const auto was = l != nullptr ? l->name : String();
                  if (l != nullptr) l->name = n;
                  if (auto* c = p.channel (w.channel); c != nullptr && w.own) c->name = n;
                  if (auto* t = p.track (w.mix); t != nullptr && w.mix != 1 && (w.lane == 0 || t->name == was)) t->name = n;
              });
        return Obj().set ("index", index).set ("name", n);
    }
    var colourTrack (const var& a)
    {
        const int index = whole (a, "track_index"), c = (int) number (a, "color_index", 0, 69);
        const auto w = placeOf (song(), index);
        edit ("colour",
              [&] (Project& p)
              {
                  if (auto* l = p.lane (w.lane))
                      l->colour = paletteColour (c);
                  else if (auto* t = p.track (w.mix))
                      t->colour = paletteColour (c);
              });
        return Obj().set ("index", index).set ("color_index", c);
    }
    var flag (const var& a, const char* key, bool mute)
    {
        const int index = whole (a, "track_index");
        const bool on = (bool) need (a, key);
        const auto w = placeOf (song(), index);
        edit (key,
              [&] (Project& p)
              {
                  if (auto* l = p.lane (w.lane))
                      (mute ? l->mute : l->solo) = on;
                  else if (auto* t = p.track (w.mix))
                      (mute ? t->mute : t->solo) = on;
              });
        return Obj().set ("index", index).set (key, on);
    }
    var mute (const var& a) { return flag (a, "mute", true); }
    var solo (const var& a) { return flag (a, "solo", false); }
    var arm (const var& a)
    {
        const int index = whole (a, "track_index");
        const auto& l = laneAt (song(), index);
        const bool on = (bool) need (a, "arm");
        if (studio.isArmed (l.id) != on) studio.armLane (l.id);
        return Obj().set ("index", index).set ("arm", on);
    }
    var monitor (const var& a)
    {
        const int index = whole (a, "track_index"), s = (int) number (a, "state", 0, 2);
        const Id id = laneAt (song(), index).id;
        edit ("monitoring", [&] (Project& p) { p.lane (id)->monitor = s == 0 ? 2 : s == 1 ? 1 : 0; });
        return Obj().set ("index", index).set ("monitoring_state", s);
    }
    var freeze (const var& a)
    {
        const int index = whole (a, "track_index");
        const auto w = placeOf (song(), index);
        const auto* t = song().track (w.mix);
        if (t != nullptr && t->frozen.on()) return Obj().set ("track_index", index).set ("is_frozen", true).set ("note", "Track is already frozen");
        if (const auto why = cannotFreeze (song(), w.mix); why.isNotEmpty()) fail ("INVALID_PARAM", why);
        if (! studio.onFreeze) fail ("STATE_ERROR", "Loopblade has no window to do it in");
        const Id track = w.mix;
        auto* s = &studio;
        juce::MessageManager::callAsync (
            [s, track]
            {
                if (s->onFreeze) s->onFreeze (track, 1);
            });
        return Obj().set ("track_index", index).set ("freezing", true).set ("note", "Freeze initiated. Poll get_freeze_status to check completion.");
    }
    var freezeStatus (const var& a)
    {
        const int index = whole (a, "track_index");
        const auto* t = song().track (placeOf (song(), index).mix);
        return Obj().set ("track_index", index).set ("is_frozen", t != nullptr && t->frozen.on()).set ("is_rendering", studio.isExporting());
    }
    var flatten (const var& a)
    {
        const int index = whole (a, "track_index");
        const auto w = placeOf (song(), index);
        if (const auto* t = song().track (w.mix); t == nullptr || ! t->frozen.on()) fail ("INVALID_PARAM", "Track is not frozen");
        if (studio.onFreeze) studio.onFreeze (w.mix, 2);
        return Obj().set ("track_index", index).set ("flattened", true);
    }
    var stopTrack (const var& a)
    {
        const int index = whole (a, "track_index");
        studio.engine.launch (laneAt (song(), index).id, 0);
        return Obj().set ("index", index).set ("stopped", true);
    }

    // ---------------------------------------------------------- clips
    bool sounding (const Lane& l, Id clip) const
    {
        auto* rt = studio.engine.builder.lane (l.id);
        return rt != nullptr && rt->uiPlaying == clip;
    }
    void fillClip (Obj& o, const Lane& l, const Clip& c) const
    {
        const auto pat = song().pattern (c.pattern);
        const double len = c.type == ClipType::pattern && pat ? beats (pat->length) : beats (c.length);
        o.set ("name", c.name)
            .set ("color_index", pat ? colourIndex (pat->colour) : 0)
            .set ("length", len)
            .set ("is_playing", sounding (l, c.id))
            .set ("is_recording", false)
            .set ("is_midi_clip", c.type == ClipType::pattern)
            .set ("is_audio_clip", c.type == ClipType::audio)
            .set ("looping", true)
            .set ("loop_start", 0)
            .set ("loop_end", len)
            .set ("start_marker", 0)
            .set ("end_marker", len)
            .set ("launch_mode", 0)
            .set ("launch_quantization", 0);
    }
    var clipInfo (const var& a)
    {
        const int t = whole (a, "track_index"), s = whole (a, "clip_index");
        const auto& c = slotAt (song(), t, s);
        Obj o;
        o.set ("track_index", t).set ("clip_index", s);
        fillClip (o, laneAt (song(), t), c);
        return o;
    }
    static void scenesUpTo (Project& p, int slot)
    {
        while ((int) p.scenes.size() <= slot) p.addScene();
        for (auto& l : p.lanes) l.slots.resize (p.scenes.size());
    }
    var createClip (const var& a)
    {
        const int t = whole (a, "track_index"), s = (int) number (a, "clip_index", 0, kMaxScenes - 1);
        const double len = number (a, "length", 0.25, 4096);
        const auto& l = laneAt (song(), t);
        if (s < (int) l.slots.size() && l.slots[(size_t) s]) fail ("INVALID_PARAM", "There is already a clip in that slot");
        if (mainChannel (song(), l) == nullptr) fail ("STATE_ERROR", "That is an audio track: only a MIDI track holds notes");
        const Id id = l.id;
        const auto name = l.name;
        edit ("add clip",
              [&] (Project& p)
              {
                  scenesUpTo (p, s);
                  auto& pat = p.addPattern (name + " " + String (s + 1));
                  pat.length = ticks (len);
                  const Id pid = pat.id;
                  p.lane (id)->slots[(size_t) s] = p.makePatternClip (pid, 0);
              });
        return Obj().set ("track_index", t).set ("clip_index", s).set ("name", slotAt (song(), t, s).name).set ("length", len).set ("loop_end", len).set ("end_marker", len);
    }
    var deleteClip (const var& a)
    {
        const int t = whole (a, "track_index"), s = whole (a, "clip_index");
        slotAt (song(), t, s);
        const Id id = laneAt (song(), t).id;
        edit ("delete clip", [&] (Project& p) { p.lane (id)->slots[(size_t) s].reset(); });
        return Obj().set ("track_index", t).set ("clip_index", s).set ("deleted", true);
    }
    // a copy with notes of its own, for another lane's instrument when need be
    static Clip copyOf (Project& p, const Clip& c, Id fromChannel, Id toChannel)
    {
        Clip n = c;
        n.id = p.newId();
        if (c.type != ClipType::pattern) return n;
        const auto src = p.pattern (c.pattern);
        if (! src) return n;
        auto& q = p.addPattern (src->name);
        const Id id = q.id;
        q = *src;
        q.id = id;
        if (fromChannel != toChannel && toChannel != 0)
            if (const auto it = q.notes.find (fromChannel); it != q.notes.end())
            {
                auto notes = it->second;
                q.notes.erase (it);
                q.notes[toChannel] = std::move (notes);
            }
        n.pattern = id;
        return n;
    }
    var duplicateClip (const var& a)
    {
        const int t = whole (a, "track_index"), s = whole (a, "clip_index"), tt = whole (a, "target_track"), ts = (int) number (a, "target_clip", 0, kMaxScenes - 1);
        const Clip c = slotAt (song(), t, s);
        const auto from = placeOf (song(), t), to = placeOf (song(), tt);
        if (to.lane == 0) fail ("INVALID_PARAM", "That is not a track with clips");
        if (c.type == ClipType::pattern && to.channel == 0) fail ("STATE_ERROR", "Notes cannot go on an audio track");
        edit ("duplicate clip",
              [&] (Project& p)
              {
                  scenesUpTo (p, ts);
                  auto n = copyOf (p, c, from.channel, to.channel);
                  p.lane (to.lane)->slots[(size_t) ts] = n;
              });
        return Obj().set ("source_track", t).set ("source_clip", s).set ("target_track", tt).set ("target_clip", ts).set ("duplicated", true);
    }
    var fire (const var& a)
    {
        const int t = whole (a, "track_index"), s = whole (a, "clip_index");
        const auto& c = slotAt (song(), t, s);
        studio.engine.launch (laneAt (song(), t).id, c.id);
        return Obj().set ("track_index", t).set ("clip_index", s).set ("fired", true);
    }
    var stopClip (const var& a)
    {
        const int t = whole (a, "track_index"), s = whole (a, "clip_index");
        studio.engine.launch (laneAt (song(), t).id, 0);
        return Obj().set ("track_index", t).set ("clip_index", s).set ("stopped", true);
    }
    var clipName (const var& a)
    {
        const int t = whole (a, "track_index"), s = whole (a, "clip_index");
        const auto n = words (a, "name");
        const Id id = slotAt (song(), t, s).id;
        renameClip (id, n);
        return Obj().set ("track_index", t).set ("clip_index", s).set ("name", n);
    }
    void renameClip (Id id, const String& n)
    {
        edit ("name clip",
              [&] (Project& p)
              {
                  auto* c = p.clip (id);
                  if (c == nullptr)
                      for (auto& l : p.lanes)
                          for (auto& s : l.slots)
                              if (s && s->id == id) c = &*s;
                  if (c == nullptr) return;
                  c->name = n;
                  if (auto* pat = p.editPattern (c->pattern)) pat->name = n;
              });
    }
    var clipLoop (const var& a)
    {
        const int t = whole (a, "track_index"), s = whole (a, "clip_index");
        const auto c = slotAt (song(), t, s);
        const auto pat = song().pattern (c.pattern);
        const double was = pat ? beats (pat->length) : beats (c.length), end = number (a, "end", 0.25, 4096, was);
        if (number (a, "start", 0, 4096, 0) != 0) fail ("INVALID_PARAM", "A clip's loop begins at its start here");
        if (c.type == ClipType::pattern)
            edit ("clip length",
                  [&] (Project& p)
                  {
                      if (auto* q = p.editPattern (c.pattern)) q->length = ticks (end);
                  });
        return Obj().set ("track_index", t).set ("clip_index", s).set ("looping", true).set ("loop_start", 0).set ("loop_end", c.type == ClipType::pattern ? end : was);
    }

    // ---------------------------------------------------------- notes
    struct Notes
    {
        Id pattern = 0, channel = 0;
        double length = 0, offset = 0;
    };
    Notes notesOf (const var& a, bool arrangement) const
    {
        const int t = whole (a, "track_index"), s = whole (a, "clip_index");
        const auto& c = arrangement ? arrangedAt (song(), t, s) : slotAt (song(), t, s);
        if (c.type != ClipType::pattern) fail ("INVALID_PARAM", "That clip is audio: it has no notes");
        const auto pat = song().pattern (c.pattern);
        if (! pat) fail ("NOT_FOUND", "The clip's pattern is gone");
        const auto w = placeOf (song(), t);
        if (w.channel == 0) fail ("STATE_ERROR", "That track has no instrument");
        return { pat->id, w.channel, beats (pat->length), 0 };
    }
    std::vector<Note> read (const Notes& n) const
    {
        const auto pat = song().pattern (n.pattern);
        const auto it = pat->notes.find (n.channel);
        return it == pat->notes.end() ? std::vector<Note>() : it->second;
    }
    void write (const Notes& n, std::vector<Note> v, const char* what)
    {
        if (v.size() > 20000) fail ("INVALID_PARAM", "Too many notes");
        sortNotes (v);
        edit (what,
              [&] (Project& p)
              {
                  if (auto* q = p.editPattern (n.pattern)) q->notes[n.channel] = v;
              });
    }
    struct Range
    {
        int low, high;
        Tick from, to;
        bool has (const Note& n) const { return n.key >= low && n.key < high && n.start >= from && n.start < to; }
    };
    Range rangeOf (const var& a, const Notes& n) const
    {
        const int low = (int) number (a, "from_pitch", 0, 127, 0), span = (int) number (a, "pitch_span", 0, 128, 128);
        const double from = number (a, "from_time", 0, kMostBeats, 0), len = number (a, "time_span", 0, kMostBeats, std::max (n.length, 32768.0));
        return { low, low + span, ticks (from), ticks (from) + ticks (len) };
    }
    static Obj head (const var& a) { return Obj().set ("track_index", whole (a, "track_index")).set ("clip_index", whole (a, "clip_index")); }
    var addNotes (const var& a, bool arrangement)
    {
        const auto n = notesOf (a, arrangement);
        const auto list = need (a, "notes");
        if (! list.isArray() || list.size() == 0) fail ("INVALID_PARAM", "notes list cannot be empty");
        if (list.size() > 20000) fail ("INVALID_PARAM", "Too many notes");
        auto v = read (n);
        double end = n.length;
        for (int i = 0; i < list.size(); ++i)
        {
            const auto x = noteFrom (list[i]);
            end = std::max (end, beats (x.start + x.length));
            v.push_back (x);
        }
        sortNotes (v);
        if (v.size() > 20000) fail ("INVALID_PARAM", "Too many notes");
        const bool longer = end > n.length + 1e-9;
        if (longer) end = std::ceil (end / song().beatsPerBar - 1e-9) * song().beatsPerBar;
        edit ("notes",
              [&] (Project& p)
              {
                  if (auto* q = p.editPattern (n.pattern))
                  {
                      q->notes[n.channel] = v;
                      q->length = std::max (q->length, ticks (std::min (end, 4096.0)));
                  }
              });
        auto o = head (a).set ("notes_added", list.size());
        if (longer) o.set ("loop_end_extended_to", end);
        return o;
    }
    var getNotes (const var& a, bool arrangement)
    {
        const auto n = notesOf (a, arrangement);
        const auto v = read (n);
        const auto ids = idsOf (v);
        const auto r = rangeOf (a, n);
        juce::Array<var> out;
        for (size_t i = 0; i < v.size(); ++i)
            if (r.has (v[i])) out.add (noteTo (v[i], ids[i]));
        return head (a).set ("notes", out);
    }
    var removeNotes (const var& a, bool arrangement)
    {
        const auto n = notesOf (a, arrangement);
        auto v = read (n);
        const auto r = rangeOf (a, n);
        std::erase_if (v, [&] (auto& x) { return r.has (x); });
        write (n, v, "remove notes");
        return head (a).set ("removed", true);
    }
    static std::set<int> idSet (const var& a)
    {
        const auto l = need (a, "note_ids");
        if (! l.isArray() || l.size() == 0) fail ("INVALID_PARAM", "note_ids list cannot be empty");
        std::set<int> s;
        for (int i = 0; i < l.size(); ++i) s.insert ((int) l[i]);
        return s;
    }
    var removeIds (const var& a, bool arrangement)
    {
        const auto n = notesOf (a, arrangement);
        const auto v = read (n);
        const auto ids = idsOf (v);
        const auto gone = idSet (a);
        std::vector<Note> left;
        for (size_t i = 0; i < v.size(); ++i)
            if (! gone.contains (ids[i])) left.push_back (v[i]);
        const int count = (int) (v.size() - left.size());
        write (n, left, "remove notes");
        return head (a).set ("removed_count", count);
    }
    var modify (const var& a, bool arrangement)
    {
        const auto n = notesOf (a, arrangement);
        auto v = read (n);
        const auto ids = idsOf (v);
        const auto l = need (a, "modifications");
        if (! l.isArray() || l.size() == 0) fail ("INVALID_PARAM", "modifications list cannot be empty");
        int count = 0;
        for (int i = 0; i < l.size(); ++i)
        {
            const auto m = l[i];
            const int id = whole (m, "note_id");
            for (size_t k = 0; k < v.size(); ++k)
            {
                if (ids[k] != id) continue;
                auto& x = v[k];
                x.key = (int) number (m, "pitch", 0, 127, x.key);
                x.start = ticks (number (m, "start_time", 0, kMostBeats, beats (x.start)));
                x.length = std::max<Tick> (1, ticks (number (m, "duration", 0, kMostBeats, beats (x.length))));
                x.velocity = (float) juce::jlimit (1.0 / 127, 1.0, number (m, "velocity", 0, 127, x.velocity * 127.0) / 127);
                x.chance = (float) number (m, "probability", 0, 1, x.chance);
                x.deviation = (float) (std::abs (number (m, "velocity_deviation", -127, 127, x.deviation * 127.0)) / 127);
                x.release = (float) (number (m, "release_velocity", 0, 127, x.release * 127.0) / 127);
                if (m.hasProperty ("mute")) x.chance = (bool) m["mute"] ? 0.0f : x.chance <= 0 ? 1.0f : x.chance;
                ++count;
            }
        }
        if (count == 0) fail ("INVALID_PARAM", "No matching notes found for the given IDs");
        write (n, v, "change notes");
        return head (a).set ("modified_count", count);
    }
    var copyNotes (const var& a, bool arrangement)
    {
        const auto n = notesOf (a, arrangement);
        auto v = read (n);
        const auto ids = idsOf (v);
        const auto which = idSet (a);
        const double off = number (a, "time_offset", -kMostBeats, kMostBeats, 0);
        std::vector<Note> more;
        for (size_t i = 0; i < v.size(); ++i)
            if (which.contains (ids[i]))
            {
                auto x = v[i];
                x.start += ticks (off);
                if (x.start >= 0) more.push_back (x);
            }
        if (more.empty()) fail ("INVALID_PARAM", "No matching notes found for the given IDs");
        v.insert (v.end(), more.begin(), more.end());
        write (n, v, "duplicate notes");
        return head (a).set ("duplicated_count", (int) more.size());
    }
    var transpose (const var& a, bool arrangement)
    {
        arrangement = arrangement || (bool) a.getProperty ("arrangement", false);
        const auto n = notesOf (a, arrangement);
        auto v = read (n);
        const int by = (int) number (a, "semitones", -127, 127);
        const auto r = rangeOf (a, n);
        int count = 0, skipped = 0;
        for (auto& x : v)
        {
            if (! r.has (x)) continue;
            if (x.key + by < 0 || x.key + by > 127)
            {
                ++skipped;
                continue;
            }
            x.key += by;
            ++count;
        }
        write (n, v, "transpose");
        return head (a).set ("transposed_count", count).set ("skipped_count", skipped).set ("semitones", by);
    }
    var quantize (const var& a)
    {
        const auto n = notesOf (a, false);
        auto v = read (n);
        static constexpr double grids[] = { 0, 1, 0.5, 1.0 / 3, 0.5, 0.25, 1.0 / 6, 0.25, 0.125 };
        const int grid = (int) number (a, "grid", 0, 8);
        const double amount = number (a, "amount", 0, 1, 1), g = grids[grid];
        if (g > 0)
            for (auto& x : v)
            {
                const double at = beats (x.start), to = std::round (at / g) * g;
                x.start = std::max<Tick> (0, ticks (at + (to - at) * amount));
            }
        write (n, v, "quantise");
        return head (a).set ("grid", grid).set ("amount", amount).set ("quantized", true);
    }
    var addNotesS (const var& a) { return addNotes (a, false); }
    var addNotesA (const var& a) { return addNotes (a, true); }
    var getNotesS (const var& a) { return getNotes (a, false); }
    var getNotesA (const var& a) { return getNotes (a, true); }
    var removeNotesS (const var& a) { return removeNotes (a, false); }
    var removeNotesA (const var& a) { return removeNotes (a, true); }
    var removeIdsS (const var& a) { return removeIds (a, false); }
    var removeIdsA (const var& a) { return removeIds (a, true); }
    var modifyS (const var& a) { return modify (a, false); }
    var modifyA (const var& a) { return modify (a, true); }
    var copyNotesS (const var& a) { return copyNotes (a, false); }
    var copyNotesA (const var& a) { return copyNotes (a, true); }
    var transposeS (const var& a) { return transpose (a, false); }
    var transposeA (const var& a) { return transpose (a, true); }

    // ---------------------------------------------------------- arrangement
    var arrangementClips (const var& a)
    {
        const int t = whole (a, "track_index");
        const auto v = arranged (laneAt (song(), t));
        juce::Array<var> out;
        for (int i = 0; i < (int) v.size(); ++i)
            out.add (Obj()
                         .set ("index", i)
                         .set ("name", v[(size_t) i]->name)
                         .set ("start_time", beats (v[(size_t) i]->start))
                         .set ("end_time", beats (v[(size_t) i]->start + v[(size_t) i]->length))
                         .set ("length", beats (v[(size_t) i]->length))
                         .set ("color_index", 0)
                         .set ("is_audio_clip", v[(size_t) i]->type == ClipType::audio));
        return Obj().set ("track_index", t).set ("clips", out);
    }
    var arrangeFromSlot (const var& a)
    {
        const int t = whole (a, "track_index"), s = whole (a, "clip_slot_index");
        const double at = number (a, "start_time", 0, kMostBeats), len = number (a, "length", 0.25, 65536);
        const Clip c = slotAt (song(), t, s);
        const Id lane = laneAt (song(), t).id;
        const auto name = a.getProperty ("name", "").toString().substring (0, 200);
        edit ("arrange clip",
              [&] (Project& p)
              {
                  Clip n = c;
                  n.id = p.newId();
                  n.start = ticks (at);
                  n.length = ticks (len);
                  if (name.isNotEmpty()) n.name = name;
                  p.lane (lane)->clips.push_back (n);
              });
        const auto pat = song().pattern (c.pattern);
        return Obj()
            .set ("track_index", t)
            .set ("start_time", at)
            .set ("length", len)
            .set ("clip_count", 1)
            .set ("source_length", pat ? beats (pat->length) : beats (c.length))
            .set ("name", name.isEmpty() ? c.name : name);
    }
    var arrangeNew (const var& a)
    {
        const int t = whole (a, "track_index");
        const double at = number (a, "start_time", 0, kMostBeats), len = number (a, "length", 0.25, 4096);
        const auto w = placeOf (song(), t);
        if (w.lane == 0 || w.channel == 0) fail ("STATE_ERROR", "Only a MIDI track holds notes");
        auto name = a.getProperty ("name", "").toString().substring (0, 200);
        if (name.isEmpty()) name = song().lane (w.lane)->name;
        Id made = 0;
        edit ("arrange clip",
              [&] (Project& p)
              {
                  auto& pat = p.addPattern (name);
                  pat.length = ticks (len);
                  const Id pid = pat.id;
                  auto c = p.makePatternClip (pid, ticks (at));
                  made = c.id;
                  p.lane (w.lane)->clips.push_back (c);
              });
        const auto v = arranged (laneAt (song(), t));
        int index = 0;
        for (int i = 0; i < (int) v.size(); ++i)
            if (v[(size_t) i]->id == made) index = i;
        return Obj()
            .set ("track_index", t)
            .set ("clip_index", index)
            .set ("start_time", at)
            .set ("length", len)
            .set ("name", name)
            .set ("has_envelope_support", false)
            .set ("native", true);
    }
    var arrangementName (const var& a)
    {
        const int t = whole (a, "track_index"), i = whole (a, "clip_index");
        const auto n = words (a, "name");
        renameClip (arrangedAt (song(), t, i).id, n);
        return Obj().set ("track_index", t).set ("clip_index", i).set ("name", n);
    }
    var arrangementAutomation (const var& a)
    {
        const int t = whole (a, "track_index");
        const auto w = placeOf (song(), t);
        if (w.lane == 0) fail ("INVALID_PARAM", "That is not a track with clips");
        const auto type = words (a, "parameter_type");
        Target target;
        const ParamInfo* info = nullptr;
        String name = type;
        if (type == "volume" || type == "panning")
        {
            const bool v = type == "volume";
            target.kind = w.own || w.channel == 0 ? (v ? Target::Kind::trackGain : Target::Kind::trackPan) : (v ? Target::Kind::channelGain : Target::Kind::channelPan);
            target.id = w.own || w.channel == 0 ? w.mix : w.channel;
        }
        else if (type == "device")
        {
            target.kind = Target::Kind::device;
            target.id = deviceAt (a);
            target.param = whole (a, "parameter_index");
            const auto* d = song().device (target.id);
            if (d->kind != DeviceKind::plugin)
            {
                const auto& all = kindInfo (d->kind).params;
                if (target.param < 0 || target.param >= (int) all.size()) fail ("INDEX_ERROR", "Parameter index out of range");
                info = &all[(size_t) target.param];
                name = info->name;
            }
        }
        else
            fail ("INVALID_PARAM", "parameter_type must be device, volume or panning");
        const auto& clip = arrangedAt (song(), t, whole (a, "clip_index"));
        const Tick start = clip.start, length = clip.length;
        const auto list = need (a, "points");
        if (! list.isArray() || list.size() == 0 || list.size() > 5000) fail ("INVALID_PARAM", "points must be a list");
        std::vector<Point> points;
        for (int i = 0; i < list.size(); ++i)
        {
            const double at = number (list[i], "time", 0, kMostBeats);
            const double v = number (list[i], "value", -1e9, 1e9);
            Point q;
            q.at = ticks (at);
            if (info != nullptr)
                q.value = info->toNorm ((float) juce::jlimit ((double) info->min, (double) info->max, v));
            else if (type == "volume")
                q.value = gainToFader ((float) toGain (juce::jlimit (0.0, 1.0, v)));
            else if (type == "panning")
                q.value = (float) juce::jlimit (0.0, 1.0, v * 0.5 + 0.5);
            else
                q.value = (float) juce::jlimit (0.0, 1.0, v);
            points.push_back (q);
        }
        std::stable_sort (points.begin(), points.end(), [] (auto& x, auto& y) { return x.at < y.at; });
        edit ("automation",
              [&] (Project& p)
              {
                  Clip c;
                  c.id = p.newId();
                  c.type = ClipType::automation;
                  c.name = name;
                  c.start = start;
                  c.length = length;
                  c.target = target;
                  c.points = points;
                  auto& l = p.addLane (p.lane (w.lane)->name + " " + name);
                  l.clips.push_back (c);
              });
        return Obj().set ("track_index", t).set ("clip_index", a["clip_index"]).set ("parameter_name", name).set ("points_written", (int) points.size()).set ("method", "direct");
    }

    // ---------------------------------------------------------- scenes
    int sceneIndex (const var& a) const
    {
        const int i = whole (a, "scene_index");
        if (i < 0 || i >= (int) song().scenes.size()) fail ("INDEX_ERROR", "Scene index " + String (i) + " out of range (0.." + String ((int) song().scenes.size() - 1) + ")");
        return i;
    }
    var scenes (const var&)
    {
        juce::Array<var> v;
        for (int i = 0; i < (int) song().scenes.size(); ++i) v.add (Obj().set ("index", i).set ("name", song().scenes[(size_t) i]).set ("tempo", var()).set ("color_index", 0));
        return Obj().set ("scenes", v);
    }
    var addScene (const var& a)
    {
        const int at = (int) number (a, "index", -1, kMaxScenes, -1);
        if ((int) song().scenes.size() >= kMaxScenes) fail ("STATE_ERROR", "The song has as many scenes as it can hold");
        int made = 0;
        edit ("add scene",
              [&] (Project& p)
              {
                  p.addScene();
                  made = (int) p.scenes.size() - 1;
                  if (at >= 0 && at < made)
                  {
                      std::rotate (p.scenes.begin() + at, p.scenes.end() - 1, p.scenes.end());
                      for (auto& l : p.lanes) std::rotate (l.slots.begin() + at, l.slots.end() - 1, l.slots.end());
                      made = at;
                  }
              });
        return Obj().set ("index", made).set ("name", song().scenes[(size_t) made]).set ("color_index", 0);
    }
    var deleteScene (const var& a)
    {
        const int i = sceneIndex (a);
        if (song().scenes.size() <= 1) fail ("STATE_ERROR", "The last scene cannot be deleted");
        edit ("delete scene",
              [i] (Project& p)
              {
                  p.scenes.erase (p.scenes.begin() + i);
                  for (auto& l : p.lanes)
                      if (i < (int) l.slots.size()) l.slots.erase (l.slots.begin() + i);
              });
        return Obj().set ("deleted", i);
    }
    var duplicateScene (const var& a)
    {
        const int i = sceneIndex (a);
        if ((int) song().scenes.size() >= kMaxScenes) fail ("STATE_ERROR", "The song has as many scenes as it can hold");
        edit ("duplicate scene",
              [i] (Project& p)
              {
                  p.addScene();
                  std::rotate (p.scenes.begin() + i + 1, p.scenes.end() - 1, p.scenes.end());
                  p.scenes[(size_t) i + 1] = p.scenes[(size_t) i];
                  for (size_t k = 0; k < p.lanes.size(); ++k)
                  {
                      std::rotate (p.lanes[k].slots.begin() + i + 1, p.lanes[k].slots.end() - 1, p.lanes[k].slots.end());
                      if (const auto c = p.lanes[k].slots[(size_t) i])
                      {
                          auto n = copyOf (p, *c, 0, 0);
                          p.lanes[k].slots[(size_t) i + 1] = n;
                      }
                  }
              });
        return Obj().set ("index", i + 1).set ("name", song().scenes[(size_t) i + 1]);
    }
    var fireScene (const var& a)
    {
        const int i = sceneIndex (a);
        studio.launchScene (i);
        return Obj().set ("index", i).set ("fired", true);
    }
    var sceneName (const var& a)
    {
        const int i = sceneIndex (a);
        const auto n = words (a, "name");
        edit ("name scene", [&] (Project& p) { p.scenes[(size_t) i] = n; });
        return Obj().set ("index", i).set ("name", n);
    }
    var matrix (const var&)
    {
        juce::Array<var> tracks, rows, all;
        const auto& p = song();
        for (int i = 0; i < (int) p.lanes.size(); ++i) tracks.add (Obj().set ("index", i).set ("name", p.lanes[(size_t) i].name));
        for (int s = 0; s < (int) p.scenes.size(); ++s)
        {
            all.add (Obj().set ("index", s).set ("name", p.scenes[(size_t) s]).set ("tempo", var()));
            juce::Array<var> row;
            for (auto& l : p.lanes)
            {
                const bool has = s < (int) l.slots.size() && l.slots[(size_t) s];
                Obj o;
                o.set ("state", ! has ? "empty" : sounding (l, l.slots[(size_t) s]->id) ? "playing" : "stopped");
                if (has) o.set ("name", l.slots[(size_t) s]->name);
                row.add (o);
            }
            rows.add (row);
        }
        return Obj().set ("tracks", tracks).set ("scenes", all).set ("matrix", rows);
    }
    var stopAll (const var&)
    {
        for (auto& l : song().lanes) studio.engine.launch (l.id, 0);
        return Obj().set ("stopped", true);
    }
    var playing (const var&)
    {
        juce::Array<var> v;
        for (int t = 0; t < (int) song().lanes.size(); ++t)
        {
            const auto& l = song().lanes[(size_t) t];
            for (int s = 0; s < (int) l.slots.size(); ++s)
                if (l.slots[(size_t) s] && sounding (l, l.slots[(size_t) s]->id))
                    v.add (Obj()
                               .set ("track_index", t)
                               .set ("track_name", l.name)
                               .set ("clip_index", s)
                               .set ("clip_name", l.slots[(size_t) s]->name)
                               .set ("is_playing", true)
                               .set ("is_triggered", false));
        }
        return Obj().set ("clips", v);
    }

    // ---------------------------------------------------------- mixing
    var volume (const var& a)
    {
        const int index = whole (a, "track_index");
        const double v = number (a, "volume", 0, 1);
        const auto w = placeOf (song(), index);
        edit ("volume",
              [&] (Project& p)
              {
                  auto* c = p.channel (w.channel);
                  if (! w.own && c != nullptr)
                      c->gain = (float) toGain (v);
                  else if (auto* t = p.track (w.mix))
                      t->gain = (float) toGain (v);
              });
        return Obj().set ("index", index).set ("volume", volumeOf (index));
    }
    var pan (const var& a)
    {
        const int index = whole (a, "track_index");
        const float v = (float) number (a, "pan", -1, 1);
        const auto w = placeOf (song(), index);
        edit ("pan",
              [&] (Project& p)
              {
                  auto* c = p.channel (w.channel);
                  if (! w.own && c != nullptr)
                      c->pan = v;
                  else if (auto* t = p.track (w.mix))
                      t->pan = v;
              });
        return Obj().set ("index", index).set ("pan", v);
    }
    var send (const var& a)
    {
        const int index = whole (a, "track_index"), s = whole (a, "send_index");
        const double v = number (a, "value", 0, 1);
        const auto w = placeOf (song(), index);
        const auto r = returns (song());
        if (s < 0 || s >= (int) r.size()) fail ("INDEX_ERROR", "Send index " + String (s) + " out of range");
        if (w.mix == 1) fail ("STATE_ERROR", "That track plays straight into the master, which has no sends");
        const Id to = r[(size_t) s]->id;
        if (! song().canRoute (w.mix, to)) fail ("STATE_ERROR", "That would make a loop");
        edit ("send",
              [&] (Project& p)
              {
                  auto* t = p.track (w.mix);
                  for (auto& x : t->sends)
                      if (x.to == to)
                      {
                          x.gain = (float) toGain (v);
                          return;
                      }
                  t->sends.push_back ({ to, (float) toGain (v) });
              });
        return Obj().set ("index", index).set ("send_index", s).set ("value", v);
    }
    var returnTracks (const var&)
    {
        juce::Array<var> v;
        const auto r = returns (song());
        for (int i = 0; i < (int) r.size(); ++i)
            v.add (Obj()
                       .set ("index", i)
                       .set ("name", r[(size_t) i]->name)
                       .set ("color_index", colourIndex (r[(size_t) i]->colour))
                       .set ("volume", fromGain (r[(size_t) i]->gain))
                       .set ("panning", r[(size_t) i]->pan));
        return Obj().set ("return_tracks", v);
    }
    var master (const var&)
    {
        juce::Array<var> d;
        const auto ids = devicesOf (-1000);
        for (int i = 0; i < (int) ids.size(); ++i) d.add (deviceSummary (ids[(size_t) i], i, false));
        const auto* m = song().track (1);
        return Obj().set ("name", "Master").set ("volume", fromGain (m->gain)).set ("panning", m->pan).set ("devices", d);
    }
    var masterVolume (const var& a)
    {
        const double v = number (a, "volume", 0, 1);
        edit ("master volume", [v] (Project& p) { p.track (1)->gain = (float) toGain (v); });
        return Obj().set ("volume", fromGain (song().track (1)->gain));
    }
    void levels (Obj& o, Id mix, bool stereo) const
    {
        float l = 0, r = 0;
        if (auto* rt = studio.engine.builder.track (mix); rt != nullptr && studio.engine.isPlaying())
        {
            l = rt->peakL.load();
            r = rt->peakR.load();
        }
        o.set ("level", std::max (l, r));
        if (stereo) o.set ("left", l).set ("right", r);
    }
    var meters (const var& a)
    {
        juce::Array<var> v;
        const bool stereo = (bool) a.getProperty ("include_stereo", false);
        const auto one = [&] (int i)
        {
            const auto w = placeOf (song(), i);
            Obj o;
            o.set ("index", i).set ("name", w.lane != 0 ? song().lane (w.lane)->name : song().track (w.mix)->name);
            levels (o, w.mix, stereo);
            v.add (o);
        };
        if (a.hasProperty ("track_index") && ! a["track_index"].isVoid())
            one (whole (a, "track_index"));
        else
            for (int i = 0; i < (int) song().lanes.size(); ++i) one (i);
        return Obj().set ("tracks", v);
    }
    var masterMeters (const var&)
    {
        Obj o;
        levels (o, 1, true);
        return o;
    }
    var snapshot (const var&)
    {
        juce::Array<var> tracks, rets;
        const auto& p = song();
        for (int i = 0; i < (int) p.lanes.size(); ++i)
        {
            const auto w = placeOf (p, i);
            Obj lv;
            levels (lv, w.mix, false);
            tracks.add (Obj()
                            .set ("index", i)
                            .set ("name", p.lanes[(size_t) i].name)
                            .set ("meter_level", var (lv)["level"])
                            .set ("volume", volumeOf (i))
                            .set ("pan", panOf (i))
                            .set ("mute", p.lanes[(size_t) i].mute)
                            .set ("solo", p.lanes[(size_t) i].solo)
                            .set ("has_audio_output", true));
        }
        const auto r = returns (p);
        for (int i = 0; i < (int) r.size(); ++i)
        {
            Obj lv;
            levels (lv, r[(size_t) i]->id, false);
            rets.add (Obj()
                          .set ("index", i)
                          .set ("name", r[(size_t) i]->name)
                          .set ("meter_level", var (lv)["level"])
                          .set ("volume", fromGain (r[(size_t) i]->gain))
                          .set ("pan", r[(size_t) i]->pan)
                          .set ("mute", r[(size_t) i]->mute)
                          .set ("solo", r[(size_t) i]->solo));
        }
        Obj m;
        levels (m, 1, true);
        m.set ("volume", fromGain (p.track (1)->gain));
        return Obj().set ("tracks", tracks).set ("return_tracks", rets).set ("master", m).set ("is_playing", studio.engine.isPlaying()).set ("tempo", p.bpm);
    }

    // ---------------------------------------------------------- devices
    var deviceInfo (const var& a)
    {
        const Id id = deviceAt (a);
        const auto* d = song().device (id);
        return Obj()
            .set ("name", d->label())
            .set ("class_name", d->kind == DeviceKind::plugin ? "PluginDevice" : kindInfo (d->kind).name)
            .set ("is_active", ! d->bypass)
            .set ("can_have_chains", false)
            .set ("parameter_count", paramsOf (id).size());
    }
    var deviceParams (const var& a) { return Obj().set ("parameters", paramsOf (deviceAt (a))); }
    var setOne (Id id, const var& which, double value)
    {
        const auto list = paramsOf (id);
        var found;
        for (int i = 0; i < list.size(); ++i)
            if (which.isString() ? list[i]["name"].toString().equalsIgnoreCase (which.toString()) : (int) list[i]["index"] == (int) which) found = list[i];
        if (found.isVoid()) fail ("NOT_FOUND", "There is no parameter " + which.toString());
        const double lo = found["min"], hi = found["max"];
        if (! (value >= lo - 1e-6 && value <= hi + 1e-6))
            fail ("INVALID_PARAM", "Value " + String (value) + " out of range " + String (lo) + ".." + String (hi) + " for " + found["name"].toString());
        const int param = found["index"];
        if (song().device (id)->kind == DeviceKind::plugin)
            studio.setTarget ({ Target::Kind::device, id, param }, (float) value, true);
        else
            edit ("device",
                  [&] (Project& p)
                  {
                      if (auto* d = p.device (id); d != nullptr && param < (int) d->params.size()) d->params[(size_t) param] = (float) value;
                  });
        const auto now = paramsOf (id);
        for (int i = 0; i < now.size(); ++i)
            if ((int) now[i]["index"] == param) return now[i];
        return found;
    }
    var setParam (const var& a)
    {
        const Id id = deviceAt (a);
        const bool byName = a.hasProperty ("parameter_name") && a["parameter_name"].isString();
        if (! byName) whole (a, "parameter_index");
        return setOne (id, byName ? a["parameter_name"] : a["parameter_index"], number (a, "value", -1e9, 1e9));
    }
    var setMany (const var& a)
    {
        const Id id = deviceAt (a);
        const auto list = need (a, "parameters");
        if (! list.isArray()) fail ("INVALID_PARAM", "parameters must be a list");
        juce::Array<var> out;
        int good = 0, bad = 0;
        for (int i = 0; i < list.size(); ++i)
        {
            const auto which = list[i].getProperty ("name_or_index", var());
            try
            {
                const auto r = setOne (id, which, number (list[i], "value", -1e9, 1e9));
                out.add (
                    Obj().set ("ok", true).set ("name", r["name"]).set ("value", r["value"]).set ("value_string", r["value_string"]).set ("display_value", r["display_value"]));
                ++good;
            }
            catch (const Bad& e)
            {
                out.add (Obj().set ("ok", false).set ("name_or_index", which).set ("error", e.text));
                ++bad;
            }
        }
        return Obj().set ("ok", bad == 0).set ("applied", good).set ("failed", bad).set ("parameters", out);
    }
    var toggleDevice (const var& a)
    {
        const Id id = deviceAt (a);
        const bool on = (bool) need (a, "active");
        edit ("device on or off",
              [&] (Project& p)
              {
                  if (auto* d = p.device (id)) d->bypass = ! on;
              });
        return Obj().set ("name", song().device (id)->label()).set ("is_active", on);
    }
    var deleteDevice (const var& a)
    {
        const Id id = deviceAt (a);
        const auto w = placeOf (song(), whole (a, "track_index"));
        if (const auto* c = song().channel (w.channel); c != nullptr && c->inst.id == id)
            fail ("STATE_ERROR", "The instrument cannot be removed, only replaced by loading another");
        studio.removeDevice (id);
        return Obj().set ("deleted", a["device_index"]);
    }
    const PluginEntry* pluginNamed (const String& n, bool part) const
    {
        const PluginEntry* best = nullptr;
        for (auto& e : studio.library.entries())
        {
            if (e.hidden || e.quarantined) continue;
            if (e.desc.name.equalsIgnoreCase (n)) return &e;
            if (part && best == nullptr && e.desc.name.containsIgnoreCase (n)) best = &e;
        }
        return best;
    }
    const KindInfo* kindNamed (const String& n) const
    {
        // what Live calls them
        static const std::pair<const char*, DeviceKind> also[] = { { "Operator", DeviceKind::synth },
                                                                   { "Analog", DeviceKind::synth },
                                                                   { "Wavetable", DeviceKind::synth },
                                                                   { "Drift", DeviceKind::synth },
                                                                   { "Simpler", DeviceKind::sampler },
                                                                   { "Sampler", DeviceKind::sampler },
                                                                   { "Drum Rack", DeviceKind::drums },
                                                                   { "EQ Eight", DeviceKind::eq },
                                                                   { "EQ Three", DeviceKind::eq },
                                                                   { "Glue Compressor", DeviceKind::compressor },
                                                                   { "Hybrid Reverb", DeviceKind::reverb },
                                                                   { "Echo", DeviceKind::delay },
                                                                   { "Auto Filter", DeviceKind::filter },
                                                                   { "Pedal", DeviceKind::distortion },
                                                                   { "Overdrive", DeviceKind::overdrive },
                                                                   { "Saturator", DeviceKind::overdrive },
                                                                   { "Chorus-Ensemble", DeviceKind::chorus },
                                                                   { "Phaser-Flanger", DeviceKind::phaser },
                                                                   { "Amp", DeviceKind::amp },
                                                                   { "Beat Repeat", DeviceKind::beatRepeat } };
        for (auto& k : allKinds())
            if (n.equalsIgnoreCase (k.name) && k.kind != DeviceKind::plugin && k.kind != DeviceKind::none) return &k;
        for (auto& [name, kind] : also)
            if (n.equalsIgnoreCase (name)) return &kindInfo (kind);
        return nullptr;
    }
    var put (int index, const KindInfo* kind, const PluginEntry* plugin, const String& sample)
    {
        const auto w = placeOf (song(), index);
        const bool instrument = kind != nullptr ? kind->instrument : plugin->desc.isInstrument;
        if (instrument && w.lane == 0) fail ("STATE_ERROR", "An instrument needs a track with clips");
        if (! instrument && w.lane != 0 && w.mix == 1)
            fail ("STATE_ERROR", "That track plays straight into the master. Put the effect on the master (-1000), or use a track of its own");
        if (const auto* t = song().track (w.mix); ! instrument && t != nullptr && t->fx.size() >= (size_t) kMaxFx)
            fail ("STATE_ERROR", "The track has as many effects as it can hold");
        Id made = 0;
        edit ("load device",
              [&] (Project& p)
              {
                  auto d = p.makeDevice (kind != nullptr ? kind->kind : DeviceKind::plugin);
                  if (plugin != nullptr) d.plugin = plugin->ref();
                  d.sample = sample;
                  made = d.id;
                  if (! instrument)
                  {
                      if (auto* t = p.track (w.mix)) t->fx.push_back (d);
                      return;
                  }
                  auto* c = p.channel (w.channel);
                  if (c == nullptr)
                  {
                      const auto name = p.lane (w.lane)->name;
                      const Id mix = p.lane (w.lane)->track;
                      c = &p.addChannel (DeviceKind::synth, name);
                      c->track = mix;
                  }
                  c->inst = d;
              });
        const auto why = studio.missingReason (made);
        if (why.isNotEmpty()) fail ("STATE_ERROR", why);
        const auto ids = devicesOf (index);
        int at = 0;
        for (int i = 0; i < (int) ids.size(); ++i)
            if (ids[(size_t) i] == made) at = i;
        const auto* d = song().device (made);
        return Obj()
            .set ("loaded", d->label())
            .set ("name", d->label())
            .set ("class_name", d->kind == DeviceKind::plugin ? "PluginDevice" : kindInfo (d->kind).name)
            .set ("track_index", index)
            .set ("device_index", at)
            .set ("device_count", (int) ids.size())
            .set ("parameter_count", paramsOf (made).size());
    }
    var findAndLoad (const var& a)
    {
        const int index = whole (a, "track_index");
        const auto n = words (a, "device_name");
        placeOf (song(), index);
        if (! (bool) a.getProperty ("allow_duplicate", false))
        {
            const auto ids = devicesOf (index);
            for (int i = 0; i < (int) ids.size(); ++i)
                if (song().device (ids[(size_t) i])->label().equalsIgnoreCase (n))
                    return Obj().set ("loaded", song().device (ids[(size_t) i])->label()).set ("track_index", index).set ("device_index", i).set ("already_present", true);
        }
        const auto* kind = kindNamed (n);
        const auto* plugin = kind == nullptr ? pluginNamed (n, true) : nullptr;
        if (kind == nullptr && plugin == nullptr) fail ("NOT_FOUND", "There is no device or plug-in called " + n + ". Use search_browser to find the exact name");
        return put (index, kind, plugin, {});
    }
    var insertDevice (const var& a)
    {
        return findAndLoad (Obj().set ("track_index", need (a, "track_index")).set ("device_name", need (a, "device_name")).set ("allow_duplicate", true));
    }
    var loadUri (const var& a)
    {
        const int index = whole (a, "track_index");
        const auto uri = need (a, "uri").toString();
        placeOf (song(), index);
        if (uri.startsWith ("loopblade:device:"))
        {
            const auto id = uri.fromLastOccurrenceOf (":", false, false);
            for (auto& k : allKinds())
                if (id == k.id && k.kind != DeviceKind::plugin && k.kind != DeviceKind::none) return put (index, &k, nullptr, {});
        }
        if (uri.startsWith ("loopblade:plugin:"))
            if (const auto* e = pluginNamed (juce::URL::removeEscapeChars (uri.fromFirstOccurrenceOf ("plugin:", false, false)), false)) return put (index, nullptr, e, {});
        if (uri.startsWith ("loopblade:sample:"))
        {
            // only what the library lists
            const auto path = juce::URL::removeEscapeChars (uri.fromFirstOccurrenceOf ("sample:", false, false));
            const auto all = studio.samples.get();
            for (auto& s : all->samples)
                if (s.path == path) return put (index, &kindInfo (DeviceKind::sampler), nullptr, path);
        }
        fail ("NOT_FOUND", "There is nothing at " + uri.substring (0, 200) + ". Use search_browser");
    }
    static var item (const String& name, const String& uri) { return Obj().set ("name", name).set ("is_loadable", true).set ("is_folder", false).set ("uri", uri); }
    juce::Array<var> browse (const String& path, const String& filter, int most) const
    {
        juce::Array<var> v;
        const auto where = path.toLowerCase().upToFirstOccurrenceOf ("/", false, false);
        const auto fits = [&] (const String& n) { return filter.isEmpty() || n.containsIgnoreCase (filter); };
        const bool inst = where == "instruments" || where == "sounds", fx = where == "audio_effects" || where == "effects" || where == "fx", plug = where == "plugins",
                   drum = where == "drums", smp = where == "samples";
        if (! inst && ! fx && ! plug && ! drum && ! smp && where != "user_library" && where != "packs" && where != "midi_effects" && where != "max_for_live")
            fail ("INVALID_PARAM", "Unknown category " + where + ". There are instruments, audio_effects, plugins, drums and samples");
        for (auto& k : allKinds())
            if (k.kind != DeviceKind::plugin && k.kind != DeviceKind::none && ((inst && k.instrument) || (fx && ! k.instrument) || (drum && k.kind == DeviceKind::drums)) &&
                fits (k.name) && v.size() < most)
                v.add (item (k.name, "loopblade:device:" + String (k.id)));
        for (auto& e : studio.library.entries())
            if (! e.hidden && ! e.quarantined && (plug || (inst && e.desc.isInstrument) || (fx && ! e.desc.isInstrument)) && fits (e.desc.name) && v.size() < most)
                v.add (item (e.desc.name, "loopblade:plugin:" + juce::URL::addEscapeChars (e.desc.name, true)));
        if (smp || drum)
        {
            const auto all = studio.samples.get();
            SampleIndex::Query q;
            q.words = filter;
            for (int i : SampleIndex::find (*all, q))
            {
                if (v.size() >= most) break;
                const auto& s = all->samples[(size_t) i];
                if (drum && (int) s.kind > (int) SampleKind::percussion) continue;
                if (! s.cloud) v.add (item (s.name, "loopblade:sample:" + juce::URL::addEscapeChars (s.path, true)));
            }
        }
        return v;
    }
    var search (const var& a)
    {
        const auto path = words (a, "path");
        const int most = (int) number (a, "max_results", 1, 1000, 100);
        const auto v = browse (path, a.getProperty ("name_filter", "").toString(), most);
        return Obj().set ("path", path).set ("items", v).set ("total_results", v.size());
    }
    var items (const var& a)
    {
        const auto path = words (a, "path");
        return Obj().set ("path", path).set ("items", browse (path, {}, 500));
    }
    var tree (const var&)
    {
        juce::Array<var> v;
        for (auto* c : { "instruments", "audio_effects", "plugins", "drums", "samples" })
        {
            const auto all = browse (c, {}, 100000);
            juce::Array<var> few;
            for (int i = 0; i < std::min (10, all.size()); ++i) few.add (all[i]["name"]);
            v.add (Obj().set ("name", c).set ("children_count", all.size()).set ("children_preview", few));
        }
        return Obj().set ("categories", v);
    }
    static const std::map<String, Fn>& table()
    {
        using C = Commands;
        static const std::map<String, Fn> t {
            { "ping", &C::ping },
            { "get_session_info", &C::sessionInfo },
            { "set_tempo", &C::setTempo },
            { "set_time_signature", &C::setSignature },
            { "start_playback", &C::play },
            { "continue_playback", &C::resume },
            { "stop_playback", &C::halt },
            { "toggle_metronome", &C::metronome },
            { "set_session_loop", &C::loop },
            { "undo", &C::undo },
            { "redo", &C::redo },
            { "jump_to_time", &C::jump },
            { "back_to_arranger", &C::backToArranger },
            { "force_arrangement", &C::forceArrangement },
            { "start_recording", &C::record },
            { "stop_recording", &C::recordStop },
            { "get_cue_points", &C::cues },
            { "jump_to_cue", &C::jumpCue },
            { "toggle_cue_point", &C::toggleCue },
            { "set_cue_point_name", &C::cueName },
            { "get_track_info", &C::trackInfo },
            { "create_midi_track", &C::addMidi },
            { "create_audio_track", &C::addAudio },
            { "create_return_track", &C::addReturn },
            { "delete_track", &C::removeTrack },
            { "set_track_name", &C::renameTrack },
            { "set_track_color", &C::colourTrack },
            { "set_track_mute", &C::mute },
            { "set_track_solo", &C::solo },
            { "set_track_arm", &C::arm },
            { "set_track_input_monitoring", &C::monitor },
            { "stop_track_clips", &C::stopTrack },
            { "freeze_track", &C::freeze },
            { "get_freeze_status", &C::freezeStatus },
            { "flatten_track", &C::flatten },
            { "get_clip_info", &C::clipInfo },
            { "create_clip", &C::createClip },
            { "delete_clip", &C::deleteClip },
            { "duplicate_clip", &C::duplicateClip },
            { "fire_clip", &C::fire },
            { "stop_clip", &C::stopClip },
            { "set_clip_name", &C::clipName },
            { "set_clip_loop", &C::clipLoop },
            { "add_notes", &C::addNotesS },
            { "get_notes", &C::getNotesS },
            { "remove_notes", &C::removeNotesS },
            { "remove_notes_by_id", &C::removeIdsS },
            { "modify_notes", &C::modifyS },
            { "duplicate_notes", &C::copyNotesS },
            { "transpose_notes", &C::transposeS },
            { "quantize_clip", &C::quantize },
            { "get_arrangement_clips", &C::arrangementClips },
            { "create_arrangement_clip", &C::arrangeFromSlot },
            { "create_native_arrangement_clip", &C::arrangeNew },
            { "set_arrangement_clip_name", &C::arrangementName },
            { "set_arrangement_automation", &C::arrangementAutomation },
            { "add_arrangement_notes", &C::addNotesA },
            { "get_arrangement_notes", &C::getNotesA },
            { "remove_arrangement_notes", &C::removeNotesA },
            { "remove_arrangement_notes_by_id", &C::removeIdsA },
            { "modify_arrangement_notes", &C::modifyA },
            { "duplicate_arrangement_notes", &C::copyNotesA },
            { "transpose_arrangement_notes", &C::transposeA },
            { "get_scenes_info", &C::scenes },
            { "create_scene", &C::addScene },
            { "delete_scene", &C::deleteScene },
            { "duplicate_scene", &C::duplicateScene },
            { "fire_scene", &C::fireScene },
            { "set_scene_name", &C::sceneName },
            { "get_scene_matrix", &C::matrix },
            { "stop_all_clips", &C::stopAll },
            { "get_playing_clips", &C::playing },
            { "set_track_volume", &C::volume },
            { "set_track_pan", &C::pan },
            { "set_track_send", &C::send },
            { "get_return_tracks", &C::returnTracks },
            { "get_master_track", &C::master },
            { "set_master_volume", &C::masterVolume },
            { "get_track_meters", &C::meters },
            { "get_master_meters", &C::masterMeters },
            { "get_mix_snapshot", &C::snapshot },
            { "get_device_info", &C::deviceInfo },
            { "get_device_parameters", &C::deviceParams },
            { "set_device_parameter", &C::setParam },
            { "batch_set_parameters", &C::setMany },
            { "toggle_device", &C::toggleDevice },
            { "delete_device", &C::deleteDevice },
            { "find_and_load_device", &C::findAndLoad },
            { "insert_device", &C::insertDevice },
            { "load_device_by_uri", &C::loadUri },
            { "load_browser_item", &C::loadUri },
            { "search_browser", &C::search },
            { "get_browser_items", &C::items },
            { "get_browser_tree", &C::tree },
        };
        return t;
    }
    Studio& studio;
    const String token;
};
}

juce::var LivePilotBridge::handle (const juce::var& command)
{
    JUCE_ASSERT_MESSAGE_THREAD
    const auto id = command.getProperty ("id", "unknown");
    const auto error = [&] (const String& code, const String& text) -> var
    { return Obj().set ("id", id).set ("ok", false).set ("error", Obj().set ("code", code).set ("message", text)); };
    if (! command.isObject()) return error ("INVALID_PARAM", "A command is an object");
    if (! command.hasProperty ("type")) return error ("INVALID_PARAM", "Missing 'type' field");
    auto params = command.getProperty ("params", var());
    if (params.isVoid() || params.isUndefined()) params = Obj();
    if (params.getDynamicObject() == nullptr) return error ("INVALID_PARAM", "'params' must be an object/dict");
    try
    {
        // while something is rendered the engine belongs to that
        if (const auto t = command["type"].toString(); studio.isExporting() && ! t.startsWith ("get_") && t != "ping")
            return error ("STATE_ERROR", "Loopblade is rendering. Ask again when get_freeze_status says it is done");
        Commands c (studio, token);
        const auto r = c.run (command["type"].toString(), params);
        ++done;
        return Obj().set ("id", id).set ("ok", true).set ("result", r);
    }
    catch (const Bad& b)
    {
        return error (b.code, b.text);
    }
    catch (const std::exception& e)
    {
        return error ("INTERNAL", e.what());
    }
}

// ================================================================ the wire
struct LivePilotBridge::Client final : juce::Thread
{
    Client (LivePilotBridge& b, std::unique_ptr<juce::StreamingSocket> s) : juce::Thread ("LivePilot client"), bridge (b), socket (std::move (s)), shared (b.shared)
    {
        ++bridge.connected;
        startThread();
    }
    ~Client() override
    {
        signalThreadShouldExit();
        socket->close();
        stopThread (4000);
    }
    void say (const var& v)
    {
        auto text = juce::JSON::toString (v, true) + "\n";
        const auto bytes = text.toRawUTF8();
        const int n = (int) text.getNumBytesAsUTF8();
        for (int at = 0; at < n && ! threadShouldExit();)
        {
            const int w = socket->write (bytes + at, std::min (65536, n - at));
            if (w <= 0) break;
            at += w;
        }
    }
    void run() override
    {
        juce::MemoryBlock held;
        char b[8192];
        while (! threadShouldExit())
        {
            const int ready = socket->waitUntilReady (true, 200);
            if (ready < 0) break;
            if (ready == 0) continue;
            const int n = socket->read (b, sizeof (b), false);
            if (n <= 0) break;
            held.append (b, (size_t) n);
            if (held.getSize() > 4 * 1024 * 1024) break;
            bool good = true;
            for (;;)
            {
                const auto* from = static_cast<const char*> (held.getData());
                const auto* end = static_cast<const char*> (std::memchr (from, '\n', held.getSize()));
                if (end == nullptr) break;
                const auto line = String::fromUTF8 (from, (int) (end - from)).trim();
                held.removeSection (0, (size_t) (end - from) + 1);
                if (line.isEmpty()) continue;
                // a web page that tries to talk to it begins otherwise, and is hung up on
                if (! line.startsWithChar ('{'))
                {
                    good = false;
                    break;
                }
                answer (line);
            }
            if (! good) break;
        }
        --bridge.connected;
    }
    void answer (const String& line)
    {
        var v;
        if (const auto r = juce::JSON::parse (line, v); r.failed())
        {
            say (Obj().set ("id", "unknown").set ("ok", false).set ("error", Obj().set ("code", "INVALID_PARAM").set ("message", "Bad JSON: " + r.getErrorMessage())));
            return;
        }
        struct Job
        {
            std::mutex lock;
            bool begun = false, given = false;
            var result;
            juce::WaitableEvent ready;
        };
        auto job = std::make_shared<Job>();
        juce::MessageManager::callAsync (
            [job, v, s = shared]
            {
                {
                    const std::lock_guard<std::mutex> l (job->lock);
                    if (job->given) return;      // nobody waits for it any more: it must not happen
                    job->begun = true;
                }
                LivePilotBridge* owner = nullptr;
                {
                    const std::lock_guard<std::mutex> l (s->lock);
                    owner = s->owner;
                }
                // the owner goes on this same thread, so it cannot go in between
                if (owner != nullptr) job->result = owner->handle (v);
                job->ready.signal();
            });
        const auto until = juce::Time::getMillisecondCounter() + 15000;
        while (! threadShouldExit() && ! job->ready.wait (50))
        {
            if (juce::Time::getMillisecondCounter() < until) continue;
            const std::lock_guard<std::mutex> l (job->lock);
            if (job->begun) continue;
            job->given = true;
            say (Obj()
                     .set ("id", v.getProperty ("id", "unknown"))
                     .set ("ok", false)
                     .set ("error", Obj().set ("code", "TIMEOUT").set ("message", "Loopblade was too busy to answer")));
            return;
        }
        if (threadShouldExit()) return;
        say (job->result);
    }
    LivePilotBridge& bridge;
    std::unique_ptr<juce::StreamingSocket> socket;
    std::shared_ptr<Shared> shared;
};

LivePilotBridge::LivePilotBridge (Studio& s) : juce::Thread ("LivePilot"), studio (s)
{
    shared->owner = this;
}

LivePilotBridge::~LivePilotBridge()
{
    {
        const std::lock_guard<std::mutex> l (shared->lock);
        shared->owner = nullptr;
    }
    stop();
}

juce::String LivePilotBridge::start (int port)
{
    if (isOn()) return {};
    // Windows would let two programs listen at the same place
    {
        juce::StreamingSocket probe;
        if (probe.connect ("127.0.0.1", port, 200)) return "Something else is listening on port " + String (port);
    }
    if (! listener.createListener (port, "127.0.0.1")) return "Port " + String (port) + " cannot be used";
    startThread();
    return {};
}

void LivePilotBridge::stop()
{
    signalThreadShouldExit();
    listener.close();
    stopThread (3000);
    crew.clear();
}

void LivePilotBridge::run()
{
    while (! threadShouldExit())
    {
        std::erase_if (crew, [] (auto& c) { return ! c->isThreadRunning(); });
        const int ready = listener.waitUntilReady (true, 250);
        if (ready < 0) break;
        if (ready == 0) continue;
        std::unique_ptr<juce::StreamingSocket> s (listener.waitForNextConnection());
        if (s == nullptr) continue;
        if (crew.size() >= 8)
        {
            s->close();
            continue;
        }
        crew.push_back (std::make_unique<Client> (*this, std::move (s)));
    }
}
}
