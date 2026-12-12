// nova-mcp: a Model Context Protocol server (stdio) that lets Claude Desktop, Cowork, or any MCP client
// drive a running Nova. It holds no song state; every tool call is forwarded to the app's control server
// on 127.0.0.1:47800, which runs it through the same Command API the UI uses.
#include <juce_core/juce_core.h>
#include <iostream>

namespace
{
constexpr int port = 47800;

juce::var obj (std::initializer_list<std::pair<const char*, juce::var>> props)
{
    auto* o = new juce::DynamicObject();
    for (auto& p : props)
        o->setProperty (p.first, p.second);
    return juce::var (o);
}


// Nova may be on a different port when something else already held 47800. It writes its port to a file; if that
// is stale, probe the usual range and take the first listener that says it is Nova.
bool isNova (juce::StreamingSocket& s)
{
    const juce::String hello = "{\"method\":\"hello\"}\n";
    s.write (hello.toRawUTF8(), (int) hello.getNumBytesAsUTF8());
    juce::MemoryBlock buffer;
    char c = 0;
    auto deadline = juce::Time::getMillisecondCounter() + 1500;
    while (juce::Time::getMillisecondCounter() < deadline)
    {
        if (s.waitUntilReady (true, 200) != 1)
            continue;
        if (s.read (&c, 1, false) != 1)
            return false;
        if (c == '\n')
            return juce::JSON::parse (buffer.toString()).getProperty ("app", {}).toString() == "Nova";
        buffer.append (&c, 1);
    }
    return false;
}

int cachedPort = 0;

bool connectToNova (juce::StreamingSocket& socket)
{
    juce::Array<int> candidates;
    if (cachedPort > 0)
        candidates.add (cachedPort);
    auto file = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Nova").getChildFile ("control-port");
    if (auto p = file.loadFileAsString().trim().getIntValue(); p > 0)
        candidates.addIfNotAlreadyThere (p);
    for (int p = port; p < port + 10; ++p)
        candidates.addIfNotAlreadyThere (p);

    for (auto p : candidates)
    {
        juce::StreamingSocket probe;
        if (! probe.connect ("127.0.0.1", p, 500))
            continue;
        if (! isNova (probe))
            continue;               // someone else's server on that port
        probe.close();
        if (socket.connect ("127.0.0.1", p, 3000))
        {
            cachedPort = p;
            return true;
        }
    }
    return false;
}

// One request/response with the app. Returns an empty var if the app isn't reachable.
juce::var askNova (const juce::var& request, juce::String& problem)
{
    juce::StreamingSocket socket;

    if (! connectToNova (socket))
    {
        problem = "Nova is not running. Open Nova, then try again.";
        return {};
    }

    auto line = juce::JSON::toString (request, true) + "\n";
    socket.write (line.toRawUTF8(), (int) line.getNumBytesAsUTF8());

    juce::MemoryBlock buffer;
    char c = 0;
    auto deadline = juce::Time::getMillisecondCounter() + 130000;

    while (juce::Time::getMillisecondCounter() < deadline)
    {
        if (socket.waitUntilReady (true, 500) != 1)
            continue;
        if (socket.read (&c, 1, false) != 1)
            break;
        if (c == '\n')
            return juce::JSON::parse (buffer.toString());
        buffer.append (&c, 1);
    }

    problem = "Nova did not answer in time.";
    return {};
}

void send (const juce::var& message)
{
    std::cout << juce::JSON::toString (message, true).toStdString() << std::endl;
}

void reply (const juce::var& id, const juce::var& result)
{
    send (obj ({ { "jsonrpc", "2.0" }, { "id", id }, { "result", result } }));
}

void fail (const juce::var& id, int code, const juce::String& message)
{
    send (obj ({ { "jsonrpc", "2.0" }, { "id", id }, { "error", obj ({ { "code", code }, { "message", message } }) } }));
}

void handle (const juce::var& msg)
{
    auto method = msg.getProperty ("method", {}).toString();
    auto id = msg.getProperty ("id", {});
    auto params = msg.getProperty ("params", {});
    bool isRequest = msg.hasProperty ("id");

    if (method == "initialize")
    {
        auto version = params.getProperty ("protocolVersion", "2025-03-26").toString();
        reply (id, obj ({ { "protocolVersion", version },
                          { "capabilities", obj ({ { "tools", obj ({ { "listChanged", false } }) } }) },
                          { "serverInfo", obj ({ { "name", "nova" }, { "version", "0.1.0" } }) },
                          { "instructions", "Nova is a local DAW. Call get_song_state first. Tracks, clips, devices and notes are addressed by zero-based index in song order. Everything is undoable with the undo tool." } }));
    }
    else if (method == "ping")
    {
        reply (id, obj ({}));
    }
    else if (method == "tools/list")
    {
        juce::String problem;
        auto r = askNova (obj ({ { "method", "tools/list" } }), problem);

        if (r.isVoid())
            reply (id, obj ({ { "tools", juce::Array<juce::var>() } }));   // list stays empty until Nova is open
        else
            reply (id, obj ({ { "tools", r.getProperty ("tools", {}) } }));
    }
    else if (method == "tools/call")
    {
        juce::String problem;
        auto r = askNova (obj ({ { "method", "tools/call" },
                                 { "name", params.getProperty ("name", {}) },
                                 { "arguments", params.getProperty ("arguments", obj ({})) } }), problem);

        if (r.isVoid())
            reply (id, obj ({ { "content", juce::Array<juce::var> { obj ({ { "type", "text" }, { "text", problem } }) } }, { "isError", true } }));
        else
            reply (id, obj ({ { "content", juce::Array<juce::var> { obj ({ { "type", "text" }, { "text", r.getProperty ("text", {}) } }) } },
                              { "isError", ! (bool) r.getProperty ("ok", false) } }));
    }
    else if (isRequest)
    {
        fail (id, -32601, "Method not found: " + method);
    }
    // notifications (e.g. notifications/initialized) need no reply
}
} // namespace

int main()
{
    std::string line;

    while (std::getline (std::cin, line))
    {
        auto msg = juce::JSON::parse (juce::String (line));

        if (msg.isObject())
            handle (msg);
    }

    return 0;
}
