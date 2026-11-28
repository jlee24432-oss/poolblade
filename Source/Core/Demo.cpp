#include "Core/Demo.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace lb
{
namespace
{
constexpr double kBreakBpm = 96;
constexpr int kBreakSteps = 32;      // two bars of sixteenths
constexpr double kRate = 48000;

// A breakbeat, played at 96 bpm by a drummer made of code: sine kicks that fall in pitch, noise snares with a body,
// and hats. Seeded, so it is the same file every time.
bool writeBreak (const juce::File& f)
{
    const double step = 60.0 / kBreakBpm / 4;
    const int length = (int) std::lround (step * kBreakSteps * kRate);
    juce::AudioBuffer<float> out (2, length);
    out.clear();
    juce::Random random (96);
    const auto add = [&] (double atStep, float pan, const std::function<float (double)>& voice, double seconds)
    {
        const int from = (int) std::lround (atStep * step * kRate), n = std::min (length - from, (int) (seconds * kRate));
        for (int i = 0; i < n; ++i)
        {
            const float v = voice (i / kRate);
            out.addSample (0, from + i, v * (1 - std::max (0.0f, pan)));
            out.addSample (1, from + i, v * (1 + std::min (0.0f, pan)));
        }
    };
    const auto kick = [] (float vel)
    {
        return [vel, phase = 0.0] (double t) mutable
        {
            const double hz = 48 + 110 * std::exp (-t * 38);
            phase += juce::MathConstants<double>::twoPi * hz / kRate;
            return vel * (float) (std::sin (phase) * std::exp (-t * 9) + (t < 0.004 ? 0.3 * (1 - t / 0.004) : 0));
        };
    };
    const auto snare = [&random] (float vel)
    {
        return [vel, &random, phase = 0.0, last = 0.0f] (double t) mutable
        {
            phase += juce::MathConstants<double>::twoPi * 186 / kRate;
            const float noise = random.nextFloat() * 2 - 1;
            const float bright = noise - last * 0.6f;      // a little brighter than plain noise
            last = noise;
            return vel * (float) (0.55 * bright * std::exp (-t * 17) + 0.5 * std::sin (phase) * std::exp (-t * 30));
        };
    };
    const auto hat = [&random] (float vel, double decay)
    {
        return [vel, decay, &random, last = 0.0f] (double t) mutable
        {
            const float noise = random.nextFloat() * 2 - 1;
            const float high = noise - last;      // only the top of the noise
            last = noise;
            return vel * 0.35f * high * (float) std::exp (-t / decay);
        };
    };
    for (auto [s, v] : { std::pair (0, 1.0f), { 6, 0.7f }, { 10, 0.9f }, { 16, 1.0f }, { 22, 0.7f }, { 26, 0.85f } }) add (s, 0, kick (v), 0.6);
    for (auto [s, v] : { std::pair (4, 0.9f), { 12, 0.9f }, { 20, 0.9f }, { 28, 0.95f }, { 7, 0.3f }, { 15, 0.25f }, { 23, 0.3f }, { 30, 0.35f } })
        add (s, v < 0.5f ? -0.25f : 0.0f, snare (v), 0.35);
    for (int s = 0; s < kBreakSteps; s += 2)
        add (s, 0.3f, hat (s % 4 == 0 ? 0.7f : 0.45f, s == 14 || s == 30 ? 0.12 : 0.03), 0.4);
    out.applyGain (0.8f / std::max (0.001f, out.getMagnitude (0, length)));
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    auto stream = std::make_unique<juce::FileOutputStream> (f);
    if (! stream->openedOk()) return false;
    std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (stream.get(), kRate, 2, 24, {}, 0));
    if (w == nullptr) return false;
    stream.release();      // the writer has it now
    return w->writeFromAudioSampleBuffer (out, 0, length);
}

Note at (double step, double steps, int key, float velocity)
{
    Note n;
    n.start = (Tick) std::lround (step * kStep);
    n.length = std::max<Tick> (1, (Tick) std::lround (steps * kStep) - 12);
    n.key = key;
    n.velocity = velocity;
    return n;
}
}

juce::String sampleSongWords()
{
    return "The sample song uses both halves of Loopblade at once.\n\n"
           "FL side. Rack: step patterns with swing, a chance and a pan on single steps. Piano roll: a bassline that slides "
           "from chord to chord. Playlist: the patterns arranged into 32 bars, with an automation clip opening the chords' "
           "filter.\n\n"
           "Ableton side. Session (Tab): five scenes to launch; in Drop the drums play a fill every fourth bar by follow "
           "actions. A breakbeat recorded at 96 bpm, warped to 124. A clip envelope sweeps the Breakdown. The lead has a "
           "rack with a clean and a dirty chain, and two macros, Grit and Echo.\n\n"
           "Press Play to hear the arrangement, or Tab and launch a scene.";
}

