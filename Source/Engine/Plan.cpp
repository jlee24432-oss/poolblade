#include "Engine/Plan.h"
#include "Core/Groove.h"
#include <algorithm>
#include <functional>
#include <set>

namespace lb
{
float faderToGain (float n)
{
    return 2 * n * n * n;
}
float gainToFader (float g)
{
    return std::cbrt (std::max (0.0f, g) / 2);
}
double normToBpm (float n)
{
    return 60 + 140.0 * n;
}
float bpmToNorm (double b)
{
    return (float) juce::jlimit (0.0, 1.0, (b - 60) / 140);
}

namespace
{
double toBeats (Tick t)
{
    return (double) t / (double) kPpq;
}

template <typename M>
auto* look (M& m, Id id)
{
    auto it = m.find (id);
    return it == m.end() ? nullptr : it->second.get();
}


// Processing order for things that feed each other. next (i) lists what i feeds.
std::vector<int> topological (int n, const std::function<std::vector<int> (int)>& next)
{
    std::vector<int> state ((size_t) n, 0), order;
    std::function<void (int)> visit = [&] (int i)
    {
        if (state[(size_t) i] != 0) return;
        state[(size_t) i] = 1;
        for (int k : next (i))
            if (k >= 0 && k < n) visit (k);
        order.push_back (i);
    };
    for (int i = 0; i < n; ++i) visit (i);
    std::reverse (order.begin(), order.end());
    return order;
}
}

Device* PlanBuilder::device (Id id) const
{
    auto it = devices.find (id);
    return it == devices.end() ? nullptr : it->second.device.get();
}
TrackRt* PlanBuilder::track (Id id) const
{
    return look (tracks, id);
}
ChannelRt* PlanBuilder::channel (Id id) const
{
    return look (channels, id);
}
LaneRt* PlanBuilder::lane (Id id) const
{
    return look (lanes, id);
}

void PlanBuilder::setRate (double r)
{
    rate = r;
    for (auto& [id, d] : devices) d.device->prepare (rate, kMaxBlock);
    edges.clear();
    for (auto& [id, t] : tracks) t->started = false;
    for (auto& [id, l] : lanes)
    {
        l->player.forget();
        l->under.forget();
    }
}

void PlanBuilder::retryPlugin (Id id)
{
    devices.erase (id);
}

DevicePtr PlanBuilder::ensure (const DeviceModel& m, AssetPool& pool)
{
    auto it = devices.find (m.id);
    if (it != devices.end() && (it->second.kind != m.kind || it->second.identifier != m.plugin.identifier))
    {
        if (onDeviceRemoved) onDeviceRemoved (m.id, *it->second.device);
        devices.erase (it);
        it = devices.end();
    }
    if (it == devices.end())
    {
        DevicePtr d;
        if (m.kind == DeviceKind::plugin)
            d = makePlugin ? makePlugin (m) : DevicePtr();
        else
            d = kindInfo (m.kind).instrument ? makeInstrument (m.kind) : makeEffect (m.kind);
        if (! d) return {};
        d->update (m, pool);
        d->prepare (rate, kMaxBlock);
        it = devices.emplace (m.id, Entry { d, m.kind, m.plugin.identifier }).first;
    }
    else
        it->second.device->update (m, pool);
    return it->second.device;
}

std::shared_ptr<EdgeRt> PlanBuilder::edge (EdgeKey key, int delay)
{
    std::shared_ptr<EdgeRt> e;
    if (auto it = edges.find (key); it != edges.end() && (delay == 0 || it->second->line.size >= delay + kMaxBlock)) e = it->second;
    if (! e)
    {
        e = std::make_shared<EdgeRt>();
        if (delay > 0) e->line.prepare (delay);
        e->gain.prepare (rate);
    }
    usedEdges[key] = e;
    return e;
}

std::unique_ptr<Plan> PlanBuilder::build (const Project& p, AssetPool& pool)
{
    auto plan = std::make_unique<Plan>();
    plan->bpm = p.bpm;
    plan->beatsPerBar = p.beatsPerBar;
    plan->loop = p.loop;
    plan->loopStart = toBeats (p.loopStart);
    plan->loopEnd = toBeats (p.loopEnd);
    plan->launchQuantum = toBeats (p.launchQuantum);
    plan->songEnd = toBeats (p.songLength());

    // ---- forget what is gone
    std::set<Id> live = resting;
    p.forEachDevice ([&] (auto& d) { live.insert (d.id); });
    for (auto it = devices.begin(); it != devices.end();)
        if (! live.contains (it->first))
        {
            if (onDeviceRemoved) onDeviceRemoved (it->first, *it->second.device);
            it = devices.erase (it);
        }
        else
            ++it;
    std::erase_if (channels, [&] (auto& x) { return p.channel (x.first) == nullptr; });
    std::erase_if (tracks, [&] (auto& x) { return p.track (x.first) == nullptr; });
    std::erase_if (lanes, [&] (auto& x) { return p.lane (x.first) == nullptr; });
    usedEdges.clear();

    // ---- tracks in order
    const int nt = (int) p.tracks.size();
    auto trackIndex = [&] (Id id)
    {
        for (int i = 0; i < nt; ++i)
            if (p.tracks[(size_t) i].id == id) return i;
        return 0;
    };
    const auto order = topological (nt,
                                    [&] (int i)
                                    {
                                        std::vector<int> out;
                                        auto& t = p.tracks[(size_t) i];
                                        if (t.id != 1) out.push_back (trackIndex (t.output));
                                        for (auto& s : t.sends) out.push_back (trackIndex (s.to));
                                        for (int k = 0; k < nt; ++k)
                                            for (auto& d : p.tracks[(size_t) k].fx)
                                                if (d.sidechain == t.id) out.push_back (k);
                                        return out;
                                    });
    // how far each track is from the sources: tracks at the same level do not depend on each other
    std::vector<int> level ((size_t) nt, 0);
    for (int i : order)
    {
        auto& t = p.tracks[(size_t) i];
        const auto push = [&] (int k) { level[(size_t) k] = std::max (level[(size_t) k], level[(size_t) i] + 1); };
        if (t.id != 1) push (trackIndex (t.output));
        for (auto& s : t.sends) push (trackIndex (s.to));
        for (int k = 0; k < nt; ++k)
            for (auto& d : p.tracks[(size_t) k].fx)
                if (d.sidechain == t.id) push (k);
    }
    std::vector<int> at ((size_t) nt);      // model index -> plan index
    {
        int k = 0;
        std::vector<int> sorted;
        for (int i : order)
            if (p.tracks[(size_t) i].id != 1) sorted.push_back (i);
        for (int i : order)
            if (p.tracks[(size_t) i].id == 1) sorted.push_back (i);
        std::stable_sort (sorted.begin(), sorted.end() - 1, [&] (int a, int b) { return level[(size_t) a] < level[(size_t) b]; });
        for (int q = 0; q < nt;)
        {
            int end = q + 1;
            while (end < nt - 1 && q < nt - 1 && level[(size_t) sorted[(size_t) end]] == level[(size_t) sorted[(size_t) q]]) ++end;
            plan->trackStages.emplace_back (q, end);
            q = end;
        }
        for (int i : sorted) at[(size_t) i] = k++;
        plan->tracks.resize ((size_t) nt);
        for (int i : sorted)
        {
            auto& t = p.tracks[(size_t) i];
            auto& pt = plan->tracks[(size_t) at[(size_t) i]];
            pt.id = t.id;
            auto& rt = tracks[t.id];
            if (! rt)
            {
                rt = std::make_shared<TrackRt>();
                for (auto* s : { &rt->l, &rt->r, &rt->open }) s->prepare (rate);
                rt->width.prepare (rate, 20);
            }
            pt.rt = rt;
            pt.gain = t.gain;
            pt.pan = t.pan;
            pt.width = t.mono ? 0.0f : t.width;
            for (auto& d : t.fx)
            {
                if (d.kind == DeviceKind::none) continue;
                if (auto dev = ensure (d, pool))
                {
                    PlanFx fx;
                    fx.id = d.id;
                    fx.device = dev;
                    fx.side.track = d.sidechain != 0 ? -2 : -1;      // filled in below
                    pt.fx.push_back (fx);
                }
            }
            // racks: each member goes to its rack's chain, and the rack runs it
            for (size_t f = 0; f < pt.fx.size(); ++f)
            {
                const auto* dm = p.device (pt.fx[f].id);
                if (dm == nullptr) continue;
                if (dm->kind == DeviceKind::rack)
                {
                    for (int c = 0; c < RackRt::kChains; ++c) pt.fx[f].chainOn[c] = (size_t) (8 + c) < dm->labels.size() && dm->labels[(size_t) (8 + c)].isNotEmpty();
                    continue;
                }
                if (dm->rack == 0) continue;
                for (size_t r = 0; r < f; ++r)
                    if (pt.fx[r].id == dm->rack)
                    {
                        pt.fx[f].inRack = (int) r;
                        const int c = juce::jlimit (0, RackRt::kChains - 1, dm->chain);
                        pt.fx[r].chains[c].push_back ((int) f);
                        pt.fx[r].chainOn[c] = true;
                    }
            }
        }
    }
    auto planTrack = [&] (Id id) { return at[(size_t) trackIndex (id)]; };

    // ---- mute and solo
    const bool anySolo = std::any_of (p.tracks.begin(), p.tracks.end(), [] (auto& t) { return t.solo; });
    auto leadsTo = [&] (Id from, Id to)
    {
        for (int hops = 0; from != 0 && hops < kMaxTracks; ++hops)
        {
            if (from == to) return true;
            auto* t = p.track (from);
            from = t != nullptr && from != 1 ? t->output : 0;
        }
        return false;
    };
    for (auto& t : p.tracks)
    {
        bool open = ! t.mute;
        if (anySolo && t.id != 1 && ! t.isReturn)
            open = open && std::any_of (p.tracks.begin(), p.tracks.end(), [&] (auto& s) { return s.solo && (leadsTo (t.id, s.id) || leadsTo (s.id, t.id)); });
        plan->tracks[(size_t) planTrack (t.id)].audible = open;
    }

    // ---- channels
    const int nc = (int) p.channels.size();
    auto channelIndex = [&] (Id id)
    {
        for (int i = 0; i < nc; ++i)
            if (p.channels[(size_t) i].id == id) return i;
        return -1;
    };
    auto corder = topological (nc, [&] (int i) { return std::vector<int> { channelIndex (p.channels[(size_t) i].midiTo) }; });
    const bool channelSolo = std::any_of (p.channels.begin(), p.channels.end(), [] (auto& c) { return c.solo; });
    std::vector<int> depth ((size_t) nc, 0);      // how many channels feed notes to this one, in a chain
    for (int i : corder)
        if (const int k = channelIndex (p.channels[(size_t) i].midiTo); k >= 0) depth[(size_t) k] = std::max (depth[(size_t) k], depth[(size_t) i] + 1);
    std::stable_sort (corder.begin(), corder.end(), [&] (int a, int b) { return depth[(size_t) a] < depth[(size_t) b]; });
    for (int q = 0; q < nc;)
    {
        int end = q + 1;
        while (end < nc && depth[(size_t) corder[(size_t) end]] == depth[(size_t) corder[(size_t) q]]) ++end;
        plan->channelStages.emplace_back (q, end);
        q = end;
    }
    for (int i : corder)
    {
        auto& c = p.channels[(size_t) i];
        PlanChannel pc;
        pc.id = c.id;
        pc.rootKey = c.rootKey;
        pc.device = c.inst.kind == DeviceKind::none ? DevicePtr() : ensure (c.inst, pool);
        auto& rt = channels[c.id];
        if (! rt)
        {
            rt = std::make_shared<ChannelRt>();
            rt->l.prepare (rate);
            rt->r.prepare (rate);
            rt->notePan.prepare (rate, 1);
        }
        pc.rt = rt;
        pc.gain = c.gain;
        pc.velocity = c.velocity;
        pc.pan = c.pan;
        pc.bendRange = c.bendRange;
        pc.audible = ! c.mute && (! channelSolo || c.solo);
        pc.out.track = planTrack (c.track);
        plan->channels.push_back (std::move (pc));
    }
    for (auto& pc : plan->channels)
        if (auto* c = p.channel (pc.id); c != nullptr && c->midiTo != 0) pc.midiTo = plan->findChannel (c->midiTo);
    for (auto& c : p.channels) plan->rackOrder.push_back (plan->findChannel (c.id));

    // ---- latency: everything that meets is delayed to the slowest
    std::vector<int> in ((size_t) nt, 0), out ((size_t) nt, 0);
    std::vector<std::vector<int>> prefix ((size_t) nt);
    auto latencyOf = [] (const DevicePtr& d) { return d && ! d->bypass.load() ? juce::jlimit (0, 1 << 20, d->latency()) : 0; };
    for (auto& pc : plan->channels) in[(size_t) pc.out.track] = std::max (in[(size_t) pc.out.track], latencyOf (pc.device));
    for (int k = 0; k < nt; ++k)
    {
        auto& pt = plan->tracks[(size_t) k];
        auto& model = *p.track (pt.id);
        auto& pre = prefix[(size_t) k];
        int sum = 0;
        for (auto& fx : pt.fx)
        {
            // a rack's members are heard where the rack is
            const int here = fx.inRack >= 0 ? pre[(size_t) fx.inRack] : sum;
            pre.push_back (here);
            if (fx.side.track == -2)
            {
                fx.side.track = planTrack (p.device (fx.id)->sidechain);
                in[(size_t) k] = std::max (in[(size_t) k], out[(size_t) fx.side.track] - here);
            }
            if (fx.inRack >= 0) continue;
            if (const auto* dm = p.device (fx.id); dm != nullptr && dm->kind == DeviceKind::rack)
            {
                // as late as its slowest chain; the others are held back to meet it
                int chainLatency[RackRt::kChains] {}, most = 0;
                for (int c = 0; c < RackRt::kChains; ++c)
                {
                    for (int member : fx.chains[c]) chainLatency[c] += latencyOf (pt.fx[(size_t) member].device);
                    if (fx.chainOn[c]) most = std::max (most, chainLatency[c]);
                }
                for (int c = 0; c < RackRt::kChains; ++c) fx.chainDelay[c] = fx.chainOn[c] ? most - chainLatency[c] : 0;
                auto& kept = racks[fx.id];
                if (! kept || kept->prepared < most)
                {
                    kept = std::make_shared<RackRt>();      // a plan still playing may use the old one
                    for (auto& line : kept->lines) line.prepare (most);
                    for (auto& s : kept->level) s.prepare (rate, 10);
                    kept->prepared = most;
                }
                fx.rack = kept;
                sum += latencyOf (fx.device) + most;
                continue;
            }
            sum += latencyOf (fx.device);
        }
        out[(size_t) k] = in[(size_t) k] + sum;
        pt.latency = out[(size_t) k];
        auto feed = [&] (Id to, float gain)
        {
            PlanEdge e;
            e.track = planTrack (to);
            e.gain = gain;
            in[(size_t) e.track] = std::max (in[(size_t) e.track], out[(size_t) k]);
            pt.outs.push_back (e);
        };
        if (pt.id != 1)
        {
            feed (model.output, 1);
            for (auto& s : model.sends) feed (s.to, s.gain);
        }
    }
    for (auto& pc : plan->channels)
    {
        pc.out.delay = in[(size_t) pc.out.track] - latencyOf (pc.device);
        pc.out.rt = edge ({ 0, pc.id, 0 }, pc.out.delay);
    }
    for (int k = 0; k < nt; ++k)
    {
        auto& pt = plan->tracks[(size_t) k];
        for (size_t f = 0; f < pt.fx.size(); ++f)
            if (auto& s = pt.fx[f].side; s.track >= 0)
            {
                s.delay = in[(size_t) k] + prefix[(size_t) k][f] - out[(size_t) s.track];
                s.rt = edge ({ 1, pt.fx[f].id, plan->tracks[(size_t) s.track].id }, s.delay);
            }
        int kind = 2;
        for (auto& e : pt.outs)
        {
            e.delay = in[(size_t) e.track] - out[(size_t) k];
            e.rt = edge ({ kind, pt.id, plan->tracks[(size_t) e.track].id }, e.delay);
            kind = 3;
        }
    }
    plan->latency = out[(size_t) plan->master()];
    // waking helpers costs more than it saves until there is enough to do
    int heavy = 0;
    p.forEachDevice ([&heavy] (auto& d) { heavy += d.bypass ? 0 : d.kind == DeviceKind::plugin ? 4 : d.kind == DeviceKind::synth || d.kind == DeviceKind::reverb ? 1 : 0; });
    plan->worthSharing = heavy >= 8;

    // ---- patterns
    for (auto& pat : p.patterns)
    {
        PlanPattern pp;
        pp.id = pat->id;
        pp.length = toBeats (pat->length);
        for (auto& [ch, notes] : pat->notes)
        {
            const int index = plan->findChannel (ch);
            if (index < 0 || notes.empty()) continue;
            PlanPattern::Part part { index, {} };
            part.notes.reserve (notes.size());
            for (auto& n : notes)
                if (n.start < pat->length)
                {
                    const auto o = played (*pat, ch, n);
                    part.notes.push_back ({ toBeats (o.start), toBeats (o.start + o.length), (juce::uint8) o.key, o.velocity, o.deviation, o.chance, o.release, o.pan, o.slide });
                }
            std::sort (part.notes.begin(), part.notes.end(), [] (auto& a, auto& b) { return a.start < b.start; });
            pp.parts.push_back (std::move (part));
        }
        plan->patterns.push_back (std::move (pp));
    }
    auto patternIndex = [&] (Id id)
    {
        for (size_t i = 0; i < p.patterns.size(); ++i)
            if (p.patterns[i]->id == id) return (int) i;
        return -1;
    };

    // ---- lanes
    auto compile = [&] (const Clip& c, PlanClip& pc) -> bool
    {
        pc.id = c.id;
        pc.type = c.type;
        pc.start = toBeats (c.start);
        pc.end = toBeats (c.start + c.length);
        pc.length = toBeats (c.length);
        pc.offset = toBeats (c.offset);
        pc.fadeIn = toBeats (c.fadeIn);
        pc.fadeOut = toBeats (c.fadeOut);
        pc.fadeInBend = c.fadeInBend;
        pc.fadeOutBend = c.fadeOutBend;
        pc.followA = c.followA;
        pc.followB = c.followB;
        pc.followChance = c.followChance;
        switch (c.type)
        {
            case ClipType::pattern: pc.pattern = patternIndex (c.pattern); return pc.pattern >= 0;
            case ClipType::automation:
                pc.target = c.target;
                pc.points = c.points;
                if (auto it = devices.find (c.target.id); c.target.kind == Target::Kind::device && it != devices.end()) pc.device = it->second.device;
                return c.target.kind != Target::Kind::none && ! c.points.empty();
            case ClipType::audio:
            {
                auto& a = pc.audio;
                a.asset = pool.find (c.audio.file);
                if (! a.asset) return false;
                a.warp = c.audio.warp && c.audio.markers.size() >= 2;
                a.tonal = c.audio.tonal;
                a.complex = c.audio.complex;
                a.reverse = c.audio.reverse;
                a.gain = c.audio.gain;
                a.pitch = std::exp2 (c.audio.semitones / 12.0);
                a.loopBeats = toBeats (c.loopLength);
                for (auto& m : c.audio.markers) a.markers.push_back ({ m.beat, m.seconds * a.asset->rate });
                return true;
            }
        }
        return false;
    };
    const bool laneSolo = std::any_of (p.lanes.begin(), p.lanes.end(), [] (auto& l) { return l.solo; });
    for (auto& l : p.lanes)
    {
        PlanLane pl;
        pl.id = l.id;
        auto& rt = lanes[l.id];
        if (! rt) rt = std::make_shared<LaneRt>();
        pl.rt = rt;
        pl.audible = ! l.mute && (! laneSolo || l.solo);
        pl.track = planTrack (l.track);
        pl.input = l.input;
        pl.monitor = l.monitor;
        pl.voice = l.role == 2;
        pl.inputGain = juce::Decibels::decibelsToGain (l.inputGain);
        // how long a clip's content takes to go round: a pattern's length, an audio clip's loop; 0 when it does not
        const auto roundOf = [&] (const Clip& c) -> Tick
        {
            if (c.type == ClipType::pattern)
                if (auto pat = p.pattern (c.pattern)) return pat->length;
            if (c.type == ClipType::audio) return c.loopLength;
            return 0;
        };
        // a clip's envelopes as automation clips of its own, with the same place
        const auto envelopesOf = [&] (const Clip& c, const PlanClip& parent, bool slot, std::vector<PlanClip>& into)
        {
            const Tick period = roundOf (c);
            for (auto& e : c.envelopes)
            {
                if (e.target.kind == Target::Kind::clipGain) continue;      // the clip plays it itself (gainPoints)
                Clip a;
                a.id = c.id;
                a.type = ClipType::automation;
                a.start = c.start;
                a.length = c.length;
                a.offset = c.offset;
                a.target = e.target;
                if (slot || period <= 0)
                    a.points = e.points;
                else
                    // unrolled over the clip, round after round
                    for (Tick k = c.offset / period; k * period < c.offset + c.length && a.points.size() < 20000 && k < c.offset / period + 512; ++k)
                        for (auto pt : e.points)
                            if (pt.at < period)
                            {
                                pt.at += k * period;
                                a.points.push_back (pt);
                            }
                PlanClip pc;
                if (! compile (a, pc)) continue;
                pc.start = parent.start;
                pc.end = parent.end;
                if (slot) pc.length = toBeats (period);      // a slot's envelope goes round with it
                into.push_back (std::move (pc));
                plan->hasAutomation = true;
            }
        };
        const auto clipGainOf = [] (const Clip& c, PlanClip& pc)
        {
            for (auto& e : c.envelopes)
                if (e.target.kind == Target::Kind::clipGain && c.type == ClipType::audio) pc.gainPoints = e.points;
        };
        for (auto& c : l.clips)
        {
            PlanClip pc;
            if (c.mute || ! compile (c, pc)) continue;
            clipGainOf (c, pc);
            if (c.type == ClipType::automation) plan->hasAutomation = true;
            if (c.type == ClipType::audio)
            {
                plan->audioEdges.push_back (pc.start);
                plan->audioEdges.push_back (pc.end);
                if (pc.fadeIn > 0) plan->audioEdges.push_back (pc.start + pc.fadeIn);
            }
            const PlanClip parent = pc;
            pl.clips.push_back (std::move (pc));
            envelopesOf (c, parent, false, pl.clips);      // right after it: the clips stay in order of start
        }
        for (auto& s : l.slots)
        {
            PlanClip pc;
            if (! s || ! compile (*s, pc)) continue;
            clipGainOf (*s, pc);
            // a follow action is due after its own time, or after the clip has gone round once
            const Tick round = roundOf (*s);
            pc.followAfter = toBeats (s->followAfter > 0 ? s->followAfter : round > 0 ? round : s->length);
            envelopesOf (*s, pc, true, pl.slotEnvs);
            pl.slots.push_back (std::move (pc));
        }
        plan->laneDelays.push_back (in[(size_t) pl.track]);
        plan->laneEdges.push_back (edge ({ 4, l.id, 0 }, in[(size_t) pl.track]));
        plan->lanes.push_back (std::move (pl));
    }
    std::sort (plan->audioEdges.begin(), plan->audioEdges.end());
    for (int li = 0; li < (int) plan->lanes.size(); ++li)
        for (int ci = 0; ci < (int) (plan->lanes[(size_t) li].clips.size() + plan->lanes[(size_t) li].slotEnvs.size()); ++ci)
        {
            auto& lane = plan->lanes[(size_t) li];
            const bool slot = ci >= (int) lane.clips.size();
            const int index = slot ? ci - (int) lane.clips.size() : ci;
            const auto& c = slot ? lane.slotEnvs[(size_t) index] : lane.clips[(size_t) index];
            if (c.type != ClipType::automation) continue;
            if (c.target.kind == Target::Kind::tempo) plan->hasTempo = true;
            PlanAuto a;
            if (c.target.kind == Target::Kind::device) a.device = c.device;
            if (c.target.kind == Target::Kind::channelGain || c.target.kind == Target::Kind::channelPan) a.channel = plan->findChannel (c.target.id);
            if (c.target.kind == Target::Kind::trackGain || c.target.kind == Target::Kind::trackPan)
                for (int k = 0; k < (int) plan->tracks.size(); ++k)
                    if (plan->tracks[(size_t) k].id == c.target.id) a.track = k;
            if (! a.device && a.channel < 0 && a.track < 0) continue;
            auto it = std::find_if (plan->autos.begin(), plan->autos.end(), [&a] (auto& x) { return x.device == a.device && x.channel == a.channel && x.track == a.track; });
            if (it == plan->autos.end()) it = plan->autos.insert (it, a);
            PlanAuto::Part part { li, index };
            part.slot = slot;
            part.period = slot ? c.length : 0;
            it->parts.push_back (part);
        }
    // ---- what the racks' macros move
    for (auto& pt : plan->tracks)
        for (auto& fx : pt.fx)
            if (fx.rack != nullptr)
                if (const auto* dm = p.device (fx.id))
                    for (auto& m : dm->maps)
                    {
                        auto it = devices.find (m.device);
                        if (it == devices.end() || ! it->second.device || fx.maps.size() >= (size_t) RackRt::kMostMaps) continue;
                        fx.maps.push_back ({ it->second.device, m.macro, m.param, m.from, m.to });
                    }
    // ---- modulators
    std::map<Id, ModKept> keptNow;
    for (auto& m : p.modulators)
    {
        PlanMod x;
        x.m = m;
        auto& kept = keptNow[m.id] = modsKept.contains (m.id) ? modsKept[m.id] : ModKept { std::make_shared<std::atomic<float>> (0.0f), std::make_shared<float> (0.0f) };
        x.shown = kept.shown;
        x.level = kept.level;
        for (int k = 0; k < (int) plan->tracks.size(); ++k)
            if (plan->tracks[(size_t) k].id == m.source) x.source = k;
        for (auto& r : m.routes)
        {
            PlanMod::Route q;
            q.amount = r.amount;
            q.base = r.base;
            q.param = r.target.param;
            if (r.target.kind == Target::Kind::device)
            {
                if (auto it = devices.find (r.target.id); it != devices.end()) q.device = it->second.device;
                if (const auto* dm = p.device (r.target.id); dm != nullptr && dm->kind != DeviceKind::plugin)
                {
                    const auto& info = kindInfo (dm->kind).params;
                    if (q.param >= (int) info.size() || q.param >= (int) dm->params.size()) continue;
                    q.base = info[(size_t) q.param].toNorm (dm->params[(size_t) q.param]);
                }
            }
            else if (r.target.kind == Target::Kind::channelGain || r.target.kind == Target::Kind::channelPan)
            {
                q.channel = plan->findChannel (r.target.id);
                q.pan = r.target.kind == Target::Kind::channelPan;
                if (const auto* c = p.channel (r.target.id)) q.base = q.pan ? c->pan * 0.5f + 0.5f : gainToFader (c->gain);
            }
            else
            {
                for (int k = 0; k < (int) plan->tracks.size(); ++k)
                    if (plan->tracks[(size_t) k].id == r.target.id) q.track = k;
                q.pan = r.target.kind == Target::Kind::trackPan;
                if (const auto* t = p.track (r.target.id)) q.base = q.pan ? t->pan * 0.5f + 0.5f : gainToFader (t->gain);
            }
            if (q.device || q.channel >= 0 || q.track >= 0) x.routes.push_back (std::move (q));
        }
        plan->mods.push_back (std::move (x));
    }
    modsKept = std::move (keptNow);
    edges = usedEdges;
    return plan;
}
}
