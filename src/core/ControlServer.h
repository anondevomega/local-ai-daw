#pragma once

#include "CommandApi.h"

namespace nova
{
/** Lets other programs on this computer drive the running app through the Command API.
    Listens on 127.0.0.1 only. One JSON object per line in, one JSON object per line out:
      {"method":"tools/list"}                                  -> {"tools":[...]}
      {"method":"tools/call","name":"play","arguments":{}}    -> {"ok":true,"text":"<command result JSON>"}
    Commands always run on the message thread. The nova-mcp helper uses this to speak MCP to Claude Desktop. */
class ControlServer : private juce::Thread
{
public:
    static constexpr int defaultPort = 47800;

    explicit ControlServer (CommandApi&, int port = defaultPort);
    ~ControlServer() override;

    bool isListening() const noexcept   { return listening; }
    /** If nothing could be bound yet, tries again (the other program may have quit). True when listening. */
    bool tryListen();
    int getPort() const noexcept        { return port; }

    /** Where the chosen port is written for nova-mcp to read. */
    static juce::File portFile();

private:
    void run() override;
    juce::String handleLine (const juce::String&);

    CommandApi& api;
    int port, preferredPort;
    std::atomic<bool> listening { false };
    juce::StreamingSocket server;
};

} // namespace nova
