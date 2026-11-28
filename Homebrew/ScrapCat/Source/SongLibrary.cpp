#include "SongLibrary.h"
using namespace juce;

namespace
{
constexpr double kRate = 44100;
constexpr int kMaxSeconds = 15 * 60, kCacheVersion = 2;
const char* const kPartIds[song::kParts] = { "drums", "bass", "other", "vocals", "song" };

// FNV-1a over the whole file: enough to tell songs apart.
String contentId (const File& f)
{
    uint64 h = 14695981039346656037ull;
    FileInputStream in (f);
    std::vector<uint8> block (1 << 16);
    for (int n = 0; in.openedOk() && (n = in.read (block.data(), (int) block.size())) > 0;)
        for (int i = 0; i < n; ++i) h = (h ^ block[(size_t) i]) * 1099511628211ull;
    return String::toHexString ((int64) h).paddedLeft ('0', 16).substring (0, 10);
}

var toJson (const LoadedSong& s)
{
    auto* o = new DynamicObject();
    o->setProperty ("version", kCacheVersion);
    o->setProperty ("name", s.name);
    o->setProperty ("seconds", s.seconds);
    o->setProperty ("separated", s.separated);
    o->setProperty ("bpm", s.info.bpm);
    o->setProperty ("steady", s.info.steady);
    o->setProperty ("key", s.info.key);
    o->setProperty ("minor", s.info.minor);
    Array<var> beats;
    for (double b : s.info.beats) beats.add (b);
    o->setProperty ("beats", beats);
    return var (o);
}
}

// ------------------------------------------------------------------ LoadedSong
File LoadedSong::partFile (int part) const
{
    return folder.getChildFile (String (kPartIds[jlimit (0, song::kParts - 1, part)]) + ".wav");
}

double LoadedSong::beatTime (double beat) const
{
    const auto& b = info.beats;
    if (b.size() < 2) return beat * 60.0 / jmax (1.0, info.bpm);
    const auto last = (double) b.size() - 1;
    if (beat >= last) return b.back() + (beat - last) * (b.back() - b[b.size() - 2]);
    if (beat <= 0) return b.front() + beat * (b[1] - b[0]);
    const auto i = (size_t) beat;
    return b[i] + (beat - (double) i) * (b[i + 1] - b[i]);
}

std::shared_ptr<const smp::Clip> LoadedSong::makeClip (const song::Sample& s) const
{
    if (s.beats < 1) return nullptr;
    WavAudioFormat wav;
    std::unique_ptr<AudioFormatReader> reader (wav.createReaderFor (partFile (s.part).createInputStream().release(), true));
    if (reader == nullptr) return nullptr;
    const auto start = (int64) std::llround (beatTime (s.beat) * reader->sampleRate), end = (int64) std::llround (beatTime (s.beat + s.beats) * reader->sampleRate);
    const int length = (int) jlimit<int64> (64, (int64) (reader->sampleRate * 40), end - start), total = length + (int) (0.6 * reader->sampleRate);
    AudioBuffer<float> b (2, total);
    b.clear();
    reader->read (&b, 0, total, jmax<int64> (0, start), true, true);
    auto clip = std::make_shared<smp::Clip>();
    clip->l.assign (b.getReadPointer (0), b.getReadPointer (0) + total);
    clip->r.assign (b.getReadPointer (1), b.getReadPointer (1) + total);
    clip->length = length;
    clip->beats = s.beats;
    clip->group = s.beats == 1 ? -1 : s.part;
    // a couple of milliseconds in and out keeps the edges clean
    const int edge = 88;
    for (int i = 0; i < edge; ++i)
    {
        const float g = (float) i / (float) edge;
        clip->l[(size_t) i] *= g;
        clip->r[(size_t) i] *= g;
    }
    return clip;
}

// ------------------------------------------------------------------ SongLibrary
SongLibrary::SongLibrary() : Thread ("SCRAPCAT song loader") {}

SongLibrary::~SongLibrary()
{
    stopFlag = true;
    stopThread (10000);
}

File SongLibrary::cacheRoot()
{
    // local app data, because Documents is often synced to the cloud and stems are large and private
#if JUCE_WINDOWS
    return File::getSpecialLocation (File::windowsLocalAppData).getChildFile ("Homebrew/ScrapCat/Songs");
#elif JUCE_MAC
    // ~/Library/Caches: this user's, on this Mac only, and not carried off to iCloud
    return File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Library/Caches/Homebrew/ScrapCat/Songs");
#else
    return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Homebrew/ScrapCat/Songs");
#endif
}
File SongLibrary::modelFile()
{
    // it ships inside the plugin bundle, so it is found whichever account or sandbox the host runs in
    const auto binary = File::getSpecialLocation (File::currentExecutableFile);
    const auto bundled = binary.getParentDirectory().getSiblingFile ("Resources/stems.bin");
    if (bundled.existsAsFile()) return bundled;
    const auto beside = binary.getSiblingFile ("stems.bin");      // the standalone app and the tests
    if (beside.existsAsFile()) return beside;
    return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Homebrew/ScrapCat/stems.bin");
}
bool SongLibrary::canSeparate()
{
    return StemNet::supported() && modelFile().existsAsFile();
}

