// Offline export, audio recording, and turning a session performance into an arrangement.
#pragma once
#include "Core/Document.h"
#include "Engine/Engine.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <set>
#include <thread>

namespace lb
{
struct ExportOptions
{
    enum class Format
    {
        wav16,
        wav24,
        wav32f,
        flac24,
        mp3,
        m4a
    };
    Format format = Format::wav24;
    juce::File file;
    bool stems = false;      // one file per mixer track beside the mix
    double fromBeat = 0, toBeat = 0;
    double tailSeconds = 4;
    bool mix = true;             // the whole song in one file
    std::set<Id> only;           // stems of these tracks; empty: of all
    bool normalise = false;      // the loudest point at -1 dB; stems by the same amount, so that they still add up
    double fileRate = 0;         // 0: as the engine runs
    const char* extension() const { return format == Format::flac24 ? ".flac" : format == Format::mp3 ? ".mp3" : format == Format::m4a ? ".m4a" : ".wav"; }
};

// Renders song time [from, to) plus a tail. Latency is trimmed, so the first frame is the first beat.
// The audio device must be stopped. progress returns false to cancel.
juce::AudioBuffer<float> renderOffline (Engine&, double fromBeat, double toBeat, double tailSeconds, int block, const std::function<bool (float)>& progress = {},
                                        TrackTap* = nullptr, juce::int64* endFrame = nullptr);      // endFrame: where exactly "to" is
juce::Result writeAudio (const juce::AudioBuffer<float>&, double rate, const juce::File&, ExportOptions::Format);
juce::Result exportSong (Engine&, const Project&, const ExportOptions&, const std::function<bool (float)>& progress);

// Writes the sound card's input to disk while the song plays.
class Recorder final : public InputSink
{
public:
    Recorder() = default;
    ~Recorder() override;
    juce::Result start (const juce::File& wav, double rate, int channels);
    struct Take
    {
        juce::File file;
        double startBeat = 0;
        juce::int64 frames = 0;
        bool dropped = false;
    };
    Take finish();
    bool isOpen() const { return open; }
    juce::int64 framesSoFar() const { return count.load(); }
    void push (const float* const* in, int channels, int n, double beat) override;

private:
    // JUCE's threaded writer takes a lock to wake its thread, so the ring and the polling are done here
    void run();
    void drain();
    std::unique_ptr<juce::AudioFormatWriter> file_;
    std::vector<float> ring;      // interleaved
    juce::AbstractFifo fifo { 16 };
    std::thread thread;
    std::atomic<bool> open { false }, quit { false };
    std::atomic<int> busy { 0 };
    std::atomic<double> first { -1 };
    std::atomic<juce::int64> count { 0 };
    std::atomic<bool> overflow { false };
    int channelCount = 0;
    juce::File file;
};
// Collects launches while session recording is on and writes them into the playlist.
class SessionCapture
{
public:
    void begin (double beat);
    void notice (const Notice&);
    void finish (Document&, double endBeat);
    bool isActive() const { return active; }

private:
    struct Event
    {
        Id lane, clip;
        double beat;
    };
    std::vector<Event> events;
    bool active = false;
    double startBeat = 0;
};

// Collects played notes and adds them to a pattern.
class NoteCapture
{
public:
    void begin (Id pattern, double patternLength, double quantise);
    void notice (const Notice&);
    void finish (Document&, double endBeat);
    bool isActive() const { return pattern != 0; }

private:
    struct Open
    {
        Id channel;
        int key;
        double beat;
        float velocity;
        bool done;
        double length;
    };
    std::vector<Open> notes;
    Id pattern = 0;
    double length = 4, quantise = 0;
};

void carve (Lane&, Tick from, Tick to, const std::function<Id()>& newId);      // cut a hole in a playlist lane
}
