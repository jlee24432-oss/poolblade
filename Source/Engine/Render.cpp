#include "Engine/Render.h"
#include "Engine/MediaEncoder.h"
#include <set>
#include <algorithm>

namespace lb
{
juce::AudioBuffer<float> renderOffline (Engine& e, double from, double to, double tail, int block, const std::function<bool (float)>& progress, TrackTap* tap,
                                        juce::int64* endFrame)
{
    e.setOffline (true);
    e.resetDevices();
    e.stop();
    e.stop();
    e.backToArrangement();
    e.setPatternMode (0);
    e.setStopAt (to);
    juce::AudioBuffer<float> chunk (2, block);
    // flush what was still ringing, and let the plan arrive
    for (int i = 0; i < (int) (e.getRate() * 0.1) / block + 2; ++i) e.process (nullptr, 0, chunk.getArrayOfWritePointers(), 2, block);
    e.pump();
    e.resetDevices();
    e.seek (from);
    e.play();
    e.setTap (tap);
    const int latency = e.getLatency();
    std::vector<float> l, r;
    const auto tailFrames = (juce::int64) (tail * e.getRate());
    juce::int64 done = 0, stopAt = -1;
    bool stopped = false;
    const auto cap = (juce::int64) (e.getRate() * 60 * 60 * 2);
    while (done < cap)
    {
        const int n = block;
        const double beat = e.isPlaying() && done > 0 ? e.getBeat() : from;
        e.process (nullptr, 0, chunk.getArrayOfWritePointers(), 2, n);
        l.insert (l.end(), chunk.getReadPointer (0), chunk.getReadPointer (0) + n);
        r.insert (r.end(), chunk.getReadPointer (1), chunk.getReadPointer (1) + n);
        done += n;
        if (! stopped && ! e.isPlaying())
        {
            stopped = true;
            stopAt = done;
            if (endFrame != nullptr) *endFrame = done - n + (juce::int64) std::llround (juce::jlimit (0.0, (double) n, (to - beat) * 60 * e.getRate() / std::max (1.0, e.getBpm())));
        }
        if (stopped && done >= stopAt + tailFrames + latency) break;
        if ((done / block) % 16 == 0)
        {
            if (progress && ! progress ((float) juce::jlimit (0.0, 1.0, (e.getBeat() - from) / std::max (0.01, to - from)))) break;
            Notice ignored;
            while (e.nextNotice (ignored))
            {
            }
        }
    }
    e.setTap (nullptr);
    e.setStopAt (-1);
    e.stop();
    e.stop();
    e.process (nullptr, 0, chunk.getArrayOfWritePointers(), 2, block);
    e.setOffline (false);
    const int total = (int) std::max<juce::int64> (0, (juce::int64) l.size() - latency);
    juce::AudioBuffer<float> out (2, total);
    if (total > 0)
    {
        out.copyFrom (0, 0, l.data() + latency, total);
        out.copyFrom (1, 0, r.data() + latency, total);
    }
    return out;
}

juce::Result writeAudio (const juce::AudioBuffer<float>& a, double rate, const juce::File& file, ExportOptions::Format format)
{
    juce::TemporaryFile temp (file);
    if (format == ExportOptions::Format::mp3 || format == ExportOptions::Format::m4a)
    {
        if (auto r = encodeMedia (a, rate, temp.getFile(), format == ExportOptions::Format::mp3 ? 320 : 256); r.failed()) return r;
    }
    else
    {
        auto stream = std::make_unique<juce::FileOutputStream> (temp.getFile());
        if (! stream->openedOk()) return juce::Result::fail ("Cannot write to " + file.getFullPathName());
        std::unique_ptr<juce::AudioFormat> f;
        if (format == ExportOptions::Format::flac24)
            f = std::make_unique<juce::FlacAudioFormat>();
        else
            f = std::make_unique<juce::WavAudioFormat>();
        const int bits = format == ExportOptions::Format::wav16 ? 16 : format == ExportOptions::Format::wav32f ? 32 : 24;
        std::unique_ptr<juce::AudioFormatWriter> w (f->createWriterFor (stream.get(), rate, 2, bits, {}, 5));
        if (! w) return juce::Result::fail ("That format cannot be written at this sample rate.");
        juce::ignoreUnused (stream.release());      // the writer owns it now
        juce::AudioBuffer<float> copy (a);
        if (bits == 16)
        {
            // triangular dither
            juce::Random rnd (1);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < copy.getNumSamples(); ++i) copy.addSample (c, i, (rnd.nextFloat() - rnd.nextFloat()) / 32768.0f);
        }
        if (! w->writeFromAudioSampleBuffer (copy, 0, copy.getNumSamples())) return juce::Result::fail ("The disk is full or not writable.");
    }
    return temp.overwriteTargetFileWithTemporary() ? juce::Result::ok() : juce::Result::fail ("Cannot replace " + file.getFullPathName());
}

