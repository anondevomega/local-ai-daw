#include "ControlServer.h"

namespace nova
{
namespace
{
juce::String compact (const juce::var& v)   { return juce::JSON::toString (v, true); }

juce::var errorReply (const juce::String& message)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("ok", false);
    o->setProperty ("text", compact ([&] { auto* e = new juce::DynamicObject(); e->setProperty ("ok", false); e->setProperty ("error", message); return juce::var (e); }()));
    return juce::var (o);
}

// Runs fn on the message thread and waits for it.
template <typename Fn>
bool onMessageThread (Fn fn, int timeoutMs = 120000)
{
    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
    {
        fn();
        return true;
    }

    auto done = std::make_shared<juce::WaitableEvent>();
    auto work = std::make_shared<Fn> (std::move (fn));
    juce::MessageManager::callAsync ([done, work] { (*work)(); done->signal(); });
    return done->wait (timeoutMs);
}
} // namespace

ControlServer::ControlServer (CommandApi& a, int p) : juce::Thread ("Nova control server"), api (a), port (p), preferredPort (p)
{
    tryListen();
}

bool ControlServer::tryListen()
{
    if (listening)
        return true;

    // Another program (a second copy of Nova, a fork) may already hold the preferred port: use the next free one
    // and write it to a file, which nova-mcp reads, so both can run side by side.
    for (int i = 0; i < 10 && ! listening; ++i)
    {
        port = preferredPort + i;
        listening = server.createListener (port, "127.0.0.1");
    }

    if (listening)
    {
        startThread();
        auto file = portFile();
        file.getParentDirectory().createDirectory();
        file.replaceWithText (juce::String (port) + "\n");
    }

    return listening;
}

juce::File ControlServer::portFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Nova").getChildFile ("control-port");
}

ControlServer::~ControlServer()
{
    signalThreadShouldExit();
    server.close();
    stopThread (3000);
}

void ControlServer::run()
{
    while (! threadShouldExit())
    {
        std::unique_ptr<juce::StreamingSocket> client (server.waitForNextConnection());

        if (client == nullptr)
            continue;

        juce::MemoryBlock buffer;
        char c = 0;

        while (! threadShouldExit() && buffer.getSize() < 8 * 1024 * 1024)
        {
            if (client->waitUntilReady (true, 200) != 1)
            {
                if (client->waitUntilReady (true, 0) < 0)
                    break;
                continue;
            }

            if (client->read (&c, 1, false) != 1)
                break;

            if (c != '\n')
            {
                buffer.append (&c, 1);
                continue;
            }

            auto line = buffer.toString();
            buffer.reset();
            auto reply = handleLine (line) + "\n";
            client->write (reply.toRawUTF8(), (int) reply.getNumBytesAsUTF8());
        }
    }
}

juce::String ControlServer::handleLine (const juce::String& line)
{
    auto msg = juce::JSON::parse (line);

    if (! msg.isObject())
        return compact (errorReply ("Expected a JSON object"));

    auto method = msg.getProperty ("method", {}).toString();
    juce::String reply;

    if (method == "hello")
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("app", "Nova");
        o->setProperty ("port", port);
        return compact (juce::var (o));
    }

    if (method == "tools/list")
    {
        if (! onMessageThread ([&] { auto* o = new juce::DynamicObject(); o->setProperty ("tools", api.listTools()); reply = compact (juce::var (o)); }))
            return compact (errorReply ("Nova did not respond in time"));
        return reply;
    }

    if (method == "tools/call")
    {
        auto* call = new juce::DynamicObject();
        call->setProperty ("name", msg.getProperty ("name", {}));
        call->setProperty ("arguments", msg.getProperty ("arguments", {}));
        auto callJson = compact (juce::var (call));
        juce::String text;

        if (! onMessageThread ([&] { text = api.executeJson (callJson); }))
            return compact (errorReply ("Nova did not respond in time"));

        auto parsed = juce::JSON::parse (text);
        auto* o = new juce::DynamicObject();
        o->setProperty ("ok", (bool) parsed.getProperty ("ok", false));
        o->setProperty ("text", text);
        return compact (juce::var (o));
    }

    return compact (errorReply ("Unknown method: " + method));
}

} // namespace nova
