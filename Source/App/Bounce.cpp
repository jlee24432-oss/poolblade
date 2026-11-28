// Freezing and bouncing, from anywhere in the program.
#include "App/Pages.h"
#include "Engine/Freeze.h"

namespace lb
{
namespace
{
juce::File newFile (Studio& s, const char* folder, const juce::String& name)
{
    auto n = juce::File::createLegalFileName (name).substring (0, 50);
    if (n.isEmpty()) n = "Sound";
    return s.projectFolder().getChildFile (folder).getNonexistentChildFile (n + " " + juce::Time::getCurrentTime().formatted ("%Y%m%d %H%M%S"), ".wav");
}

void render (Studio& s, Shell& sh, const juce::String& title, const Project& song, Id track, double from, double to, const juce::File& file,
             std::function<void (const Bounced&)> done)
{
    auto b = std::make_shared<Bounced>();
    auto p = std::make_shared<Project> (song);
    sh.work (
        title, *p,
        [&s, b, p, track, from, to, file] (const std::function<bool (float)>& progress)
        {
            *b = bounce (s.engine, *p, track, from, to, progress);
            return writeBounce (*b, s.engine.getRate(), file);
        },
        [&s, b, file, done] (juce::Result r)
        {
            if (r.failed())
            {
                s.toast (r.getErrorMessage(), r.getErrorMessage() != "Cancelled");
                return;
            }
            s.engine.assets.loadNow (file.getFullPathName());
            done (*b);
        });
}
}

void freezeTrack (Studio& s, Shell& sh, Id track)
{
    if (const auto why = cannotFreeze (s.doc.get(), track); why.isNotEmpty())
    {
        s.toast (why, true);
        return;
    }
    const auto name = s.doc.get().track (track)->name;
    const auto file = newFile (s, "Frozen", name);
    s.gatherStates();
    render (s, sh, "Freezing " + name, onlyTrack (s.doc.get(), track), track, 0, (double) soundingLength (s.doc.get()) / kPpq, file,
            [&s, track, file, name] (const Bounced& b)
            {
                for (auto& d : frozenDevices (s.doc.get())) s.closeEditor (d);
                s.doc.edit ("Freeze " + name,
                            [&] (Project& p)
                            {
                                if (auto* t = p.track (track)) t->frozen = { file.getFullPathName(), b.markers, b.length };
                            });
                s.toast (name + " is frozen. It plays a recording now; unfreeze it to change it");
            });
}

void unfreezeTrack (Studio& s, Id track)
{
    s.doc.edit ("Unfreeze",
                [track] (Project& p)
                {
                    if (auto* t = p.track (track)) t->frozen = {};
                });
}

void flattenTrack (Studio& s, Id track)
{
    const auto* t = s.doc.get().track (track);
    if (t == nullptr || ! t->frozen.on()) return;
    const auto f = t->frozen;
    const auto name = t->name;
    s.gatherStates();
    s.doc.edit ("Flatten " + name,
                [&] (Project& p)
                {
                    auto& l = p.addLane (name);
                    l.track = track;
                    Clip c;
                    c.id = p.newId();
                    c.type = ClipType::audio;
                    c.name = name;
                    c.length = f.length;
                    c.audio.file = f.file;
                    c.audio.markers = f.markers;
                    const Id lane = l.id;
                    for (auto& o : p.lanes)
                        if (o.id != lane && o.track == track) std::erase_if (o.clips, [] (auto& x) { return x.type == ClipType::audio; });
                    p.lane (lane)->clips.push_back (c);
                    p.track (track)->fx.clear();
                    p.track (track)->frozen = {};
                    std::vector<Id> gone;
                    for (auto& x : p.channels)
                        if (x.track == track) gone.push_back (x.id);
                    for (Id id : gone) p.removeChannel (id);
                });
    s.toast (name + " is audio now. Undo brings the instruments and effects back");
}

void bounceTrack (Studio& s, Shell& sh, Id track)
{
    const auto* t = s.doc.get().track (track);
    if (t == nullptr) return;
    if (s.doc.get().songLength() <= 0)
    {
        s.toast ("The playlist is empty. Bouncing takes what the playlist plays", true);
        return;
    }
    const auto name = t->name;
    const auto file = newFile (s, "Bounced", name);
    render (s, sh, "Bouncing " + name, onlyTrack (s.doc.get(), track), track, 0, (double) soundingLength (s.doc.get()) / kPpq, file,
            [&s, track, file, name] (const Bounced& b)
            {
                s.doc.edit ("Bounce " + name,
                            [&] (Project& p)
                            {
                                const auto* was = p.track (track);
                                if (was == nullptr) return;
                                MixTrack like = *was;
                                auto& n = p.addTrack (name + " bounced");
                                const Id to = n.id;
                                if (track != 1)
                                {
                                    n.gain = like.gain;
                                    n.pan = like.pan;
                                    n.output = like.output;
                                    n.sends = like.sends;
                                    p.track (track)->mute = true;
                                }
                                auto& l = p.addLane (name + " bounced");
                                l.track = to;
                                const Id lane = l.id;
                                auto c = clipOf (p, b, file, name + " bounced", 0);
                                // the whole song on top of itself would be twice as loud
                                c.mute = track == 1;
                                p.lane (lane)->clips.push_back (c);
                            });
                s.toast (track == 1 ? juce::String ("The mix is on a new lane, muted") : name + " is on a track of its own as audio. The one it was made from is muted");
            });
}

void bounceClip (Studio& s, Shell& sh, Id clip, bool toSampler)
{
    const auto* c = s.doc.get().clip (clip);
    if (c == nullptr || c->type == ClipType::automation) return;
    const auto name = c->name;
    const Tick start = c->start;
    const auto file = newFile (s, "Bounced", name);
    const double from = (double) c->start / kPpq, to = (double) (c->start + c->length) / kPpq;
    render (s, sh, "Bouncing " + name, onlyClip (s.doc.get(), clip), 0, from, to, file,
            [&s, clip, file, name, start, toSampler] (const Bounced& b)
            {
                if (toSampler)
                {
                    s.addSampler (file);
                    s.toast (name + " is in a new sampler of the Rack");
                    return;
                }
                s.doc.edit ("Bounce " + name,
                            [&] (Project& p)
                            {
                                Id home = 0;
                                for (auto& l : p.lanes)
                                    for (auto& x : l.clips)
                                        if (x.id == clip)
                                        {
                                            x.mute = true;
                                            home = l.id;
                                        }
                                Lane n = p.addLane (name + " bounced");
                                p.lanes.pop_back();
                                n.clips.push_back (clipOf (p, b, file, name + " bounced", start));
                                size_t at = p.lanes.size();
                                for (size_t i = 0; i < p.lanes.size(); ++i)
                                    if (p.lanes[i].id == home) at = i + 1;
                                p.lanes.insert (p.lanes.begin() + (std::ptrdiff_t) at, std::move (n));
                            });
                s.toast (name + " is audio on the lane under it. The clip itself is muted");
            });
}

void bouncePattern (Studio& s, Shell& sh, Id pattern, Id channel, bool toSampler)
{
    const auto pat = s.doc.get().pattern (pattern);
    if (! pat) return;
    const auto* ch = s.doc.get().channel (channel);
    const auto name = ch != nullptr ? ch->name : pat->name;
    const auto file = newFile (s, "Bounced", name);
    render (s, sh, "Bouncing " + name, onlyPattern (s.doc.get(), pattern, channel), 0, 0, (double) pat->length / kPpq, file,
            [&s, file, name, toSampler] (const Bounced& b)
            {
                if (toSampler)
                {
                    s.addSampler (file);
                    s.toast (name + " is in a new sampler");
                    return;
                }
                s.doc.edit ("Bounce " + name,
                            [&] (Project& p)
                            {
                                auto& l = p.addLane (name + " bounced");
                                const Id lane = l.id;
                                const Tick at = (Tick) std::floor (s.engine.getBeat() / p.beatsPerBar + 0.01) * p.barLength();
                                auto c = clipOf (p, b, file, name + " bounced", at);
                                p.lane (lane)->clips.push_back (c);
                            });
                s.toast (name + " is audio on a new lane of the playlist");
            });
}

void addFreezeMenu (juce::PopupMenu& m, const Studio& s, Id track, int firstId)
{
    const auto* t = s.doc.get().track (track);
    if (t == nullptr) return;
    if (t->frozen.on())
    {
        m.addItem (firstId, "Unfreeze " + t->name);
        m.addItem (firstId + 2, "Flatten " + t->name + " to audio");
    }
    else
        m.addItem (firstId + 1, "Freeze " + t->name, track != 1 && ! t->isReturn);
    m.addItem (firstId + 3, "Bounce " + t->name + " to a new track");
}

bool chooseFreeze (Studio& s, Shell& sh, Id track, int r, int firstId)
{
    switch (r - firstId)
    {
        case 0: unfreezeTrack (s, track); return true;
        case 1: freezeTrack (s, sh, track); return true;
        case 2: flattenTrack (s, track); return true;
        case 3: bounceTrack (s, sh, track); return true;
        default: return false;
    }
}
}
