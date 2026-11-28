#include "Engine/Assets.h"
#include "Core/SampleIndex.h"
#include "Engine/MediaEncoder.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace lb
{
namespace
{
juce::String keyFor (const juce::String& file, bool whole)
{
    return whole ? "whole|" + file : file;
}
}

namespace
{
// WAV with 64-bit numbers, which the usual reader does not know.
struct DoubleWav final : juce::AudioFormatReader
{
    DoubleWav (juce::InputStream* s, double rate, unsigned int channels, juce::int64 at, juce::int64 frames) : juce::AudioFormatReader (s, "WAV"), start (at)
    {
        sampleRate = rate;
        numChannels = channels;
        lengthInSamples = frames;
        bitsPerSample = 32;
        usesFloatingPointData = true;
    }
    bool readSamples (int* const* dest, int dests, int offset, juce::int64 from, int n) override
    {
        clearSamplesBeyondAvailableLength (dest, dests, offset, from, n, lengthInSamples);
        if (n <= 0) return true;
        std::vector<double> b ((size_t) n * numChannels, 0.0);
        input->setPosition (start + from * (juce::int64) numChannels * 8);
        input->read (b.data(), (int) (b.size() * 8));
        for (int c = 0; c < dests; ++c)
            if (dest[c] != nullptr)
                for (int i = 0; i < n; ++i) reinterpret_cast<float*> (dest[c])[offset + i] = c < (int) numChannels ? (float) b[(size_t) i * numChannels + (size_t) c] : 0.0f;
        return true;
    }
    const juce::int64 start;
};

std::unique_ptr<juce::AudioFormatReader> doubleWav (const juce::File& f)
{
    auto in = std::make_unique<juce::FileInputStream> (f);
    if (! in->openedOk()) return {};
    char id[4];
    const auto is = [&] (const char* what) { return in->read (id, 4) == 4 && std::memcmp (id, what, 4) == 0; };
    if (! is ("RIFF")) return {};
    in->readInt();
    if (! is ("WAVE")) return {};
    int channels = 0, rate = 0, bits = 0, format = 0;
    while (in->getPosition() + 8 <= in->getTotalLength())
    {
        if (in->read (id, 4) != 4) return {};
        const juce::int64 size = (juce::uint32) in->readInt(), at = in->getPosition();
        if (std::memcmp (id, "fmt ", 4) == 0)
        {
            format = in->readShort();
            channels = in->readShort();
            rate = in->readInt();
            in->readInt();
            in->readShort();
            bits = in->readShort();
        }
        if (std::memcmp (id, "data", 4) == 0)
        {
            if (format != 3 || bits != 64 || channels < 1 || channels > 32 || rate < 1000 || rate > 1000000) return {};
            const auto frames = std::min (size, in->getTotalLength() - at) / (8 * channels);
            return std::make_unique<DoubleWav> (in.release(), rate, (unsigned int) channels, at, frames);
        }
        in->setPosition (at + size + (size & 1));
    }
    return {};
}

std::unique_ptr<juce::AudioFormatReader> readerFor (juce::AudioFormatManager& m, const juce::File& file)
{
    const auto f = reachable (file);
    if (std::unique_ptr<juce::AudioFormatReader> r (m.createReaderFor (f)); r) return r;
    return f.hasFileExtension ("wav") ? doubleWav (f) : nullptr;
}
}
AssetPool::AssetPool()
{
    manager.registerBasicFormats();
    cacheFolder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("LoopbladeCache");
}

juce::String AssetPool::wildcard() const
{
    return manager.getWildcardForAllFormats() + ";*.m4a;*.aac;*.mp4";
}

AssetPool::~AssetPool()
{
    stopping = true;
    alive.reset();
    threads.removeAllJobs (true, 10000);
}

void AssetPool::setRate (double r)
{
    if (r == rate) return;
    rate = r;
    ++generation;
    assets.clear();
    loading.clear();
    bad.clear();
}

void AssetPool::forget (const juce::String& f)
{
    assets.erase (f);
    assets.erase (keyFor (f, true));
    bad.erase (f);
}

namespace
{
double bessel (double x)
{
    double sum = 1, term = 1;
    for (int k = 1; k < 30; ++k)
    {
        term *= (x / (2 * k)) * (x / (2 * k));
        sum += term;
    }
    return sum;
}

// Windowed sinc, read from a finely sampled table. No latency: sample 0 stays sample 0.
class Resampler
{
public:
    explicit Resampler (double ratio_) : ratio (ratio_)
    {
        constexpr int kSide = 24;
        const double cut = std::min (1.0, 1 / ratio) * 0.97, reach = kSide / std::min (1.0, 1 / ratio);
        side = (int) std::ceil (reach);
        table.assign ((size_t) (side + 1) * kSteps + 2, 0.0f);
        for (size_t i = 0; i < table.size(); ++i)
        {
            const double x = (double) i / kSteps, u = x / reach;
            if (u >= 1) break;
            const double s = x < 1e-9 ? cut : std::sin (juce::MathConstants<double>::pi * cut * x) / (juce::MathConstants<double>::pi * x);
            table[i] = (float) (s * bessel (9 * std::sqrt (1 - u * u)) / bessel (9));
        }
    }
    int getSide() const { return side; }
    // in holds total frames of the file from base on, or at least those that count for this output frame
    void one (juce::int64 outFrame, const float* inL, const float* inR, juce::int64 base, juce::int64 total, float& l, float& r) const
    {
        const double at = (double) outFrame * ratio;
        const auto k0 = std::max<juce::int64> (0, (juce::int64) std::floor (at) - side + 1), k1 = std::min (total - 1, (juce::int64) std::floor (at) + side);
        l = r = 0;
        for (auto k = k0; k <= k1; ++k)
        {
            const double p = std::abs (at - (double) k) * kSteps;
            const auto q = (size_t) p;
            const float f = (float) (p - (double) q), w = table[q] + f * (table[q + 1] - table[q]);
            l += w * inL[k - base];
            r += w * inR[k - base];
        }
    }

private:
    static constexpr int kSteps = 512;
    const double ratio;
    int side = 0;
    std::vector<float> table;
};

// Finds where something is struck, a piece at a time.
class OnsetFinder
{
public:
    static constexpr int kHop = 128;
    explicit OnsetFinder (double rate) : apart ((int) (rate * 0.04 / kHop)), last (-apart) {}
    // frames: a whole number of hops, following on from the last call
    void add (const float* left, const float* right, int frames)
    {
        std::vector<float> l (before[0], before[0] + kHop), r (before[1], before[1] + kHop);
        l.insert (l.end(), left, left + frames);
        r.insert (r.end(), right, right + frames);
        for (int h = 0; h < frames / kHop; ++h, ++i)
        {
            // differences stress the high end, where attacks live
            const float *a = l.data() + (h + 1) * kHop, *b = r.data() + (h + 1) * kHop;
            float e = 0, top = 0;
            for (int k = 1; k < kHop; ++k)
            {
                const float d = a[k] + b[k] - a[k - 1] - b[k - 1];
                e += d * d;
                top = std::max (top, std::abs (a[k] + b[k]));
            }
            e = std::sqrt (e / kHop);
            if (e > 2.5f * recent && e > 0.003f && i - last >= apart)
            {
                int at = i * kHop;
                for (int k = i > 0 ? -kHop : 0; k < kHop; ++k)
                    if (std::abs (a[k] + b[k]) > 0.3f * top)
                    {
                        at = i * kHop + k;
                        break;
                    }
                found.push_back (std::max (0, at - 64));
                last = i;
            }
            recent = std::max (e, recent * 0.93f + 1e-6f);
        }
        if (frames >= kHop)
        {
            memcpy (before[0], left + frames - kHop, sizeof (before[0]));
            memcpy (before[1], right + frames - kHop, sizeof (before[1]));
        }
    }
    std::vector<int> found;

private:
    const int apart;
    int i = 0, last;
    float recent = 1e-5f;      // a slowly falling memory of the loudest difference
    float before[2][kHop] {};
};
}

juce::AudioBuffer<float> resampleAudio (const juce::AudioBuffer<float>& in, double ratio, int frames)
{
    const Resampler r (ratio);
    juce::AudioBuffer<float> out (2, frames);
    for (int i = 0; i < frames; ++i) r.one (i, in.getReadPointer (0), in.getReadPointer (1), 0, in.getNumSamples(), out.getWritePointer (0)[i], out.getWritePointer (1)[i]);
    return out;
}

void AudioAsset::finishPeaks()
{
    coarse.clear();
    const size_t step = kCoarse * 2;
    for (size_t i = 0; i < peaks.size(); i += step)
    {
        float lo = 0, hi = 0;
        for (size_t k = i; k < std::min (peaks.size(), i + step); k += 2)
        {
            lo = std::min (lo, peaks[k]);
            hi = std::max (hi, peaks[k + 1]);
        }
        coarse.push_back (lo);
        coarse.push_back (hi);
    }
}
AssetPtr AssetPool::decode (juce::AudioFormatManager& manager, const juce::File& file, double rate, juce::int64 most)
{
    juce::AudioBuffer<float> raw;
    double fileRate = 0;
    if (auto reader = readerFor (manager, file); reader)
    {
        if (reader->lengthInSamples <= 0 || reader->numChannels < 1 || ! (reader->sampleRate >= 1000 && reader->sampleRate <= 1000000)) return {};
        const int frames = (int) std::min<juce::int64> (reader->lengthInSamples, most);
        raw.setSize (2, frames);
        raw.clear();
        if (! reader->read (&raw, 0, frames, 0, true, true)) return {};
        if (reader->numChannels == 1) raw.copyFrom (1, 0, raw, 0, 0, frames);
        fileRate = reader->sampleRate;
    }
    else if (file.hasFileExtension ("m4a;aac;mp4;wma;3gp"))
        raw = decodeMedia (file, fileRate, most);
    const int n = raw.getNumSamples();
    if (n == 0) return {};
    for (int c = 0; c < 2; ++c)
    {
        auto* d = raw.getWritePointer (c);
        for (int i = 0; i < n; ++i)
            if (! std::isfinite (d[i])) d[i] = 0;
    }
    auto a = std::make_shared<AudioAsset>();
    a->file = file.getFullPathName();
    a->rate = rate;
    a->fileRate = fileRate;
    if (fileRate == rate)
        a->audio = std::move (raw);
    else
    {
        const double ratio = fileRate / rate;
        const int out = (int) std::ceil (n / ratio);
        a->audio = resampleAudio (raw, ratio, out);
    }
    const int frames = a->audio.getNumSamples();
    a->peaks.reserve ((size_t) (frames / AudioAsset::kPeakSize + 1) * 2);
    for (int i = 0; i < frames; i += AudioAsset::kPeakSize)
    {
        const auto range = a->audio.findMinMax (0, i, std::min (AudioAsset::kPeakSize, frames - i));
        a->peaks.push_back (range.getStart());
        a->peaks.push_back (range.getEnd());
    }
    a->finishPeaks();
    a->onsets = findOnsets (a->audio, rate);
    a->bpm = guessBpm (a->audio, rate);
    return a;
}

std::vector<int> AssetPool::findOnsets (const juce::AudioBuffer<float>& b, double rate)
{
    OnsetFinder f (rate);
    f.add (b.getReadPointer (0), b.getReadPointer (1), b.getNumSamples() / OnsetFinder::kHop * OnsetFinder::kHop);
    return f.found;
}

// ================================================================ long files
namespace
{
constexpr int kIndexMagic = 0x4c425833;

juce::uint64 fingerprint (const juce::File& f, double rate)
{
    return (juce::uint64) (f.getFullPathName().toLowerCase() + "|" + juce::String (f.getSize()) + "|" + juce::String (f.getLastModificationTime().toMilliseconds()) + "|" +
                           juce::String (rate))
        .hashCode64();
}

// Straight from a file that is already as the engine wants it.
struct FileSource final : PageSource
{
    std::unique_ptr<juce::AudioFormatReader> reader;
    bool read (juce::int64 frame, int n, float* l, float* r) override
    {
        float* out[] = { l, r };
        juce::AudioBuffer<float> b (out, 2, n);
        if (! reader->read (&b, 0, n, frame, true, true)) return false;
        if (reader->numChannels == 1) memcpy (r, l, sizeof (float) * (size_t) n);
        return true;
    }
};

// From the converted copy: 32-bit float, left and right by turns.
struct CacheSource final : PageSource
{
    explicit CacheSource (const juce::File& f) : in (f) {}
    juce::FileInputStream in;
    std::vector<float> both;
    bool read (juce::int64 frame, int n, float* l, float* r) override
    {
        both.resize ((size_t) n * 2);
        const int bytes = n * 8;
        if (! in.openedOk() || ! in.setPosition (frame * 8) || in.read (both.data(), bytes) != bytes) return false;
        for (int i = 0; i < n; ++i)
        {
            l[i] = both[(size_t) i * 2];
            r[i] = both[(size_t) i * 2 + 1];
        }
        return true;
    }
};

bool loadIndex (const juce::File& f, AudioAsset& a, juce::int64& frames)
{
    juce::FileInputStream in (f);
    if (! in.openedOk() || in.readInt() != kIndexMagic) return false;
    frames = in.readInt64();
    a.fileRate = in.readDouble();
    a.bpm = in.readDouble();
    const int np = in.readInt(), no = in.readInt();
    if (frames <= 0 || frames > AssetPool::kMaxStreamed || np < 0 || no < 0 || in.getTotalLength() != 36 + (juce::int64) np * 4 + (juce::int64) no * 4) return false;
    a.peaks.resize ((size_t) np);
    a.onsets.resize ((size_t) no);
    return in.read (a.peaks.data(), np * 4) == np * 4 && in.read (a.onsets.data(), no * 4) == no * 4;
}

void saveIndex (const juce::File& f, const AudioAsset& a, juce::int64 frames)
{
    juce::MemoryOutputStream out;
    out.writeInt (kIndexMagic);
    out.writeInt64 (frames);
    out.writeDouble (a.fileRate);
    out.writeDouble (a.bpm);
    out.writeInt ((int) a.peaks.size());
    out.writeInt ((int) a.onsets.size());
    out.write (a.peaks.data(), a.peaks.size() * 4);
    out.write (a.onsets.data(), a.onsets.size() * 4);
    f.replaceWithData (out.getData(), out.getDataSize());
}
}

void AssetPool::setCacheFolder (const juce::File& f)
{
    cacheFolder = f;
    f.createDirectory();
    // what nobody has used for a month, and more than 20 GB, goes
    auto files = f.findChildFiles (juce::File::findFiles, false, "*.lbcache");
    std::sort (files.begin(), files.end(), [] (auto& a, auto& b) { return a.getLastAccessTime() > b.getLastAccessTime(); });
    juce::int64 total = 0;
    for (auto& x : files)
    {
        total += x.getSize();
        if (total > (20LL << 30) || (juce::Time::getCurrentTime() - x.getLastAccessTime()).inDays() > 30)
        {
            x.withFileExtension ("lbindex").deleteFile();
            x.deleteFile();
        }
    }
    for (auto& x : f.findChildFiles (juce::File::findFiles, false, "*.part")) x.deleteFile();
}

// Goes through the file once to look at it, and to convert it when it is not already as the engine wants it.
AssetPtr AssetPool::decodeLong (juce::AudioFormatManager& manager, const juce::File& file, double rate, const juce::File& cache, std::shared_ptr<Streamer> streamer,
                                const std::atomic<bool>& stop)
{
    auto a = std::make_shared<AudioAsset>();
    a->file = file.getFullPathName();
    a->rate = rate;
    cache.createDirectory();
    const auto name = juce::String::toHexString ((juce::int64) fingerprint (file, rate));
    const auto index = cache.getChildFile (name + ".lbindex"), copy = cache.getChildFile (name + ".lbcache");
    auto reader = readerFor (manager, file);
    juce::AudioBuffer<float> media;      // what only Windows can read comes whole
    double fileRate = 0;
    if (reader)
    {
        if (reader->lengthInSamples <= 0 || reader->numChannels < 1 || ! (reader->sampleRate >= 1000 && reader->sampleRate <= 1000000)) return {};
        fileRate = reader->sampleRate;
    }
    const bool direct = reader && fileRate == rate && file.hasFileExtension ("wav;aif;aiff;bwf");
    juce::int64 frames = 0;
    const bool known = loadIndex (index, *a, frames) && (direct || copy.getSize() == frames * 8);
    if (! known)
    {
        if (! reader)
        {
            media = decodeMedia (file, fileRate, kMaxFrames);
            if (media.getNumSamples() == 0) return {};
        }
        const juce::int64 total = reader ? std::min (reader->lengthInSamples, (juce::int64) ((double) kMaxStreamed * std::min (1.0, fileRate / rate))) : media.getNumSamples();
        const double ratio = fileRate / rate;
        frames = fileRate == rate ? total : (juce::int64) std::ceil ((double) total / ratio);
        a->fileRate = fileRate;
        a->peaks.clear();
        std::unique_ptr<juce::FileOutputStream> out;
        const auto part = cache.getChildFile (name + ".part");
        if (! direct)
        {
            if (cache.getBytesFreeOnVolume() < frames * 8 + (2LL << 30)) return {};      // never fills the disk
            part.deleteFile();
            out = std::make_unique<juce::FileOutputStream> (part);
            if (! out->openedOk()) return {};
        }
        const Resampler convert (ratio);
        OnsetFinder onsets (rate);
        juce::int64 heldFrom = 0, heldTo = 0;
        juce::AudioBuffer<float> in (2, 1), held (2, 1), piece (2, Stream::kPage), start (2, (int) std::min<juce::int64> (frames, (juce::int64) (rate * 60)));
        std::vector<float> both ((size_t) Stream::kPage * 2);
        for (juce::int64 at = 0; at < frames; at += Stream::kPage)
        {
            if (stop) return {};
            const int n = (int) std::min<juce::int64> (Stream::kPage, frames - at);
            // the stretch of the file this piece is made of
            const auto from = fileRate == rate ? at : std::max<juce::int64> (0, (juce::int64) std::floor ((double) at * ratio) - convert.getSide() - 1);
            const auto to = std::min (total, fileRate == rate ? at + n : (juce::int64) std::floor ((double) (at + n) * ratio) + convert.getSide() + 2);
            const int m = (int) std::max<juce::int64> (1, to - from);
            in.setSize (2, m, false, false, true);
            if (reader)
            {
                const int kept = from >= heldFrom && from < heldTo ? (int) std::min<juce::int64> (heldTo - from, m) : 0;
                for (int c = 0; c < 2 && kept > 0; ++c) in.copyFrom (c, 0, held, c, (int) (from - heldFrom), kept);
                if (m > kept)
                {
                    if (! reader->read (&in, kept, m - kept, from + kept, true, true)) return {};
                    if (reader->numChannels == 1) in.copyFrom (1, kept, in, 0, kept, m - kept);
                }
                held.makeCopyOf (in, true);
                heldFrom = from;
                heldTo = from + m;
            }
            else
                for (int c = 0; c < 2; ++c) in.copyFrom (c, 0, media, c, (int) from, std::min (m, media.getNumSamples() - (int) from));
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < m; ++i)
                    if (! std::isfinite (in.getSample (c, i))) in.setSample (c, i, 0);
            piece.clear();
            auto *l = piece.getWritePointer (0), *r = piece.getWritePointer (1);
            if (fileRate == rate)
                for (int c = 0; c < 2; ++c) piece.copyFrom (c, 0, in, c, 0, n);
            else
                for (int i = 0; i < n; ++i) convert.one (at + i, in.getReadPointer (0), in.getReadPointer (1), from, total, l[i], r[i]);
            for (int i = 0; i < n; i += AudioAsset::kPeakSize)
            {
                const auto range = piece.findMinMax (0, i, std::min (AudioAsset::kPeakSize, n - i));
                a->peaks.push_back (range.getStart());
                a->peaks.push_back (range.getEnd());
            }
            onsets.add (l, r, n / OnsetFinder::kHop * OnsetFinder::kHop);
            if (at < start.getNumSamples())
                for (int c = 0; c < 2; ++c) start.copyFrom (c, (int) at, piece, c, 0, (int) std::min<juce::int64> (n, start.getNumSamples() - at));
            if (out)
            {
                for (int i = 0; i < n; ++i)
                {
                    both[(size_t) i * 2] = l[i];
                    both[(size_t) i * 2 + 1] = r[i];
                }
                if (! out->write (both.data(), (size_t) n * 8)) return {};
            }
        }
        a->onsets = std::move (onsets.found);
        a->bpm = guessBpm (start, rate);
        if (out)
        {
            out->flush();
            out.reset();
            copy.deleteFile();
            if (! part.moveFileTo (copy)) return {};
        }
        saveIndex (index, *a, frames);
    }
    else
        a->fileRate = fileRate > 0 ? fileRate : a->fileRate;
    a->finishPeaks();
    std::unique_ptr<PageSource> source;
    if (direct)
    {
        auto s = std::make_unique<FileSource>();
        s->reader = std::move (reader);
        source = std::move (s);
    }
    else
    {
        copy.setLastAccessTime (juce::Time::getCurrentTime());
        source = std::make_unique<CacheSource> (copy);
    }
    a->stream = std::make_unique<Stream> (std::move (streamer), std::move (source), (int) frames);
    return a;
}

