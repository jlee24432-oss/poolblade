// Lets LivePilot work on this song: the same commands it sends to Live, answered by Loopblade. Only this computer can reach it.
#pragma once
#include "App/Studio.h"

namespace lb
{
class LivePilotBridge final : private juce::Thread
{
public:
    static constexpr int kPort = 9879;      // Live's own is 9878
    explicit LivePilotBridge (Studio&);
    ~LivePilotBridge() override;
    juce::String start (int port = kPort);      // an error, or empty
    void stop();
    bool isOn() const { return isThreadRunning(); }
    int clients() const { return connected; }
    int answered() const { return done; }
    juce::var handle (const juce::var& command);      // message thread; the whole answer

private:
    void run() override;
    struct Client;
    juce::var call (const juce::String& type, const juce::var& params);
    Studio& studio;
    juce::StreamingSocket listener;
    juce::String token = juce::Uuid().toString();
    std::atomic<int> connected { 0 }, done { 0 };
    std::vector<std::unique_ptr<Client>> crew;
    struct Shared
    {
        std::mutex lock;
        LivePilotBridge* owner = nullptr;      // null once it has gone
    };
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
};
}