namespace
{
struct StemTap final : TrackTap
{
    std::map<Id, std::pair<std::vector<float>, std::vector<float>>> stems;
    std::map<Id, int> latency;
    juce::int64 frames = 0;
    void track (Id id, const juce::AudioBuffer<float>& a, int n, int late) override
    {
        latency[id] = late;
        auto& s = stems[id];
        s.first.resize ((size_t) frames, 0.0f);      // tracks that were silent so far
        s.second.resize ((size_t) frames, 0.0f);
        s.first.insert (s.first.end(), a.getReadPointer (0), a.getReadPointer (0) + n);
        s.second.insert (s.second.end(), a.getReadPointer (1), a.getReadPointer (1) + n);
        if (id == 1) frames += n;
    }
};
}

juce::Result exportSong (Engine& e, const Project& p, const ExportOptions& o, const std::function<bool (float)>& progress)
{
    if (o.toBeat <= o.fromBeat) return juce::Result::fail ("There is nothing to export: the playlist is empty.");
    if (const auto r = o.file.getParentDirectory().createDirectory(); r.failed()) return r;
    StemTap tap;
    bool cancelled = false;
    auto watch = [&] (float f)
    {
        if (progress && ! progress (f)) cancelled = true;
        return ! cancelled;
    };
    juce::int64 end = 0;
    auto mix = renderOffline (e, o.fromBeat, o.toBeat, o.tailSeconds, 512, watch, o.stems ? &tap : nullptr, &end);
    if (cancelled) return juce::Result::fail ("Cancelled.");
    // to the frame: a part that ends on a bar line can be looped
    if (const auto exact = end + (juce::int64) (o.tailSeconds * e.getRate()); end > 0 && exact < mix.getNumSamples()) mix.setSize (2, (int) exact, true);
    const double rate = o.fileRate > 0 ? o.fileRate : e.getRate();
    const float peak = mix.getMagnitude (0, mix.getNumSamples());
    const float gain = o.normalise && peak > 1e-5f ? 0.891f / peak : 1.0f;
    const auto write = [&] (juce::AudioBuffer<float>& a, const juce::File& f)
    {
        a.applyGain (gain);
        if (rate == e.getRate()) return writeAudio (a, rate, f, o.format);
        const double ratio = e.getRate() / rate;
        return writeAudio (resampleAudio (a, ratio, (int) std::lround (a.getNumSamples() / ratio)), rate, f, o.format);
    };
    if (o.mix || ! o.stems)
        if (auto r = write (mix, o.file); r.failed()) return r;
    if (o.stems)
    {
        const int n = mix.getNumSamples();
        std::set<juce::String> used;
        for (auto& [id, s] : tap.stems)
        {
            auto* t = p.track (id);
            if (id == 1 || t == nullptr || (! o.only.empty() && ! o.only.contains (id))) continue;
            juce::AudioBuffer<float> a (2, n);
            a.clear();
            const int late = tap.latency[id], have = std::min (n, (int) s.first.size() - late);
            if (have <= 0) continue;
            a.copyFrom (0, 0, s.first.data() + late, have);
            a.copyFrom (1, 0, s.second.data() + late, have);
            if (a.getMagnitude (0, n) < 1e-6f) continue;
            auto name = juce::File::createLegalFileName (t->name.isEmpty() ? juce::String ("Track") : t->name);
            for (int k = 2; ! used.insert (name.toLowerCase()).second; ++k) name = juce::File::createLegalFileName (t->name) + " " + juce::String (k);
            const auto f = o.file.getSiblingFile (o.file.getFileNameWithoutExtension() + " - " + name + o.extension());
            if (auto r = write (a, f); r.failed()) return r;
        }
    }
    return juce::Result::ok();
}

