// A few threads that help the audio thread for the length of one block. The audio thread never sleeps waiting for them:
// it takes jobs too, and only spins for the ones already being finished.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

namespace lb
{
class Workers
{
public:
    Workers();
    ~Workers();
    Workers (const Workers&) = delete;
    Workers& operator= (const Workers&) = delete;

    static int mostHelpers();                           // what suits this computer
    void setHelpers (int n) { helpers.store (n); }      // any thread; 0 = the audio thread alone
    int getHelpers() const { return helpers.load(); }

    // ---- audio thread
    void beginBlock();
    void endBlock();
    // Calls f (i) once for every i in 0..n-1, on any thread, and returns when all are done.
    template <typename F>
    void run (int n, F& f)
    {
        runJobs (n, [] (void* c, int i) { (*static_cast<F*> (c)) (i); }, &f);
    }

    // Tests watch what the helpers do through this.
    static inline std::atomic<void (*) (bool entering)> watch { nullptr };

private:
    using Fn = void (*) (void*, int);
    void runJobs (int n, Fn, void* context);
    bool takeJob();
    void threadMain();

    // epoch (32 bits), how many jobs (16), the next one (16): taken with one compare-and-swap, so a late
    // helper can never mistake a new set of jobs for an old one
    std::atomic<std::uint64_t> ticket { 0 };
    std::atomic<int> done { 0 };
    std::atomic<Fn> fn { nullptr };
    std::atomic<void*> context { nullptr };
    std::atomic<bool> active { false }, quit { false };
    std::atomic<int> helpers { 0 };
    std::uint32_t epoch = 0;
    void* semaphore = nullptr;
    std::vector<std::thread> threads;
};
}