void SongLibrary::load (const File& f)
{
    cancel();
    request = f;
    requestIsCache = false;
    stopFlag = false;
    progress = 0;
    say (decoding, "OPENING " + f.getFileName());
    startThread (Thread::Priority::low);
}

void SongLibrary::reopen (const File& folder)
{
    cancel();
    request = folder;
    requestIsCache = true;
    stopFlag = false;
    progress = 0;
    say (decoding, "REOPENING");
    startThread (Thread::Priority::low);
}

void SongLibrary::cancel()
{
    stopFlag = true;
    stopThread (10000);
    stage = idle;
}

String SongLibrary::message() const
{
    const ScopedLock sl (lock);
    return text;
}

std::shared_ptr<const LoadedSong> SongLibrary::takeResult()
{
    const ScopedLock sl (lock);
    return std::exchange (result, nullptr);
}

void SongLibrary::say (Stage s, const String& t)
{
    const ScopedLock sl (lock);
    text = t;
    stage = s;
}

void SongLibrary::fail (const String& t)
{
    say (failed, t);
}

void SongLibrary::run()
{
    if (! requestIsCache)
    {
        process (request);
        return;
    }
    if (auto s = readCache (request))
    {
        const ScopedLock sl (lock);
        result = s;
        text = s->name;
        stage = finished;
    }
    else
        fail ("THIS SET'S SONG IS NO LONGER IN " + cacheRoot().getFullPathName());
}

bool SongLibrary::decode (const File& f, song::Stereo& out, String& error)
{
    AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (f));
    if (reader == nullptr)
    {
        error = f.existsAsFile() ? "CAN'T READ THIS KIND OF FILE" : "FILE NOT FOUND";
        return false;
    }
    if (reader->lengthInSamples < reader->sampleRate * 4)
    {
        error = "TOO SHORT: LOAD A WHOLE SONG";
        return false;
    }
    const int n = (int) jmin (reader->lengthInSamples, (int64) (reader->sampleRate * kMaxSeconds));
    AudioBuffer<float> b (2, n);
    for (int pos = 0; pos < n;)
    {
        if (stopFlag) return false;
        const int m = jmin (1 << 18, n - pos);
        if (! reader->read (&b, pos, m, pos, true, true))
        {
            error = "THE FILE IS DAMAGED";
            return false;
        }
        pos += m;
        progress = 0.05f * (float) pos / (float) n;
    }
    if (reader->numChannels == 1) b.copyFrom (1, 0, b, 0, 0, n);
    const double ratio = reader->sampleRate / kRate;
    if (std::abs (ratio - 1) < 1.0e-6)
    {
        out.l.assign (b.getReadPointer (0), b.getReadPointer (0) + n);
        out.r.assign (b.getReadPointer (1), b.getReadPointer (1) + n);
    }
    else
    {
        const int m = (int) ((n - 512) / ratio);
        out.l.resize ((size_t) m);
        out.r.resize ((size_t) m);
        WindowedSincInterpolator a, c;
        a.process (ratio, b.getReadPointer (0), out.l.data(), m);
        c.process (ratio, b.getReadPointer (1), out.r.data(), m);
    }
    for (auto* v : { &out.l, &out.r })
        for (auto& x : *v)
            if (! std::isfinite (x)) x = 0;
    return true;
}

bool SongLibrary::writePart (const File& f, const song::Stereo& s)
{
    f.deleteFile();
    auto stream = f.createOutputStream();
    if (stream == nullptr) return false;
    WavAudioFormat wav;
    std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (stream.get(), kRate, 2, 16, {}, 0));
    if (w == nullptr) return false;
    (void) stream.release();      // the writer owns it now
    AudioBuffer<float> b (2, 1 << 16);
    for (int pos = 0; pos < s.size();)
    {
        const int m = jmin (b.getNumSamples(), s.size() - pos);
        for (int i = 0; i < m; ++i)
        {
            b.setSample (0, i, jlimit (-1.0f, 1.0f, s.l[(size_t) (pos + i)]));
            b.setSample (1, i, jlimit (-1.0f, 1.0f, s.r[(size_t) (pos + i)]));
        }
        if (! w->writeFromAudioSampleBuffer (b, 0, m)) return false;
        pos += m;
    }
    return true;
}

bool SongLibrary::readPart (const File& f, song::Stereo& out)
{
    WavAudioFormat wav;
    std::unique_ptr<AudioFormatReader> r (wav.createReaderFor (f.createInputStream().release(), true));
    if (r == nullptr) return false;
    AudioBuffer<float> b (2, (int) r->lengthInSamples);
    if (! r->read (&b, 0, b.getNumSamples(), 0, true, true)) return false;
    out.l.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
    out.r.assign (b.getReadPointer (1), b.getReadPointer (1) + b.getNumSamples());
    return true;
}

