#include "App/AiHub.h"
#include "App/LivePilot.h"
#include "App/Pages.h"
#include "Core/Motion.h"

namespace lb
{
using juce::var;
namespace
{
var schema (const char* json)
{
    return juce::JSON::parse (juce::String::fromUTF8 (json));
}
var obj (std::initializer_list<std::pair<const char*, var>> kv)
{
    auto* o = new juce::DynamicObject();
    for (auto& [k, v] : kv)
        if (! v.isVoid()) o->setProperty (k, v);
    return var (o);
}
void put (var& o, const char* k, const var& v)
{
    if (auto* d = o.getDynamicObject()) d->setProperty (k, v);
}
const char* const kKeyNames[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
juce::String keyText (int key, bool minor)
{
    return key < 0 ? juce::String ("not set") : juce::String (kKeyNames[key % 12]) + (minor ? " minor" : " major");
}
// "A minor", "f# major", "Bb": a key, or -1
int keyFrom (juce::String s, bool& minor)
{
    s = s.trim();
    minor = s.containsIgnoreCase ("min") || (s.length() >= 2 && s.endsWithChar ('m') && ! s.containsIgnoreCase ("maj"));
    static const std::pair<const char*, int> names[] = { { "C#", 1 }, { "Db", 1 }, { "D#", 3 }, { "Eb", 3 }, { "F#", 6 }, { "Gb", 6 }, { "G#", 8 }, { "Ab", 8 },
                                                         { "A#", 10 }, { "Bb", 10 }, { "C", 0 },  { "D", 2 },  { "E", 4 },  { "F", 5 },  { "G", 7 },  { "A", 9 },  { "B", 11 } };
    for (auto& [n, k] : names)
        if (s.startsWithIgnoreCase (n)) return k;
    return -1;
}
}

AiHub::AiHub (Studio& s) : studio (s), bridge (std::make_unique<LivePilotBridge> (s))
{
    build();
}

AiHub::~AiHub()
{
    *alive = false;
}

const AiHub::Tool* AiHub::find (const juce::String& n) const
{
    for (auto& t : list)
        if (t.name == n) return &t;
    return nullptr;
}

AiHub::Permission AiHub::permission() const
{
    return (Permission) juce::jlimit (0, 2, studio.settings.getIntValue ("aiPermission", (int) Permission::ask));
}

void AiHub::setPermission (Permission p)
{
    studio.settings.setValue ("aiPermission", (int) p);
}

const char* AiHub::permissionName (Permission p)
{
    static const char* n[] = { "Read only: it can look, not change", "Ask me before each change", "Full control" };
    return n[juce::jlimit (0, 2, (int) p)];
}

std::shared_ptr<AiHub::Request> AiHub::newRequest (const juce::String& source, const juce::String& label, bool teach)
{
    auto r = std::make_shared<Request>();
    r->source = source;
    r->label = "AI: " + (label.trim().isEmpty() ? juce::String ("changes") : label.trim().replaceCharacters ("\r\n", "  ").substring (0, 70));
    r->key = "ai#" + juce::String (++requests) + "#" + juce::Uuid().toString().substring (0, 8);
    r->teach = teach;
    return r;
}

juce::var AiHub::forward (const juce::String& type, const juce::var& params)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("id", "ai");
    o->setProperty ("type", type);
    o->setProperty ("params", params.isObject() ? params : var (new juce::DynamicObject()));
    const auto r = bridge->handle (var (o));
    if (! (bool) r["ok"])
    {
        const auto m = r["error"]["message"].toString();
        throw ToolError { m.isNotEmpty() ? m : "That did not work (" + r["error"]["code"].toString() + ")" };
    }
    return r["result"];
}

Id AiHub::mixOfLane (int i) const
{
    const auto& p = studio.doc.get();
    if (i < 0 || i >= (int) p.lanes.size()) throw ToolError { "There is no track " + juce::String (i) + "; get_project_info lists them" };
    const auto& l = p.lanes[(size_t) i];
    if (l.track != 1) return l.track;
    for (auto& c : p.channels)
        if (c.name == l.name && c.track != 1) return c.track;
    return l.track;
}

juce::String AiHub::describe (const juce::String& tool, const juce::var& a)
{
    juce::String s = tool.replaceCharacter ('_', ' ');
    juce::StringArray bits;
    for (auto* k : { "name", "instrument", "gesture", "shape", "key", "bpm", "action", "parameter_type", "parameter" })
        if (a.hasProperty (k)) bits.add (juce::String (k).replaceCharacter ('_', ' ') + " " + a[k].toString().substring (0, 40));
    for (auto* k : { "track_index", "clip_index", "scene_index", "from_track_index", "volume", "pan" })
        if (a.hasProperty (k)) bits.add (juce::String (k).replaceCharacter ('_', ' ') + " " + a[k].toString());
    if (a["notes"].isArray()) bits.add (juce::String (a["notes"].size()) + " notes");
    if (bits.size() > 0) s << ": " << bits.joinIntoString (", ");
    return s;
}

juce::String AiHub::context() const
{
    const auto& p = studio.doc.get();
    const int bar = (int) std::floor (std::max (0.0, studio.engine.getBeat()) / std::max (1, p.beatsPerBar)) + 1;
    juce::String s;
    s << "Song \"" << p.title << "\": " << juce::String (p.bpm, 1) << " BPM, " << p.beatsPerBar << "/4, key " << keyText (p.key, p.minor) << ", "
      << (studio.engine.isPlaying() ? "playing" : "stopped") << " at bar " << bar << ". Loop " << (p.loop ? "on" : "off") << ", bars "
      << (int) (p.loopStart / std::max<Tick> (1, p.barLength()) + 1) << " to " << (int) (p.loopEnd / std::max<Tick> (1, p.barLength())) << ".\n";
    s << "Tracks (track_index: name):";
    for (int i = 0; i < (int) p.lanes.size(); ++i) s << (i == 0 ? " " : ", ") << i << ": " << p.lanes[(size_t) i].name;
    s << "\n";
    if (const auto* c = studio.selectedChannel())
        s << "Selected channel: \"" << c->name << "\", instrument " << c->inst.label() << ".\n";
    if (const auto* t = p.track (studio.track))
    {
        juce::StringArray fx;
        for (auto& d : t->fx) fx.add (d.label());
        s << "Selected mixer track: \"" << t->name << "\"" << (fx.isEmpty() ? juce::String() : ", effects " + fx.joinIntoString (", ")) << ".\n";
    }
    if (const auto pat = studio.selectedPattern()) s << "Selected pattern: \"" << pat->name << "\".\n";
    return s;
}

void AiHub::note (const Request& r, const juce::String& tool, const juce::var& args, const juce::String& outcome, const juce::String& result)
{
    actions.push_back ({ juce::Time::getCurrentTime(), r.source, tool, describe (tool, args), outcome, result.substring (0, 400) });
    while (actions.size() > 500) actions.pop_front();
    sendChangeMessage();
}

void AiHub::clearLog()
{
    actions.clear();
    sendChangeMessage();
}

void AiHub::call (std::shared_ptr<Request> r, const juce::String& name, const juce::var& args, std::function<void (const juce::var&, bool)> done)
{
    const auto error = [] (const juce::String& m) { return obj ({ { "error", m } }); };
    const auto* t = find (name);
    if (t == nullptr)
    {
        note (*r, name, args, "refused", "no such tool");
        done (error ("Loopblade has no tool called " + name), true);
        return;
    }
    const bool writes = t->writes;
    const auto run = [this, r, t, name, args, done, error, writes]
    {
        var result;
        bool failed = false;
        // every change of one request is one step to undo
        if (writes) studio.doc.openGroup (r->label, r->key);
        try
        {
            result = t->run (args.isObject() ? args : var (new juce::DynamicObject()));
        }
        catch (const ToolError& e)
        {
            result = error (e.message);
            failed = true;
        }
        if (writes) studio.doc.closeGroup();
        if (writes && ! failed) ++r->writes;
        note (*r, name, args, failed ? "failed" : "done", juce::JSON::toString (result, true));
        done (result, failed);
    };
    if (! writes)
    {
        run();
        return;
    }
    const auto p = permission();
    if (p == Permission::readOnly)
    {
        note (*r, name, args, "refused", "read only");
        done (error ("Loopblade lets AI only look, not change (Settings > AI). Tell the person what you would do instead"), true);
        return;
    }
    if (r->teach && r->writes >= 1)
    {
        note (*r, name, args, "refused", "Teach me: one change per turn");
        done (error ("Teach me mode: one change per turn. Explain what you did, then let the person do the next step themselves"), true);
        return;
    }
    if (p == Permission::full || r->allowAll)
    {
        run();
        return;
    }
    if (! ask)
    {
        note (*r, name, args, "denied", "nobody to ask");
        done (error ("The person was not asked, so nothing was changed"), true);
        return;
    }
    ask (r->source, describe (name, args),
         [alive = alive, this, r, run, done, error, name, args] (int answer)
         {
             if (! *alive) return;
             if (answer == 0)
             {
                 note (*r, name, args, "denied", "the person said no");
                 done (error ("The person said no to this change"), true);
                 return;
             }
             if (answer == 2) r->allowAll = true;
             run();
         });
}

// ================================================================ the tools
void AiHub::build()
{
    const auto add = [this] (const char* name, bool writes, const char* description, const char* json, std::function<var (const var&)> run)
    { list.push_back ({ name, description, schema (json), writes, std::move (run) }); };
    const auto at = [] (const var& a) { return obj ({ { "track_index", a["track_index"] }, { "clip_index", a["clip_index"] } }); };
    const auto session = [] (const var& a) { return a["where"].toString() == "session"; };

    // ---------------------------------------------------------- looking
    add ("get_project_info", false,
         "The song as it stands: tempo, time signature, key, whether it plays and where, the loop, every track by its track_index (as every other tool "
         "addresses tracks), scenes, and what is selected. Call it first.",
         R"j({"type":"object","properties":{}})j",
         [this] (const var&)
         {
             auto info = forward ("get_session_info", {});
             const auto& p = studio.doc.get();
             put (info, "key", keyText (p.key, p.minor));
             put (info, "selection", context());
             return info;
         });
    add ("get_track", false, "One track: its clips in the session slots, its devices (by device_index), its volume and pan, its sends.",
         R"j({"type":"object","properties":{"track_index":{"type":"integer"}},"required":["track_index"]})j",
         [this] (const var& a) { return forward ("get_track_info", obj ({ { "track_index", a["track_index"] } })); });
    add ("list_clips", false, "The clips of a track in the arrangement (the song from left to right), by clip_index, with where each starts and how long it is, in beats.",
         R"j({"type":"object","properties":{"track_index":{"type":"integer"}},"required":["track_index"]})j",
         [this] (const var& a) { return forward ("get_arrangement_clips", obj ({ { "track_index", a["track_index"] } })); });
    add ("get_notes", false, "The notes of a clip: pitch (MIDI number, 60 = middle C), start_time and duration in beats from the clip's start, velocity 1-127, and a note_id.",
         R"j({"type":"object","properties":{"track_index":{"type":"integer"},"clip_index":{"type":"integer"},"where":{"type":"string","enum":["arrangement","session"],"description":"arrangement (default) or a session slot"}},"required":["track_index","clip_index"]})j",
         [this, at, session] (const var& a) { return forward (session (a) ? "get_notes" : "get_arrangement_notes", at (a)); });
    add ("list_plugins", false, "Instruments and effects that can be loaded: Loopblade's own and the plug-ins installed on this computer.",
         R"j({"type":"object","properties":{"search":{"type":"string","description":"part of a name, vendor or type"},"kind":{"type":"string","enum":["instrument","effect","any"]}}})j",
         [this] (const var& a)
         {
             const auto search = a["search"].toString().toLowerCase().trim();
             const auto kind = a["kind"].toString();
             juce::Array<var> out;
             const auto wanted = [&] (const juce::String& text, bool instrument)
             {
                 if ((kind == "instrument" && ! instrument) || (kind == "effect" && instrument)) return false;
                 return search.isEmpty() || text.toLowerCase().contains (search);
             };
             for (auto& k : allKinds())
                 if (k.kind != DeviceKind::none && k.kind != DeviceKind::plugin && wanted (juce::String (k.name) + " " + k.blurb, k.instrument) && out.size() < 300)
                     out.add (obj ({ { "name", k.name }, { "type", k.instrument ? "instrument" : "effect" }, { "about", k.blurb }, { "built_in", true } }));
             for (auto& e : studio.library.entries())
                 if (! e.hidden && ! e.hiddenByUser && ! e.quarantined && out.size() < 300
                     && wanted (e.desc.name + " " + e.desc.manufacturerName + " " + e.desc.category, e.desc.isInstrument))
                     out.add (obj ({ { "name", e.desc.name }, { "vendor", e.desc.manufacturerName }, { "type", e.desc.isInstrument ? "instrument" : "effect" } }));
             return obj ({ { "plugins", out }, { "how", "load one onto a track with load_plugin, by its name" } });
         });
    add ("get_device_parameters", false, "The controls of a device on a track: name, value, min and max.",
         R"j({"type":"object","properties":{"track_index":{"type":"integer"},"device_index":{"type":"integer"}},"required":["track_index","device_index"]})j",
         [this] (const var& a) { return forward ("get_device_parameters", obj ({ { "track_index", a["track_index"] }, { "device_index", a["device_index"] } })); });
    add ("get_mixer", false, "Every track's volume, pan, mute, solo, sends and level, the returns and the master.", R"j({"type":"object","properties":{}})j",
         [this] (const var&) { return forward ("get_mix_snapshot", {}); });

    // ---------------------------------------------------------- making and changing
    add ("create_track", true,
         "A new track: a MIDI track (a channel with an instrument, the Synth unless another is named, its own mixer track and a playlist lane) or an audio track. "
         "Answers its track_index.",
         R"j({"type":"object","properties":{"name":{"type":"string"},"kind":{"type":"string","enum":["midi","audio"]},"instrument":{"type":"string","description":"optional: an instrument from list_plugins"}},"required":["name"]})j",
         [this] (const var& a)
         {
             const bool audio = a["kind"].toString() == "audio";
             auto r = forward (audio ? "create_audio_track" : "create_midi_track", obj ({ { "name", a["name"] } }));
             put (r, "track_index", r["index"]);
             if (const auto inst = a["instrument"].toString(); ! audio && inst.isNotEmpty() && ! inst.equalsIgnoreCase ("synth"))
                 put (r, "instrument", forward ("find_and_load_device", obj ({ { "track_index", r["index"] }, { "device_name", inst } })));
             return r;
         });
    add ("create_clip", true,
         "A new empty MIDI clip on a track: in the arrangement at a beat (default), or in a session slot. Answers its clip_index. Then write_notes.",
         R"j({"type":"object","properties":{"track_index":{"type":"integer"},"start_beat":{"type":"number","description":"arrangement: where it starts, in beats from the song's start (bar 1 = beat 0)"},"length_beats":{"type":"number","description":"default 16 (four bars of 4/4)"},"name":{"type":"string"},"where":{"type":"string","enum":["arrangement","session"]},"slot_index":{"type":"integer","description":"session: which slot (scene)"}},"required":["track_index"]})j",
         [this, session] (const var& a)
         {
             if (session (a))
                 return forward ("create_clip", obj ({ { "track_index", a["track_index"] }, { "clip_index", a.getProperty ("slot_index", 0) }, { "length", a.getProperty ("length_beats", 16) } }));
             return forward ("create_native_arrangement_clip",
                             obj ({ { "track_index", a["track_index"] }, { "start_time", a.getProperty ("start_beat", 0) }, { "length", a.getProperty ("length_beats", 16) }, { "name", a["name"] } }));
         });
    add ("write_notes", true,
         "Writes notes into a clip. pitch: MIDI number (60 = middle C, 45 = the A below the bass clef's middle). start_time and duration in beats from the clip's "
         "start. velocity 1-127. replace: clear the clip first.",
         R"j({"type":"object","properties":{"track_index":{"type":"integer"},"clip_index":{"type":"integer"},"where":{"type":"string","enum":["arrangement","session"]},"replace":{"type":"boolean"},"notes":{"type":"array","items":{"type":"object","properties":{"pitch":{"type":"integer"},"start_time":{"type":"number"},"duration":{"type":"number"},"velocity":{"type":"integer"}},"required":["pitch","start_time","duration"]}}},"required":["track_index","clip_index","notes"]})j",
         [this, at, session] (const var& a)
         {
             if ((bool) a.getProperty ("replace", false)) forward (session (a) ? "remove_notes" : "remove_arrangement_notes", at (a));
             auto args = at (a);
             put (args, "notes", a["notes"]);
             return forward (session (a) ? "add_notes" : "add_arrangement_notes", args);
         });
    add ("edit_notes", true, "Changes or removes notes of a clip by their note_id (from get_notes).",
         R"j({"type":"object","properties":{"track_index":{"type":"integer"},"clip_index":{"type":"integer"},"where":{"type":"string","enum":["arrangement","session"]},"modifications":{"type":"array","items":{"type":"object","properties":{"note_id":{"type":"integer"},"pitch":{"type":"integer"},"start_time":{"type":"number"},"duration":{"type":"number"},"velocity":{"type":"integer"}},"required":["note_id"]}},"remove_note_ids":{"type":"array","items":{"type":"integer"}}},"required":["track_index","clip_index"]})j",
         [this, at, session] (const var& a)
         {
             var r = obj ({});
             if (a["modifications"].isArray())
             {
                 auto args = at (a);
                 put (args, "modifications", a["modifications"]);
                 put (r, "modified", forward (session (a) ? "modify_notes" : "modify_arrangement_notes", args));
             }
             if (a["remove_note_ids"].isArray())
             {
                 auto args = at (a);
                 put (args, "note_ids", a["remove_note_ids"]);
                 put (r, "removed", forward (session (a) ? "remove_notes_by_id" : "remove_arrangement_notes_by_id", args));
             }
             return r;
         });
    add ("load_plugin", true, "Loads an instrument or effect onto a track, by its name from list_plugins.",
         R"j({"type":"object","properties":{"track_index":{"type":"integer"},"name":{"type":"string"},"allow_duplicate":{"type":"boolean"}},"required":["track_index","name"]})j",
         [this] (const var& a)
         {
             return forward ("find_and_load_device", obj ({ { "track_index", a["track_index"] }, { "device_name", a["name"] }, { "allow_duplicate", a["allow_duplicate"] } }));
         });
    add ("set_parameter", true, "Sets a control of a device on a track, by its name or index, within its min and max (see get_device_parameters).",
         R"j({"type":"object","properties":{"track_index":{"type":"integer"},"device_index":{"type":"integer"},"parameter":{"type":["string","integer"]},"value":{"type":"number"}},"required":["track_index","device_index","parameter","value"]})j",
         [this] (const var& a)
         {
             auto args = obj ({ { "track_index", a["track_index"] }, { "device_index", a["device_index"] }, { "value", a["value"] } });
             put (args, a["parameter"].isString() ? "parameter_name" : "parameter_index", a["parameter"]);
             return forward ("set_device_parameter", args);
         });
    add ("set_volume_pan", true, "A track's volume (0 to 1, where 0.85 is 0 dB) and pan (-1 left to 1 right).",
         R"j({"type":"object","properties":{"track_index":{"type":"integer"},"volume":{"type":"number"},"pan":{"type":"number"}},"required":["track_index"]})j",
         [this] (const var& a)
         {
             var r = obj ({});
             if (a.hasProperty ("volume")) put (r, "volume", forward ("set_track_volume", obj ({ { "track_index", a["track_index"] }, { "volume", a["volume"] } }))["volume"]);
             if (a.hasProperty ("pan")) put (r, "pan", forward ("set_track_pan", obj ({ { "track_index", a["track_index"] }, { "pan", a["pan"] } }))["pan"]);
             return r;
         });
    add ("set_track", true, "Renames, recolours (color_index 0-69), mutes or solos a track.",
         R"j({"type":"object","properties":{"track_index":{"type":"integer"},"name":{"type":"string"},"color_index":{"type":"integer"},"mute":{"type":"boolean"},"solo":{"type":"boolean"}},"required":["track_index"]})j",
         [this] (const var& a)
         {
             const var t = a["track_index"];
             if (a.hasProperty ("name")) forward ("set_track_name", obj ({ { "track_index", t }, { "name", a["name"] } }));
             if (a.hasProperty ("color_index")) forward ("set_track_color", obj ({ { "track_index", t }, { "color_index", a["color_index"] } }));
             if (a.hasProperty ("mute")) forward ("set_track_mute", obj ({ { "track_index", t }, { "mute", a["mute"] } }));
             if (a.hasProperty ("solo")) forward ("set_track_solo", obj ({ { "track_index", t }, { "solo", a["solo"] } }));
             return forward ("get_track_info", obj ({ { "track_index", t } }));
         });
    add ("delete_track", true, "Deletes a track.", R"j({"type":"object","properties":{"track_index":{"type":"integer"}},"required":["track_index"]})j",
         [this] (const var& a) { return forward ("delete_track", obj ({ { "track_index", a["track_index"] } })); });
    add ("add_automation", true,
         "Automation over an arrangement clip's span, for the track's volume or panning or a device's control: either points [{time in beats from the "
         "clip's start, value}] (volume 0-1, panning -1..1, a device control in its own range), or a shape that moves in time with the song.",
         R"j({"type":"object","properties":{"track_index":{"type":"integer"},"clip_index":{"type":"integer"},"parameter_type":{"type":"string","enum":["volume","panning","device"]},"device_index":{"type":"integer"},"parameter_index":{"type":"integer"},"points":{"type":"array","items":{"type":"object","properties":{"time":{"type":"number"},"value":{"type":"number"}},"required":["time","value"]}},"shape":{"type":"string","enum":["rise","fall","swell","sine","triangle","saw up","saw down","square","random steps","drift","gate","pump","bounce"]},"rate_beats":{"type":"number","description":"one cycle or step, in beats (0.5 = an eighth note)"},"centre":{"type":"number","description":"0-1 of the control's range"},"depth":{"type":"number","description":"0-1 of the control's range"}},"required":["track_index","clip_index","parameter_type"]})j",
         [this] (const var& a)
         {
             auto args = obj ({ { "track_index", a["track_index"] }, { "clip_index", a["clip_index"] }, { "parameter_type", a["parameter_type"] } });
             const auto type = a["parameter_type"].toString();
             if (type == "device")
             {
                 put (args, "device_index", a["device_index"]);
                 put (args, "parameter_index", a["parameter_index"]);
             }
             var points = a["points"];
             if (! points.isArray())
             {
                 // a shape of Motion's over the clip, as the person would draw it in the Motion section
                 const auto clips = forward ("get_arrangement_clips", obj ({ { "track_index", a["track_index"] } }))["clips"];
                 const int ci = (int) a["clip_index"];
                 if (! clips.isArray() || ci < 0 || ci >= clips.size()) throw ToolError { "There is no clip " + a["clip_index"].toString() + " on that track" };
                 const double length = clips[ci]["length"];
                 motion::Settings s;
                 s.shape = motion::Shape::sine;
                 for (int k = 0; k < (int) motion::Shape::count; ++k)
                     if (a["shape"].toString().equalsIgnoreCase (motion::shapeName ((motion::Shape) k))) s.shape = (motion::Shape) k;
                 s.from = 0;
                 s.to = (Tick) std::llround (length * kPpq);
                 s.rate = (Tick) std::llround ((double) a.getProperty ("rate_beats", 1.0) * kPpq);
                 s.centre = (float) (double) a.getProperty ("centre", type == "volume" ? 0.7 : 0.5);
                 s.depth = (float) (double) a.getProperty ("depth", 0.3);
                 double lo = 0, hi = 1;
                 if (type == "panning") lo = -1;
                 if (type == "device")
                 {
                     const auto params = forward ("get_device_parameters", obj ({ { "track_index", a["track_index"] }, { "device_index", a["device_index"] } }))["parameters"];
                     for (int i = 0; params.isArray() && i < params.size(); ++i)
                         if ((int) params[i]["index"] == (int) a["parameter_index"])
                         {
                             lo = params[i]["min"];
                             hi = params[i]["max"];
                         }
                 }
                 juce::Array<var> out;
                 for (auto& q : motion::shape (s)) out.add (obj ({ { "time", (double) q.at / kPpq }, { "value", lo + (hi - lo) * q.value } }));
                 points = out;
             }
             put (args, "points", points);
             return forward ("set_arrangement_automation", args);
         });
    add ("motion_gesture", true,
         "One of Loopblade's Motion gestures on a track: build, drop, wobble, pump, evolve, glitch, tension, open up or darken. It picks the fitting controls "
         "(filters, space, drive, width...) and automates them, over the loop when it is on, else over the given bars from the playhead.",
         R"j({"type":"object","properties":{"gesture":{"type":"string","enum":["build","drop","wobble","pump","evolve","glitch","tension","open up","darken"]},"track_index":{"type":"integer","description":"default: the selected mixer track"},"bars":{"type":"integer"},"amount":{"type":"number","description":"0-1, default 0.7"}},"required":["gesture"]})j",
         [this] (const var& a)
         {
             int g = -1;
             for (int k = 0; k < (int) motion::Gesture::count; ++k)
                 if (a["gesture"].toString().removeCharacters (" ").equalsIgnoreCase (juce::String (motion::gestureName ((motion::Gesture) k)).removeCharacters (" "))) g = k;
             if (g < 0) throw ToolError { "There is no gesture called " + a["gesture"].toString() };
             const Id mix = a.hasProperty ("track_index") ? mixOfLane ((int) a["track_index"]) : studio.track;
             const auto [from, to] = studio.motionSpan (a.hasProperty ("bars") ? juce::jlimit (1, 64, (int) a["bars"]) : -1);
             const auto moves = motion::gesture ((motion::Gesture) g, studio.motionControls (mix), from, to, (float) (double) a.getProperty ("amount", 0.7),
                                                 (juce::uint32) juce::Time::currentTimeMillis());
             if (moves.empty()) throw ToolError { "Nothing on that track fits that gesture" };
             studio.applyMotion (motion::gestureName ((motion::Gesture) g), moves, from, to);
             juce::Array<var> names;
             for (auto& m : moves) names.add (studio.targetName (m.target));
             return obj ({ { "moved", names }, { "from_beat", (double) from / kPpq }, { "to_beat", (double) to / kPpq } });
         });
    add ("sidechain", true, "Makes a track duck under another (a compressor listening to it), as for a bass under a kick.",
         R"j({"type":"object","properties":{"track_index":{"type":"integer","description":"the track that ducks"},"from_track_index":{"type":"integer","description":"the track it ducks under, the kick"}},"required":["track_index","from_track_index"]})j",
         [this] (const var& a)
         {
             const Id track = mixOfLane ((int) a["track_index"]), under = mixOfLane ((int) a["from_track_index"]);
             if (track == 1 || under == 1 || track == under) throw ToolError { "Both need mixer tracks of their own, and two different ones" };
             sidechainDuck (studio, track, under);
             return obj ({ { "ducks", studio.doc.get().track (track)->name }, { "under", studio.doc.get().track (under)->name } });
         });
    add ("set_tempo", true, "The song's tempo in BPM.", R"j({"type":"object","properties":{"bpm":{"type":"number"}},"required":["bpm"]})j",
         [this] (const var& a) { return forward ("set_tempo", obj ({ { "tempo", a["bpm"] } })); });
    add ("set_key", true, "The song's key, which House, the sample library, Auto tune and the piano roll's scale go by. For example \"A minor\" or \"F# major\".",
         R"j({"type":"object","properties":{"key":{"type":"string"}},"required":["key"]})j",
         [this] (const var& a)
         {
             bool minor = true;
             const int k = keyFrom (a["key"].toString(), minor);
             if (k < 0) throw ToolError { "Not a key: " + a["key"].toString() };
             studio.setSongKey (k, minor);
             return obj ({ { "key", keyText (k, minor) } });
         });
    add ("transport", false, "Plays or stops the song.", R"j({"type":"object","properties":{"action":{"type":"string","enum":["play","stop"]}},"required":["action"]})j",
         [this] (const var& a) { return forward (a["action"].toString() == "stop" ? "stop_playback" : "start_playback", {}); });
    add ("launch", false, "Launches a session clip (track_index and slot_index) or a whole scene (scene_index).",
         R"j({"type":"object","properties":{"track_index":{"type":"integer"},"slot_index":{"type":"integer"},"scene_index":{"type":"integer"}}})j",
         [this] (const var& a)
         {
             if (a.hasProperty ("scene_index")) return forward ("fire_scene", obj ({ { "scene_index", a["scene_index"] } }));
             return forward ("fire_clip", obj ({ { "track_index", a["track_index"] }, { "clip_index", a["slot_index"] } }));
         });
}
}
