#include "Engine/Engine.h"
#include "Engine/Freeze.h"
#include "Core/Modulation.h"
#include "Core/Velocity.h"
#include <algorithm>

namespace lb
{
Engine::Engine()
{
    laneBuffer.clear();
    assets.streamer->setHinter ([this] { askAhead(); });
}

Engine::~Engine()
{
    assets.streamer->setHinter ({});
    delete incoming.exchange (nullptr);
    Plan* p = nullptr;
    while (retired.pop (p)) delete p;
    delete previous;
    delete plan;
}

// ================================================================ message thread
void Engine::prepare (double r)
{
    rate = r;
    quick = 1.0f - (float) std::exp (-1.0 / (r * 0.0005));
    room.setSampleRate (r);
    juce::Reverb::Parameters hall;
    hall.roomSize = 0.62f;
    hall.damping = 0.5f;
    hall.wetLevel = 0.5f;
    hall.dryLevel = 0;
    room.setParameters (hall);
    room.reset();
    roomLeft = 0;
    builder.setRate (r);
    assets.setRate (r);
    ctx.rate = r;
    // nothing is rendering, so the old plan and its delay lines can go now
    const double beat = playing ? beatAt (now) : stoppedAt;
    delete incoming.exchange (nullptr);
    Plan* p = nullptr;
    while (retired.pop (p)) delete p;
    delete previous;
    previous = nullptr;
    delete plan;
    plan = nullptr;
    playing = false;
    counting = false;
    uiPlaying = false;
    uiCount = 0;
    stoppedAt = beat;
}

void Engine::sync (const Project& p)
{
    pump();
    builder.resting = frozenDevices (p);
    auto next = anyFrozen (p) ? builder.build (asPlayed (p), assets) : builder.build (p, assets);
    uiLatency = next->latency;
    {
        std::vector<Hint> h;
        for (auto& l : next->lanes)
        {
            for (auto& c : l.clips)
                if (c.type == ClipType::audio && c.audio.asset && c.audio.asset->stream) h.push_back ({ c.audio, c.start, c.end, c.offset, false });
            for (auto& c : l.slots)
                if (c.type == ClipType::audio && c.audio.asset && c.audio.asset->stream) h.push_back ({ c.audio, 0, c.length, c.offset, true });
        }
        const std::lock_guard<std::mutex> lock (hintLock);
        hints.swap (h);
        hintLoop = next->loop;
        hintLoopStart = next->loopStart;
        hintLoopEnd = next->loopEnd;
    }
    delete incoming.exchange (next.release());
}

// The streaming thread: what will be played soon, wherever the playhead may go next.
void Engine::askAhead()
{
    const std::lock_guard<std::mutex> lock (hintLock);
    const double beat = uiBeat, tempo = std::max (1.0, (double) uiBpm), ahead = AudioPlan::kAheadSeconds * tempo / 60;
    const auto around = [&] (const Hint& h, double at)
    {
        if (h.end < at || h.start > at + ahead) return;
        double local = std::max (0.0, at - h.start);
        if (h.audio.loopBeats > 0) local = std::fmod (local, h.audio.loopBeats);
        juce::int64 a = 0, b = 0;
        h.audio.span (local + h.offset, local + h.offset + tempo / 60, tempo, a, b);
        h.audio.asset->stream->want (a, b);
    };
    for (auto& h : hints)
    {
        if (h.slot || h.audio.loopBeats > 0)
        {
            // may be launched, or come round again, at any moment
            juce::int64 a = 0, b = 0;
            h.audio.span (h.offset, h.offset + tempo / 120, tempo, a, b);
            if (h.slot || (h.start < beat + ahead && h.end > beat)) h.audio.asset->stream->want (a, b);
        }
        if (h.slot) continue;
        around (h, beat);
        if (hintLoop && beat < hintLoopEnd && beat + ahead > hintLoopEnd) around (h, hintLoopStart);
        if (! uiPlaying && beat > 0) around (h, 0);
    }
}

// The audio thread: is everything there for the next n samples of this clip?
bool Engine::clipReady (const PlanClip& c, double pos, double step, int n)
{
    const auto& stream = c.audio.asset->stream;
    if (! stream) return true;
    juce::int64 a = 0, b = 0;
    c.audio.span (pos, pos + n * step, bpm, a, b);
    if (offline) return stream->waitFor (a, b, 10000), true;
    const bool good = stream->ready (a, b);
    // and a few pages more
    const auto more = (juce::int64) (AudioPlan::kAheadSeconds * rate);
    if (c.audio.reverse)
        stream->want (a - more, a);
    else
        stream->want (b, b + more);
    return good;
}

void Engine::pump()
{
    Plan* p = nullptr;
    while (retired.pop (p)) delete p;
}

void Engine::send (const Command& c)
{
    if (! commands.push (c)) ++dropped;
}

void Engine::play (int countInBeats)
{
    Command c;
    c.kind = Command::Kind::play;
    c.key = countInBeats;
    send (c);
}
void Engine::stop()
{
    send ({ Command::Kind::stop });
}
void Engine::panic()
{
    send ({ Command::Kind::panic });
}
void Engine::backToArrangement()
{
    send ({ Command::Kind::back });
}
void Engine::seek (double beat)
{
    send ({ Command::Kind::seek, 0, 0, std::max (0.0, beat) });
}
void Engine::launch (Id lane, Id clip)
{
    if (clip != 0) patternMode = 0;
    send ({ Command::Kind::launch, lane, clip });
}
void Engine::launchNow (Id lane, Id clip)
{
    if (clip != 0) patternMode = 0;
    send ({ Command::Kind::launch, lane, clip, 0, 0, true });
}
void Engine::noteOn (Id ch, int key, float v)
{
    send ({ Command::Kind::note, ch, 0, juce::jlimit (0.01f, 1.0f, v), juce::jlimit (0, 127, key) });
}
void Engine::noteOff (Id ch, int key)
{
    send ({ Command::Kind::note, ch, 0, 0, juce::jlimit (0, 127, key) });
}
void Engine::setPatternMode (Id p)
{
    patternMode = p;
    send ({ Command::Kind::pattern, p });
}

void Engine::midiIn (const juce::MidiMessage& m)
{
    if (m.getRawDataSize() > 3 || m.getRawDataSize() < 1 || m.getRawData()[0] >= 0xf0) return;
    LiveMidi e;
    e.size = m.getRawDataSize();
    std::copy_n (m.getRawData(), e.size, e.data);
    e.ms = juce::Time::getMillisecondCounterHiRes();
    const juce::ScopedLock sl (midiProducers);
    if (! midiQueue.push (e)) ++dropped;
}

void Engine::padIn (int pad, const juce::MidiMessage& m)
{
    if (pad < 0 || pad > 127 || ! m.isNoteOnOrOff()) return;
    LiveMidi e;
    e.size = 3;
    e.data[0] = (juce::uint8) (m.isNoteOn() ? 0x90 : 0x80);
    e.data[1] = 60;      // the channel's own pitch, on the audio thread
    e.data[2] = (juce::uint8) (m.isNoteOn() ? m.getVelocity() : 0);
    e.ms = juce::Time::getMillisecondCounterHiRes();
    e.pad = (juce::int8) pad;
    const juce::ScopedLock sl (midiProducers);
    if (! midiQueue.push (e)) ++dropped;
}

void Engine::resetDevices()
{
    builder.forEachDevice ([] (Id, Device& d) { d.reset(); });
}

// ================================================================ audio thread
void Engine::swapPlan()
{
    if (retired.space() < 2) return;
    auto* next = incoming.exchange (nullptr, std::memory_order_acq_rel);
    if (next == nullptr) return;
    if (previous != nullptr) retired.push (previous);
    previous = plan;
    plan = next;
    automationDue = true;
    for (auto& l : plan->lanes)
    {
        const auto find = [&] (Id id) -> const AudioPlan*
        {
            for (auto& c : l.clips)
                if (c.id == id && c.type == ClipType::audio) return &c.audio;
            for (auto& c : l.slots)
                if (c.id == id && c.type == ClipType::audio) return &c.audio;
            return nullptr;
        };
        l.rt->player.rebind (find);
        l.rt->under.rebind (find);
    }
    // notes of a channel whose device was replaced or whose lane is gone end by themselves; a lost slot stops its lane
    for (auto& l : plan->lanes)
        if (l.rt->slotClip != 0 && std::none_of (l.slots.begin(), l.slots.end(), [&] (auto& s) { return s.id == l.rt->slotClip; }))
        {
            l.rt->slotClip = 0;
            l.rt->uiPlaying = 0;
            silenceLane (l.id);
        }
    if (! plan->hasAutomation)
    {
        tempoOverride = 0;
        for (auto& c : plan->channels)
        {
            c.rt->gainOverride = -1;
            c.rt->panOverride = -2;
        }
        for (auto& t : plan->tracks)
        {
            t.rt->gainOverride = -1;
            t.rt->panOverride = -2;
        }
    }
    if (tempoOverride <= 0 && plan->bpm != bpm)
    {
        if (playing) reanchor (beatAt (now));
        bpm = plan->bpm;
    }
}

void Engine::reanchor (double beat)
{
    anchorBeat = beat;
    anchorSample = (double) now;
}

void Engine::startAt (double beat)
{
    reanchor (beat);
    covered = beat - kEps;
    automationDue = true;
    sessionOffset = 0;
    for (auto& l : plan->lanes)
        if (l.rt->slotClip != 0) l.rt->launchBeat = std::floor (beat / std::max (0.25, plan->launchQuantum)) * std::max (0.25, plan->launchQuantum);
}

void Engine::runCommands()
{
    Command c;
    while (commands.pop (c))
    {
        switch (c.kind)
        {
            case Command::Kind::play:
                if (! playing && c.key > 0 && ! counting)
                    beginCount (c.key);
                else if (! playing && ! counting)
                {
                    playing = true;
                    startAt (stoppedAt);
                }
                break;
            case Command::Kind::stop:
                if (counting)
                {
                    counting = false;      // where it was going to start is kept
                    break;
                }
                if (playing)
                {
                    stoppedAt = beatAt (now);
                    playing = false;
                    silenceNotes (false);
                    for (auto& l : plan->lanes)
                    {
                        l.rt->pending = false;
                        l.rt->uiQueued = 0;
                        l.rt->uiStopping = false;
                    }
                    notify ({ Notice::Kind::songStopped, 0, 0, 0, 0, stoppedAt });
                }
                else
                    stoppedAt = 0;
                break;
            case Command::Kind::seek:
                if (playing)
                {
                    silenceNotes (true);
                    const double was = beatAt (now);
                    sessionOffset += was - c.value;
                    reanchor (c.value);
                    automationDue = true;
                    covered = c.value - kEps;
                }
                else
                    stoppedAt = c.value;
                break;
            case Command::Kind::panic:
                silenceNotes (false);
                for (auto& ch : plan->channels)
                {
                    for (int k = 0; k < 16; ++k)
                    {
                        ch.rt->add (0, (juce::uint8) (0xb0 | k), 123, 0);
                        ch.rt->add (0, (juce::uint8) (0xb0 | k), 120, 0);
                    }
                    if (ch.device) ch.device->reset();
                }
                for (auto& t : plan->tracks)
                    for (auto& f : t.fx) f.device->reset();
                break;
            case Command::Kind::pattern:
                if (pattern != c.id)
                {
                    silenceNotes (false);
                    const bool modeChange = (pattern == 0) != (c.id == 0);
                    pattern = c.id;
                    if (modeChange)
                    {
                        stoppedAt = 0;
                        counting = false;
                        if (playing) startAt (0);
                    }
                }
                break;
            case Command::Kind::launch:
            {
                const int li = plan->findLane (c.id);
                if (li < 0) break;
                auto& rt = *plan->lanes[(size_t) li].rt;
                const bool starting = ! playing && c.clip != 0;
                if (pattern != 0 && c.clip != 0)
                {
                    pattern = 0;
                    silenceNotes (false);
                }
                if (starting)
                {
                    counting = false;
                    playing = true;
                    startAt (stoppedAt);
                }
                const double sb = playing ? beatAt (now) + sessionOffset : 0;
                const double q = plan->launchQuantum;
                rt.pending = true;
                rt.pendingClip = c.clip;
                rt.pendingBeat = c.now || starting || ! playing || q <= 0 ? sb : std::ceil (sb / q - 1e-6) * q;
                rt.uiQueued = c.clip;
                rt.uiStopping = c.clip == 0;
                break;
            }
            case Command::Kind::back:
                for (auto& l : plan->lanes)
                {
                    auto& rt = *l.rt;
                    if (rt.session)
                    {
                        silenceLane (l.id);
                        notify ({ Notice::Kind::laneStopped, l.id, 0, 0, 0, playing ? beatAt (now) : stoppedAt });
                    }
                    rt.session = false;
                    rt.slotClip = 0;
                    rt.pending = false;
                    rt.uiPlaying = 0;
                    rt.uiQueued = 0;
                    rt.uiSession = false;
                    rt.uiStopping = false;
                }
                break;
            case Command::Kind::note:
                if (const int i = plan->findChannel (c.id); i >= 0)
                {
                    auto& rt = *plan->channels[(size_t) i].rt;
                    if (float v = (float) c.value; c.value > 0)
                    {
                        if (shapeVelocity (plan->channels[(size_t) i].velocity, v, (juce::uint32) now))
                            rt.add (0, 0x90, (juce::uint8) c.key, (juce::uint8) juce::jlimit (1, 127, (int) std::lround (v * 127)));
                    }
                    else
                        rt.add (0, 0x80, (juce::uint8) c.key, 0);
                    remember (c.value > 0, c.id, c.key, (float) c.value, now);
                    if (recordNotes) recorded (c.value > 0, c.id, c.key, (float) c.value, now);
                }
                break;
        }
    }
}

void Engine::runMidiIn (int n)
{
    const int i = plan->findChannel (focus);
    LiveMidi e;
    const double ms = juce::Time::getMillisecondCounterHiRes();
    while (midiQueue.pop (e))
    {
        const int kind = e.data[0] & 0xf0;
        if (kind == 0xb0) notify ({ Notice::Kind::controller, 0, 0, e.data[1], (float) e.data[2] / 127.0f, 0 });
        int to = i;
        if (e.pad >= 0)
        {
            // a pad plays its channel of the rack, at that channel's own pitch
            to = e.pad < (int) plan->rackOrder.size() ? plan->rackOrder[(size_t) e.pad] : -1;
            if (to >= 0) e.data[1] = (juce::uint8) juce::jlimit (0, 127, plan->channels[(size_t) to].rootKey);
        }
        if (to < 0) continue;
        auto& c = plan->channels[(size_t) to];
        // keep the player's timing: events from the last block land at the same spacing in this one
        const int at = juce::jlimit (0, std::min (n, kMaxBlock) - 1, n - 1 - (int) ((ms - e.ms) * 0.001 * rate));
        if (float v = (float) e.data[2] / 127.0f; kind == 0x90 && e.data[2] > 0 && c.velocity.on)
        {
            if (shapeVelocity (c.velocity, v, (juce::uint32) now + e.data[1]))
                c.rt->add (at, e.data[0], e.data[1], (juce::uint8) juce::jlimit (1, 127, (int) std::lround (v * 127)), e.size);
        }
        else
            c.rt->add (at, e.data[0], e.data[1], e.data[2], e.size);
        if (kind == 0x90 && e.data[2] > 0) c.rt->noteCount.fetch_add (1, std::memory_order_relaxed);
        if (kind == 0x90 || kind == 0x80) remember (kind == 0x90 && e.data[2] > 0, c.id, e.data[1], (float) e.data[2] / 127.0f, now + at);
        if (recordNotes && (kind == 0x90 || kind == 0x80))
        {
            const bool on = kind == 0x90 && e.data[2] > 0;
            recorded (on, c.id, e.data[1], on ? (float) e.data[2] / 127.0f : 0.0f, now + at);
        }
    }
}

// A note played just ahead of the first beat of a count-in belongs on it.
void Engine::recorded (bool on, Id channel, int key, float velocity, juce::int64 sample)
{
    if (playing)
        notify ({ on ? Notice::Kind::noteOn : Notice::Kind::noteOff, channel, 0, key, velocity, beatAt (sample) });
    else if (counting && countBeats - countAt - (double) (sample - now) * bpm / (60 * rate) < 0.25)
        notify ({ on ? Notice::Kind::noteOn : Notice::Kind::noteOff, channel, 0, key, velocity, stoppedAt + (on ? 0 : 0.05) });
}

void Engine::silenceNotes (bool arrangementOnly)
{
    for (auto& c : plan->channels)
    {
        if (c.rt->heldCount == 0) continue;
        for (int k = 0; k < 128; ++k)
        {
            auto& h = c.rt->held[k];
            if (! h.on || (arrangementOnly && h.session)) continue;
            h.on = false;
            --c.rt->heldCount;
            c.rt->add (0, 0x80, (juce::uint8) k, 0);
        }
    }
}

void Engine::silenceLane (Id lane)
{
    for (auto& c : plan->channels)
    {
        if (c.rt->heldCount == 0) continue;
        for (int k = 0; k < 128; ++k)
        {
            auto& h = c.rt->held[k];
            if (! h.on || h.lane != lane) continue;
            h.on = false;
            --c.rt->heldCount;
            c.rt->add (0, 0x80, (juce::uint8) k, 0);
        }
    }
}

int Engine::offsetOf (double beat, int m) const
{
    return juce::jlimit (0, m - 1, (int) ((juce::int64) std::ceil (sampleOf (beat) - 1e-3) - now));
}

void Engine::startNote (PlanChannel& c, int offset, int key, float velocity, float release, double offBeat, Id lane, bool session, float pan, float slide)
{
    auto& rt = *c.rt;
    auto& h = rt.held[key];
    if (h.on)
        rt.add (offset, 0x80, (juce::uint8) key, 0);
    else
        ++rt.heldCount;
    h = { true, session, lane, offBeat, (juce::uint8) juce::jlimit (0, 127, (int) std::lround (release * 127)) };
    // its own pan, from this sample (a note without one is in the middle)
    if (rt.panCount < ChannelRt::kMostPans && (pan != 0 || rt.notePan.target != 0 || rt.panCount > 0)) rt.pans[rt.panCount++] = { offset, pan };
    // a slide bends the pitch over the note; a note after one starts unbent
    if (slide != 0)
    {
        rt.add (offset, 0xe0, 0, 64);
        rt.slide = { now + offset, (juce::int64) std::ceil (sampleOf (offBeat - sessionOffset)), slide, c.bendRange, 8192, true };
        rt.bent = true;
    }
    else if (rt.bent)
    {
        rt.add (offset, 0xe0, 0, 64);
        rt.slide.on = false;
        rt.bent = false;
    }
    rt.add (offset, 0x90, (juce::uint8) key, (juce::uint8) juce::jlimit (1, 127, (int) std::lround (velocity * 127)));
    rt.noteCount.fetch_add (1, std::memory_order_relaxed);
}

// Plays the notes whose time lies in (from, to], in song beats. base is the song beat of the pattern's local zero.
void Engine::emitPattern (const PlanPattern& pat, double from, double to, double base, double songEnd, Id lane, bool session, int m)
{
    const double lf = from - base, lt = to - base;
    if (lt < -kEps) return;
    const auto k0 = (juce::int64) std::floor ((lf - kEps) / pat.length), k1 = (juce::int64) std::floor ((lt + kEps) / pat.length);
    for (auto k = std::max<juce::int64> (0, k0); k <= k1; ++k)
    {
        const double start = (double) k * pat.length;
        for (auto& part : pat.parts)
        {
            auto it = std::upper_bound (part.notes.begin(), part.notes.end(), lf - start, [] (double v, const PlanNote& n) { return v < n.start; });
            for (; it != part.notes.end() && it->start + start <= lt; ++it)
            {
                const double on = base + start + it->start;
                const double off = std::min (base + start + it->end, songEnd);
                auto& c = plan->channels[(size_t) part.channel];
                // the same place in the song always falls out the same way, and another time round another way
                const auto seed = (juce::uint32) std::llround ((on + sessionOffset) * 960) * 131u + it->key + (juce::uint32) c.id * 7919u;
                if (it->chance < 1 && chanceOf (seed, 5) >= it->chance) continue;
                float v = it->velocity;
                if (it->deviation > 0) v = juce::jlimit (1.0f / 127, 1.0f, v + (chanceOf (seed, 6) * 2 - 1) * it->deviation);
                if (! shapeVelocity (c.velocity, v, seed)) continue;
                startNote (c, offsetOf (on, m), it->key, v, it->release, off + sessionOffset, lane, session, it->pan, it->slide);
            }
        }
    }
}

void Engine::emitNotes (int m, double from, double to)
{
    if (pattern != 0)
    {
        for (auto& p : plan->patterns)
            if (p.id == pattern) emitPattern (p, from, to, 0, 1e12, 0, false, m);
        return;
    }
    for (auto& l : plan->lanes)
    {
        auto& rt = *l.rt;
        if (rt.session)
        {
            if (rt.slotClip == 0 || ! l.audible) continue;
            for (auto& s : l.slots)
                if (s.id == rt.slotClip && s.type == ClipType::pattern)
                    emitPattern (plan->patterns[(size_t) s.pattern], from, to, rt.launchBeat - sessionOffset - s.offset, 1e12, l.id, true, m);
            continue;
        }
        if (! l.audible) continue;
        for (auto& c : l.clips)
        {
            if (c.start > to) break;
            if (c.type != ClipType::pattern || c.end <= from + 2 * kEps) continue;
            emitPattern (plan->patterns[(size_t) c.pattern], std::max (from, c.start - kEps), std::min (to, c.end - 2 * kEps), c.start - c.offset, c.end, l.id, false, m);
        }
    }
}

void Engine::applyLaunches()
{
    const double sb = beatAt (now) + sessionOffset;
    for (auto& l : plan->lanes)
    {
        auto& rt = *l.rt;
        if (! rt.pending || rt.pendingBeat > sb + kEps) continue;
        const bool found = rt.pendingClip == 0 || std::any_of (l.slots.begin(), l.slots.end(), [&] (auto& s) { return s.id == rt.pendingClip; });
        rt.pending = false;
        rt.uiQueued = 0;
        rt.uiStopping = false;
        if (! found) continue;
        silenceLane (l.id);
        rt.session = true;
        rt.slotClip = rt.pendingClip;
        rt.launchBeat = rt.pendingBeat;
        rt.followDue = -1;
        for (auto& s : l.slots)
            if (s.id == rt.slotClip && s.follows()) rt.followDue = rt.launchBeat + s.followAfter;
        rt.uiPlaying = rt.slotClip;
        rt.uiSession = true;
        notify ({ rt.slotClip != 0 ? Notice::Kind::laneLaunched : Notice::Kind::laneStopped, l.id, rt.slotClip, 0, 0, rt.pendingBeat - sessionOffset });
    }
}

// A slot that has played its time does what its follow action says: A, or B when chance says so. The launch is exact,
// not on the launch grid, so a chain of clips plays without a gap.
void Engine::applyFollow (int m)
{
    const double sb = beatAt (now) + sessionOffset, ahead = m * bpm / (60 * rate);
    for (auto& l : plan->lanes)
    {
        auto& rt = *l.rt;
        if (! rt.session || rt.slotClip == 0 || rt.pending || rt.followDue < 0 || rt.followDue > sb + ahead + kEps) continue;
        const int n = (int) l.slots.size();
        int here = -1;
        for (int i = 0; i < n; ++i)
            if (l.slots[(size_t) i].id == rt.slotClip) here = i;
        if (here < 0)
        {
            rt.followDue = -1;
            continue;
        }
        const auto& s = l.slots[(size_t) here];
        const Follow what = chooser.nextFloat() < s.followChance ? s.followA : s.followB;
        int to = here;
        switch (what)
        {
            case Follow::none:
                rt.followDue += s.followAfter;      // round again, and ask again then
                continue;
            case Follow::again: break;
            case Follow::next: to = (here + 1) % n; break;
            case Follow::previous: to = (here + n - 1) % n; break;
            case Follow::first: to = 0; break;
            case Follow::last: to = n - 1; break;
            case Follow::any: to = chooser.nextInt (n); break;
            case Follow::other:
                if (n > 1) to = (here + 1 + chooser.nextInt (n - 1)) % n;
                break;
            case Follow::stop: to = -1; break;
        }
        rt.pending = true;
        rt.pendingClip = to >= 0 ? l.slots[(size_t) to].id : 0;
        rt.pendingBeat = rt.followDue;
        rt.uiQueued = rt.pendingClip;
        rt.uiStopping = to < 0;
        rt.followDue = -1;
    }
}

void Engine::applyTempo (double beat)
{
    for (auto& l : plan->lanes)
    {
        if (! l.audible || l.rt->session) continue;
        for (auto& c : l.clips)
        {
            if (c.start > beat + kEps) break;
            if (c.type != ClipType::automation || c.target.kind != Target::Kind::tempo || c.end < beat) continue;
            tempoOverride = normToBpm (evaluateAt (c.points, (beat - c.start + c.offset) * (double) kPpq));
        }
    }
}

// Where everything automated goes in the next m samples. Devices get a move at every 32nd sample of the song that changes
// something, and exactly at each point of the curve; faders get a path to follow sample by sample.
void Engine::gatherMoves (double beat, int m)
{
    constexpr int grid = LevelPath::kGrid;
    const double step = bpm / (60 * rate);
    const bool due = automationDue;
    automationDue = false;
    const auto valueOf = [&] (const PlanClip& c, double at) { return evaluateAt (c.points, (juce::jlimit (c.start, c.end, at) - c.start + c.offset) * (double) kPpq); };
    const auto clipOf = [&] (const PlanAuto::Part& p) -> const PlanClip&
    {
        const auto& l = plan->lanes[(size_t) p.lane];
        return p.slot ? l.slotEnvs[(size_t) p.clip] : l.clips[(size_t) p.clip];
    };
    // whether a part moves its control at song beat at, and to what: an arranged clip while it lasts, a slot's envelope while
    // the slot plays, going round with it
    const auto partAt = [&] (const PlanAuto::Part& p, double at, double slack, float& v)
    {
        const auto& l = plan->lanes[(size_t) p.lane];
        const auto& c = clipOf (p);
        if (! l.audible) return false;
        if (! p.slot)
        {
            if (l.rt->session || c.start > at + slack || c.end < at - slack) return false;
            v = valueOf (c, at);
            return true;
        }
        const auto& rt = *l.rt;
        if (! rt.session || rt.slotClip != c.id) return false;
        double local = at + sessionOffset - rt.launchBeat;
        if (local < -slack) return false;
        local = std::max (0.0, local) + c.offset;
        if (p.period > 0) local = std::fmod (local, p.period);
        v = evaluateAt (c.points, local * (double) kPpq);
        return true;
    };
    for (auto& a : plan->autos)
    {
        if (a.device != nullptr)
        {
            auto& d = *a.device;
            d.moves = 0;
            int cuts[64], n = 0;
            if (due) cuts[n++] = 0;
            for (int o = (grid - (int) (now % grid)) % grid; o < m && n < 32; o += grid) cuts[n++] = o;
            for (auto& p : a.parts)
            {
                if (p.slot) continue;      // a slot's envelope moves on the grid alone
                const auto& c = plan->lanes[(size_t) p.lane].clips[(size_t) p.clip];
                const auto add = [&] (double at)
                {
                    const double o = std::ceil ((at - beat) / step - 1e-3);
                    if (o >= 0 && o < m && n < 64) cuts[n++] = (int) o;
                };
                if (c.start >= beat + m * step || c.end < beat) continue;
                add (c.start);
                add (c.end);
                const double origin = c.start - c.offset;
                auto it = std::lower_bound (c.points.begin(), c.points.end(), (beat - origin) * kPpq - 1, [] (const Point& q, double v) { return (double) q.at < v; });
                for (int k = 0; it != c.points.end() && k < 24; ++it, ++k)
                {
                    const double at = origin + (double) it->at / kPpq;
                    if (at >= beat + m * step) break;
                    if (at >= c.start && at <= c.end) add (at);
                }
            }
            std::sort (cuts, cuts + n);
            n = (int) (std::unique (cuts, cuts + n) - cuts);
            for (int i = 0; i < n; ++i)
            {
                const double at = beat + cuts[i] * step;
                for (auto& p : a.parts)
                {
                    float v = 0;
                    if (! partAt (p, at, step * 0.01, v)) continue;
                    if ((std::abs (v - p.last) < 1e-6f && ! (due && i == 0)) || d.moves >= Device::kMostMoves) continue;
                    p.last = v;
                    d.moving[d.moves++] = { cuts[i], clipOf (p).target.param, v };
                }
            }
            continue;
        }
        LevelPath& path = a.channel >= 0 ? plan->channels[(size_t) a.channel].rt->path : plan->tracks[(size_t) a.track].rt->path;
        float& gain = a.channel >= 0 ? plan->channels[(size_t) a.channel].rt->gainOverride : plan->tracks[(size_t) a.track].rt->gainOverride;
        float& pan = a.channel >= 0 ? plan->channels[(size_t) a.channel].rt->panOverride : plan->tracks[(size_t) a.track].rt->panOverride;
        path.on = false;
        bool hasGain = false, hasPan = false;
        const int before = (int) (now % grid), count = (before + m + grid - 1) / grid + 1;
        for (auto& p : a.parts)
        {
            const auto& l = plan->lanes[(size_t) p.lane];
            const auto& c = clipOf (p);
            if (p.slot)
            {
                if (! l.audible || ! l.rt->session || l.rt->slotClip != c.id) continue;
                const bool slotGain = c.target.kind == Target::Kind::channelGain || c.target.kind == Target::Kind::trackGain;
                for (int k = 0; k < count && k < LevelPath::kMost; ++k)
                {
                    float v = 0;
                    if (! partAt (p, beat + (k * grid - before) * step, 0, v))
                    {
                        if (! (slotGain ? hasGain : hasPan)) (slotGain ? path.gain : path.pan)[k] = slotGain ? (gain >= 0 ? gain : -1.0f) : (pan >= -1 ? pan : -2.0f);
                        continue;
                    }
                    (slotGain ? path.gain : path.pan)[k] = slotGain ? faderToGain (v) : v * 2 - 1;
                }
                (slotGain ? hasGain : hasPan) = true;
                continue;
            }
            if (! l.audible || l.rt->session || c.start > beat + (m + grid) * step || c.end < beat) continue;
            const bool isGain = c.target.kind == Target::Kind::channelGain || c.target.kind == Target::Kind::trackGain;
            if (c.start > beat + kEps && ! (isGain ? gain >= 0 : pan >= -1) && c.start > beat + m * step) continue;
            for (int k = 0; k < count && k < LevelPath::kMost; ++k)
            {
                const double at = beat + (k * grid - before) * step;
                // until its clip begins a fader stays where it was
                if (at < c.start - step * 0.01)
                {
                    if (! (isGain ? hasGain : hasPan)) (isGain ? path.gain : path.pan)[k] = isGain ? (gain >= 0 ? gain : -1.0f) : (pan >= -1 ? pan : -2.0f);
                    continue;
                }
                const float v = valueOf (c, at);
                (isGain ? path.gain : path.pan)[k] = isGain ? faderToGain (v) : v * 2 - 1;
            }
            (isGain ? hasGain : hasPan) = true;
        }
        if (! hasGain && ! hasPan) continue;
        for (int k = 0; k < count && k < LevelPath::kMost; ++k)
        {
            if (! hasGain) path.gain[k] = gain;
            if (! hasPan) path.pan[k] = pan;
        }
        path.on = true;
        const int last = std::min (LevelPath::kMost, count) - 1;
        if (hasGain) gain = path.gain[last];
        if (hasPan) pan = path.pan[last];
    }
}
// On top of automation where there is some, otherwise about where the control stands.
void Engine::gatherModulation (double beat, int m)
{
    constexpr int grid = LevelPath::kGrid, coarse = grid * 2;
    const double step = bpm / (60 * rate);
    for (auto& x : plan->mods)
    {
        if (x.m.kind == Modulator::Kind::follower && x.source >= 0)
        {
            // as loud as the track was a moment ago
            const auto& a = plan->tracks[(size_t) x.source].rt->audio;
            const float now_ = std::min (1.0f, std::max (a.getMagnitude (0, 0, std::min (m, a.getNumSamples())), a.getMagnitude (1, 0, std::min (m, a.getNumSamples()))));
            const float c = 1 - std::exp (-(float) m / (0.001f * (now_ > *x.level ? x.m.attack : x.m.release) * (float) rate));
            *x.level += c * (now_ - *x.level);
        }
        const auto value = [&] (int at) { return modValue (x.m, beat + at * step, (beat + at * step) * 60 / bpm, *x.level); };
        x.shown->store (value (0), std::memory_order_relaxed);
        if (! x.m.on) continue;
        for (auto& r : x.routes)
        {
            if (r.device)
            {
                auto& d = *r.device;
                float base = r.base;
                const int had = d.moves;
                // the automation or an earlier modulator of the same control is moved along
                bool mine = false;
                for (int i = 0; i < had; ++i)
                    if (d.moving[i].param == r.param)
                    {
                        mine = true;
                        base = d.moving[i].value;
                        d.moving[i].value = juce::jlimit (0.0f, 1.0f, base + value (d.moving[i].at) * r.amount);
                    }
                if (mine) continue;
                for (int at = 0; at < m && d.moves < Device::kMostMoves; at += coarse)
                    d.moving[d.moves++] = { at, r.param, juce::jlimit (0.0f, 1.0f, base + value (at) * r.amount) };
                if (had > 0) std::sort (d.moving, d.moving + d.moves, [] (auto& a, auto& b) { return a.at < b.at; });
                continue;
            }
            auto& path = r.channel >= 0 ? plan->channels[(size_t) r.channel].rt->path : plan->tracks[(size_t) r.track].rt->path;
            const float gainNow = r.channel >= 0 ? plan->channels[(size_t) r.channel].rt->gainOverride : plan->tracks[(size_t) r.track].rt->gainOverride;
            const float panNow = r.channel >= 0 ? plan->channels[(size_t) r.channel].rt->panOverride : plan->tracks[(size_t) r.track].rt->panOverride;
            const int before = (int) (now % grid), count = std::min (LevelPath::kMost, (before + m + grid - 1) / grid + 1);
            if (! path.on)
            {
                for (int k = 0; k < count; ++k)
                {
                    path.gain[k] = gainNow;
                    path.pan[k] = panNow;
                }
                path.on = true;
            }
            for (int k = 0; k < count; ++k)
            {
                const float v = value (k * grid - before) * r.amount;
                if (r.pan)
                    path.pan[k] = juce::jlimit (-1.0f, 1.0f, (path.pan[k] >= -1 ? path.pan[k] : r.base * 2 - 1) + v * 2);
                else
                    path.gain[k] = faderToGain (juce::jlimit (0.0f, 1.0f, (path.gain[k] >= 0 ? gainToFader (path.gain[k]) : r.base) + v));
            }
        }
    }
}

void Engine::mixEdge (const PlanEdge& e, const juce::AudioBuffer<float>& src, juce::AudioBuffer<float>& dst, int m, float gain, int)
{
    auto& rt = *e.rt;
    if (! rt.started)
    {
        rt.gain.snap (gain);
        rt.started = true;
    }
    rt.gain.target = gain;
    const float* l = src.getReadPointer (0);
    const float* r = src.getReadPointer (1);
    const bool steady = rt.gain.settled();
    if (e.delay != rt.lastDelay)
    {
        if (e.delay > 0) rt.line.clear();
        rt.lastDelay = e.delay;
    }
    if (steady && rt.gain.now == 1.0f)
    {
        if (e.delay > 0)
        {
            rt.line.delay = e.delay;
            rt.line.addTo (dst, l, r, m);
        }
        else
        {
            dst.addFrom (0, 0, l, m);
            dst.addFrom (1, 0, r, m);
        }
        return;
    }
    float* tl = rt.scratch.getWritePointer (0);
    float* tr = rt.scratch.getWritePointer (1);
    for (int i = 0; i < m; ++i)
    {
        const float g = rt.gain.next();
        tl[i] = l[i] * g;
        tr[i] = r[i] * g;
    }
    if (e.delay > 0)
    {
        rt.line.delay = e.delay;
        rt.line.addTo (dst, tl, tr, m);
    }
    else
    {
        dst.addFrom (0, 0, tl, m);
        dst.addFrom (1, 0, tr, m);
    }
}

namespace
{
// Balance: the centre is exactly unity, so an untouched channel is untouched.
void balance (float gain, float pan, float& l, float& r)
{
    l = gain * std::min (1.0f, 1 - pan);
    r = gain * std::min (1.0f, 1 + pan);
}
}

// Follows an automated fader: straight lines between the grid's points, and a very short smoothing against jumps.
template <typename Rt>
void Engine::faderPath (Rt& rt, juce::AudioBuffer<float>& block, int m, float gain, float pan, bool open)
{
    constexpr int grid = LevelPath::kGrid;
    const int before = (int) (now % grid);
    auto* l = block.getWritePointer (0);
    auto* r = block.getWritePointer (1);
    const auto at = [&] (int k, float& gl, float& gr)
    {
        const float g = rt.path.gain[k], p = rt.path.pan[k];
        balance (! open ? 0.0f : g >= 0 ? g : gain, p >= -1 ? p : pan, gl, gr);
    };
    float l0 = 0, r0 = 0, l1 = 0, r1 = 0;
    at (0, l0, r0);
    at (1, l1, r1);
    for (int i = 0, k = 0, x = before; i < m; ++i, ++x)
    {
        if (x == grid)
        {
            x = 0;
            ++k;
            l0 = l1;
            r0 = r1;
            at (k + 1, l1, r1);
        }
        const float f = (float) x / grid;
        rt.l.now += quick * (l0 + f * (l1 - l0) - rt.l.now);
        rt.r.now += quick * (r0 + f * (r1 - r0) - rt.r.now);
        l[i] *= rt.l.now;
        r[i] *= rt.r.now;
    }
}

// One instrument. May run on any thread: touches only its own channel.
void Engine::renderChannel (PlanChannel& c, int m)
{
    auto& rt = *c.rt;
    // a sliding note: pitch-bend steps every 64 samples, from nothing to its slide at its end
    if (rt.slide.on)
    {
        auto& s = rt.slide;
        for (int i = 0; i < m && rt.count < ChannelRt::kMaxEvents - 1; i += 64)
        {
            const juce::int64 at = now + i;
            if (at < s.from) continue;
            const double t = s.to > s.from ? juce::jlimit (0.0, 1.0, (double) (at - s.from) / (double) (s.to - s.from)) : 1.0;
            const int v = juce::jlimit (0, 16383, 8192 + (int) std::lround (t * s.semis / std::max (1, s.range) * 8192));
            if (v != s.sent)
            {
                rt.add (i, 0xe0, (juce::uint8) (v & 127), (juce::uint8) (v >> 7));
                s.sent = v;
            }
            if (t >= 1)
            {
                s.on = false;      // it stays bent until the next note
                break;
            }
        }
    }
    // note-offs first at the same moment, so a repeated note is not cut by the end of the one before
    std::stable_sort (rt.events, rt.events + rt.count, [] (const MidiEvent& a, const MidiEvent& b) { return a.offset != b.offset ? a.offset < b.offset : a.isOff() > b.isOff(); });
    rt.midi.clear();
    int kept = 0;
    for (int i = 0; i < rt.count; ++i)
    {
        auto& e = rt.events[i];
        if (e.offset >= m)
        {
            e.offset -= m;
            rt.events[kept++] = e;
        }
        else
            rt.midi.addEvent (e.data, e.size, e.offset);
    }
    rt.count = kept;
    rt.audio.clear (0, m);
    juce::AudioBuffer<float> block (rt.audio.getArrayOfWritePointers(), 2, m);
    if (c.device && ! c.device->bypass.load (std::memory_order_relaxed)) c.device->run (block, rt.midi, nullptr, ctx);
    // notes' own pans: each from the sample its note starts, gliding over a few milliseconds
    if (rt.panCount > 0 || rt.notePan.now != 0 || ! rt.notePan.settled())
    {
        auto* l = block.getWritePointer (0);
        auto* r = block.getWritePointer (1);
        int next = 0;
        for (int i = 0; i < m; ++i)
        {
            while (next < rt.panCount && rt.pans[next].at <= i) rt.notePan.target = rt.pans[next++].pan;
            const float p = rt.notePan.next();
            l[i] *= std::min (1.0f, 1 - p);
            r[i] *= std::min (1.0f, 1 + p);
        }
        // a note that starts later than this block keeps its place for the next
        int later = 0;
        for (int k = next; k < rt.panCount; ++k) rt.pans[later++] = { rt.pans[k].at - m, rt.pans[k].pan };
        rt.panCount = later;
    }
    float gl, gr;
    balance (c.audible ? (rt.gainOverride >= 0 ? rt.gainOverride : c.gain) : 0.0f, rt.panOverride >= -1 ? rt.panOverride : c.pan, gl, gr);
    if (! rt.started)
    {
        // an automated fader begins where its curve does, not where it ends up
        if (rt.path.on && rt.path.gain[0] >= 0) balance (c.audible ? rt.path.gain[0] : 0.0f, rt.path.pan[0] >= -1 ? rt.path.pan[0] : c.pan, gl, gr);
        rt.l.snap (gl);
        rt.r.snap (gr);
        rt.started = true;
    }
    rt.l.target = gl;
    rt.r.target = gr;
    if (rt.path.on)
        faderPath (rt, block, m, c.gain, c.pan, c.audible);
    else if (rt.l.settled() && rt.r.settled())
    {
        block.applyGain (0, 0, m, gl);
        block.applyGain (1, 0, m, gr);
    }
    else
    {
        auto* l = block.getWritePointer (0);
        auto* r = block.getWritePointer (1);
        for (int i = 0; i < m; ++i)
        {
            l[i] *= rt.l.next();
            r[i] *= rt.r.next();
        }
    }
    const float peak = block.getMagnitude (0, m);
    if (peak > rt.level.load (std::memory_order_relaxed)) rt.level.store (peak, std::memory_order_relaxed);
}

void Engine::renderChannels (int m)
{
    for (auto& t : plan->tracks) t.rt->audio.clear (0, m);
    for (auto [from, to] : plan->channelStages)
    {
        auto job = [this, m, first = from] (int i) { renderChannel (plan->channels[(size_t) first + (size_t) i], m); };
        workers.run (to - from, job);
        // everything that is shared happens here, one at a time and always in the same order
        for (int i = from; i < to; ++i)
        {
            auto& c = plan->channels[(size_t) i];
            if (c.midiTo >= 0)
            {
                auto& target = *plan->channels[(size_t) c.midiTo].rt;
                for (const auto msg : c.rt->midi)
                    if (msg.numBytes >= 1 && msg.numBytes <= 3)
                        target.add (msg.samplePosition, msg.data[0], msg.numBytes > 1 ? msg.data[1] : (juce::uint8) 0, msg.numBytes > 2 ? msg.data[2] : (juce::uint8) 0,
                                    msg.numBytes);
            }
            mixEdge (c.out, c.rt->audio, plan->tracks[(size_t) c.out.track].rt->audio, m, 1);
        }
    }
}
// What is being played into the sound card, on the tracks of the lanes that are to be heard. Not held back for other plug-ins.
void Engine::hearInputs (int m)
{
    const float c = 1 / (float) (0.01 * rate);
    boothOn = false;
    std::fill (dry, dry + m, 0.0f);
    const float meTo = juce::jlimit (0.0f, 2.0f, booth.me.load (std::memory_order_relaxed)), meFrom = meNow, meStep = (meTo - meFrom) / (float) m;
    meNow = meTo;
    for (auto& l : plan->lanes)
    {
        auto& rt = *l.rt;
        const bool wanted = inputCount > 0 && l.audible && (l.monitor == 2 || (l.monitor == 1 && rt.armed.load (std::memory_order_relaxed)));
        if (! wanted && rt.monitorGain <= 0) continue;
        const int first = l.input > 0 ? l.input - 1 : l.input < 0 ? -l.input - 1 : 0, second = l.input > 0 ? first : first + 1;
        const float* a = first < inputCount ? inputs[first] : nullptr;
        const float* b = second < inputCount ? inputs[second] : l.input <= 0 ? a : nullptr;      // a single input is heard on both sides
        auto& to = plan->tracks[(size_t) l.track].rt->audio;
        float g = rt.monitorGain;
        if (l.voice && wanted) boothOn = true;
        for (int i = 0; i < m; ++i)
        {
            g = juce::jlimit (0.0f, 1.0f, g + (wanted ? c : -c));
            const float x = g * l.inputGain * (l.voice ? meFrom + meStep * (float) i : 1.0f);
            if (a != nullptr) to.addSample (0, i, a[i] * x);
            if (b != nullptr) to.addSample (1, i, b[i] * x);
            if (l.voice && a != nullptr) dry[i] += a[i] * x;
        }
        rt.monitorGain = inputCount > 0 ? g : 0.0f;
    }
}

void Engine::renderLanes (int m, double beat)
{
    const double step = bpm / (60 * rate);
    for (size_t i = 0; i < plan->lanes.size(); ++i)
    {
        auto& l = plan->lanes[i];
        auto& rt = *l.rt;
        const PlanClip* clip = nullptr;
        const PlanClip* under = nullptr;      // still heard beneath the fade-in of the clip on top
        double local = 0;
        if (playing && pattern == 0 && l.audible)
        {
            if (rt.session)
            {
                for (auto& s : l.slots)
                    if (s.id == rt.slotClip && rt.slotClip != 0)
                    {
                        local = beat + sessionOffset - rt.launchBeat;
                        double len = s.length;
                        if (s.type == ClipType::pattern) len = plan->patterns[(size_t) s.pattern].length;
                        rt.uiProgress.store ((float) (std::fmod (std::max (0.0, local), len) / len), std::memory_order_relaxed);
                        if (s.type == ClipType::audio) clip = &s;
                    }
            }
            else
                for (auto& c : l.clips)
                {
                    if (c.start > beat + step * 0.5) break;
                    if (c.type == ClipType::audio && c.end > beat + step * 0.5)
                    {
                        under = clip;
                        clip = &c;
                        local = beat - c.start;
                    }
                    if (! rt.session && (clip == nullptr || local >= clip->fadeIn - step * 0.5)) under = nullptr;
                }
        }
        if (clip == nullptr && rt.player.isIdle() && rt.under.isIdle()) continue;
        laneBuffer.clear (0, m);
        float* out[2] = { laneBuffer.getWritePointer (0), laneBuffer.getWritePointer (1) };
        // what was playing goes on underneath, without a break
        if (under != nullptr && under->id == rt.player.playingClip() && under->id != rt.under.playingClip()) std::swap (rt.player, rt.under);
        const auto fadesOf = [&] (const PlanClip& c, float* gains) -> const float*
        {
            const double here = beat - c.start;
            if (rt.session || (here >= c.fadeIn && c.end - c.start - here - m * step >= c.fadeOut)) return nullptr;
            for (int k = 0; k < m; ++k) gains[k] = c.fadeAt (here + k * step);
            return gains;
        };
        if (under != nullptr)
        {
            const float* own = fadesOf (*under, underGains);
            for (int k = 0; k < m; ++k)
            {
                const float g = clip->fadeAt (local + k * step);
                underGains[k] = std::sqrt (std::max (0.0f, 1 - g * g)) * (own != nullptr ? own[k] : 1.0f);
            }
            double pos = std::max (0.0, beat - under->start);
            if (under->audio.loopBeats > 0)
            {
                int done = 0;
                while (done < m)
                {
                    double q = std::fmod (pos + done * step, under->audio.loopBeats);
                    if (under->audio.loopBeats - q < step * 0.01) q = 0;
                    const int seg = std::min (m - done, std::max (1, (int) std::ceil ((under->audio.loopBeats - q) / step - 0.01)));
                    const bool there = clipReady (*under, q + under->offset, step, seg);
                    rt.under.render (there ? &under->audio : nullptr, there ? under->id : 0, out[0] + done, out[1] + done, seg, q + under->offset, step, bpm, false,
                                     underGains + done);
                    done += seg;
                }
            }
            else
            {
                const bool there = clipReady (*under, pos + under->offset, step, m);
                rt.under.render (there ? &under->audio : nullptr, there ? under->id : 0, out[0], out[1], m, pos + under->offset, step, bpm, false, underGains);
            }
        }
        else if (! rt.under.isIdle())
            rt.under.render (nullptr, 0, out[0], out[1], m, 0, step, bpm, false);
        if (clip == nullptr)
            rt.player.render (nullptr, 0, out[0], out[1], m, 0, step, bpm, false);
        else
        {
            const float* fades = fadesOf (*clip, fadeGains);

            double loopLen = clip->audio.loopBeats;
            if (rt.session && loopLen <= 0) loopLen = clip->length;
            if (! clip->gainPoints.empty())
            {
                // its own gain curve, on top of its fades, going round with its loop
                for (int k = 0; k < m; ++k)
                {
                    double pos = std::max (0.0, local + k * step);
                    if (loopLen > 0) pos = std::fmod (pos, loopLen);
                    const float g = faderToGain (evaluateAt (clip->gainPoints, (pos + clip->offset) * (double) kPpq));
                    fadeGains[k] = (fades != nullptr ? fades[k] : 1.0f) * g;
                }
                fades = fadeGains;
            }
            int done = 0;
            while (done < m)
            {
                double pos = std::max (0.0, local + done * step);
                int seg = m - done;
                if (loopLen > 0)
                {
                    pos = std::fmod (pos, loopLen);
                    if (loopLen - pos < step * 0.01) pos = 0;
                    seg = std::min (seg, std::max (1, (int) std::ceil ((loopLen - pos) / step - 0.01)));
                }
                // what has not come off the disk yet is left out, with a fade, until it has
                if (clipReady (*clip, pos + clip->offset, step, seg))
                    rt.player.render (&clip->audio, clip->id, out[0] + done, out[1] + done, seg, pos + clip->offset, step, bpm, false, fades != nullptr ? fades + done : nullptr);
                else
                {
                    ++late;
                    rt.player.render (nullptr, 0, out[0] + done, out[1] + done, seg, 0, step, bpm, false);
                }
                done += seg;
            }
        }
        // the lane buffer doubles as the edge's scratch, so it goes straight into the delay line
        auto& e = *plan->laneEdges[i];
        const int delay = plan->laneDelays[i];
        auto& dst = plan->tracks[(size_t) l.track].rt->audio;
        if (delay > 0)
        {
            if (e.lastDelay != delay) e.line.clear();
            e.lastDelay = delay;
            e.line.delay = delay;
            e.line.addTo (dst, out[0], out[1], m);
        }
        else
        {
            dst.addFrom (0, 0, out[0], m);
            dst.addFrom (1, 0, out[1], m);
        }
    }
}

// One mixer track's effects and fader. May run on any thread: reads only tracks of earlier levels.
void Engine::runFx (PlanFx& f, juce::AudioBuffer<float>& block, juce::MidiBuffer& midi, int m)
{
    const juce::AudioBuffer<float>* side = nullptr;
    if (f.side.track >= 0)
    {
        auto& buffer = f.side.rt->side;
        buffer.clear (0, m);
        mixEdge (f.side, plan->tracks[(size_t) f.side.track].rt->audio, buffer, m, 1);
        side = &buffer;
    }
    midi.clear();
    if (! f.device->bypass.load (std::memory_order_relaxed)) f.device->run (block, midi, side, ctx);
}

// A rack: the same sound into every chain at once, each chain's effects one after another, the quicker chains held back to
// the slowest, and the chains added together at their levels. Its macros move what they are mapped to first.
void Engine::renderRack (PlanTrack& t, PlanFx& r, juce::AudioBuffer<float>& block, int m)
{
    auto& k = *r.rack;
    const auto& d = *r.device;
    for (size_t j = 0; j < r.maps.size() && j < (size_t) RackRt::kMostMaps; ++j)
    {
        auto& map = r.maps[j];
        const float v = juce::jlimit (0.0f, 1.0f, map.from + d.p (juce::jlimit (0, 7, map.macro)) * (map.to - map.from));
        if (std::abs (v - k.lastMap[j]) < 1e-6f) continue;
        k.lastMap[j] = v;
        map.device->automate (map.param, v);
    }
    if (d.bypass.load (std::memory_order_relaxed)) return;
    bool any = false;
    for (bool on : r.chainOn) any = any || on;
    if (! any) return;      // no chains: as if it were not there
    for (int c = 0; c < 2; ++c) k.in.copyFrom (c, 0, block, c, 0, m);
    k.sum.clear (0, m);
    juce::AudioBuffer<float> chain (k.chain.getArrayOfWritePointers(), 2, m);
    for (int c = 0; c < RackRt::kChains; ++c)
    {
        if (! r.chainOn[c]) continue;
        const float level = d.p (8 + c) * (d.p (16 + c) > 0.5f ? 1.0f : 0.0f);
        auto& smooth = k.level[c];
        if (! k.started) smooth.snap (level);
        smooth.target = level;
        for (int ch = 0; ch < 2; ++ch) chain.copyFrom (ch, 0, k.in, ch, 0, m);
        for (int member : r.chains[c])
            if (member >= 0 && member < (int) t.fx.size()) runFx (t.fx[(size_t) member], chain, t.rt->noMidi, m);
        auto* l = chain.getWritePointer (0);
        auto* rr = chain.getWritePointer (1);
        if (smooth.settled())
        {
            if (smooth.now != 1) chain.applyGain (0, m, smooth.now);
        }
        else
            for (int i = 0; i < m; ++i)
            {
                const float g = smooth.next();
                l[i] *= g;
                rr[i] *= g;
            }
        if (r.chainDelay[c] > 0)
        {
            k.lines[c].delay = r.chainDelay[c];
            k.lines[c].addTo (k.sum, l, rr, m);
        }
        else
        {
            k.sum.addFrom (0, 0, l, m);
            k.sum.addFrom (1, 0, rr, m);
        }
    }
    k.started = true;
    for (int c = 0; c < 2; ++c) block.copyFrom (c, 0, k.sum, c, 0, m);
}

void Engine::renderTrack (PlanTrack& t, int m)
{
    auto& rt = *t.rt;
    juce::AudioBuffer<float> block (rt.audio.getArrayOfWritePointers(), 2, m);
    for (auto& f : t.fx)
    {
        if (f.inRack >= 0) continue;      // its rack runs it
        if (f.rack != nullptr)
            renderRack (t, f, block, m);
        else
            runFx (f, block, rt.noMidi, m);
    }
    // stereo width, after the effects: the sides made smaller or larger against the middle; mono has none
    if (! rt.widthStarted)
    {
        rt.width.snap (t.width);
        rt.widthStarted = true;
    }
    rt.width.target = t.width;
    if (! (rt.width.settled() && rt.width.now == 1.0f))
    {
        auto* l = block.getWritePointer (0);
        auto* r = block.getWritePointer (1);
        for (int i = 0; i < m; ++i)
        {
            const float w = rt.width.next(), mid = 0.5f * (l[i] + r[i]), side = 0.5f * (l[i] - r[i]) * w;
            l[i] = mid + side;
            r[i] = mid - side;
        }
    }
    float gl, gr;
    balance (rt.gainOverride >= 0 ? rt.gainOverride : t.gain, rt.panOverride >= -1 ? rt.panOverride : t.pan, gl, gr);
    if (! rt.started)
    {
        // an automated fader begins where its curve does, not where it ends up
        if (rt.path.on && rt.path.gain[0] >= 0) balance (rt.path.gain[0], rt.path.pan[0] >= -1 ? rt.path.pan[0] : t.pan, gl, gr);
        rt.l.snap (gl);
        rt.r.snap (gr);
        rt.started = true;
    }
    rt.l.target = gl;
    rt.r.target = gr;
    if (t.outs.empty() && ! t.audible) rt.l.target = rt.r.target = 0;      // the master has no edge to close
    if (rt.path.on)
        faderPath (rt, block, m, t.gain, t.pan, ! (t.outs.empty() && ! t.audible));
    else if (rt.l.settled() && rt.r.settled())
    {
        if (rt.l.now != 1) block.applyGain (0, 0, m, rt.l.now);
        if (rt.r.now != 1) block.applyGain (1, 0, m, rt.r.now);
    }
    else
    {
        auto* l = block.getWritePointer (0);
        auto* r = block.getWritePointer (1);
        for (int i = 0; i < m; ++i)
        {
            l[i] *= rt.l.next();
            r[i] *= rt.r.next();
        }
    }
    const float pl = block.getMagnitude (0, 0, m), pr = block.getMagnitude (1, 0, m);
    if (pl > rt.peakL.load (std::memory_order_relaxed)) rt.peakL.store (pl, std::memory_order_relaxed);
    if (pr > rt.peakR.load (std::memory_order_relaxed)) rt.peakR.store (pr, std::memory_order_relaxed);
    {
        const float ml = block.getRMSLevel (0, 0, m), mr = block.getRMSLevel (1, 0, m), power = 0.5f * (ml * ml + mr * mr);
        if (power > rt.power.load (std::memory_order_relaxed)) rt.power.store (power, std::memory_order_relaxed);
    }
    if (! std::isfinite (pl + pr)) block.clear();
}

void Engine::renderTracks (int m)
{
    auto* watcher = tap.load (std::memory_order_acquire);
    for (auto [from, to] : plan->trackStages)
    {
        auto job = [this, m, first = from] (int i) { renderTrack (plan->tracks[(size_t) first + (size_t) i], m); };
        workers.run (to - from, job);
        for (int i = from; i < to; ++i)
        {
            auto& t = plan->tracks[(size_t) i];
            if (watcher != nullptr && (t.audible || t.outs.empty())) watcher->track (t.id, t.rt->audio, m, t.latency);
            // the singer's own balance: the music against their voice
            const bool mine = std::any_of (plan->lanes.begin(), plan->lanes.end(), [i] (auto& l) { return l.voice && l.track == i; });
            const float music = boothOn && ! mine ? juce::jlimit (0.0f, 1.5f, booth.music.load (std::memory_order_relaxed)) : 1.0f;
            for (auto& e : t.outs) mixEdge (e, t.rt->audio, plan->tracks[(size_t) e.track].rt->audio, m, t.audible ? e.gain * (e.track == plan->master() ? music : 1.0f) : 0.0f);
        }
    }
}
void Engine::setClick (const Click& c)
{
    clickGain = juce::jlimit (0.0f, 1.0f, c.level);
    clickDivision = juce::jlimit (1, 4, c.division);
    clickSound = juce::jlimit (0, 2, c.sound);
    clickAccent = c.accent;
    clickOnlyRecording = c.onlyRecording;
}

void Engine::beginCount (int beats)
{
    counting = true;
    countBeats = juce::jlimit (1, 64, beats);
    countAt = 0;
    countCovered = -kEps;
    if (plan->hasTempo && pattern == 0)
    {
        // counted at the speed of where the song will start
        applyTempo (stoppedAt);
        if (tempoOverride > 0) bpm = tempoOverride;
    }
}

// How much may be rendered before the count-in ends; 0 when it is over.
int Engine::countChunk (int most) const
{
    return (int) juce::jlimit (0.0, (double) most, std::ceil ((countBeats - countAt) * 60 * rate / bpm - 1e-3));
}

// Clicks on beats after from, up to to; first is the beat of the first sample.
void Engine::click (float* const* out, int outChannels, int offset, int m, double from, double to, double first, bool startsNew)
{
    int start = -1;
    double level = clickGain.load (std::memory_order_relaxed);
    const double divisions = clickDivision.load (std::memory_order_relaxed);
    const double beat = std::floor (to * divisions) / divisions;
    if (startsNew && beat > from && beat <= to)
    {
        start = juce::jlimit (0, m - 1, (int) std::ceil ((beat - first) * 60 * rate / bpm - 1e-3));
        const int kind = clickSound.load (std::memory_order_relaxed);
        const bool whole = std::abs (beat - std::round (beat)) < 1e-6;
        const bool strong = whole && clickAccent.load (std::memory_order_relaxed) && std::fmod (std::round (beat), plan->beatsPerBar) < 0.5;
        static constexpr double pitch[3][2] = { { 1100, 1600 }, { 820, 1250 }, { 3400, 5200 } };
        static constexpr double decay[3] = { 0.012, 0.007, 0.003 };
        clickHz = pitch[kind][strong ? 1 : 0];
        clickDecay = std::exp (-1 / (rate * decay[kind]));
        if (! whole) level *= 0.45;
    }
    const float noise = clickSound.load (std::memory_order_relaxed) == 2 ? 0.6f : 0.0f;
    for (int i = 0; i < m; ++i)
    {
        if (i == start)
        {
            clickPhase = 0;
            clickLevel = level;
        }
        if (clickLevel < 1e-4) continue;
        clickNoise = clickNoise * 1664525u + 1013904223u;
        const double tone = std::sin (clickPhase), hiss = (double) (clickNoise >> 8) / 8388608.0 - 1;
        const float x = (float) ((tone * (1 - noise) + hiss * noise) * clickLevel);
        clickPhase += juce::MathConstants<double>::twoPi * clickHz / rate;
        clickLevel *= clickDecay;
        for (int c = 0; c < std::min (2, outChannels); ++c) out[c][offset + i] += x;
    }
}

int Engine::renderChunk (const float* const* in, int inChannels, float* const* out, int outChannels, int offset, int most)
{
    int m = std::min (most, kMaxBlock);
    double to = 0, beat = 0;
    if (counting && countChunk (m) == 0)
    {
        counting = false;
        playing = true;
        startAt (stoppedAt);
    }
    if (counting) m = countChunk (m);
    if (playing)
    {
        // the tempo moves on an absolute grid, so it does not depend on the sound card's block size
        if (plan->hasTempo && pattern == 0 && (now % 128 == 0 || automationDue)) applyTempo (beatAt (now));
        if (tempoOverride > 0 && tempoOverride != bpm)
        {
            reanchor (beatAt (now));
            bpm = tempoOverride;
        }
        // loop
        double loopStart = plan->loopStart, loopEnd = plan->loopEnd;
        bool loop = plan->loop && ! loopOff.load (std::memory_order_relaxed) && pattern == 0 && ! sessionRecord && ! offline.load (std::memory_order_relaxed);
        if (pattern != 0)
        {
            loop = true;
            loopStart = 0;
            loopEnd = 4;
            for (auto& p : plan->patterns)
                if (p.id == pattern) loopEnd = p.length;
        }
        beat = beatAt (now);
        const double sampleBeats = bpm / (60 * rate);
        if (pattern != 0 && beat > loopEnd + sampleBeats)
        {
            silenceNotes (true);
            reanchor (std::fmod (beat, loopEnd));
            beat = beatAt (now);
            covered = beat - kEps;
        }
        // the first sample after the end is where the wrap happens
        loop = loop && beat < loopEnd + sampleBeats;
        bool endsAtLoop = false;
        if (loop)
        {
            double left = std::ceil (sampleOf (loopEnd) - 1e-3) - (double) now;
            if (left <= 0)
            {
                // keep the fraction of a sample, so that a loop never drifts
                const double exact = sampleOf (loopEnd);
                silenceNotes (true);
                sessionOffset += loopEnd - loopStart;
                automationDue = true;
                anchorBeat = loopStart;
                anchorSample = exact;
                covered = loopStart - kEps;
                beat = beatAt (now);
                left = std::ceil (sampleOf (loopEnd) - 1e-3) - (double) now;
            }
            if (left > 0 && left <= m)
            {
                m = (int) left;
                endsAtLoop = true;
            }
        }
        applyFollow (m);
        applyLaunches();
        double endsAtLaunch = -1;
        for (auto& l : plan->lanes)
            if (l.rt->pending)
            {
                const double at = l.rt->pendingBeat - sessionOffset, left = std::ceil (sampleOf (at) - 1e-3) - (double) now;
                if (left > 0 && left <= m)
                {
                    if (left < m) endsAtLoop = false;
                    endsAtLaunch = endsAtLaunch >= 0 && left == m ? std::min (at, endsAtLaunch) : at;
                    m = (int) left;
                }
            }
        if (plan->hasTempo)
        {
            const int left = 128 - (int) (now % 128);
            if (left < m)
            {
                m = left;
                endsAtLoop = false;
                endsAtLaunch = -1;
            }
        }
        for (auto it = std::upper_bound (plan->audioEdges.begin(), plan->audioEdges.end(), beat); it != plan->audioEdges.end(); ++it)
        {
            const double left = std::ceil (sampleOf (*it) - 1e-3) - (double) now;
            if (left <= 0) continue;
            if (left < m)
            {
                m = (int) left;
                endsAtLoop = false;
                endsAtLaunch = -1;
            }
            break;
        }
        double finish = stopAt.load (std::memory_order_relaxed);
        if (finish >= 0)
        {
            const double left = std::ceil (sampleOf (finish) - 1e-3) - (double) now;
            if (left > 0 && left <= m)
                m = (int) left;
            else
                finish = -1;
        }
        to = beatAt (now + m - 1) + kEps;
        if (finish >= 0) to = std::min (to, finish - 2 * kEps);
        if (endsAtLoop) to = loopEnd - 2 * kEps;
        if (endsAtLaunch >= 0) to = std::min (endsAtLoop ? to : 1e18, endsAtLaunch - 2 * kEps);
        // note-offs due in this stretch
        const double sessionTo = to + sessionOffset;
        auto offs = [&]
        {
            for (auto& c : plan->channels)
            {
                if (c.rt->heldCount == 0) continue;
                for (int k = 0; k < 128; ++k)
                {
                    auto& h = c.rt->held[k];
                    if (! h.on || h.off > sessionTo) continue;
                    h.on = false;
                    --c.rt->heldCount;
                    c.rt->add (offsetOf (h.off - sessionOffset, m), 0x80, (juce::uint8) k, h.release);
                }
            }
        };
        offs();
        emitNotes (m, covered, to);
        offs();
    }
    else
        m = std::min (m, kMaxBlock);

    ctx.bpm = bpm;
    ctx.beatsPerBar = plan->beatsPerBar;
    ctx.beat = playing ? beat : stoppedAt;
    ctx.playing = playing;
    ctx.loop = plan->loop;
    ctx.loopStart = plan->loopStart;
    ctx.loopEnd = plan->loopEnd;
    ctx.sample = playing ? (juce::int64) std::llround (beat * 60 * rate / bpm) : 0;
    ctx.offline = offline.load (std::memory_order_relaxed);
    ctx.recording = sink.load (std::memory_order_relaxed) != nullptr;

    if (auto* s = sink.load (std::memory_order_acquire); s != nullptr && playing && inChannels > 0)
    {
        const float* shifted[kMostInputs] {};
        const int channels = std::min (kMostInputs, inChannels);
        for (int c = 0; c < channels; ++c) shifted[c] = in[c] + offset;
        s->push (shifted, channels, m, beat);
    }

    const bool moving = playing && pattern == 0 && plan->hasAutomation;
    if (moving) gatherMoves (beat, m);
    if (! plan->mods.empty()) gatherModulation (playing ? beat : freeBeat, m);
    freeBeat += m * bpm / (60 * rate);
    renderChannels (m);
    inputCount = offline.load (std::memory_order_relaxed) || in == nullptr ? 0 : std::min (kMostInputs, inChannels);
    for (int c = 0; c < inputCount; ++c) inputs[c] = in[c] != nullptr ? in[c] + offset : nullptr;
    renderLanes (m, beat);
    hearInputs (m);
    renderTracks (m);
    for (auto& x : plan->mods)
        for (auto& r : x.routes)
        {
            if (r.device) r.device->moves = 0;
            if (r.channel >= 0) plan->channels[(size_t) r.channel].rt->path.on = false;
            if (r.track >= 0) plan->tracks[(size_t) r.track].rt->path.on = false;
        }
    if (moving)
        for (auto& a : plan->autos)
        {
            if (a.device) a.device->moves = 0;
            if (a.channel >= 0) plan->channels[(size_t) a.channel].rt->path.on = false;
            if (a.track >= 0) plan->tracks[(size_t) a.track].rt->path.on = false;
        }

    auto& master = plan->tracks[(size_t) plan->master()].rt->audio;
    for (int c = 0; c < outChannels; ++c)
        if (c < 2)
            juce::FloatVectorOperations::copy (out[c] + offset, master.getReadPointer (c), m);
        else
            juce::FloatVectorOperations::clear (out[c] + offset, m);
    if (outChannels == 1)
    {
        juce::FloatVectorOperations::multiply (out[0] + offset, 0.5f, m);
        juce::FloatVectorOperations::addWithMultiply (out[0] + offset, master.getReadPointer (1), 0.5f, m);
    }
    // a room round the voice, for comfort: in the headphones only
    const float roomTo = boothOn && inputCount > 0 ? juce::jlimit (0.0f, 1.0f, booth.room.load (std::memory_order_relaxed)) : 0.0f;
    if (roomTo > 0) roomLeft = (int) (rate * 3);
    if (! offline.load (std::memory_order_relaxed) && (roomTo > 0 || roomLeft > 0) && outChannels > 0)
    {
        const float step = (roomTo - roomNow) / (float) m;
        for (int i = 0; i < m; ++i) wetL[i] = wetR[i] = dry[i] * (roomNow + step * (float) i);
        roomNow = roomTo;
        room.processStereo (wetL, wetR, m);
        for (int c = 0; c < std::min (2, outChannels); ++c) juce::FloatVectorOperations::add (out[c] + offset, c == 0 ? wetL : wetR, m);
        roomLeft = std::max (0, roomLeft - m);
    }
    else
        roomNow = 0;
    if (! ctx.offline)
    {
        if (counting)
        {
            const double each = bpm / (60 * rate), end = std::min (countAt + (m - 1) * each + kEps, countBeats - 2 * kEps);
            click (out, outChannels, offset, m, countCovered, end, countAt, true);
            countCovered = end;
            countAt += m * each;
        }
        else
        {
            const bool wanted = playing && metronome && (recordNotes || ! clickOnlyRecording.load (std::memory_order_relaxed));
            if (wanted || clickLevel >= 1e-4) click (out, outChannels, offset, m, covered, to, beat, wanted);
        }
    }
    if (playing) covered = to;
    now += m;
    if (const double finish = stopAt.load (std::memory_order_relaxed); playing && finish >= 0 && (double) now >= sampleOf (finish) - 1e-3)
    {
        stoppedAt = finish;
        playing = false;
        silenceNotes (false);
    }
    return m;
}

void Engine::process (const float* const* in, int inChannels, float* const* out, int outChannels, int n)
{
    const juce::ScopedNoDenormals noDenormals;
    const auto began = juce::Time::getHighResolutionTicks();
    swapPlan();
    if (plan == nullptr)
    {
        for (int c = 0; c < outChannels; ++c) juce::FloatVectorOperations::clear (out[c], n);
        return;
    }
    runCommands();
    runMidiIn (n);
    if (plan->worthSharing) workers.beginBlock();
    for (int done = 0; done < n;) done += renderChunk (in, inChannels, out, outChannels, done, n - done);
    workers.endBlock();
    uiPlaying.store (playing, std::memory_order_relaxed);
    uiCount.store (counting ? juce::jlimit (1, 64, (int) std::ceil (countBeats - countAt - 1e-6)) : 0, std::memory_order_relaxed);
    uiBeat.store (playing ? beatAt (now) : stoppedAt, std::memory_order_relaxed);
    uiBpm.store (bpm, std::memory_order_relaxed);
    const double spent = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - began);
    const float load = (float) (spent * rate / std::max (1, n));
    cpu.store (cpu.load (std::memory_order_relaxed) * 0.95f + 0.05f * load, std::memory_order_relaxed);
    // an export may take as long as it likes; live, a block made too late is a gap in the sound
    if (! offline.load (std::memory_order_relaxed))
    {
        if (load > worstLoad.load (std::memory_order_relaxed)) worstLoad.store (load, std::memory_order_relaxed);
        if (load > 1.0f) lateBlocks.fetch_add (1, std::memory_order_relaxed);
    }
}
}
