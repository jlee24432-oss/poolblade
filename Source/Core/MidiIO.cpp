#include "Core/MidiIO.h"
#include <cmath>
#include <map>

namespace lb
{
namespace
{
constexpr int kFileTicks = 960;
juce::int64 fileTick (Tick t)
{
    return (juce::int64) std::llround ((double) t * kFileTicks / kPpq);
}
}

bool isMidiFile (const juce::String& f)
{
    return juce::File (f).hasFileExtension ("mid;midi");
}

juce::MidiFile patternToMidi (const Project& p, const Pattern& pat)
{
    juce::MidiFile file;
    file.setTicksPerQuarterNote (kFileTicks);
    {
        juce::MidiMessageSequence head;
        head.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / std::max (1.0, p.bpm))), 0);
        head.addEvent (juce::MidiMessage::timeSignatureMetaEvent (p.beatsPerBar, 4), 0);
        head.addEvent (juce::MidiMessage::textMetaEvent (3, pat.name), 0);
        head.addEvent (juce::MidiMessage::endOfTrack(), (double) fileTick (pat.length));
        file.addTrack (head);
    }
    int melodic = 0;
    for (auto& c : p.channels)
    {
        const auto it = pat.notes.find (c.id);
        if (it == pat.notes.end() || it->second.empty()) continue;
        const bool drums = c.inst.kind == DeviceKind::drums || c.inst.kind == DeviceKind::slicer;
        int ch = 10;
        if (! drums)
        {
            ch = 1 + melodic++ % 15;      // every one its own, and never the drums
            if (ch >= 10) ++ch;
        }
        juce::MidiMessageSequence s;
        s.addEvent (juce::MidiMessage::textMetaEvent (3, c.name), 0);
        for (auto& n : it->second)
        {
            if (n.start >= pat.length) continue;
            const auto key = (juce::uint8) juce::jlimit (0, 127, n.key);
            s.addEvent (juce::MidiMessage::noteOn (ch, key, juce::jlimit (0.01f, 1.0f, n.velocity)), (double) fileTick (n.start));
            s.addEvent (juce::MidiMessage::noteOff (ch, key), (double) fileTick (std::min (pat.length, n.start + std::max<Tick> (1, n.length))));
        }
        s.updateMatchedPairs();
        s.addEvent (juce::MidiMessage::endOfTrack(), (double) fileTick (pat.length));
        file.addTrack (s);
    }
    return file;
}

bool writePatternMidi (const Project& p, const Pattern& pat, const juce::File& f)
{
    const auto file = patternToMidi (p, pat);
    f.getParentDirectory().createDirectory();
    juce::FileOutputStream out (f);
    if (! out.openedOk()) return false;
    out.setPosition (0);
    out.truncate();
    return file.writeTo (out, 1) && out.getStatus().wasOk();
}

