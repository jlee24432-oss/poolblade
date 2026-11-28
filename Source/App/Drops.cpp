// What can be dragged, and what happens where it is let go. One set of rules for every section.
#include "../../Homebrew/Common/LoopbladeLink.h"      // what Loopblade's own plug-ins understand
#include "Core/Arrange.h"
#include "Core/MidiIO.h"
#include "App/DeckBooth.h"
#include "Core/Generate.h"
#include "App/Pages.h"

namespace lb
{
std::function<void (const juce::File&)> onDeckDrop;

Dropped readDrop (const Studio& s, const juce::var& what)
{
    Dropped d;
    const auto t = what.toString();
    const auto rest = t.fromFirstOccurrenceOf (":", false, false);
    if (t.startsWith ("file:") && juce::File::isAbsolutePath (rest)) d.files.add (rest);
    if (t.startsWith ("plugin:"))
    {
        for (auto& e : s.library.entries())
            if (e.desc.createIdentifierString() == rest) d.plugin = e.ref();
        for (auto& k : allKinds())
            if (rest == k.id && k.kind != DeviceKind::plugin && k.kind != DeviceKind::none) d.kind = k.kind;
    }
    if (t.startsWith ("clip:"))
        if (const auto* c = s.doc.get().clip ((Id) rest.getLargeIntValue())) d.clip = *c;
    if (t.startsWith ("slot:"))
        for (auto& l : s.doc.get().lanes)
            for (auto& x : l.slots)
                if (x && x->id == (Id) rest.getLargeIntValue()) d.clip = *x;
    if (t.startsWith ("pattern:"))
        if (s.doc.get().pattern ((Id) rest.getLargeIntValue())) d.pattern = (Id) rest.getLargeIntValue();
    if (d.clip && d.clip->type == ClipType::audio) d.files.add (d.clip->audio.file);
    if (d.clip && d.clip->type == ClipType::pattern) d.pattern = d.clip->pattern;
    return d;
}

bool Dropped::instrument() const
{
    return plugin ? plugin->instrument : kind != DeviceKind::none && kindInfo (kind).instrument;
}

bool isDrop (const juce::var& what, const char* kinds)
{
    const auto t = what.toString();
    for (auto& k : juce::StringArray::fromTokens (kinds, " ", ""))
        if (t.startsWith (k + ":")) return true;
    return false;
}

juce::String dragLabel (const Studio& s, const juce::String& what)
{
    const auto id = (Id) what.fromFirstOccurrenceOf (":", false, false).getLargeIntValue();
    if (what.startsWith ("effect:"))
    {
        const auto* e = s.doc.get().device (id);
        return e != nullptr ? e->label() : juce::String ("Effect");
    }
    const auto d = readDrop (s, what);
    if (d.plugin) return d.plugin->name;
    if (d.kind != DeviceKind::none) return kindInfo (d.kind).name;
    if (d.clip) return clipLabel (s, *d.clip);
    if (d.pattern != 0)
        if (const auto p = s.doc.get().pattern (d.pattern)) return p->name.isEmpty() ? juce::String ("Pattern") : p->name;
    return d.files.isEmpty() ? juce::String ("Item") : juce::File (d.files[0]).getFileNameWithoutExtension();
}

juce::ScaledImage dragChip (const juce::String& label, const juce::String& hint, bool can)
{
    constexpr int w = 250, h = 60, gap = 14;
    constexpr double scale = 2;
    juce::Image im (juce::Image::ARGB, (int) ((w + gap) * scale), (int) ((h + gap) * scale), true);
    juce::Graphics g (im);
    g.addTransform (juce::AffineTransform::scale ((float) scale));
    const auto shape = cutCorners (juce::Rectangle<float> ((float) gap, (float) gap, (float) w - 2, (float) (hint.isEmpty() ? 34 : h) - 2), 8);
    g.setColour (col::themed (0xf0101722));
    g.fillPath (shape);
    g.setColour (can ? col::greenLight : hint.isEmpty() ? col::silverDark : col::bad);
    g.strokePath (shape, juce::PathStrokeType (1.6f));
    g.setColour (col::white);
    g.setFont (uiFont (16, true));
    g.drawFittedText (label, gap + 12, gap + 3, w - 24, 26, juce::Justification::centredLeft, 1, 0.75f);
    g.setColour (can ? col::greenLight : col::themed (0xffff9a90));
    g.setFont (uiFont (13));
    if (hint.isNotEmpty()) g.drawFittedText (hint, gap + 12, gap + 30, w - 24, 22, juce::Justification::centredLeft, 1, 0.7f);
    return { im, scale };
}

bool startDrag (Studio& s, juce::Component& from, const juce::String& what)
{
    auto* dc = juce::DragAndDropContainer::findParentDragContainerFor (&from);
    if (dc == nullptr || dc->isDragAndDropActive()) return false;
    const juce::Point<int> none;
    dc->startDragging (what, &from, dragChip (dragLabel (s, what), {}, false), false, &none);
    return dc->isDragAndDropActive();
}

// What each section can do with each kind of thing, when it is let go on no place in particular.
juce::String dropWords (const Dropped& d, const juce::String& page)
{
    const bool sound = ! d.files.isEmpty(), notes = d.pattern != 0 && ! sound, device = d.plugin.has_value() || d.kind != DeviceKind::none;
    const auto is = [&] (const char* name) { return page == name; };
    if (! d.any()) return {};
    if (is ("Rack")) return device ? (d.instrument() ? "Add as a new instrument" : "Add to the selected track") : sound ? "Make a new sampler" : "Open this pattern";
    if (is ("Mixer")) return device ? (d.instrument() ? "Add as a new instrument" : "Add to the selected track") : "Put on a new lane of the selected track";
    if (is ("Playlist") || is ("Session"))
        return device ? (d.instrument() ? juce::String ("Add as a new instrument") : juce::String ("Add to the selected track")) : juce::String ("Put on the selected lane");
    if (is ("Record") || is ("Vocals")) return sound ? "Put on the selected lane" : "";
    if (is ("Sampler")) return sound ? "Open in the Sampler" : "";
    if (is ("CD Blade")) return sound ? "Load on a deck" : "";
    juce::ignoreUnused (notes);
    return {};
}

void moveEffect (Studio& s, Id device, Id to, int index, bool copy)
{
    const auto& now = s.doc.get();
    const auto* t = now.track (to);
    const auto* d = now.device (device);
    if (t == nullptr || d == nullptr) return;
    const bool here = std::any_of (t->fx.begin(), t->fx.end(), [device] (auto& x) { return x.id == device; });
    if (! (here && ! copy) && t->fx.size() >= (size_t) kMaxFx)
    {
        s.toast (t->name + " has no room for another effect", true);
        return;
    }
    const auto words = d->label() + (copy ? " copied to " : here ? " moved on " : " moved to ") + t->name;
    s.gatherStates();
    s.doc.edit (copy ? "Copy effect" : "Move effect",
                [&] (Project& p)
                {
                    DeviceModel m = *p.device (device);
                    int at = index;
                    if (copy)
                        m.id = p.newId();
                    else
                        for (auto& x : p.tracks)
                            for (int i = 0; i < (int) x.fx.size(); ++i)
                                if (x.fx[(size_t) i].id == device)
                                {
                                    x.fx.erase (x.fx.begin() + i);
                                    if (x.id == to && i < at) --at;
                                    break;
                                }
                    if (m.sidechain != 0 && (m.sidechain == to || ! p.canRoute (m.sidechain, to))) m.sidechain = 0;
                    auto& fx = p.track (to)->fx;
                    fx.insert (fx.begin() + juce::jlimit (0, (int) fx.size(), at), m);
                });
    s.selectTrack (to);
    s.toast (words);
}

Tick playheadBar (const Studio& s)
{
    return (Tick) std::floor (std::max (0.0, s.engine.getBeat()) / s.doc.get().beatsPerBar + 0.01) * s.doc.get().barLength();
}

void dropOnLane (Studio& s, const Dropped& d, Id lane, Tick at)
{
    if (d.clip || d.pattern != 0)
    {
        s.doc.edit ("Drop on a lane",
                    [&] (Project& p)
                    {
                        auto* l = p.lane (lane);
                        if (l == nullptr) return;
                        Clip c = d.clip ? *d.clip : p.makePatternClip (d.pattern, at);
                        c.id = p.newId();
                        c.start = at;
                        c.mute = false;
                        p.lane (lane)->clips.push_back (c);
                    });
        return;
    }
    for (auto& f : d.files)
    {
        const Id id = s.addAudioClip (lane, at, juce::File (f));
        if (const auto* c = s.doc.get().clip (id)) at += c->length;
    }
}

void dropInSlot (Studio& s, const Dropped& d, Id lane, int scene)
{
    s.doc.edit ("Drop in the session",
                [&] (Project& p)
                {
                    const auto put = [&] (const Clip& c)
                    {
                        while ((int) p.scenes.size() <= scene && (int) p.scenes.size() < kMaxScenes) p.addScene();
                        if (auto* l = p.lane (lane); l != nullptr && scene < (int) l->slots.size()) l->slots[(size_t) scene++] = c;
                    };
                    if (d.clip || d.pattern != 0)
                    {
                        Clip c = d.clip ? *d.clip : p.makePatternClip (d.pattern, 0);
                        c.id = p.newId();
                        c.start = 0;
                        c.mute = false;
                        put (c);
                    }
                    else
                        for (auto& f : d.files) put (s.makeAudioClip (p, juce::File (f), 0));
                });
}

// A mixer track: sounds get a lane that plays through it, effects go on it, instruments play through it.
void dropOnTrack (Studio& s, const Dropped& d, Id track)
{
    if (s.doc.get().track (track) == nullptr) return;
    if (d.plugin || d.kind != DeviceKind::none)
    {
        if (! d.instrument())
        {
            if (d.plugin)
                s.addEffect (track, *d.plugin);
            else
                s.addEffect (track, d.kind);
            return;
        }
        if (d.plugin)
            s.addPlugin (*d.plugin);
        else
            s.addInstrument (d.kind);
        const Id ch = s.channel;
        s.doc.edit ("Route",
                    [=] (Project& p)
                    {
                        if (auto* c = p.channel (ch)) c->track = track;
                    });
        return;
    }
    if (d.files.isEmpty() && d.pattern == 0) return;
    Id lane = 0;
    s.doc.edit ("New lane on a track",
                [&] (Project& p)
                {
                    auto& l = p.addLane (d.files.isEmpty() ? p.track (track)->name : juce::File (d.files[0]).getFileNameWithoutExtension());
                    l.track = track;
                    lane = l.id;
                });
    dropOnLane (s, d, lane, playheadBar (s));
    s.toast ("On a new lane that plays through " + s.doc.get().track (track)->name);
}

// A channel of the rack, or 0 for a new one.
void dropOnChannel (Studio& s, const Dropped& d, Id channel)
{
    const auto* c = s.doc.get().channel (channel);
    if (d.plugin || d.kind != DeviceKind::none)
    {
        if (! d.instrument())
            dropOnTrack (s, d, c != nullptr ? c->track : s.track);
        else if (c != nullptr && d.plugin)
            s.replaceInstrument (channel, *d.plugin);
        else if (c != nullptr)
            s.doc.edit ("Replace instrument",
                        [&] (Project& p)
                        {
                            if (auto* x = p.channel (channel)) x->inst = p.makeDevice (d.kind);
                        });
        else if (d.plugin)
            s.addPlugin (*d.plugin);
        else
            s.addInstrument (d.kind);
        return;
    }
    if (c != nullptr && ! d.files.isEmpty())
    {
        // a sample on a row: the row plays it from now on, with the notes it has
        s.doc.edit ("Replace sound",
                    [&] (Project& p)
                    {
                        auto* x = p.channel (channel);
                        if (x == nullptr) return;
                        if (x->inst.kind != DeviceKind::sampler) x->inst = p.makeDevice (DeviceKind::sampler);
                        x->inst.sample = d.files[0];
                    });
        s.selectChannel (channel);
        s.toast (s.doc.get().channel (channel)->name + " plays " + juce::File (d.files[0]).getFileNameWithoutExtension() + " now");
        return;
    }
    for (auto& f : d.files) s.addSampler (juce::File (f));
    if (d.files.isEmpty() && d.pattern != 0) s.selectPattern (d.pattern);
}

// Anywhere that has no place of its own for it: what makes the most sense in that section.
void dropOnPage (Studio& s, Shell& sh, const Dropped& d, const juce::String& page)
{
    if (dropWords (d, page).isEmpty())
    {
        s.toast (page + " has no use for that. Drag it onto a blade to open another section");
        return;
    }
    const bool lanes = page == "Playlist" || page == "Session" || page == "Record" || page == "Vocals";
    if (page == "CD Blade")
    {
        if (onDeckDrop) onDeckDrop (juce::File (d.files[0]));
    }
    else if (d.plugin || d.kind != DeviceKind::none)
        dropOnChannel (s, d, 0);
    else if (page == "Sampler" && ! d.files.isEmpty())
    {
        s.workFile = d.files[0];
        s.changed();
    }
    else if (page == "Mixer")
        dropOnTrack (s, d, s.track);
    else if (lanes || d.files.isEmpty())
    {
        const auto* l = s.doc.get().lane (s.lane);
        if (l == nullptr && ! s.doc.get().lanes.empty()) l = &s.doc.get().lanes.front();
        if (l == nullptr) return;
        const auto name = l->name;
        dropOnLane (s, d, l->id, playheadBar (s));
        s.toast ("Put on " + name + " at the playhead");
    }
    else
    {
        dropOnChannel (s, d, 0);
        s.toast (d.files.size() > 1 ? juce::String ("Each is in a new sampler of the Rack")
                                    : juce::File (d.files[0]).getFileNameWithoutExtension() + " is in a new sampler of the Rack");
    }
    juce::ignoreUnused (sh);
}

std::function<void (const juce::File&)> onFindKey;
std::function<void()> onShowCheck;

void addShapes (juce::PopupMenu& m, const Studio& s, int first)
{
    for (int i = 0; i < (int) SongShape::count; ++i) m.addItem (first + i, songShapeName ((SongShape) i));
    m.addSeparator();
    for (int d = 0; d < kDecks; ++d)
        m.addItem (first + 20 + d,
                   "Like the song on deck " + juce::String (d == 0 ? "A" : "B") + (s.booth->decks.track (d) != nullptr ? ": " + s.booth->on (d).name() : " (CD Blade)"),
                   s.booth->decks.track (d) != nullptr && ! s.booth->on (d).parts.empty() && s.booth->on (d).bpm > 0);
}

void buildFrom (Studio& s, Shell& sh, Id pattern, int choice)
{
    std::vector<SongPart> parts;
    if (choice >= 0 && choice < (int) SongShape::count) parts = songShape ((SongShape) choice);
    if (const int d = choice - 20; d >= 0 && d < kDecks && s.booth->decks.track (d) != nullptr)
    {
        // how loud each of its parts is says what belongs in it
        const auto& f = s.booth->on (d);
        const auto& a = *s.booth->decks.track (d)->asset;
        std::vector<double> loud;
        for (size_t i = 0; i < f.parts.size(); ++i)
        {
            const double to = i + 1 < f.parts.size() ? f.parts[i + 1] : a.seconds();
            const int from = juce::jlimit (0, std::max (0, a.audio.getNumSamples() - 1), (int) (f.parts[i] * a.rate)),
                      n = juce::jlimit (1, a.audio.getNumSamples() - from, (int) ((to - f.parts[i]) * a.rate));
            loud.push_back (a.audio.getRMSLevel (0, from, n));
        }
        parts = shapeLike (f.parts, loud, a.seconds(), f.bpm, s.doc.get().beatsPerBar);
    }
    SongBuilt r;
    if (parts.empty())
        r.problem = "Its parts are not known";
    else
    {
        // not a step of undo when there is nothing to do
        Project trial = s.doc.get();
        r = buildSong (trial, pattern, parts);
        if (r.problem.isEmpty()) s.doc.edit ("Build a song", [&] (Project& p) { r = buildSong (p, pattern, parts); });
    }
    if (r.problem.isNotEmpty())
    {
        s.toast (r.problem, true);
        return;
    }
    s.setSongMode (true);
    if (! s.engine.isPlaying()) s.engine.seek ((double) r.from / kPpq);
    s.toast ("A song of " + juce::String ((int) ((r.to - r.from) / s.doc.get().barLength())) + " bars in " + juce::String (r.parts) + " parts is in the playlist. Make it yours");
    sh.showPage ("Playlist");
}

namespace
{
// Instruments of the song that take a sound from Loopblade: its own copies of the Homebrew plug-ins
const char* takesSounds (const Channel& c)
{
    if (c.inst.kind != DeviceKind::plugin) return nullptr;
    for (auto* n : { "PUNCH-12", "GRAIN-6", "AC3D", "SCRAPCAT" })
        if (c.inst.plugin.name == n) return n;
    return nullptr;
}
}

void addSendTo (juce::PopupMenu& m, const Studio& studio)
{
    juce::PopupMenu s;
    s.addItem (kSendTo, "The playlist, at the playhead");
    s.addItem (kSendTo + 1, "A new sampler in the Rack");
    s.addItem (kSendTo + 2, "The Sampler, to cut it up");
    s.addSeparator();
    s.addItem (kSendTo + 3, "CD Blade, deck A");
    s.addItem (kSendTo + 4, "CD Blade, deck B");
    s.addSeparator();
    s.addItem (kSendTo + 5, "The key finder");
    s.addItem (kSendTo + 6, "The mix check, as the reference");
    bool first = true;
    const auto& chans = studio.doc.get().channels;
    for (int i = 0; i < (int) chans.size() && i < 64; ++i)
        if (const auto* n = takesSounds (chans[(size_t) i]))
        {
            if (first) s.addSeparator();
            first = false;
            const bool song = juce::String (n) == "SCRAPCAT";
            s.addItem (kSendTo + 20 + i, chans[(size_t) i].name + (song ? ": find its chords" : ": the chosen pad"));
        }
    m.addSubMenu ("Send to", s);
}

bool sendTo (Studio& s, Shell& sh, const juce::File& f, int r)
{
    if (r < kSendTo || r > kSendTo + 6 + 14 + 64) return false;
    if (r >= kSendTo + 20)
    {
        const auto& chans = s.doc.get().channels;
        const int i = r - kSendTo - 20;
        if (i >= (int) chans.size() || takesSounds (chans[(size_t) i]) == nullptr) return true;
        const auto& c = chans[(size_t) i];
        auto* d = s.pluginDevice (c.inst.id);
        if (d == nullptr || ! f.existsAsFile() || ! d->sendMidi (lblink::loadMessage (lblink::kChosenPad, f.getFullPathName())))
            s.toast (c.name + " could not take " + f.getFileName(), true);
        else
            s.toast (f.getFileNameWithoutExtension() + " went to " + c.name);
        return true;
    }
    if (! f.existsAsFile())
    {
        s.toast (f.getFileName() + " is not there any more", true);
        return true;
    }
    if (r == kSendTo)
    {
        const auto* l = s.doc.get().lane (s.lane);
        if (l == nullptr && ! s.doc.get().lanes.empty()) l = &s.doc.get().lanes.front();
        if (l == nullptr)
        {
            s.toast ("The playlist has no lane yet", true);
            return true;
        }
        const auto name = l->name;
        s.addAudioClip (l->id, playheadBar (s), f);
        sh.showPage ("Playlist");
        s.toast ("Put on " + name + " at the playhead");
    }
    if (r == kSendTo + 1)
    {
        s.addSampler (f);
        sh.showPage ("Rack");
    }
    if (r == kSendTo + 2)
    {
        s.workFile = f.getFullPathName();
        sh.showPage ("Sampler");
    }
    if (r == kSendTo + 3 || r == kSendTo + 4)
    {
        s.booth->load (r - kSendTo - 3, f);
        sh.showPage ("CD Blade");
    }
    if (r == kSendTo + 6)
    {
        sh.showPage ("Mixer");
        if (onShowCheck) onShowCheck();
        if (onReference) onReference (f);
    }
    if (r == kSendTo + 5)
    {
        sh.showPage ("Vocals");
        if (onFindKey) onFindKey (f);
    }
    return true;
}

bool keyOfNotes (const Studio& s, int& key, bool& minor)
{
    const auto& p = s.doc.get();
    std::vector<std::pair<int, double>> all;
    const auto take = [&] (const Pattern& pat, double times)
    {
        for (auto& [ch, notes] : pat.notes)
        {
            const auto* c = p.channel (ch);
            if (c == nullptr || c->inst.kind == DeviceKind::drums || c->inst.kind == DeviceKind::slicer || notes.empty()) continue;
            // a row that plays one key only is a drum, whatever plays it
            if (notes.size() > 3 && std::all_of (notes.begin(), notes.end(), [&] (auto& n) { return n.key == notes.front().key; })) continue;
            for (auto& n : notes) all.push_back ({ n.key, (double) n.length / kPpq * times });
        }
    };
    for (auto& l : p.lanes)
        for (auto& c : l.clips)
            if (c.type == ClipType::pattern && ! c.mute && ! l.mute)
                if (const auto pat = p.pattern (c.pattern)) take (*pat, (double) c.length / (double) std::max<Tick> (1, pat->length));
    if (all.empty())
        for (auto& pat : p.patterns) take (*pat, 1);
    const auto k = gen::findKey (all);
    if (k.root < 0) return false;
    key = k.root;
    minor = k.scale != gen::Scale::major && k.scale != gen::Scale::mixolydian;
    return true;
}

bool isDropFile (const juce::String& f)
{
    return isSoundFile (f) || isMidiFile (f);
}

Dropped droppedFiles (Studio& s, const juce::StringArray& files, Id channel)
{
    Dropped d;
    for (auto& f : files)
    {
        if (isSoundFile (f)) d.files.add (f);
        if (! isMidiFile (f) || d.pattern != 0) continue;
        const auto r = readMidi (juce::File (f), s.doc.get().beatsPerBar);
        if (r.problem.isNotEmpty())
        {
            s.toast (r.problem, true);
            continue;
        }
        Id made = 0;
        s.doc.edit ("MIDI file", [&] (Project& p) { made = importMidi (p, r, juce::File (f).getFileNameWithoutExtension(), channel); });
        if (made == 0) continue;
        d.pattern = made;
        int notes = 0;
        for (auto& t : r.tracks) notes += (int) t.notes.size();
        s.toast (juce::File (f).getFileNameWithoutExtension() + ": " + juce::String (notes) + " notes in a new pattern" +
                 (channel == 0 && r.tracks.size() > 1 ? ", " + juce::String ((int) r.tracks.size()) + " instruments" : juce::String()));
    }
    return d;
}

juce::File midiOf (Studio& s, Id pattern)
{
    const auto pat = s.doc.get().pattern (pattern);
    if (pat == nullptr) return {};
    const auto f = s.projectFolder().getChildFile ("MIDI").getChildFile (juce::File::createLegalFileName (pat->name.isEmpty() ? juce::String ("Pattern") : pat->name) + ".mid");
    return writePatternMidi (s.doc.get(), *pat, f) ? f : juce::File();
}

bool isSoundFile (const juce::String& f)
{
    return juce::File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg;m4a;aac;mp4;wma");
}
}
