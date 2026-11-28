#include "App/AiChat.h"
#include "App/Secrets.h"
#include <future>

namespace lb
{
using juce::var;
namespace
{
var obj (std::initializer_list<std::pair<const char*, var>> kv)
{
    auto* o = new juce::DynamicObject();
    for (auto& [k, v] : kv)
        if (! v.isVoid()) o->setProperty (k, v);
    return var (o);
}
const char* const kRules =
    "You are the Copilot inside Loopblade, a digital audio workstation with an FL-style channel rack and playlist and an Ableton-style session and "
    "mixer. You change the song only through your tools. Tracks are addressed by the track_index that get_project_info lists. Times are in beats: "
    "beat 0 is the start of bar 1, and a bar of 4/4 is 4 beats. Pitches are MIDI numbers: 60 is middle C, and a bassline usually sits between 28 "
    "and 52. Make musical choices that fit the song's tempo and key. Everything you change while answering one message is one step for the person "
    "to undo, so finish the whole job they asked for. If a tool answers with an error, read it and try another way, or say what stopped you.\n";
const char* const kJustDoIt = "Mode: Just do it. Make the change with the tools, then answer in one short line saying what you did.\n";
const char* const kTeachMe =
    "Mode: Teach me. Take turns with the person. Do at most one small step with the tools, explain in plain words what you did and why, then tell "
    "them the next step and let them do it themselves in Loopblade. When they say they did it, look with your read tools, say what they did well "
    "or what to fix, and go on.\n";
}

AiChat::AiChat (Studio& s, AiHub& h) : juce::Thread ("Loopblade Copilot"), studio (s), hub (h) {}

AiChat::~AiChat()
{
    *alive = false;
    stopAsking();
    stopThread (5000);
}

const std::vector<std::pair<juce::String, juce::String>>& AiChat::quickActions()
{
    static const std::vector<std::pair<juce::String, juce::String>> a {
        { "Suggest chords for this clip",
          "Suggest chords that fit the selected pattern and the song's key, and put them on a new track as a four-bar clip I can try. Say which chords they are." },
        { "Make a drum pattern in this style", "Make a drum pattern that fits this song's style and tempo, as a four-bar clip on a new drum track." },
        { "Why is my mix muddy?", "Look at the mixer and the effects and tell me why my mix may sound muddy, and what you would change. Do not change anything yet." },
        { "Organize and color my tracks", "Name and colour my tracks so that similar ones share a colour: drums, bass, chords, leads, vocals, effects." },
        { "Set up sidechain from kick", "Set up a sidechain so that the bass, and anything else low, ducks under the kick." },
    };
    return a;
}

AiChat::Backend AiChat::backend() const
{
    return studio.settings.getIntValue ("aiBackend", 0) == 1 ? Backend::local : Backend::claude;
}
void AiChat::setBackend (Backend b)
{
    studio.settings.setValue ("aiBackend", (int) b);
}
AiChat::Mode AiChat::mode() const
{
    return studio.settings.getIntValue ("aiMode", 0) == 1 ? Mode::teachMe : Mode::justDoIt;
}
void AiChat::setMode (Mode m)
{
    studio.settings.setValue ("aiMode", (int) m);
}

void AiChat::post (std::function<void()> f)
{
    juce::MessageManager::callAsync ([a = alive, f = std::move (f)] {
        if (*a) f();
    });
}

void AiChat::say (Line::Who who, const juce::String& text)
{
    post ([this, who, text] {
        lines.push_back ({ who, text });
        if (onChange) onChange();
    });
}

void AiChat::setStatus (const juce::String& text)
{
    post ([this, text] {
        statusText = text;
        if (onChange) onChange();
    });
}

void AiChat::clear()
{
    if (isBusy()) return;
    lines.clear();
    claudeHistory.clear();
    localHistory.clear();
    statusText = {};
    if (onChange) onChange();
}

void AiChat::stopAsking()
{
    signalThreadShouldExit();
    std::lock_guard<std::mutex> l (streamLock);
    if (active != nullptr) active->cancel();
}

void AiChat::send (const juce::String& text)
{
    if (text.trim().isEmpty() || isBusy()) return;
    // everything the request needs, taken here, on the message thread
    ask = {};
    ask.backend = backend();
    if (ask.backend != historyOf)
    {
        // another AI: it starts afresh
        claudeHistory.clear();
        localHistory.clear();
        historyOf = ask.backend;
    }
    ask.system = juce::String (kRules) + (mode() == Mode::teachMe ? kTeachMe : kJustDoIt) + "\nWhere things stand now:\n" + hub.context();
    ask.cpuLimit = (float) juce::jlimit (0.3, 1.0, studio.settings.getDoubleValue ("aiCpuLimit", 0.75));
    juce::Array<var> claudeTools, localTools;
    for (auto& t : hub.tools())
    {
        claudeTools.add (obj ({ { "name", t.name }, { "description", t.description }, { "input_schema", t.schema } }));
        localTools.add (obj ({ { "type", "function" }, { "function", obj ({ { "name", t.name }, { "description", t.description }, { "parameters", t.schema } }) } }));
    }
    ask.claudeTools = claudeTools;
    ask.localTools = localTools;
    if (ask.backend == Backend::claude)
    {
        ask.key = keyOverride.isNotEmpty() ? keyOverride : secrets::read (secrets::kAnthropicKey);
        ask.model = studio.settings.getValue ("aiModel", kDefaultModel);
        ask.url = studio.settings.getValue ("aiClaudeUrl", "https://api.anthropic.com").trimCharactersAtEnd ("/") + "/v1/messages";
        if (ask.key.isEmpty())
        {
            lines.push_back ({ Line::Who::you, text });
            lines.push_back ({ Line::Who::note, "There is no Claude API key yet: put one in Settings > AI (it is kept in Windows Credential Manager), or choose a "
                                                "model on this computer." });
            if (onChange) onChange();
            return;
        }
        claudeHistory.add (obj ({ { "role", "user" }, { "content", text } }));
    }
    else
    {
        ask.model = studio.settings.getValue ("aiLocalModel");
        ask.url = studio.settings.getValue ("aiLocalUrl", "http://localhost:1234/v1").trimCharactersAtEnd ("/");
        localHistory.add (obj ({ { "role", "user" }, { "content", text } }));
    }
    ask.request = hub.newRequest ("Copilot", text, mode() == Mode::teachMe);
    lines.push_back ({ Line::Who::you, text });
    statusText = "Thinking...";
    if (onChange) onChange();
    startThread();
}

AiChat::Http AiChat::request (const juce::String& url, const juce::String& headers, const juce::String& body, bool isPost)
{
    Http r;
    juce::URL u (url);
    if (isPost) u = u.withPOSTData (body);
    juce::WebInputStream s (u, isPost);
    s.withExtraHeaders (headers).withConnectionTimeout (240000).withNumRedirectsToFollow (0);
    {
        std::lock_guard<std::mutex> l (streamLock);
        if (threadShouldExit()) return r;
        active = &s;
    }
    const bool ok = s.connect (nullptr);
    r.status = s.getStatusCode();
    r.headers = s.getResponseHeaders();
    if (ok)
        r.body = s.readEntireStreamAsString();
    else
        r.error = "Could not reach " + u.getDomain() + (threadShouldExit() ? juce::String() : ": is it running, and is this computer online?");
    std::lock_guard<std::mutex> l (streamLock);
    active = nullptr;
    return r;
}

std::vector<std::pair<juce::var, bool>> AiChat::runTools (const std::vector<std::tuple<juce::String, juce::String, juce::var>>& calls)
{
    std::vector<std::pair<var, bool>> out;
    for (auto& [id, name, input] : calls)
    {
        if (threadShouldExit())
        {
            out.push_back ({ obj ({ { "error", "Stopped by the person before it ran" } }), true });
            continue;
        }
        // on the message thread, as a click would be; the person may be asked first
        auto result = std::make_shared<std::promise<std::pair<var, bool>>>();
        auto got = result->get_future();
        post ([this, result, n = name, in = input, r = ask.request] { hub.call (r, n, in, [result] (const var& v, bool e) { result->set_value ({ v, e }); }); });
        bool waited = true;
        while (got.wait_for (std::chrono::milliseconds (100)) != std::future_status::ready)
            if (threadShouldExit())
            {
                waited = false;
                break;
            }
        const auto [value, error] = waited ? got.get() : std::pair<var, bool> { obj ({ { "error", "Stopped by the person" } }), true };
        say (Line::Who::did, AiHub::describe (name, input) + (error ? "  (" + value["error"].toString() + ")" : juce::String()));
        out.push_back ({ value, error });
    }
    return out;
}

// One round with Claude: the conversation so far, its answer, and the tools it asked for, done.
bool AiChat::roundClaude (bool& more)
{
    more = false;
    const auto body = obj ({ { "model", ask.model },
                             { "max_tokens", 16000 },
                             { "system", ask.system },
                             { "tools", ask.claudeTools },
                             { "messages", claudeHistory },
                             { "output_config", obj ({ { "effort", "medium" } }) },
                             // when Claude declines on safety grounds, the API tries the request on another model by itself
                             { "fallbacks", "default" } });
    const juce::String headers = "Content-Type: application/json\r\nx-api-key: " + ask.key + "\r\nanthropic-version: 2026-10-21\r\nanthropic-beta: server-side-fallback-2026-07-01\r\n";
    Http r;
    for (int attempt = 0;; ++attempt)
    {
        r = request (ask.url, headers, juce::JSON::toString (body, true), true);
        if (threadShouldExit()) return false;
        // too busy, or overloaded: wait as it says, a few times
        const bool again = r.status == 429 || r.status == 529 || (r.status >= 500 && r.status < 600);
        if (! again || attempt >= 3) break;
        const int wait = juce::jlimit (1, 30, r.headers.getValue ("retry-after", "").getIntValue() > 0 ? r.headers.getValue ("retry-after", "").getIntValue() : 2 << attempt);
        setStatus ("Claude is busy: trying again in " + juce::String (wait) + " s");
        for (int i = 0; i < wait * 10 && ! threadShouldExit(); ++i) juce::Thread::sleep (100);
    }
    if (r.error.isNotEmpty())
    {
        say (Line::Who::note, r.error);
        return false;
    }
    const auto answer = juce::JSON::parse (r.body);
    if (r.status != 200)
    {
        auto why = answer["error"]["message"].toString();
        if (r.status == 401) why = "Claude did not accept the API key. Check it in Settings > AI";
        say (Line::Who::note, "Claude: " + (why.isNotEmpty() ? why : "error " + juce::String (r.status)));
        return false;
    }
    const auto content = answer["content"];
    const auto stop = answer["stop_reason"].toString();
    // kept as it came, thinking and all: the next request must carry it unchanged
    claudeHistory.add (obj ({ { "role", "assistant" }, { "content", content } }));
    std::vector<std::tuple<juce::String, juce::String, var>> calls;
    for (int i = 0; content.isArray() && i < content.size(); ++i)
    {
        const auto& b = content[i];
        if (b["type"] == "text" && b["text"].toString().trim().isNotEmpty()) say (Line::Who::ai, b["text"].toString().trim());
        if (b["type"] == "tool_use") calls.push_back ({ b["id"].toString(), b["name"].toString(), b["input"] });
    }
    if (stop == "refusal")
    {
        say (Line::Who::note, "Claude declined this request.");
        return false;
    }
    if (stop == "pause_turn")
    {
        more = true;      // it goes on from where it paused
        return true;
    }
    if (calls.empty() || stop == "max_tokens")
    {
        if (stop == "max_tokens") say (Line::Who::note, "The answer was cut off before it finished.");
        // a tool asked for but never run still needs an answer, or the next message is refused
        if (! calls.empty())
        {
            juce::Array<var> skipped;
            for (auto& [id, n, in] : calls) skipped.add (obj ({ { "type", "tool_result" }, { "tool_use_id", id }, { "content", "Not run: the answer was cut off" }, { "is_error", true } }));
            claudeHistory.add (obj ({ { "role", "user" }, { "content", skipped } }));
        }
        return true;
    }
    const auto results = runTools (calls);
    juce::Array<var> blocks;      // every result in one message
    for (size_t i = 0; i < calls.size(); ++i)
        blocks.add (obj ({ { "type", "tool_result" },
                           { "tool_use_id", std::get<0> (calls[i]) },
                           { "content", juce::JSON::toString (results[i].first, true) },
                           { "is_error", results[i].second ? var (true) : var() } }));
    claudeHistory.add (obj ({ { "role", "user" }, { "content", blocks } }));
    more = ! threadShouldExit();
    return true;
}

// One round with a model on this computer, in the OpenAI style that LM Studio speaks.
bool AiChat::roundLocal (bool& more)
{
    more = false;
    if (ask.model.isEmpty())
    {
        // the model that is loaded
        const auto r = request (ask.url + "/models", {}, {}, false);
        const auto models = juce::JSON::parse (r.body)["data"];
        if (models.isArray() && models.size() > 0) ask.model = models[0]["id"].toString();
        if (ask.model.isEmpty())
        {
            say (Line::Who::note, "No model answered at " + ask.url + ". Start LM Studio's server with a model loaded, or set its address in Settings > AI.");
            return false;
        }
    }
    juce::Array<var> messages { obj ({ { "role", "system" }, { "content", ask.system } }) };
    messages.addArray (localHistory);
    const auto body = obj ({ { "model", ask.model }, { "messages", messages }, { "tools", ask.localTools }, { "tool_choice", "auto" } });
    const auto r = request (ask.url + "/chat/completions", "Content-Type: application/json\r\n", juce::JSON::toString (body, true), true);
    if (threadShouldExit()) return false;
    if (r.error.isNotEmpty() || r.status != 200)
    {
        say (Line::Who::note, r.error.isNotEmpty() ? r.error : "The local model answered with error " + juce::String (r.status) + ": " + r.body.substring (0, 200));
        return false;
    }
    const auto message = juce::JSON::parse (r.body)["choices"][0]["message"];
    if (! message.isObject())
    {
        say (Line::Who::note, "The local model's answer could not be read.");
        return false;
    }
    localHistory.add (message);
    if (const auto t = message["content"].toString().trim(); t.isNotEmpty()) say (Line::Who::ai, t);
    std::vector<std::tuple<juce::String, juce::String, var>> calls;
    const auto toolCalls = message["tool_calls"];
    for (int i = 0; toolCalls.isArray() && i < toolCalls.size(); ++i)
    {
        const auto f = toolCalls[i]["function"];
        auto args = f["arguments"].isString() ? juce::JSON::parse (f["arguments"].toString()) : f["arguments"];
        calls.push_back ({ toolCalls[i]["id"].toString(), f["name"].toString(), args });
    }
    if (calls.empty()) return true;
    const auto results = runTools (calls);
    for (size_t i = 0; i < calls.size(); ++i)
        localHistory.add (obj ({ { "role", "tool" }, { "tool_call_id", std::get<0> (calls[i]) }, { "content", juce::JSON::toString (results[i].first, true) } }));
    more = ! threadShouldExit();
    return true;
}

void AiChat::run()
{
    for (int round = 0; round < 16 && ! threadShouldExit(); ++round)
    {
        // Low-CPU mode: nothing is asked while the audio is busy
        for (;;)
        {
            const float load = cpuOverride ? cpuOverride() : studio.engine.getCpu();
            if (load <= ask.cpuLimit || threadShouldExit()) break;
            setStatus ("Waiting: the audio is busy (CPU " + juce::String (juce::roundToInt (load * 100)) + "%)");
            juce::Thread::sleep (250);
        }
        if (threadShouldExit()) break;
        setStatus (round == 0 ? "Thinking..." : "Working...");
        bool more = false;
        const bool ok = ask.backend == Backend::claude ? roundClaude (more) : roundLocal (more);
        if (! ok || ! more) break;
    }
    if (threadShouldExit()) say (Line::Who::note, "Stopped.");
    setStatus ({});
}
}