// ================================================================ recorder
Recorder::~Recorder()
{
    finish();
}

juce::Result Recorder::start (const juce::File& wav, double rate, int channels)
{
    finish();
    if (auto r = wav.getParentDirectory().createDirectory(); r.failed()) return r;
    wav.deleteFile();
    auto stream = std::make_unique<juce::FileOutputStream> (wav);
    if (! stream->openedOk()) return juce::Result::fail ("Cannot write to " + wav.getFullPathName());
    juce::WavAudioFormat f;
    channelCount = juce::jlimit (1, 2, channels);
    file_.reset (f.createWriterFor (stream.get(), rate, (unsigned int) channelCount, 24, {}, 0));
    if (! file_) return juce::Result::fail ("This sample rate cannot be recorded.");
    juce::ignoreUnused (stream.release());      // the writer owns it now
    file = wav;
    first = -1;
    count = 0;
    overflow = false;
    const int frames = (int) rate * 4;
    ring.assign ((size_t) frames * 2, 0.0f);
    fifo.setTotalSize (frames);
    quit = false;
    thread = std::thread ([this] { run(); });
    open = true;
    return juce::Result::ok();
}

void Recorder::push (const float* const* in, int channels, int n, double beat)
{
    ++busy;
    if (open.load() && in[0] != nullptr)
    {
        if (first.load() < 0) first = beat;
        const float* l = in[0];
        const float* r = channels > 1 && in[1] != nullptr ? in[1] : in[0];
        const auto scope = fifo.write (n);
        int i = 0;
        scope.forEach (
            [&] (int at)
            {
                ring[(size_t) at * 2] = l[i];
                ring[(size_t) at * 2 + 1] = r[i];
                ++i;
            });
        count += i;
        if (i < n) overflow = true;
    }
    --busy;
}

void Recorder::drain()
{
    while (fifo.getNumReady() > 0)
    {
        const int n = std::min (4096, fifo.getNumReady());
        juce::AudioBuffer<float> b (channelCount, n);
        const auto scope = fifo.read (n);
        int i = 0;
        scope.forEach (
            [&] (int at)
            {
                for (int c = 0; c < channelCount; ++c) b.setSample (c, i, ring[(size_t) at * 2 + (size_t) c]);
                ++i;
            });
        if (! file_->writeFromAudioSampleBuffer (b, 0, n)) overflow = true;
    }
}

void Recorder::run()
{
    while (! quit)
    {
        drain();
        juce::Thread::sleep (20);
    }
    drain();
}

Recorder::Take Recorder::finish()
{
    open = false;
    while (busy.load() > 0) juce::Thread::sleep (1);
    quit = true;
    if (thread.joinable()) thread.join();
    file_.reset();      // writes the header's final length
    return { file, std::max (0.0, first.load()), count.load(), overflow.load() };
}
// ================================================================ session -> arrangement
void carve (Lane& lane, Tick from, Tick to, const std::function<Id()>& newId)
{
    std::vector<Clip> keep;
    for (auto& c : lane.clips)
    {
        const Tick end = c.start + c.length;
        if (c.type == ClipType::automation || end <= from || c.start >= to)
        {
            keep.push_back (c);
            continue;
        }
        if (c.start < from)
        {
            Clip head = c;
            head.length = from - c.start;
            keep.push_back (head);
        }
        if (end > to)
        {
            Clip tail = c;
            if (c.start < from) tail.id = newId();
            tail.offset += to - c.start;
            tail.start = to;
            tail.length = end - to;
            keep.push_back (tail);
        }
    }
    lane.clips = std::move (keep);
}

