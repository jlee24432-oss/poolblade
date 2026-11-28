#include "Engine/Freeze.h"
#include <set>

namespace lb
{
bool anyFrozen (const Project& p)
{
    return std::any_of (p.tracks.begin(), p.tracks.end(), [] (auto& t) { return t.frozen.on(); });
}

Tick soundingLength (const Project& p)
{
    Tick n = p.songLength();
    if (n > 0)
        for (auto& t : p.tracks)
            if (t.frozen.on()) n = std::max (n, t.frozen.length);
    return n;
}

std::set<Id> frozenDevices (const Project& p)
{
    std::set<Id> s;
    for (auto& t : p.tracks)
        if (t.frozen.on())
        {
            for (auto& d : t.fx) s.insert (d.id);
            for (auto& c : p.channels)
                if (c.track == t.id) s.insert (c.inst.id);
        }
    return s;
}

Project asPlayed (const Project& song)
{
    Project p = song;
    for (size_t k = 0; k < p.tracks.size(); ++k)
    {
        auto& t = p.tracks[k];
        if (! t.frozen.on()) continue;
        const Id id = t.id;
        t.fx.clear();
        for (auto& c : p.channels)
            if (c.track == id)
            {
                c.inst.kind = DeviceKind::none;
                c.midiTo = 0;
            }
        for (auto& l : p.lanes)
            if (l.track == id)
            {
                std::erase_if (l.clips, [] (auto& c) { return c.type == ClipType::audio; });
                for (auto& s : l.slots)
                    if (s && s->type == ClipType::audio) s.reset();
            }
        Lane l;
        l.id = 0xfe000000u + (Id) k;
        l.name = "frozen";
        l.track = id;
        l.slots.resize (p.scenes.size());
        Clip c;
        c.id = 0xfd000000u + (Id) k;
        c.type = ClipType::audio;
        c.length = t.frozen.length;
        c.audio.file = t.frozen.file;
        c.audio.markers = t.frozen.markers;
        c.audio.warp = true;
        l.clips.push_back (c);
        p.lanes.push_back (std::move (l));
    }
    return p;
}

juce::String cannotFreeze (const Project& p, Id id)
{
    const auto* t = p.track (id);
    if (t == nullptr) return "There is no such track";
    if (id == 1) return "The master cannot be frozen";
    if (t->isReturn) return "A return cannot be frozen: what is sent to it goes on changing";
    if (t->frozen.on()) return "It is frozen already";
    for (auto& o : p.tracks)
    {
        if (o.id == id) continue;
        if (o.id != 1 && o.output == id) return o.name + " plays through it. Freeze that instead";
        for (auto& s : o.sends)
            if (s.to == id) return o.name + " sends to it. Freeze that instead";
    }
    bool any = false;
    for (auto& c : p.channels)
    {
        if (c.track != id) continue;
        any = true;
        const auto* to = p.channel (c.midiTo);
        if (to != nullptr && to->track != id) return c.name + " plays " + to->name + " too, which would fall silent";
    }
    for (auto& l : p.lanes) any = any || (l.track == id && std::any_of (l.clips.begin(), l.clips.end(), [] (auto& c) { return c.type == ClipType::audio; }));
    if (! any) return "Nothing plays on it";
    if (p.songLength() <= 0) return "The playlist is empty. Freezing takes what the playlist plays";
    return {};
}

namespace
{
void noSolos (Project& p)
{
    for (auto& t : p.tracks) t.solo = false;
    for (auto& l : p.lanes) l.solo = false;
    for (auto& c : p.channels) c.solo = false;
    p.loop = false;
}
void holdStill (Project& p, Id track)
{
    const auto moves = [track] (const Target& t) { return (t.kind == Target::Kind::trackGain || t.kind == Target::Kind::trackPan) && t.id == track; };
    for (auto& l : p.lanes) std::erase_if (l.clips, [&] (auto& c) { return c.type == ClipType::automation && moves (c.target); });
    for (auto& m : p.modulators) std::erase_if (m.routes, [&] (auto& r) { return moves (r.target); });
    if (auto* t = p.track (track))
    {
        t->gain = 1;
        t->pan = 0;
        t->mute = false;
    }
}
void plainMaster (Project& p)
{
    holdStill (p, 1);
    p.track (1)->fx.clear();
}
}

Project onlyTrack (Project p, Id id)
{
    noSolos (p);
    holdStill (p, id);
    return p;
}

Project onlyClip (Project p, Id id)
{
    noSolos (p);
    plainMaster (p);
    for (auto& l : p.lanes)
    {
        const bool mine = std::any_of (l.clips.begin(), l.clips.end(), [id] (auto& c) { return c.id == id; });
        std::erase_if (l.clips, [id] (auto& c) { return c.id != id && c.type != ClipType::automation; });
        if (! mine) continue;
        l.mute = false;
        for (auto& c : l.clips)
            if (c.id == id) c.mute = false;
    }
    return p;
}

Project onlyPattern (Project p, Id pattern, Id channel)
{
    noSolos (p);
    plainMaster (p);
    p.lanes.clear();
    auto& l = p.addLane ("bounce");
    const Id lane = l.id;
    const auto c = p.makePatternClip (pattern, 0);
    p.lane (lane)->clips.push_back (c);
    if (channel != 0)
        for (auto& x : p.channels) x.mute = x.id != channel;
    return p;
}

namespace
{
struct OneTap final : TrackTap
{
    Id wanted = 0;
    int late = 0;
    juce::int64 frames = 0;
    std::vector<float> l, r;
    void track (Id id, const juce::AudioBuffer<float>& a, int n, int latency) override
    {
        if (id == wanted)
        {
            late = latency;
            l.resize ((size_t) frames, 0.0f);
            r.resize ((size_t) frames, 0.0f);
            l.insert (l.end(), a.getReadPointer (0), a.getReadPointer (0) + n);
            r.insert (r.end(), a.getReadPointer (1), a.getReadPointer (1) + n);
        }
        if (id == 1) frames += n;
    }
};
}

Bounced bounce (Engine& e, const Project& p, Id track, double from, double to, const std::function<bool (float)>& progress)
{
    Bounced b;
    if (to <= from)
    {
        b.result = juce::Result::fail ("There is nothing to render");
        return b;
    }
    OneTap tap;
    tap.wanted = track;
    bool cancelled = false;
    std::vector<WarpMarker> heard { { 0, 0 } };
    const double rate = e.getRate();
    const bool tempoMoves = [&]
    {
        for (auto& l : p.lanes)
            for (auto& c : l.clips)
                if (c.type == ClipType::automation && c.target.kind == Target::Kind::tempo && ! c.mute) return true;
        return false;
    }();
    const auto watch = [&] (float f)
    {
        // a tempo that moves: where each beat really was
        const double beat = e.getBeat() - from, s = (double) tap.frames / rate;
        if (tempoMoves && e.isPlaying() && beat > heard.back().beat + 0.1 && s > heard.back().seconds + 0.01) heard.push_back ({ beat, s });
        if (progress && ! progress (f)) cancelled = true;
        return ! cancelled;
    };
    auto mix = renderOffline (e, from, to, 10, 512, watch, &tap);
    if (cancelled)
    {
        b.result = juce::Result::fail ("Cancelled");
        return b;
    }
    if (track != 0)
    {
        const int have = std::max (0, (int) tap.l.size() - tap.late);
        mix.setSize (2, have);
        if (have > 0)
        {
            mix.copyFrom (0, 0, tap.l.data() + tap.late, have);
            mix.copyFrom (1, 0, tap.r.data() + tap.late, have);
        }
    }
    const double beats = to - from;
    if (! tempoMoves || heard.size() < 2) heard = { { 0, 0 }, { beats, beats * 60 / p.bpm } };
    const auto& a1 = heard[heard.size() - 2];
    const auto& a2 = heard.back();
    const double perBeat = (a2.seconds - a1.seconds) / std::max (1e-6, a2.beat - a1.beat);
    const double songSeconds = a2.seconds + (beats - a2.beat) * perBeat;
    // the tail, as far as it is heard
    int end = mix.getNumSamples();
    const int least = std::min (end, (int) std::ceil (songSeconds * rate));
    while (end > least && mix.getMagnitude (std::max (least, end - 512), end - std::max (least, end - 512)) < 1e-5f) end = std::max (least, end - 512);
    if (end > least)
    {
        // and out, so that nothing is cut off in the middle
        const int fade = std::min (end - least, (int) (rate * 0.05));
        mix.applyGainRamp (end - fade, fade, 1, 0);
    }
    b.audio.setSize (2, end);
    for (int c = 0; c < 2; ++c)
        if (end > 0) b.audio.copyFrom (c, 0, mix, c, 0, end);
    if (end == 0 || b.audio.getMagnitude (0, end) < 1e-6f)
    {
        b.result = juce::Result::fail ("It is silent, so there is nothing to keep");
        return b;
    }
    const double total = (double) end / rate, last = std::max (beats, a2.beat + (total - a2.seconds) / perBeat);
    if (heard.back().beat < last - 1e-6) heard.push_back ({ last, a2.seconds + (last - a2.beat) * perBeat });
    b.markers = heard;
    b.length = (Tick) std::llround (last * kPpq);
    return b;
}

juce::Result writeBounce (const Bounced& b, double rate, const juce::File& f)
{
    if (b.result.failed()) return b.result;
    if (const auto r = f.getParentDirectory().createDirectory(); r.failed()) return r;
    return writeAudio (b.audio, rate, f, ExportOptions::Format::wav32f);
}

Clip clipOf (Project& p, const Bounced& b, const juce::File& f, const juce::String& name, Tick start)
{
    Clip c;
    c.id = p.newId();
    c.type = ClipType::audio;
    c.name = name;
    c.start = start;
    c.length = std::max<Tick> (30, b.length);
    c.audio.file = f.getFullPathName();
    c.audio.markers = b.markers;
    c.audio.warp = true;
    return c;
}
}
