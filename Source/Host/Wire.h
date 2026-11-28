// Messages between two of our own processes. Never waits for a process that has ended, nor for ever for one that has not.
#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>
#include <mutex>
#include <thread>

namespace lb::remote
{
class Wire
{
public:
    static constexpr juce::uint32 kMaxMessage = 512u << 20;
    ~Wire();
    Wire() = default;
    Wire (const Wire&) = delete;
    Wire& operator= (const Wire&) = delete;

    bool listen (const juce::String& name);                                                              // one side makes it
    bool connect (const juce::String& name, void* peer);                                                 // the other joins; peer: the first one's process handle
    bool accept (void* peer, int timeoutMs);                                                             // the first one waits for the other
    void start (std::function<void (juce::MemoryBlock&&)> onMessage, std::function<void()> onLost);      // on the wire's own thread
    bool send (const juce::MemoryBlock&, int timeoutMs = 10000);                                         // any thread
    void close();                                                                                        // waits for its thread
    bool isLost() const { return lost; }

private:
    bool transfer (bool write, void* data, juce::uint32 n, void* event, juce::int64 deadline);      // deadline 0 = none
    void run();
    void* pipe = nullptr;
    void* peer = nullptr;
    void* stop = nullptr;
    void* readEvent = nullptr;
    void* writeEvent = nullptr;
    std::mutex writeLock;
    std::atomic<bool> lost { false };
    std::function<void (juce::MemoryBlock&&)> message;
    std::function<void()> lostCall;
    std::thread thread;
};
}
