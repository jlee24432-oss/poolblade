#include "Engine/Workers.h"
#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Core/Os.h"
#include "Engine/Simd.h"

namespace lb
{
int Workers::mostHelpers()
{
    return juce::jlimit (0, 5, juce::SystemStats::getNumPhysicalCpus() - 2);
}

Workers::Workers()
{
    semaphore = os::makeSemaphore (64);
    const int n = semaphore != nullptr ? mostHelpers() : 0;
    helpers = n;
    threads.reserve ((size_t) n);
    for (int i = 0; i < n; ++i) threads.emplace_back ([this] { threadMain(); });
}

Workers::~Workers()
{
    quit = true;
    if (semaphore != nullptr) os::wake (semaphore, (int) threads.size() + 1);
    for (auto& t : threads) t.join();
    if (semaphore != nullptr) os::freeSemaphore (semaphore);
}

void Workers::beginBlock()
{
    const int n = std::min (helpers.load (std::memory_order_relaxed), (int) threads.size());
    if (n <= 0) return;
    active.store (true, std::memory_order_release);
    os::wake (semaphore, n);      // wakes, and returns at once
}

void Workers::endBlock()
{
    active.store (false, std::memory_order_release);
}

bool Workers::takeJob()
{
    auto t = ticket.load (std::memory_order_acquire);
    for (;;)
    {
        const auto index = (int) (t & 0xffff), total = (int) (t >> 16 & 0xffff);
        if (index >= total) return false;
        if (! ticket.compare_exchange_weak (t, t + 1, std::memory_order_acq_rel, std::memory_order_acquire)) continue;
        fn.load (std::memory_order_acquire) (context.load (std::memory_order_acquire), index);
        done.fetch_add (1, std::memory_order_acq_rel);
        return true;
    }
}

void Workers::runJobs (int n, Fn f, void* c)
{
    if (n <= 0) return;
    if (n == 1 || ! active.load (std::memory_order_relaxed) || n > 0xffff)
    {
        for (int i = 0; i < n; ++i) f (c, i);
        return;
    }
    fn.store (f, std::memory_order_release);
    context.store (c, std::memory_order_release);
    done.store (0, std::memory_order_release);
    ticket.store ((std::uint64_t) ++epoch << 32 | (std::uint64_t) n << 16, std::memory_order_release);
    while (takeJob())
    {
    }
    while (done.load (std::memory_order_acquire) < n) _mm_pause();
    // closed, so nobody can take a job between here and the next set
    ticket.store ((std::uint64_t) epoch << 32, std::memory_order_release);
}

void Workers::threadMain()
{
    auto* const urgent = os::beginAudioWork();
    const juce::ScopedNoDenormals noDenormals;
    for (;;)
    {
        os::sleepOn (semaphore);
        if (quit) break;
        auto* w = watch.load();
        if (w != nullptr) w (true);
        while (active.load (std::memory_order_acquire))
            if (! takeJob()) _mm_pause();
        if (w != nullptr) w (false);
    }
    os::endAudioWork (urgent);
}
}