bool AssetPool::isLong (const juce::File& f)
{
    if (auto r = readerFor (manager, f); r) return r->sampleRate > 0 && (double) r->lengthInSamples / r->sampleRate > streamOver;
    // others can only be told by their size: about a minute of the highest quality
    return f.hasFileExtension ("m4a;aac;mp4;wma;3gp") && f.getSize() > 2500000;
}

AssetPtr AssetPool::loadStart (const juce::String& file, double seconds)
{
    if (! juce::File::isAbsolutePath (file)) return {};
    if (auto it = assets.find (file); it != assets.end() && ! it->second->stream) return it->second;
    return decode (manager, juce::File (file), rate, (juce::int64) (seconds * 48000));
}

AssetPool::Facts AssetPool::facts (const juce::String& file)
{
    Facts f;
    if (! juce::File::isAbsolutePath (file)) return f;
    if (auto it = assets.find (file); it != assets.end()) return { it->second->seconds(), it->second->bpm };
    const juce::File x (file);
    if (! isLong (x))
    {
        if (auto a = loadNow (file)) f = { a->seconds(), a->bpm };
        return f;
    }
    if (auto r = readerFor (manager, x); r)
    {
        f.seconds = std::min ((double) r->lengthInSamples / r->sampleRate, (double) kMaxStreamed / rate);
        if (auto a = loadStart (file, 60)) f.bpm = a->bpm;
        return f;
    }
    if (auto a = loadNow (file)) f = { a->seconds(), a->bpm };
    return f;
}
// Onset strength autocorrelation, with a nudge towards loops that fill a whole number of bars.
double AssetPool::guessBpm (const juce::AudioBuffer<float>& b, double rate)
{
    const int hop = (int) (rate / 200), n = std::min (b.getNumSamples(), (int) (rate * 60)) / std::max (1, hop);
    if (n < 200) return 0;
    std::vector<float> env ((size_t) n, 0.0f);
    float last = 0;
    for (int i = 0; i < n; ++i)
    {
        const float e = std::log1p (100 * b.getRMSLevel (0, i * hop, hop));
        env[(size_t) i] = std::max (0.0f, e - last);
        last = e;
    }
    const float mean = std::accumulate (env.begin(), env.end(), 0.0f) / (float) n;
    for (auto& e : env) e -= mean;
    const double seconds = b.getNumSamples() / rate;
    auto corr = [&] (double lag)
    {
        double s = 0;
        const int l = (int) lag;
        const double f = lag - l;
        for (int i = 0; i + l + 1 < n; ++i) s += env[(size_t) i] * (env[(size_t) i + (size_t) l] * (1 - f) + env[(size_t) i + (size_t) l + 1] * f);
        return s / std::max (1, n - l);
    };
    double best = 0, bestScore = 0;
    const double zero = corr (0);
    if (zero <= 1e-9) return 0;
    for (double bpm = 70; bpm < 180; bpm += 0.25)
    {
        const double lag = 60.0 / bpm * 200;
        double s = corr (lag) + 0.5 * corr (lag * 2) + 0.5 * corr (lag / 2) + (lag * 4 < n / 2 ? 0.5 * corr (lag * 4) : 0.0);
        s *= std::exp (-0.5 * std::pow (std::log2 (bpm / 125) / 0.7, 2));
        const double beats = seconds * bpm / 60, bars = beats / 4;
        if (seconds < 40 && std::abs (bars - std::round (bars)) * 240 / bpm < 0.02 && bars > 0.5) s *= 1.3;
        if (s > bestScore)
        {
            bestScore = s;
            best = bpm;
        }
    }
    if (bestScore < zero * 0.15) return 0;
    // a loop of a whole number of bars tells the tempo exactly
    const double bars = seconds * best / 240;
    if (seconds < 40 && bars > 0.5 && std::abs (bars - std::round (bars)) < 0.04 * bars)
    {
        const double exact = std::round (bars) * 240 / seconds;
        if (std::abs (exact - best) < 2.0) best = exact;
    }
    return best;
}