std::vector<float> SongLibrary::outline (const song::Stereo& s)
{
    std::vector<float> v ((size_t) kPeakColumns, 0.0f);
    if (s.size() == 0) return v;
    for (int i = 0; i < s.size(); ++i)
    {
        auto& c = v[(size_t) ((int64) i * kPeakColumns / s.size())];
        c = jmax (c, std::abs (s.l[(size_t) i]), std::abs (s.r[(size_t) i]));
    }
    return v;
}

void SongLibrary::process (const File& f)
{
    String error;
    song::Stereo parts[song::kParts];
    if (! decode (f, parts[song::mix], error))
    {
        if (error.isNotEmpty()) fail (error);
        return;
    }
    // the folder name depends on the file's contents, so a song is only ever split once
    const auto id = contentId (f);
    const auto safe = File::createLegalFileName (f.getFileNameWithoutExtension()).substring (0, 60).trim();
    const auto folder = cacheRoot().getChildFile ((safe.isEmpty() ? String ("song") : safe) + " [" + id + "]");
    if (folder.getChildFile ("info.json").existsAsFile())
        if (auto cached = readCache (folder))
            if (cached->separated || ! canSeparate())
            {
                const ScopedLock sl (lock);
                result = cached;
                text = cached->name;
                progress = 1;
                stage = finished;
                return;
            }
    if (! folder.createDirectory())
    {
        fail ("CAN'T WRITE TO " + folder.getFullPathName());
        return;
    }

    auto s = std::make_shared<LoadedSong>();
    s->folder = folder;
    s->name = f.getFileNameWithoutExtension();
    s->seconds = parts[song::mix].size() / kRate;
    say (analysing, "READING TEMPO AND KEY");
    s->info = song::analyse (parts[song::mix], kRate, &stopFlag);
    if (stopFlag) return;
    if (s->info.beats.size() < 12)
    {
        fail ("NO CLEAR BEAT FOUND IN THIS SONG");
        return;
    }
    progress = 0.08f;

    if (canSeparate())
    {
        say (separating, "SPLITTING STEMS");
        std::string why;
        if (! net.loaded() && ! net.load (modelFile().getFullPathName().toStdString(), why))
        {
            fail (String (why).toUpperCase());
            return;
        }
        std::vector<float> out[8];
        const auto& m = parts[song::mix];
        const bool ok = net.separate (m.l.data(), m.r.data(), m.size(), out, jmax (1, SystemStats::getNumPhysicalCpus() - 1),
                                      [this] (float p)
                                      {
                                          progress = 0.08f + 0.82f * p;
                                          return ! stopFlag.load();
                                      });
        if (! ok) return;
        for (int p = 0; p < 4; ++p)
        {
            parts[p].l = std::move (out[p * 2]);
            parts[p].r = std::move (out[p * 2 + 1]);
        }
        s->separated = true;
    }
    say (finding, "HUNTING FOR SAMPLES");
    progress = 0.91f;
    for (int p = 0; p < song::kParts; ++p)
    {
        if (p < 4 && ! s->separated) continue;
        if (stopFlag) return;
        if (! writePart (s->partFile (p), parts[p]))
        {
            fail ("CAN'T SAVE THE STEMS: IS THE DISK FULL?");
            return;
        }
        s->peaks[(size_t) p] = outline (parts[p]);
        progress = 0.91f + 0.015f * (float) (p + 1);
    }
    s->candidates = song::findSamples (s->info, parts, kRate, s->separated);
    folder.getChildFile ("info.json").replaceWithText (JSON::toString (toJson (*s), true));
    const ScopedLock sl (lock);
    result = s;
    text = s->name;
    progress = 1;
    stage = finished;
}

std::shared_ptr<LoadedSong> SongLibrary::readCache (const File& folder)
{
    const auto j = JSON::parse (folder.getChildFile ("info.json"));
    if (! j.isObject() || (int) j["version"] != kCacheVersion) return nullptr;
    auto s = std::make_shared<LoadedSong>();
    s->folder = folder;
    s->name = j["name"].toString();
    s->seconds = j["seconds"];
    s->separated = j["separated"];
    s->info.bpm = j["bpm"];
    s->info.steady = j["steady"];
    s->info.key = jlimit (0, 11, (int) j["key"]);
    s->info.minor = j["minor"];
    if (auto* beats = j["beats"].getArray())
        for (auto& b : *beats) s->info.beats.push_back ((double) b);
    if (s->info.beats.size() < 12 || s->info.bpm < 20) return nullptr;
    say (finding, "REOPENING " + s->name.toUpperCase());
    song::Stereo parts[song::kParts];
    for (int p = 0; p < song::kParts; ++p)
    {
        if (p < 4 && ! s->separated) continue;
        if (stopFlag || ! readPart (s->partFile (p), parts[p])) return nullptr;
        s->peaks[(size_t) p] = outline (parts[p]);
        progress = 0.2f * (float) (p + 1);
    }
    s->candidates = song::findSamples (s->info, parts, kRate, s->separated);
    return s;
}
