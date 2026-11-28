#include "App/McpServer.h"
#include <chrono>
#include <future>

namespace lb
{
using juce::var;
namespace
{
var obj (std::initializer_list<std::pair<const char*, var>> kv)
{
    auto* o = new juce::DynamicObject();
    for (auto& [k, v] : kv) o->setProperty (k, v);
    return var (o);
}
var reply (const var& id, const var& result)
{
    return obj ({ { "jsonrpc", "2.0" }, { "id", id }, { "result", result } });
}
var failure (const var& id, int code, const juce::String& message)
{
    return obj ({ { "jsonrpc", "2.0" }, { "id", id }, { "error", obj ({ { "code", code }, { "message", message } }) } });
}
// a page in a browser must not reach it: only programs on this computer, which send no origin or a local one
bool localOrigin (const juce::String& origin)
{
    if (origin.isEmpty()) return true;
    for (auto* ok : { "http://localhost", "https://localhost", "http://127.0.0.1", "https://127.0.0.1", "http://[::1]", "https://[::1]" })
        if (origin == ok || origin.startsWith (juce::String (ok) + ":")) return true;
    return false;
}
// and a name that only this computer answers to (a web page's own name pointed here is not one)
bool localHost (const juce::String& host)
{
    return host.isEmpty() || host.startsWith ("127.0.0.1") || host.startsWith ("localhost") || host.startsWith ("[::1]");
}
const char* const kInstructions =
    "Loopblade is a digital audio workstation. Call get_project_info first: it lists every track by the track_index the other tools use. "
    "Times are in beats (beat 0 is the start of bar 1; a bar of 4/4 is 4 beats); pitches are MIDI numbers (60 is middle C). "
    "The changes of one run of calls are one step to undo for the person, labelled \"AI: ...\". The person may have to allow each change.";
}

McpServer::McpServer (AiHub& h) : juce::Thread ("Loopblade MCP"), hub (h) {}

McpServer::~McpServer()
{
    stop();
}

juce::StringArray McpServer::versions()
{
    return { "2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05" };
}

bool McpServer::isAlive (const std::shared_ptr<Shared>& s)
{
    std::lock_guard<std::mutex> l (s->lock);
    return s->alive;
}

juce::String McpServer::start (int port)
{
    stop();
    if (port < 1024 || port > 65535) return "The MCP server needs a port from 1024 to 65535";
    if (! listener.createListener (port, "127.0.0.1")) return "Port " + juce::String (port) + " is in use by another program";
    listening = port;
    shared = std::make_shared<Shared>();
    startThread();
    return {};
}

void McpServer::stop()
{
    signalThreadShouldExit();
    listener.close();
    stopThread (3000);
    {
        std::lock_guard<std::mutex> l (shared->lock);
        shared->alive = false;      // connections end, and whatever waits for the window stops waiting
    }
    std::vector<Worker> w;
    {
        std::lock_guard<std::mutex> l (lock);
        w.swap (workers);
    }
    for (auto& x : w)
        if (x.thread.joinable()) x.thread.join();
    listening = 0;
}

void McpServer::run()
{
    while (! threadShouldExit())
    {
        std::shared_ptr<juce::StreamingSocket> c (listener.waitForNextConnection());
        if (c == nullptr || threadShouldExit()) break;
        std::lock_guard<std::mutex> l (lock);
        // the connections that have ended are let go
        for (auto it = workers.begin(); it != workers.end();)
            if (it->finished->load())
            {
                it->thread.join();
                it = workers.erase (it);
            }
            else
                ++it;
        if (open.load() >= 8)
        {
            const juce::String busy = "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            c->write (busy.toRawUTF8(), (int) busy.getNumBytesAsUTF8());
            continue;
        }
        ++open;
        auto finished = std::make_shared<std::atomic<bool>> (false);
        workers.push_back ({ std::thread (
                                 [this, c, s = shared, finished]
                                 {
                                     serve (c, s);
                                     --open;
                                     *finished = true;
                                 }),
                             finished });
    }
}

// HTTP/1.1, as little of it as MCP needs: POST a JSON-RPC message, get its answer; DELETE ends a session; keep-alive.
void McpServer::serve (std::shared_ptr<juce::StreamingSocket> sock, std::shared_ptr<Shared> s)
{
    std::string data;
    double idleSince = juce::Time::getMillisecondCounterHiRes();
    const auto send = [&] (int code, const char* reason, const juce::String& extra, const juce::String& body)
    {
        juce::String h;
        h << "HTTP/1.1 " << code << " " << reason << "\r\n";
        if (body.isNotEmpty()) h << "Content-Type: application/json\r\n";
        h << "Content-Length: " << (int) body.getNumBytesAsUTF8() << "\r\n" << extra << "\r\n";
        const auto all = h + body;
        sock->write (all.toRawUTF8(), (int) all.getNumBytesAsUTF8());
    };
    while (isAlive (s))
    {
        // a whole request: its head, then as much body as it says
        size_t headEnd = data.find ("\r\n\r\n");
        while (headEnd == std::string::npos)
        {
            if (! isAlive (s) || data.size() > (1 << 16)) return;
            const int ready = sock->waitUntilReady (true, 250);
            if (ready < 0) return;
            if (ready == 0)
            {
                if (juce::Time::getMillisecondCounterHiRes() - idleSince > 120000) return;      // a quiet connection is closed
                continue;
            }
            char buf[8192];
            const int n = sock->read (buf, sizeof (buf), false);
            if (n <= 0) return;
            data.append (buf, (size_t) n);
            headEnd = data.find ("\r\n\r\n");
        }
        const auto head = juce::StringArray::fromLines (juce::String::fromUTF8 (data.data(), (int) headEnd));
        const auto words = juce::StringArray::fromTokens (head[0], " ", "");
        const auto method = words[0], path = words[1].upToFirstOccurrenceOf ("?", false, false);
        std::map<juce::String, juce::String> headers;
        for (int i = 1; i < head.size(); ++i)
            headers[head[i].upToFirstOccurrenceOf (":", false, false).trim().toLowerCase()] = head[i].fromFirstOccurrenceOf (":", false, false).trim();
        const size_t length = (size_t) juce::jlimit (0, 8 << 20, headers["content-length"].getIntValue());
        while (data.size() < headEnd + 4 + length)
        {
            if (! isAlive (s)) return;
            const int ready = sock->waitUntilReady (true, 250);
            if (ready < 0) return;
            if (ready == 0) continue;
            char buf[8192];
            const int n = sock->read (buf, sizeof (buf), false);
            if (n <= 0) return;
            data.append (buf, (size_t) n);
        }
        const auto body = juce::String::fromUTF8 (data.data() + headEnd + 4, (int) length);
        data.erase (0, headEnd + 4 + length);
        idleSince = juce::Time::getMillisecondCounterHiRes();
        const bool close = headers["connection"].equalsIgnoreCase ("close");
        const juce::String keep = close ? "Connection: close\r\n" : "";
        if (! localOrigin (headers["origin"]) || ! localHost (headers["host"]))
        {
            send (403, "Forbidden", keep, R"({"error":"Only programs on this computer may use Loopblade's MCP server"})");
            if (close) return;
            continue;
        }
        if (path != "/mcp" && path != "/")
            send (404, "Not Found", keep, {});
        else if (method == "DELETE")
        {
            {
                std::lock_guard<std::mutex> l (lock);
                clients.erase (headers["mcp-session-id"]);
            }
            send (200, "OK", keep, {});
        }
        else if (method != "POST")
            send (405, "Method Not Allowed", "Allow: POST, DELETE\r\n" + keep, {});      // no stream of its own to listen to
        else
        {
            const auto message = juce::JSON::parse (body);
            if (message.isVoid() && body.trim().isNotEmpty())
                send (400, "Bad Request", keep, juce::JSON::toString (failure ({}, -32700, "Parse error"), true));
            else
            {
                // a session begins with initialize: it gets a name of its own
                auto session = headers["mcp-session-id"];
                juce::String extra = keep;
                if (message.isObject() && message["method"].toString() == "initialize")
                {
                    session = juce::Uuid().toString();
                    extra << "Mcp-Session-Id: " << session << "\r\n";
                }
                if (session.isEmpty()) session = "default";
                const auto out = answer (message, session);
                if (out.isVoid())
                    send (202, "Accepted", extra, {});
                else
                    send (200, "OK", extra, juce::JSON::toString (out, true));
            }
        }
        if (close) return;
    }
}

juce::var McpServer::answer (const juce::var& message, const juce::String& session)
{
    if (auto* list = message.getArray())
    {
        // a batch, from clients of the protocol's first versions
        juce::Array<var> out;
        for (auto& m : *list)
            if (const auto r = answerOne (m, session, shared); ! r.isVoid()) out.add (r);
        return out.isEmpty() ? var() : var (out);
    }
    return answerOne (message, session, shared);
}

juce::var McpServer::answerOne (const juce::var& m, const juce::String& session, const std::shared_ptr<Shared>& s)
{
    const auto id = m["id"];
    const auto method = m["method"].toString();
    const bool notification = ! m.hasProperty ("id");
    if (! m.isObject() || method.isEmpty()) return notification ? var() : failure (id, -32600, "Invalid request");
    if (method == "initialize")
    {
        const auto asked = m["params"]["protocolVersion"].toString();
        {
            std::lock_guard<std::mutex> l (lock);
            clients[session] = m["params"]["clientInfo"]["name"].toString().substring (0, 60);
        }
        return reply (id, obj ({ { "protocolVersion", versions().contains (asked) ? asked : versions()[0] },
                                 { "capabilities", obj ({ { "tools", obj ({ { "listChanged", false } }) } }) },
                                 { "serverInfo", obj ({ { "name", "loopblade" }, { "title", "Loopblade" }, { "version", "1.0.0" } }) },
                                 { "instructions", kInstructions } }));
    }
    if (notification) return {};      // notifications/initialized, cancelled, and the rest: nothing to answer
    if (method == "ping") return reply (id, obj ({}));
    if (method == "tools/list")
    {
        // made once, when the hub was: safe to read from here
        juce::Array<var> list;
        for (auto& t : hub.tools())
            list.add (obj ({ { "name", t.name },
                             { "description", t.description + (t.writes ? " (changes the song)" : "") },
                             { "inputSchema", t.schema },
                             { "annotations", obj ({ { "readOnlyHint", ! t.writes }, { "destructiveHint", t.name == "delete_track" } }) } }));
        return reply (id, obj ({ { "tools", list } }));
    }
    if (method == "tools/call")
    {
        const auto name = m["params"]["name"].toString();
        const auto args = m["params"]["arguments"];
        if (hub.find (name) == nullptr) return failure (id, -32602, "Unknown tool: " + name);
        juce::String client;
        {
            std::lock_guard<std::mutex> l (lock);
            client = clients[session];
        }
        auto result = std::make_shared<std::promise<std::pair<var, bool>>>();
        auto got = result->get_future();
        juce::MessageManager::callAsync (
            [this, s, result, name, args, session, client]
            {
                if (! isAlive (s)) return;
                // calls of one session close together are one request: one step to undo
                const auto now = juce::Time::getMillisecondCounter();
                auto& r = requests[session];
                if (r == nullptr || now - lastCall[session] > 20000) r = hub.newRequest ("MCP" + (client.isEmpty() ? juce::String() : ": " + client), AiHub::describe (name, args));
                lastCall[session] = now;
                // the step to undo is called after the first change, not after what was looked at first
                if (const auto* t = hub.find (name); t != nullptr && t->writes && r->writes == 0) r->label = "AI: " + AiHub::describe (name, args).substring (0, 70);
                hub.call (r, name, args, [result] (const var& v, bool error) { result->set_value ({ v, error }); });
            });
        // the person may be asked first: up to three minutes
        for (int waited = 0; got.wait_for (std::chrono::milliseconds (100)) != std::future_status::ready; ++waited)
            if (! isAlive (s) || waited > 1800)
                return reply (id, obj ({ { "content", juce::Array<var> { obj ({ { "type", "text" }, { "text", "Loopblade did not answer in time; nothing more was done" } }) } },
                                         { "isError", true } }));
        const auto [value, error] = got.get();
        ++done;
        auto content = obj ({ { "content", juce::Array<var> { obj ({ { "type", "text" }, { "text", juce::JSON::toString (value, true) } }) } }, { "isError", error } });
        if (value.isObject()) content.getDynamicObject()->setProperty ("structuredContent", value);
        return reply (id, content);
    }
    return failure (id, -32601, "Method not found: " + method);
}
}
