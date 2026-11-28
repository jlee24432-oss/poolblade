// What an AI may do in Loopblade, for both ways in: the MCP server (any AI program on this computer) and the Copilot panel.
// The tools; who may use them (read only, ask before each change, or full control); every request as one step to undo,
// labelled "AI: ..."; and a log of everything an AI did. Message thread only.
#pragma once
#include "App/Studio.h"
#include <deque>

namespace lb
{
class LivePilotBridge;

class AiHub final : public juce::ChangeBroadcaster
{
public:
    explicit AiHub (Studio&);
    ~AiHub() override;

    struct Tool
    {
        juce::String name, description;
        juce::var schema;      // JSON Schema of its arguments
        bool writes = false;
        std::function<juce::var (const juce::var&)> run;      // throws ToolError
    };
    struct ToolError
    {
        juce::String message;
    };
    const std::vector<Tool>& tools() const { return list; }
    const Tool* find (const juce::String&) const;

    enum class Permission
    {
        readOnly,
        ask,
        full
    };
    Permission permission() const;
    void setPermission (Permission);
    static const char* permissionName (Permission);

    // One request: what a person asked for in the Copilot, or a run of calls close together from an MCP client. Its changes
    // are one step to undo, called label (unless the person edits something in between).
    struct Request
    {
        juce::String source, label, key;
        bool allowAll = false;      // "Allow the rest of this request" was pressed
        bool teach = false;         // Teach me: one change, then it is the person's turn
        int writes = 0;
    };
    std::shared_ptr<Request> newRequest (const juce::String& source, const juce::String& label, bool teach = false);

    // Runs a tool for a request, asking first when the permission says so. done gets the result, or an object with an
    // error, on the message thread.
    void call (std::shared_ptr<Request>, const juce::String& tool, const juce::var& args, std::function<void (const juce::var&, bool error)> done);

    // Asking the person, set by the window: answer 0 no, 1 yes, 2 yes to the rest of this request. Without it, asking is no.
    std::function<void (const juce::String& source, const juce::String& what, std::function<void (int)> answer)> ask;

    struct Action
    {
        juce::Time at;
        juce::String source, tool, what, outcome;      // outcome: done, failed, refused, denied
        juce::String result;
    };
    const std::deque<Action>& log() const { return actions; }
    void clearLog();

    juce::String context() const;      // where things stand and what is selected, for an AI to know where it is
    static juce::String describe (const juce::String& tool, const juce::var& args);      // in words: for asking, and the log

private:
    void build();
    juce::var forward (const juce::String& type, const juce::var& params);      // a LivePilot command, or ToolError
    Id mixOfLane (int laneIndex) const;
    void note (const Request&, const juce::String& tool, const juce::var& args, const juce::String& outcome, const juce::String& result);
    Studio& studio;
    std::unique_ptr<LivePilotBridge> bridge;
    std::vector<Tool> list;
    std::deque<Action> actions;
    int requests = 0;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};
}
