#include "CommandApi.h"

namespace nova
{
juce::var CommandResult::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("ok", ok);

    if (ok)
        o->setProperty ("data", data);
    else
        o->setProperty ("error", error);

    return juce::var (o);
}

//==============================================================================
double Args::number (const juce::Identifier& n, double fallback) const
{
    auto v = get (n);
    return (v.isDouble() || v.isInt() || v.isInt64()) ? static_cast<double> (v) : fallback;
}

int Args::integer (const juce::Identifier& n, int fallback) const
{
    auto v = get (n);
    return (v.isDouble() || v.isInt() || v.isInt64()) ? juce::roundToInt (static_cast<double> (v)) : fallback;
}

bool Args::boolean (const juce::Identifier& n, bool fallback) const
{
    auto v = get (n);
    return v.isBool() ? static_cast<bool> (v) : fallback;
}

juce::String Args::string (const juce::Identifier& n, const juce::String& fallback) const
{
    auto v = get (n);
    return v.isString() ? v.toString() : fallback;
}

//==============================================================================
juce::var Schema::object (std::initializer_list<Property> props)
{
    auto* properties = new juce::DynamicObject();
    juce::Array<juce::var> required;

    for (auto& p : props)
    {
        auto* prop = new juce::DynamicObject();
        prop->setProperty ("type", p.type);

        if (p.description.isNotEmpty())
            prop->setProperty ("description", p.description);

        if (auto* extra = p.extra.getDynamicObject())
            for (auto& nv : extra->getProperties())
                prop->setProperty (nv.name, nv.value);

        properties->setProperty (p.name, juce::var (prop));

        if (p.required)
            required.add (p.name);
    }

    auto* schema = new juce::DynamicObject();
    schema->setProperty ("type", "object");
    schema->setProperty ("properties", juce::var (properties));

    if (! required.isEmpty())
        schema->setProperty ("required", required);

    return juce::var (schema);
}

juce::var Schema::array (const juce::var& itemSchema)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("items", itemSchema);
    return juce::var (o);
}

//==============================================================================
CommandApi::CommandApi (Session& s) : session (s), catalog (s.getEngine())
{
    registerCoreCommands (*this);
    registerMixCommands (*this);
    registerSessionCommands (*this);
    registerDeviceCommands (*this);
    registerAudioCommands (*this);
    registerAutomationCommands (*this);
}

void CommandApi::add (CommandSpec spec)
{
    jassert (find (spec.name) == nullptr);

    if (spec.inputSchema.isVoid())
        spec.inputSchema = Schema::object ({});

    commands.push_back (std::move (spec));
}

const CommandSpec* CommandApi::find (const juce::String& name) const
{
    for (auto& c : commands)
        if (c.name == name)
            return &c;

    return nullptr;
}

bool CommandApi::hasCommand (const juce::String& name) const
{
    return find (name) != nullptr;
}

juce::StringArray CommandApi::getCommandNames() const
{
    juce::StringArray names;

    for (auto& c : commands)
        names.add (c.name);

    return names;
}

CommandResult CommandApi::execute (const juce::String& name, const juce::var& args)
{
    JUCE_ASSERT_MESSAGE_THREAD

    auto* spec = find (name);

    if (spec == nullptr)
        return CommandResult::failure ("Unknown command: " + name);

    if (! (args.isVoid() || args.isObject()))
        return CommandResult::failure ("Arguments for " + name + " must be a JSON object");

    if (auto* req = spec->inputSchema.getProperty ("required", {}).getArray())
        for (auto& r : *req)
            if (! args.hasProperty (juce::Identifier (r.toString())))
                return CommandResult::failure ("Missing required argument '" + r.toString() + "' for " + name);

    if (spec->undoable)
        session.getUndoManager().beginNewTransaction (name);

    try
    {
        return spec->run (session, Args (args));
    }
    catch (const std::exception& e)
    {
        return CommandResult::failure (name + " failed: " + e.what());
    }
}

juce::String CommandApi::executeJson (const juce::String& callJson)
{
    auto call = juce::JSON::parse (callJson);

    if (! call.isObject())
        return juce::JSON::toString (CommandResult::failure ("Expected {\"name\": ..., \"arguments\": {...}}").toVar(), true);

    auto result = execute (call.getProperty ("name", {}).toString(), call.getProperty ("arguments", {}));
    return juce::JSON::toString (result.toVar(), true);
}

PluginScanService& CommandApi::getScanService()
{
    if (scanService == nullptr)
        scanService = std::make_unique<PluginScanService> (session.getEngine());
    return *scanService;
}

juce::var CommandApi::listTools() const
{
    juce::Array<juce::var> tools;

    for (auto& c : commands)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", c.name);
        // Many MCP clients only show the description, so spell the argument names out there too.
        juce::String desc = c.description;
        if (auto* props = c.inputSchema.getProperty ("properties", {}).getDynamicObject(); props != nullptr && props->getProperties().size() > 0)
        {
            juce::StringArray required;
            if (auto* req = c.inputSchema.getProperty ("required", {}).getArray())
                for (auto& r : *req)
                    required.add (r.toString());

            juce::StringArray parts;
            for (auto& nv : props->getProperties())
            {
                auto type = nv.value.getProperty ("type", "").toString();
                auto what = nv.value.getProperty ("description", "").toString();
                parts.add (nv.name.toString() + " (" + type + (required.contains (nv.name.toString()) ? ", required" : "") + ")"
                           + (what.isNotEmpty() ? ": " + what : juce::String()));
            }
            desc += "  Arguments: " + parts.joinIntoString ("; ") + ".";
        }
        o->setProperty ("description", desc);
        o->setProperty ("inputSchema", c.inputSchema);
        tools.add (juce::var (o));
    }

    return tools;
}

} // namespace nova
