#include "Engine/Stream.h"
#include <algorithm>

namespace lb
{
Stream::Stream (std::shared_ptr<Streamer> s, std::unique_ptr<PageSource> src, int n)
    : streamer (std::move (s)), source (std::move (src)), frames (n), pages ((size_t) (n / kPage + 1)), stamps ((size_t) (n / kPage + 1))
{
    streamer->add (this);
}

Stream::~Stream()
{
    streamer->remove (this);
}

void Stream::ask (int page) const
{
    const auto now = streamer->now();
    stamps[(size_t) page].store (now, std::memory_order_relaxed);
    if (pages[(size_t) page].load (std::memory_order_relaxed) == nullptr) notes[page & 63].store ((juce::uint32) page + 1, std::memory_order_release);
}

void Stream::want (juce::int64 from, juce::int64 to) const
{
    if (to < 0 || from >= frames) return;
    const int a = (int) (std::max<juce::int64> (0, from) >> kPageBits), b = (int) (std::min<juce::int64> (frames - 1, to) >> kPageBits);
    for (int p = a; p <= b && p - a < 64; ++p) ask (p);
}

bool Stream::ready (juce::int64 from, juce::int64 to) const
{
    if (to < 0 || from >= frames) return true;      // nothing there to wait for
    const int a = (int) (std::max<juce::int64> (0, from) >> kPageBits), b = (int) (std::min<juce::int64> (frames - 1, to) >> kPageBits);
    bool all = true;
    for (int p = a; p <= b && p - a < 64; ++p)
    {
        ask (p);
        all = all && pages[(size_t) p].load (std::memory_order_acquire) != nullptr;
    }
    return all;
}

bool Stream::waitFor (juce::int64 from, juce::int64 to, int ms) const
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (! ready (from, to))
    {
        if (juce::Time::getMillisecondCounter() > end) return false;
        juce::Thread::sleep (1);
    }
    return true;
}

Streamer::Streamer() : thread ([this] { run(); }) {}

Streamer::~Streamer()
{
    quit = true;
    thread.join();
}

void Streamer::add (Stream* s)
{
    const std::lock_guard<std::mutex> l (lock);
    streams.push_back (s);
}

void Streamer::remove (Stream* s)
{
    const std::lock_guard<std::mutex> l (lock);
    std::erase (streams, s);
    for (int p : s->have)
        if (auto* page = s->pages[(size_t) p].exchange (nullptr)) spare.push_back (page);
    inUse -= (int) s->have.size();
}

void Streamer::setHinter (std::function<void()> f)
{
    const std::lock_guard<std::mutex> l (hintLock);
    hinter = std::move (f);
}

Stream::Page* Streamer::takePage()
{
    if (spare.empty())
    {
        all.push_back (std::make_unique<Stream::Page>());
        return all.back().get();
    }
    auto* p = spare.back();
    spare.pop_back();
    return p;
}

void Streamer::run()
{
    juce::Thread::setCurrentThreadName ("Loopblade disk");
    juce::uint32 lastSweep = 0;
    while (! quit)
    {
        clock = juce::Time::getMillisecondCounter() | 1u;
        {
            const std::lock_guard<std::mutex> l (hintLock);
            if (hinter) hinter();
        }
        bool busy = false;
        {
            const std::lock_guard<std::mutex> l (lock);
            // one page for each in turn, so that none starves
            for (auto* s : streams)
            {
                juce::uint32 note = 0;
                for (auto& n : s->notes)
                    if ((note = n.exchange (0, std::memory_order_acquire)) != 0) break;
                if (note == 0) continue;
                const auto p = (size_t) (note - 1);
                if (p >= s->pages.size() || s->pages[p].load (std::memory_order_relaxed) != nullptr) continue;
                auto* page = takePage();
                const auto first = (juce::int64) p * Stream::kPage;
                const int n = (int) std::min<juce::int64> (Stream::kPage, s->frames - first);
                if (const int slow = slowDown; slow > 0) juce::Thread::sleep (slow);
                if (n <= 0 || ! s->source->read (first, n, page->d[0], page->d[1]))
                    memset (page->d, 0, sizeof (page->d));      // unplugged or damaged: silence, and it is tried again once this is dropped
                else
                {
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < n; ++i)
                            if (! std::isfinite (page->d[c][i])) page->d[c][i] = 0;
                    for (int c = 0; c < 2; ++c) std::fill (page->d[c] + n, page->d[c] + Stream::kPage, 0.0f);
                }
                s->pages[p].store (page, std::memory_order_release);
                s->have.push_back ((int) p);
                s->loaded = (int) s->have.size();
                ++inUse;
                busy = true;
            }
            if (const auto t = now(); t - lastSweep > 500)
            {
                lastSweep = t;
                for (auto* s : streams)
                {
                    std::erase_if (s->have,
                                   [&] (int p)
                                   {
                                       if (t - s->stamps[(size_t) p].load (std::memory_order_relaxed) < kKeepMs) return false;
                                       if (auto* page = s->pages[(size_t) p].exchange (nullptr, std::memory_order_acq_rel))
                                           spare.insert (spare.begin(), page);      // used again last
                                       --inUse;
                                       return true;
                                   });
                    s->loaded = (int) s->have.size();
                }
            }
        }
        if (! busy) juce::Thread::sleep (3);
    }
}
}