Project sampleSong (const juce::File& folder)
{
    const auto breakFile = folder.getChildFile ("Break 96 bpm.wav");
    if (! breakFile.existsAsFile()) writeBreak (breakFile);

    Project p = Project::blank();
    p.title = "Sample song";
    p.bpm = 124;
    p.key = 9;      // A minor
    p.minor = true;
    const Tick bar = p.barLength();

    // ---- the mixer: five tracks, a return with a big reverb, a side-chain, a filter, a rack
    const Id drums = p.addTrack ("Drums").id;
    const Id bass = p.addTrack ("Bass").id;
    const Id chords = p.addTrack ("Chords").id;
    const Id lead = p.addTrack ("Lead").id;
    const Id breakbeat = p.addTrack ("Break").id;
    const Id space = p.addTrack ("Space", true).id;
    {
        auto vast = p.makeDevice (DeviceKind::vast);
        vast.params[1] = 3.5f;      // decay, seconds
        vast.params[8] = 1;         // a return: all of it is the reverb
        p.track (space)->fx.push_back (vast);
    }
    p.track (chords)->sends.push_back ({ space, 0.3f });
    p.track (lead)->sends.push_back ({ space, 0.25f });
    p.track (breakbeat)->sends.push_back ({ space, 0.08f });
    p.track (breakbeat)->gain = 0.6f;
    p.track (chords)->gain = 0.8f;
    p.tracks[0].gain = 0.7f;      // the master: room before the limiter
    {
        // the bass ducks under the drums
        auto comp = p.makeDevice (DeviceKind::compressor);
        comp.sidechain = drums;
        comp.params[0] = -30;
        comp.params[1] = 6;
        comp.params[2] = 1;
        comp.params[3] = 140;
        p.track (bass)->fx.push_back (comp);
    }
    auto filter = p.makeDevice (DeviceKind::filter);
    filter.params[1] = 20000;
    filter.params[2] = 0.25f;
    const Id filterId = filter.id;
    p.track (chords)->fx.push_back (filter);
    {
        // a clean chain and a dirty one with an echo, side by side; Grit and Echo move them
        auto rack = p.makeDevice (DeviceKind::rack);
        rack.labels.resize (16);
        rack.labels[0] = "Grit";
        rack.labels[1] = "Echo";
        rack.labels[8] = "Clean";
        rack.labels[9] = "Dirty echo";
        rack.params[0] = 0.35f;
        rack.params[1] = 0.5f;
        rack.params[9] = 0.6f;      // the dirty chain's level
        auto dirt = p.makeDevice (DeviceKind::distortion);
        dirt.rack = rack.id;
        dirt.chain = 1;
        auto echo = p.makeDevice (DeviceKind::drift);
        echo.rack = rack.id;
        echo.chain = 1;
        echo.params[8] = 0.5f;
        rack.maps.push_back ({ 0, dirt.id, 0, 0.05f, 0.9f });
        rack.maps.push_back ({ 1, echo.id, 8, 0.0f, 0.9f });
        p.track (lead)->fx = { rack, dirt, echo };
    }

    // ---- the channel rack: drum voices, a bass, Loom for the chords, a lead
    const auto drum = [&] (const char* name, int type, float gain, float pan)
    {
        auto& c = p.addChannel (DeviceKind::drums, name);
        c.inst.params[0] = (float) type;
        c.track = drums;
        c.gain = gain;
        c.pan = pan;
        return c.id;
    };
    const Id kick = drum ("Kick", 0, 0.85f, 0), clap = drum ("Clap", 2, 0.5f, 0), snare = drum ("Snare", 1, 0.45f, -0.1f), hat = drum ("Closed hat", 3, 0.3f, 0.15f),
             open = drum ("Open hat", 4, 0.26f, 0);
    Id bassId = 0, chordId = 0, leadId = 0;
    {
        auto& c = p.addChannel (DeviceKind::synth, "Bass");
        c.track = bass;
        c.gain = 0.6f;
        c.rootKey = 36;
        c.bendRange = 12;      // room for the slides
        c.inst.params = { 0, 3, 0.5f, 0, 6, 1, 0.6f, 0, 650, 0.25f, 0.4f, 200, 2, 300, 0.5f, 80, 0, 1, 0.75f };
        bassId = c.id;
    }
    {
        auto& c = p.addChannel (DeviceKind::loom, "Chords");
        c.track = chords;
        c.gain = 0.5f;
        auto& v = c.inst.params;
        v[6] = 0.3f;        // sway
        v[8] = 2600;        // cutoff
        v[11] = 280;        // attack
        v[14] = 900;        // release
        v[16] = 0.55f;      // level
        chordId = c.id;
    }
    {
        auto& c = p.addChannel (DeviceKind::synth, "Lead");
        c.track = lead;
        c.gain = 0.45f;
        c.inst.params = { 0, 0, 0.5f, 12, 14, 3, 0, 0, 3200, 0.25f, 0.3f, 250, 5, 400, 0.6f, 200, 0.15f, 1, 0.45f };
        leadId = c.id;
    }

    // ---- patterns, the FL way: steps with swing, chance and pan; notes that slide
    const auto hits = [] (Pattern& pt, Id ch, std::initializer_list<int> steps, float vel, float chance = 1, float pan = 0)
    {
        for (int s : steps)
        {
            auto n = at (s, 1, 60, vel);
            n.chance = chance;
            n.pan = pan;
            pt.notes[ch].push_back (n);
        }
    };
    auto* beat = p.editPattern (p.patterns[0]->id);
    beat->name = "Beat";
    beat->swing = 0.12f;
    hits (*beat, kick, { 0, 4, 8, 12 }, 0.95f);
    hits (*beat, clap, { 4, 12 }, 0.8f);
    hits (*beat, hat, { 2, 10 }, 0.75f);
    hits (*beat, hat, { 1, 3, 5, 7, 9, 11, 13, 15 }, 0.4f, 0.7f);      // played seven times in ten
    hits (*beat, open, { 6 }, 0.6f, 1, -0.35f);
    hits (*beat, open, { 14 }, 0.6f, 1, 0.35f);
    const Id beatId = beat->id;
    auto& hats = p.addPattern ("Hats");
    hats.swing = 0.12f;
    hits (hats, hat, { 2, 10 }, 0.75f);
    hits (hats, hat, { 1, 3, 5, 7, 9, 11, 13, 15 }, 0.4f, 0.7f);
    hits (hats, open, { 6 }, 0.6f, 1, -0.35f);
    hits (hats, open, { 14 }, 0.6f, 1, 0.35f);
    auto& fill = p.addPattern ("Fill");
    fill.swing = 0.12f;
    hits (fill, kick, { 0, 6, 8 }, 0.95f);
    hits (fill, clap, { 4 }, 0.8f);
    hits (fill, hat, { 0, 2, 4, 6, 8 }, 0.6f);
    int k = 0;
    for (int s : { 10, 12, 13, 14, 15 }) hits (fill, snare, { s }, 0.45f + 0.12f * (float) k++);
    // Am F C G: the bass slides into each next root
    auto& line = p.addPattern ("Bassline");
    line.length = bar * 4;
    const int roots[] = { 33, 29, 36, 31 };
    for (int b = 0; b < 4; ++b)
    {
        const int r = roots[b], next = roots[(b + 1) % 4], o = b * 16;
        for (auto n : { at (o + 0, 2, r, 0.9f), at (o + 3, 1, r, 0.7f), at (o + 4, 2, r + 12, 0.85f), at (o + 8, 2, r, 0.9f), at (o + 11, 1, r, 0.7f), at (o + 12, 1.5, r + 12, 0.8f) })
            line.notes[bassId].push_back (n);
        auto slide = at (o + 14, 2, r, 0.85f);
        slide.slide = (float) (next - r);
        line.notes[bassId].push_back (slide);
    }
    auto& pads = p.addPattern ("Chords");
    pads.length = bar * 4;
    const int voicing[4][3] = { { 57, 60, 64 }, { 57, 60, 65 }, { 55, 60, 64 }, { 55, 59, 62 } };
    for (int b = 0; b < 4; ++b)
        for (int key : voicing[b]) pads.notes[chordId].push_back (at (b * 16, 16, key, 0.7f));
    auto& hook = p.addPattern ("Lead");
    hook.length = bar * 4;
    for (auto [s, len, key] : { std::tuple (0.0, 2.0, 76), { 2, 2, 74 }, { 4, 4, 72 }, { 10, 2, 69 }, { 12, 4, 72 }, { 16, 6, 69 }, { 22, 2, 67 }, { 24, 2, 69 }, { 28, 4, 72 },
                                { 32, 4, 76 }, { 36, 2, 79 }, { 38, 2, 76 }, { 40, 4, 74 }, { 44, 4, 72 }, { 48, 6, 74 }, { 54, 2, 71 }, { 56, 2, 74 }, { 58, 6, 76 } })
        hook.notes[leadId].push_back (at (s, len, key, 0.8f));
    const Id hatsId = hats.id, fillId = fill.id, lineId = line.id, padsId = pads.id, hookId = hook.id;
    for (size_t i = 0; i < p.patterns.size(); ++i)
    {
        auto* pt = p.editPattern (p.patterns[i]->id);
        pt->colour = paletteColour ((int) i);
        for (auto& [id, notes] : pt->notes) sortNotes (notes);
    }

    // ---- the playlist: 32 bars
    const auto clipOf = [&] (Id pattern, int fromBar, int bars)
    {
        auto c = p.makePatternClip (pattern, bar * fromBar);
        c.length = bar * bars;
        return c;
    };
    const auto audioClip = [&] (int fromBar, int bars)
    {
        Clip c;
        c.id = p.newId();
        c.type = ClipType::audio;
        c.name = "Break 96 bpm";
        c.start = bar * fromBar;
        c.length = bar * bars;
        c.loopLength = bar * 2;
        c.audio.file = breakFile.getFullPathName();
        c.audio.warp = true;      // played at 96, heard at the song's tempo
        c.audio.markers = { { 0, 0 }, { kBreakSteps / 4.0, kBreakSteps / 4.0 * 60 / kBreakBpm } };
        return c;
    };
    const char* laneNames[] = { "Drums", "Bass", "Chords", "Lead", "Break", "Filter" };
    for (size_t i = 0; i < 6; ++i)
    {
        p.lanes[i].name = laneNames[i];
        p.lanes[i].colour = paletteColour ((int) i);
    }
    p.lanes[4].track = breakbeat;
    p.lanes[0].clips = { clipOf (hatsId, 0, 8), clipOf (beatId, 8, 7), clipOf (fillId, 15, 1), clipOf (beatId, 16, 7), clipOf (fillId, 23, 1), clipOf (hatsId, 24, 7), clipOf (fillId, 31, 1) };
    p.lanes[1].clips = { clipOf (lineId, 8, 16), clipOf (lineId, 28, 4) };
    p.lanes[2].clips = { clipOf (padsId, 0, 32) };
    p.lanes[3].clips = { clipOf (hookId, 16, 16) };
    p.lanes[4].clips = { audioClip (16, 8), audioClip (28, 4) };
    {
        // automation clips: the filter opens over the intro, and dips in the breakdown
        Clip c;
        c.id = p.newId();
        c.type = ClipType::automation;
        c.name = "Chords filter";
        c.target = { Target::Kind::device, filterId, 1 };
        c.length = bar * 8;
        c.points = { { 0, 0.3f, 0.3f }, { bar * 8, 1.0f, 0 } };
        auto dip = c;
        dip.id = p.newId();
        dip.start = bar * 24;
        dip.points = { { 0, 1.0f, 0 }, { bar * 4, 0.45f, 0 }, { bar * 8, 1.0f, 0 } };
        p.lanes[5].clips = { c, dip };
    }

    // ---- the session: the same parts as scenes to launch
    p.scenes = { "Intro", "Groove", "Drop", "Fill", "Breakdown" };
    for (auto& l : p.lanes) l.slots.assign (p.scenes.size(), std::nullopt);
    const auto slot = [&] (Id pattern, int bars) { return clipOf (pattern, 0, bars); };
    auto drop = slot (beatId, 1);
    drop.followA = Follow::next;      // three bars of the beat, then the fill below it
    drop.followAfter = bar * 3;
    auto fillSlot = slot (fillId, 1);
    fillSlot.followA = Follow::previous;      // and back after one
    fillSlot.followAfter = bar;
    p.lanes[0].slots = { slot (hatsId, 1), slot (beatId, 1), drop, fillSlot, slot (hatsId, 1) };
    p.lanes[1].slots = { std::nullopt, slot (lineId, 4), slot (lineId, 4), slot (lineId, 4), std::nullopt };
    auto sweep = slot (padsId, 4);
    sweep.envelopes.push_back ({ { Target::Kind::device, filterId, 1 }, { { 0, 0.35f, 0.4f }, { bar * 4, 1.0f, 0 } } });      // a clip envelope
    p.lanes[2].slots = { slot (padsId, 4), slot (padsId, 4), slot (padsId, 4), slot (padsId, 4), sweep };
    p.lanes[3].slots = { std::nullopt, std::nullopt, slot (hookId, 4), slot (hookId, 4), slot (hookId, 4) };
    auto loop = audioClip (0, 2);
    p.lanes[4].slots = { std::nullopt, std::nullopt, loop, loop, std::nullopt };
    p.lanes[4].slots[3]->id = p.newId();

    p.locators = { { p.newId(), 0, "Intro" }, { p.newId(), bar * 8, "Groove" }, { p.newId(), bar * 16, "Drop" }, { p.newId(), bar * 24, "Breakdown" } };
    p.loopStart = bar * 16;      // Loop on: the drop, again and again
    p.loopEnd = bar * 24;
    validate (p);
    return p;
}
}