MidiRead readMidi (const juce::File& f, int beatsPerBar)
{
    MidiRead r;
    juce::MidiFile file;
    juce::FileInputStream in (f);
    if (f.getSize() > 16 * 1024 * 1024 || ! in.openedOk() || ! file.readFrom (in, true))
    {
        r.problem = f.getFileName() + " is not a MIDI file that can be read";
        return r;
    }
    const short tpq = file.getTimeFormat();
    if (tpq <= 0)
    {
        // timed in frames of film: seconds, at a tempo of 120
        file.convertTimestampTicksToSeconds();
    }
    const double perBeat = tpq > 0 ? tpq : 0.5;
    juce::MidiMessageSequence tempos;
    file.findAllTempoEvents (tempos);
    if (tempos.getNumEvents() > 0) r.bpm = 60.0 / tempos.getEventPointer (0)->message.getTempoSecondsPerQuarterNote();
    Tick last = 0;
    for (int t = 0; t < file.getNumTracks() && r.tracks.size() < 64; ++t)
    {
        juce::MidiMessageSequence s (*file.getTrack (t));
        s.updateMatchedPairs();
        // a track may hold several channels: each is apart
        std::map<int, MidiTrackNotes> byChannel;
        juce::String name;
        for (int i = 0; i < s.getNumEvents(); ++i)
        {
            const auto& e = *s.getEventPointer (i);
            const auto& m = e.message;
            if (m.isTrackNameEvent() && name.isEmpty()) name = m.getTextFromTextMetaEvent().trim().substring (0, 40);
            if (! m.isNoteOn()) continue;
            const double on = m.getTimeStamp() / perBeat, off = e.noteOffObject != nullptr ? e.noteOffObject->message.getTimeStamp() / perBeat : on + 0.25;
            auto& x = byChannel[m.getChannel()];
            x.drums = m.getChannel() == 10;
            if (x.notes.size() > 100000) continue;
            const Tick start = (Tick) std::llround (std::max (0.0, on) * kPpq);
            x.notes.push_back ({ start, std::max<Tick> (1, (Tick) std::llround ((off - on) * kPpq)), m.getNoteNumber(), juce::jlimit (0.01f, 1.0f, m.getFloatVelocity()) });
            last = std::max (last, start + x.notes.back().length);
        }
        for (auto& [ch, x] : byChannel)
        {
            if (x.notes.empty()) continue;
            x.name = name.isNotEmpty() ? (byChannel.size() > 1 ? name + " " + juce::String (ch) : name)
                     : x.drums         ? juce::String ("Drums")
                                       : "Track " + juce::String ((int) r.tracks.size() + 1);
            sortNotes (x.notes);
            r.tracks.push_back (std::move (x));
        }
    }
    if (r.tracks.empty())
    {
        r.problem = f.getFileName() + " has no notes";
        return r;
    }
    const Tick bar = kPpq * std::max (1, beatsPerBar);
    r.length = std::max<Tick> (bar, (last + bar - 1) / bar * bar);
    return r;
}

Id importMidi (Project& p, const MidiRead& r, const juce::String& name, Id channel)
{
    if (r.tracks.empty()) return 0;
    const Id id = p.addPattern (name.isEmpty() ? juce::String ("MIDI") : name.substring (0, 60)).id;
    const Tick length = std::max<Tick> (kPpq, std::min<Tick> (r.length, kPpq * 4 * 256));
    std::map<Id, std::vector<Note>> notes;
    for (auto& t : r.tracks)
    {
        Id to = channel;
        if (to == 0 || p.channel (to) == nullptr)
        {
            to = 0;
            for (auto& c : p.channels)
                if (c.name.equalsIgnoreCase (t.name)) to = c.id;
            if (to == 0)
            {
                auto& c = p.addChannel (t.drums ? DeviceKind::drums : DeviceKind::synth, t.name);
                to = c.id;
            }
        }
        auto& list = notes[to];
        for (auto& n : t.notes)
            if (n.start < length && list.size() < 100000) list.push_back (n);
    }
    // one edit: each one clones the pattern
    auto* e = p.editPattern (id);
    e->length = length;
    for (auto& [ch, list] : notes)
    {
        sortNotes (list);
        e->notes[ch] = std::move (list);
    }
    return id;
}

Id combinePatterns (Project& p, const std::vector<Layer>& layers, const juce::String& name)
{
    if (layers.empty()) return 0;
    Tick from = layers.front().start, to = from;
    for (auto& l : layers)
    {
        from = std::min (from, l.start);
        to = std::max (to, l.start + l.length);
    }
    const Tick bar = p.barLength();
    to = from + std::max (bar, (to - from + bar - 1) / bar * bar);
    const Id id = p.addPattern (name.substring (0, 60)).id;
    const Tick length = std::min<Tick> (to - from, kPpq * 4 * 256);
    std::map<Id, std::vector<Note>> all;
    for (auto& l : layers)
    {
        const auto src = p.pattern (l.pattern);
        if (src == nullptr || src->length <= 0) continue;
        // a pattern repeats within its clip
        for (auto& [ch, notes] : src->notes)
        {
            auto& out = all[ch];
            for (Tick rep = -(l.offset % src->length); rep < l.length; rep += src->length)
                for (auto& n : notes)
                {
                    const Tick at = rep + n.start;
                    if (n.start >= src->length || at < 0 || at >= l.length) continue;
                    auto m = n;
                    m.start = l.start - from + at;
                    m.length = std::min (m.length, l.length - at);
                    if (m.start < length && out.size() < 100000) out.push_back (m);
                }
        }
    }
    auto* e = p.editPattern (id);
    e->length = length;
    for (auto& [ch, list] : all)
    {
        sortNotes (list);
        e->notes[ch] = std::move (list);
    }
    return id;
}
}
