// The sample song (Core/Demo): both sides of Loopblade in one song, kept exactly when saved, and heard when played.
#include "Check.h"
#include "Core/Demo.h"
#include "Core/ProjectIO.h"
#include <juce_audio_formats/juce_audio_formats.h>
using namespace lb;
using namespace lbtest;

namespace
{
juce::File folder()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lb-sample-song");
}

float energy (const juce::AudioBuffer<float>& b, double from, double to)
{
    const int a = (int) (from * 48000), n = (int) ((to - from) * 48000);
    return b.getRMSLevel (0, a, n) + b.getRMSLevel (1, a, n);
}

juce::AudioBuffer<float> heard (const Project& q, double fromBeat, int frames)
{
    Bench b;
    for (auto& l : q.lanes)
        for (auto& c : l.clips)
            if (c.type == ClipType::audio) b.engine.assets.loadNow (c.audio.file);
    b.engine.sync (q);
    b.run (512);
    b.engine.seek (fromBeat);
    b.engine.play();
    return b.run (frames);
}
}

TEST ("sample song: valid, both sides in it, saved and read back exactly")
{
    folder().deleteRecursively();
    auto p = sampleSong (folder());
    const auto wav = folder().getChildFile ("Break 96 bpm.wav");
    CHECK (wav.getSize() > 100000);
    const auto before = toText (p);
    CHECK (validate (p).isEmpty());
    CHECK (toText (p) == before);
    CHECK (! p.hasRoutingCycle());
    // the FL side: steps with swing, a chance and a pan on single steps, a bassline that slides, 32 bars of playlist
    bool swing = false, chance = false, pan = false, slide = false;
    for (auto& pt : p.patterns)
    {
        swing = swing || pt->swing > 0;
        for (auto& [id, notes] : pt->notes)
            for (auto& n : notes)
            {
                chance = chance || n.chance < 1;
                pan = pan || n.pan != 0;
                slide = slide || n.slide != 0;
            }
    }
    CHECK (swing && chance && pan && slide);
    CHECK (p.songLength() >= p.barLength() * 32);
    int patterns = 0, automation = 0, audio = 0;
    for (auto& l : p.lanes)
        for (auto& c : l.clips)
        {
            patterns += c.type == ClipType::pattern;
            automation += c.type == ClipType::automation;
            audio += c.type == ClipType::audio;
        }
    CHECK (patterns >= 10 && automation == 2 && audio == 2);
    // the Ableton side: named scenes, follow actions, a warped break, a clip envelope, a rack with two chains and macros
    int follows = 0, envelopes = 0, warped = 0;
    for (auto& l : p.lanes)
        for (auto& s : l.slots)
            if (s)
            {
                follows += s->followA != Follow::none;
                envelopes += ! s->envelopes.empty();
                warped += s->type == ClipType::audio && s->audio.warp && s->audio.markers.size() >= 2;
            }
    CHECK (p.scenes.size() == 5 && p.scenes[2] == "Drop");
    CHECK (follows == 2 && envelopes == 1 && warped == 2);
    bool rack = false;
    for (auto& t : p.tracks)
        for (auto& d : t.fx)
            if (d.kind == DeviceKind::rack) rack = d.maps.size() == 2 && d.labels.size() >= 10 && d.labels[0] == "Grit" && d.labels[9] == "Dirty echo";
    CHECK (rack);
    CHECK (p.locators.size() == 4 && p.key == 9 && p.minor);
    // two bars of the break at 96 bpm last five seconds
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    {
        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (wav));
        CHECK (r != nullptr && std::abs ((double) r->lengthInSamples / r->sampleRate - 5.0) < 0.01);
    }
    // made by code: the same file every time
    juce::MemoryBlock first, again;
    wav.loadFileAsData (first);
    wav.deleteFile();
    sampleSong (folder());
    wav.loadFileAsData (again);
    CHECK (first.getSize() > 0 && first == again);
    // saved and read back, nothing lost
    const auto back = fromText (juce::MemoryBlock (before.toRawUTF8(), before.getNumBytesAsUTF8()));
    CHECK (back.ok && back.warnings.isEmpty() && toText (back.project) == before);
}

TEST ("sample song: it plays, and the break is warped to the song's tempo")
{
    const auto p = sampleSong (folder());
    // the drop, two bars: loud enough to hear, not past full scale
    const auto all = heard (p, 64, 48000 * 4);
    const float level = all.getRMSLevel (0, 0, all.getNumSamples());
    std::printf ("[drop %.3f rms, %.3f peak] ", level, all.getMagnitude (0, all.getNumSamples()));
    CHECK (level > 0.02f);
    CHECK (all.getMagnitude (0, all.getNumSamples()) <= 1.0f);
    // the break alone: its second bar's kick lands on the song's beat 5 (1.935 s at 124), not where it was played
    // (2.5 s at 96); unwarped, that moment would be its snare
    auto solo = p;
    solo.lanes[4].solo = true;
    const auto alone = heard (solo, 64, 48000 * 4);
    const double beat = 60.0 / 124;
    const float onKick = energy (alone, 4 * beat, 4 * beat + 0.05), justBefore = energy (alone, 4 * beat - 0.06, 4 * beat - 0.005);
    std::printf ("[break %.3f at the kick, %.3f before] ", onKick, justBefore);
    CHECK (energy (alone, 0, 3.8) > 0.02f);
    CHECK (onKick > 3 * justBefore);
}
