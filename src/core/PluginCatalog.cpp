#include "PluginCatalog.h"
#include "PluginClassifier.h"

namespace nova
{
juce::var PluginEntry::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("id", id);
    o->setProperty ("name", name);
    o->setProperty ("vendor", vendor);
    o->setProperty ("format", format);
    o->setProperty ("kind", instrument ? "instrument" : "effect");
    if (category.isNotEmpty())
        o->setProperty ("category", category);
    o->setProperty ("favorite", favorite);
    o->setProperty ("type", type);
    o->setProperty ("brand", brand);
    return juce::var (o);
}

PluginCatalog::PluginCatalog (te::Engine& e) : engine (e) {}

template <typename PluginType>
static PluginEntry builtIn (const juce::String& displayName, const juce::String& category, bool instrument = false)
{
    PluginEntry e;
    e.xmlType = PluginType::xmlTypeName;
    e.id = "builtin:" + e.xmlType;
    e.name = displayName;
    e.vendor = "Built-in";
    e.format = "Built-in";
    e.category = category;
    e.instrument = instrument;
    e.description = te::PluginManager::createBuiltInPluginDescription<PluginType> (instrument);
    return e;
}

std::vector<PluginEntry> PluginCatalog::getEntries() const
{
    std::vector<PluginEntry> entries {
        builtIn<te::FourOscPlugin>   ("Four Osc Synth", "Synth", true),
        builtIn<te::SamplerPlugin>   ("Sampler", "Sampler", true),
        builtIn<te::EqualiserPlugin> ("EQ", "EQ"),
        builtIn<te::CompressorPlugin>("Compressor", "Dynamics"),
        builtIn<te::ReverbPlugin>    ("Reverb", "Reverb"),
        builtIn<te::DelayPlugin>     ("Delay", "Delay"),
        builtIn<te::ChorusPlugin>    ("Chorus", "Modulation"),
        builtIn<te::PhaserPlugin>    ("Phaser", "Modulation"),
        builtIn<te::LowPassPlugin>   ("Filter", "Filter"),
        builtIn<te::PitchShiftPlugin>("Pitch Shift", "Pitch"),
    };

    std::vector<PluginEntry> scanned;

    for (auto& d : engine.getPluginManager().knownPluginList.getTypes())
    {
        PluginEntry e;
        e.xmlType = te::ExternalPlugin::xmlTypeName;
        e.id = d.createIdentifierString();
        e.name = d.name;
        e.vendor = d.manufacturerName;
        e.format = d.pluginFormatName;
        e.category = d.category;
        e.instrument = d.isInstrument;
        e.description = d;
        scanned.push_back (std::move (e));
    }

    std::sort (scanned.begin(), scanned.end(), [] (auto& a, auto& b)
    {
        auto c = a.name.compareIgnoreCase (b.name);
        return c != 0 ? c < 0 : a.format < b.format;   // "AudioUnit" before "VST3" for the same plugin
    });

    entries.insert (entries.end(), scanned.begin(), scanned.end());

    for (auto& e : entries)
    {
        e.type = e.format == "Built-in" ? (e.category == "Dynamics" ? "Compressor" : e.category == "Synth" || e.category == "Sampler" ? e.category : e.category)
                                        : PluginClassifier::classify (e.name, e.vendor, e.category, e.instrument);
        e.favorite = isFavorite (e.id);
        e.brand = e.format == "Built-in" ? juce::String ("Nova built-in") : PluginClassifier::tidyBrand (e.vendor, e.name);
    }
    return entries;
}

std::optional<PluginEntry> PluginCatalog::find (const juce::String& idOrName) const
{
    auto entries = getEntries();
    auto wanted = idOrName.trim();

    for (auto& e : entries)
        if (e.id == wanted)
            return e;

    for (auto& e : entries)
        if (e.name.equalsIgnoreCase (wanted))
            return e;

    std::optional<PluginEntry> match;
    for (auto& e : entries)
    {
        if (e.name.containsIgnoreCase (wanted))
        {
            if (match.has_value() && match->name != e.name)
                return std::nullopt;   // ambiguous: let the caller list and choose
            if (! match.has_value())
                match = e;
        }
    }

    return match;
}

bool PluginCatalog::isFavorite (const juce::String& id) const
{
    auto& props = engine.getPropertyStorage().getPropertiesFile();
    return juce::StringArray::fromLines (props.getValue ("nova.favorites")).contains (id);
}

void PluginCatalog::setFavorite (const juce::String& id, bool favorite)
{
    auto& props = engine.getPropertyStorage().getPropertiesFile();
    auto ids = juce::StringArray::fromLines (props.getValue ("nova.favorites"));
    ids.removeString (id);
    if (favorite)
        ids.add (id);
    props.setValue ("nova.favorites", ids.joinIntoString ("\n"));
    props.saveIfNeeded();
}

te::Plugin::Ptr PluginCatalog::create (te::Edit& edit, const PluginEntry& entry) const
{
    return edit.getPluginCache().createNewPlugin (entry.xmlType, entry.description);
}

} // namespace nova
