// An MCP server (Model Context Protocol, over Streamable HTTP) so that AI programs on this computer (Claude Code, Claude
// Desktop, others) can read and change the song with Loopblade's tools. Off until it is turned on in Settings > AI; it
// listens on 127.0.0.1 alone, and refuses requests that come from web pages. What it may change is AiHub's permission.
//   claude mcp add --transport http loopblade http://127.0.0.1:9880/mcp
#pragma once
#include "App/AiHub.h"
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace lb
{
class McpServer final : private juce::Thread
{
public:
    static constexpr int kPort = 9880;
    explicit McpServer (AiHub&);
    ~McpServer() override;
    juce::String start (int port = kPort);      // an error, or empty
    void stop();
    bool isOn() const { return isThreadRunning(); }
    int port() const { return listening; }
    int answered() const { return done.load(); }
    static juce::StringArray versions();      // the protocol versions it speaks, newest first
    // One JSON-RPC message (or a list of them), answered, as the HTTP handler does with a body: void for notifications. Not
    // on the message thread: the tools run there, and this waits for them.
    juce::var answer (const juce::var& message, const juce::String& session);

private:
    struct Shared
    {
        std::mutex lock;
        bool alive = true;
    };
    void run() override;
    void serve (std::shared_ptr<juce::StreamingSocket>, std::shared_ptr<Shared>);
    juce::var answerOne (const juce::var& message, const juce::String& session, const std::shared_ptr<Shared>&);
    static bool isAlive (const std::shared_ptr<Shared>&);
    AiHub& hub;
    juce::StreamingSocket listener;
    int listening = 0;
    std::atomic<int> done { 0 }, open { 0 };
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
    struct Worker
    {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> finished;
    };
    std::mutex lock;
    std::vector<Worker> workers;      // guarded by lock
    std::map<juce::String, juce::String> clients;      // session -> the client's name; guarded by lock
    // message thread only: each session's request (its changes are one step to undo) and when it last called
    std::map<juce::String, std::shared_ptr<AiHub::Request>> requests;
    std::map<juce::String, juce::uint32> lastCall;
};
}