void SessionCapture::begin (double beat)
{
    events.clear();
    startBeat = beat;
    active = true;
}

void SessionCapture::notice (const Notice& n)
{
    if (! active) return;
    if (n.kind == Notice::Kind::laneLaunched) events.push_back ({ n.id, n.clip, n.beat });
    if (n.kind == Notice::Kind::laneStopped) events.push_back ({ n.id, 0, n.beat });
}

void SessionCapture::finish (Document& doc, double endBeat)
{
    if (! active) return;
    active = false;
    if (events.empty()) return;
    doc.edit ("Record session into playlist",
              [&] (Project& p)
              {
                  std::map<Id, std::vector<Event>> byLane;
                  for (auto& e : events) byLane[e.lane].push_back (e);
                  const Tick end = (Tick) std::llround (endBeat * kPpq);
                  for (auto& [id, list] : byLane)
                  {
                      auto* lane = p.lane (id);
                      if (lane == nullptr) continue;
                      carve (*lane, (Tick) std::llround (list.front().beat * kPpq), std::max (end, (Tick) std::llround (list.front().beat * kPpq)), [&] { return p.newId(); });
                      for (size_t i = 0; i < list.size(); ++i)
                      {
                          const Tick from = (Tick) std::llround (list[i].beat * kPpq), to = i + 1 < list.size() ? (Tick) std::llround (list[i + 1].beat * kPpq) : end;
                          if (list[i].clip == 0 || to - from < kPpq / 16) continue;
                          const Clip* src = nullptr;
                          for (auto& s : lane->slots)
                              if (s && s->id == list[i].clip) src = &*s;
                          if (src == nullptr) continue;
                          Clip c = *src;
                          c.id = p.newId();
                          c.start = from;
                          if (c.type == ClipType::audio && c.loopLength == 0) c.loopLength = c.length;
                          c.length = to - from;
                          lane->clips.push_back (std::move (c));
                      }
                  }
              });
    events.clear();
}

// ================================================================ played notes -> pattern
void NoteCapture::begin (Id p, double len, double q)
{
    notes.clear();
    pattern = p;
    length = len;
    quantise = q;
}

void NoteCapture::notice (const Notice& n)
{
    if (pattern == 0) return;
    if (n.kind == Notice::Kind::noteOn && notes.size() < 50000) notes.push_back ({ n.id, n.a, n.beat, n.value, false, 0 });
    if (n.kind == Notice::Kind::noteOff)
        for (auto it = notes.rbegin(); it != notes.rend(); ++it)
            if (! it->done && it->channel == n.id && it->key == n.a)
            {
                double len = n.beat - it->beat;
                if (len <= 0) len += length;      // the pattern went round while the key was down
                it->length = len;
                it->done = true;
                break;
            }
}

void NoteCapture::finish (Document& doc, double endBeat)
{
    if (pattern == 0) return;
    const Id id = pattern;
    pattern = 0;
    if (notes.empty()) return;
    doc.edit ("Record notes",
              [&] (Project& p)
              {
                  auto* pat = p.editPattern (id);
                  if (pat == nullptr) return;
                  for (auto& n : notes)
                  {
                      double at = std::fmod (std::max (0.0, n.beat), length), len = n.done ? n.length : std::max (0.05, endBeat - n.beat);
                      if (quantise > 0) at = std::fmod (std::round (at / quantise) * quantise, length);
                      pat->notes[n.channel].push_back ({ (Tick) std::llround (at * kPpq), std::max<Tick> (30, (Tick) std::llround (std::min (len, length) * kPpq)), n.key,
                                                         juce::jlimit (0.01f, 1.0f, n.velocity) });
                  }
                  for (auto& [ch, list] : pat->notes) sortNotes (list);
              });
    notes.clear();
}
}