AssetPtr AssetPool::find (const juce::String& file, bool whole)
{
    if (! juce::File::isAbsolutePath (file)) return {};
    const auto key = keyFor (file, whole);
    if (auto it = assets.find (key); it != assets.end()) return it->second;
    if (whole)      // a short file is the same thing
        if (auto it = assets.find (file); it != assets.end() && ! it->second->stream) return it->second;
    if (loading.contains (key) || bad.contains (file)) return {};
    loading.insert (key);
    ++pending;
    threads.addJob (
        [this, file, key, whole, r = rate, g = generation, cache = cacheFolder, weak = std::weak_ptr<bool> (alive)]
        {
            const juce::File f (file);
            AssetPtr asset;
            if (! whole && isLong (f)) asset = decodeLong (manager, f, r, cache, streamer, stopping);
            if (! asset && ! stopping) asset = decode (manager, f, r);
            juce::MessageManager::callAsync (
                [this, file, key, g, asset, weak]
                {
                    if (weak.expired()) return;
                    --pending;
                    if (g != generation) return;
                    loading.erase (key);
                    if (asset)
                        assets[key] = asset;
                    else
                        bad.insert (file);
                    if (onLoaded) onLoaded();
                });
        });
    return {};
}

AssetPtr AssetPool::loadNow (const juce::String& file, bool whole)
{
    if (file.isEmpty()) return {};
    const auto key = keyFor (file, whole);
    if (auto it = assets.find (key); it != assets.end()) return it->second;
    AssetPtr a;
    if (juce::File::isAbsolutePath (file))
    {
        const juce::File f (file);
        if (! whole && isLong (f)) a = decodeLong (manager, f, rate, cacheFolder, streamer, stopping);
        if (! a) a = decode (manager, f, rate);
    }
    if (a)
        assets[key] = a;
    else
        bad.insert (file);
    return a;
}
void AssetPool::dropUnused()
{
    std::erase_if (assets, [] (auto& x) { return x.second.use_count() == 1; });
}
}
