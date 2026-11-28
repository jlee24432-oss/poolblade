// Long audio, read from disk a page at a time ahead of where it is needed. The audio thread only looks at pages that are
// already there and leaves notes about which it will want; one background thread does all the reading.
#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace lb
{
// Reads whole frames at the engine's rate, always stereo. Only ever used by one thread.
struct PageSource
{
    virtual ~PageSource() = default;
    virtual bool read (juce::int64 frame, int n, float* l, float* r) = 0;
};

class Streamer;

class Stream
{
public:
    static constexpr int kPageBits = 14, kPage = 1 << kPageBits;
    struct Page
    {
        float d[2][kPage];
    };
    Stream (std::shared_ptr<Streamer>, std::unique_ptr<PageSource>, int frames);
    ~Stream();
    int length() const { return frames; }

    // ---- audio thread
    float at (int ch, int k) const
    {
        if (k < 0 || k >= frames) return 0;
        const auto* p = pages[(size_t) (k >> kPageBits)].load (std::memory_order_acquire);
        return p != nullptr ? p->d[ch][k & (kPage - 1)] : 0.0f;
    }
    bool ready (juce::int64 from, juce::int64 to) const;      // asks for what is missing
    void want (juce::int64 from, juce::int64 to) const;
    // ---- rendering a file: there is time to wait
    bool waitFor (juce::int64 from, juce::int64 to, int ms) const;
    int loadedPages() const { return loaded; }

private:
    friend class Streamer;
    void ask (int page) const;
    const std::shared_ptr<Streamer> streamer;
    std::unique_ptr<PageSource> source;
    const int frames;
    std::vector<std::atomic<Page*>> pages;
    mutable std::vector<std::atomic<juce::uint32>> stamps;      // when last wanted
    mutable std::atomic<juce::uint32> notes[64] {};             // page + 1
    std::vector<int> have;                                      // streaming thread
    std::atomic<int> loaded { 0 };
};

class Streamer
{
public:
    Streamer();
    ~Streamer();
    void add (Stream*);
    void remove (Stream*);                       // waits until it is not being read
    void setHinter (std::function<void()>);      // called on the streaming thread, to ask ahead; null when it returns
    juce::uint32 now() const { return clock.load (std::memory_order_relaxed); }
    int pagesInUse() const { return inUse; }
    std::atomic<int> slowDown { 0 };      // tests: milliseconds added to every page
    static constexpr juce::uint32 kKeepMs = 4000;

private:
    void run();
    Stream::Page* takePage();
    std::mutex lock;      // never taken by the audio thread
    std::vector<Stream*> streams;
    std::function<void()> hinter;
    std::mutex hintLock;
    // pages are handed round but never given back while this lives, so a late look at one is never at freed memory
    std::vector<std::unique_ptr<Stream::Page>> all;
    std::vector<Stream::Page*> spare;
    std::atomic<juce::uint32> clock { 10000 };
    std::atomic<int> inUse { 0 };
    std::atomic<bool> quit { false };
    std::thread thread;
};
}
