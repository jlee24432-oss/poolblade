// The Copilot's conversation: what the person typed, and what the AI answered and did. The AI is Claude (Anthropic's API,
// its key kept in Windows Credential Manager) or a model on this computer (LM Studio, or anything with an OpenAI-style
// endpoint), fully offline. It changes the song only through AiHub's tools, and each message's changes are one step to
// undo. Requests wait while the audio is busy, so the AI never makes it glitch. The talking happens on a thread of its
// own; the tools run on the message thread, as clicks do.
#pragma once
#include "App/AiHub.h"
#include <mutex>

namespace lb
{
class AiChat final : private juce::Thread
{
public:
    AiChat (Studio&, AiHub&);
    ~AiChat() override;

    enum class Backend
    {
        claude,
        local
    };
    enum class Mode
    {
        justDoIt,      // the AI makes the change and says so in one line
        teachMe        // one step, explained; then it is the person's turn
    };
    struct Line
    {
        enum class Who
        {
            you,
            ai,
            did,      // a tool the AI used
            note      // from Loopblade: waiting, an error
        } who;
        juce::String text;
    };
    const std::vector<Line>& transcript() const { return lines; }
    bool isBusy() const { return isThreadRunning(); }
    juce::String status() const { return statusText; }
    void send (const juce::String& text);      // message thread
    void stopAsking();                         // the request in hand
    void clear();                              // a new conversation
    Backend backend() const;
    void setBackend (Backend);
    Mode mode() const;
    void setMode (Mode);
    std::function<void()> onChange;      // message thread
    static const std::vector<std::pair<juce::String, juce::String>>& quickActions();      // what the button says, what is asked
    // for tests: a key instead of Credential Manager's, and a CPU meter instead of the engine's
    juce::String keyOverride;
    std::function<float()> cpuOverride;
    static constexpr const char* kDefaultModel = "claude-opus-5-5";

private:
    void run() override;
    struct Http
    {
        int status = 0;
        juce::String body, error;
        juce::StringPairArray headers;
    };
    Http request (const juce::String& url, const juce::String& headers, const juce::String& body, bool post);
    bool roundClaude (bool& more);
    bool roundLocal (bool& more);
    std::vector<std::pair<juce::var, bool>> runTools (const std::vector<std::tuple<juce::String, juce::String, juce::var>>& calls);      // id, name, input
    void post (std::function<void()>);      // onto the message thread, while this lives
    void say (Line::Who, const juce::String&);
    void setStatus (const juce::String&);
    Studio& studio;
    AiHub& hub;
    std::vector<Line> lines;
    juce::String statusText;
    // what one request needs, taken on the message thread before it starts
    struct Ask
    {
        Backend backend = Backend::claude;
        juce::String system, key, model, url;
        juce::var claudeTools, localTools;
        float cpuLimit = 0.75f;
        std::shared_ptr<AiHub::Request> request;
    } ask;
    juce::Array<juce::var> claudeHistory, localHistory;      // touched by the thread only while it runs
    Backend historyOf = Backend::claude;
    std::mutex streamLock;
    juce::WebInputStream* active = nullptr;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};
}
