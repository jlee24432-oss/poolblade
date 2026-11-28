#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Sampler.h"
#include "SongAnalysis.h"
#include "StemNet.h"

// Loads a song in the background: decode, analyse, split into stems, find samples. Results are cached on disk.
struct LoadedSong
{
    juce::File folder;
    juce::String name;
    double seconds = 0;
    bool separated = false;
    song::Info info;
    song::Candidates candidates;
    std::array<std::vector<float>, song::kParts> peaks;      // level outline per part, for the display

    juce::File partFile (int part) const;
    double beatTime (double beat) const;
    std::shared_ptr<const smp::Clip> makeClip (const song::Sample&) const;
};

class SongLibrary : private juce::Thread
{
public:
    enum Stage
    {
        idle,
        decoding,
        analysing,
        separating,
        finding,
        finished,
        failed
    };

    SongLibrary();
    ~SongLibrary() override;

    void load (const juce::File& audioFile);          // any file Windows can decode
    void reopen (const juce::File& cacheFolder);      // a song analysed earlier
    void cancel();
    bool busy() const { return isThreadRunning(); }
    std::shared_ptr<const LoadedSong> takeResult();      // once, after finishing

    std::atomic<int> stage { idle };
    std::atomic<float> progress { 0 };
    juce::String message() const;

    static juce::File cacheRoot();
    static juce::File modelFile();
    static bool canSeparate();
    static constexpr int kPeakColumns = 1200;

private:
    void run() override;
    void process (const juce::File&);
    std::shared_ptr<LoadedSong> readCache (const juce::File& folder);
    bool decode (const juce::File&, song::Stereo&, juce::String& error);
    static bool writePart (const juce::File&, const song::Stereo&);
    static bool readPart (const juce::File&, song::Stereo&);
    static std::vector<float> outline (const song::Stereo&);
    void fail (const juce::String&);
    void say (Stage, const juce::String&);

    juce::File request;
    bool requestIsCache = false;
    std::atomic<bool> stopFlag { false };
    mutable juce::CriticalSection lock;
    juce::String text;
    std::shared_ptr<const LoadedSong> result;
    StemNet net;
};
