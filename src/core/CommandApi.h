#pragma once

#include "PluginScanService.h"
#include "Session.h"
#include "PluginCatalog.h"

namespace nova
{
/** What a command returns: data on success, a readable error otherwise. */
struct CommandResult
{
    bool ok = true;
    juce::var data;
    juce::String error;

    static CommandResult success (juce::var d = {})        { return { true, std::move (d), {} }; }
    static CommandResult failure (const juce::String& e)   { return { false, {}, e }; }

    /** {"ok":true,"data":...} or {"ok":false,"error":"..."} */
    juce::var toVar() const;
};

/** Reads typed arguments out of a JSON object, collecting errors for the caller. */
class Args
{
public:
    explicit Args (const juce::var& v) : value (v) {}

    bool has (const juce::Identifier& n) const      { return value.hasProperty (n); }
    juce::var get (const juce::Identifier& n) const { return value.getProperty (n, {}); }

    double number (const juce::Identifier& n, double fallback) const;
    int integer (const juce::Identifier& n, int fallback) const;
    bool boolean (const juce::Identifier& n, bool fallback) const;
    juce::String string (const juce::Identifier& n, const juce::String& fallback = {}) const;

private:
    juce::var value;
};

/** Builds JSON Schema objects for tool inputs (the shape MCP and OpenAI-style tool calls use). */
struct Schema
{
    struct Property
    {
        Property (juce::String n, juce::String t, juce::String d, bool r = false, juce::var e = {})
            : name (std::move (n)), type (std::move (t)), description (std::move (d)), required (r), extra (std::move (e)) {}

        juce::String name, type, description;
        bool required = false;
        juce::var extra;    // optional object merged into the property (enum, minimum, items...)
    };

    static juce::var object (std::initializer_list<Property>);
    static juce::var array (const juce::var& itemSchema);
};

/** One action the app can perform. The UI, Claude (via MCP) and local models all
    go through these, so the AI can do anything the UI can and everything is undoable. */
struct CommandSpec
{
    juce::String name;
    juce::String description;
    juce::var inputSchema;
    bool undoable = true;
    std::function<CommandResult (Session&, const Args&)> run;
};

class CommandApi
{
public:
    explicit CommandApi (Session&);

    void add (CommandSpec);
    bool hasCommand (const juce::String& name) const;
    juce::StringArray getCommandNames() const;

    /** Runs a command on the message thread. Undoable commands get their own undo step. */
    CommandResult execute (const juce::String& name, const juce::var& args = {});

    /** Convenience for bridges: takes {"name": "...", "arguments": {...}} as JSON text. */
    juce::String executeJson (const juce::String& callJson);

    /** All commands as tool definitions: [{name, description, inputSchema}]. */
    juce::var listTools() const;

    Session& getSession() noexcept          { return session; }
    PluginCatalog& getCatalog() noexcept    { return catalog; }
    PluginScanService& getScanService();

private:
    Session& session;
    PluginCatalog catalog;
    std::unique_ptr<PluginScanService> scanService;
    std::vector<CommandSpec> commands;

    const CommandSpec* find (const juce::String&) const;
};

/** Registers the built-in command set (transport, song, tracks, clips, notes, undo). */
void registerCoreCommands (CommandApi&);
/** A track's sends to return tracks: [{return, name, level_db}]. */
juce::var describeSends (Session&, te::AudioTrack&);
/** Registers the clip-grid (session view) commands. */
void registerSessionCommands (CommandApi&);
/** Registers group, return/send and sidechain commands. */
void registerMixCommands (CommandApi&);
/** Registers plugin and device-chain commands. */
void registerDeviceCommands (CommandApi&);
/** Stops a running export and waits for its thread; call before the song is destroyed. */
void cancelRunningExport (Session&);
/** Registers audio clip, warping and sample browser commands. */
void registerAudioCommands (CommandApi&);
/** Registers automation curve read/write commands. */
void registerAutomationCommands (CommandApi&);

} // namespace nova
