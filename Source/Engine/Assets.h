// Audio files in memory at the engine's rate, shared by clips and samplers.
#pragma once
#include "Engine/Stream.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <set>

namespace lb
{
struct AudioAsset
{
    juce::String file;
    juce::AudioBuffer<float> audio;      // always two channels; empty when it is streamed
    std::unique_ptr<Stream> stream;      // long files stay on disk
    int length() const { return stream ? stream->length() : audio.getNumSamples(); }
    float get (int ch, int k) const
    {
        if (stream) return stream->at (ch, k);
        return k >= 0 && k < audio.getNumSamples() ? audio.getReadPointer (ch)[k] : 0.0f;
    }
    double rate = 48000;
    double fileRate = 48000;
    double bpm = 0;                // a guess; 0 when nothing convincing was found
    std::vector<float> peaks;      // lowest and highest of every kPeakSize frames
    static constexpr int kPeakSize = 256, kCoarse = 64;
    std::vector<float> coarse;      // the same for every kCoarse of those, for looking at hours at once
    std::vector<int> onsets;      // frames where something is struck
    double seconds() const { return length() / rate; }
    void finishPeaks();
};
using AssetPtr = std::shared_ptr<const AudioAsset>;

// Stereo, windowed sinc, no latency. ratio is input rate over output rate.
juce::AudioBuffer<float> resampleAudio (const juce::AudioBuffer<float>&, double ratio, int outFrames);

class AssetPool
{
public:
    AssetPool();
    ~AssetPool();
    void setRate (double);
    double getRate() const { return rate; }

    // Message thread. Returns at once; loads in the background and calls onLoaded when something has arrived.
    // whole: entirely in memory, however long, for instruments that jump about in it
    AssetPtr find (const juce::String& file, bool whole = false);
    AssetPtr loadNow (const juce::String& file, bool whole = false);      // blocks: tests, export
    AssetPtr loadStart (const juce::String& file, double seconds);        // blocks, but not for long: for listening and guessing
    struct Facts
    {
        double seconds = 0, bpm = 0;
    };
    Facts facts (const juce::String& file);      // quick, however long the file
    bool isLong (const juce::File&);
    bool failed (const juce::String& file) const { return bad.contains (file); }
    bool isLoading() const { return pending > 0; }
    void dropUnused();
    void forget (const juce::String& file);

    std::function<void()> onLoaded;
    juce::AudioFormatManager& formats() { return manager; }
    juce::String wildcard() const;

    static AssetPtr decode (juce::AudioFormatManager&, const juce::File&, double rate, juce::int64 most = kMaxFrames);
    static AssetPtr decodeLong (juce::AudioFormatManager&, const juce::File&, double rate, const juce::File& cache, std::shared_ptr<Streamer>, const std::atomic<bool>& stop);
    void setCacheFolder (const juce::File&);
    std::shared_ptr<Streamer> streamer = std::make_shared<Streamer>();
    double streamOver = 30;      // seconds: longer files are streamed
    std::atomic<bool> stopping { false };
    static std::vector<int> findOnsets (const juce::AudioBuffer<float>&, double rate);
    static double guessBpm (const juce::AudioBuffer<float>&, double rate);
    static constexpr juce::int64 kMaxFrames = 48000LL * 60 * 30;         // in memory
    static constexpr juce::int64 kMaxStreamed = 48000LL * 3600 * 5;      // positions have to stay exact

private:
    juce::AudioFormatManager manager;
    juce::ThreadPool threads { 2 };
    juce::File cacheFolder;
    std::map<juce::String, AssetPtr> assets;
    std::set<juce::String> loading, bad;
    std::atomic<int> pending { 0 };
    double rate = 48000;
    int generation = 0;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};
}
