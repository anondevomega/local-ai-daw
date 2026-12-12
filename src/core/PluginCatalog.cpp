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
    o->setProperty ("type", type);
    o->setProperty ("brand", brand);
    o->setProperty ("favorite", favorite);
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

    auto favs = getFavoriteIds();
    for (auto& e : entries)
    {
        e.type = e.format == "Built-in" ? (e.category == "Dynamics" ? "Compressor" : e.category == "Synth" || e.category == "Sampler" ? e.category : e.category)
                                        : PluginClassifier::classify (e.name, e.vendor, e.category, e.instrument);
        e.brand = e.format == "Built-in" ? juce::String ("Nova built-in") : PluginClassifier::tidyBrand (e.vendor, e.name);
        e.favorite = favs.contains (e.id);
    }
    return entries;
}

juce::StringArray PluginCatalog::getFavoriteIds() const
{
    auto raw = engine.getPropertyStorage().getPropertiesFile().getValue ("nova.favoritePlugins");
    juce::StringArray ids;
    ids.addLines (raw);
    ids.removeEmptyStrings (true);
    return ids;
}

bool PluginCatalog::isFavorite (const juce::String& pluginId) const
{
    return getFavoriteIds().contains (pluginId);
}

void PluginCatalog::setFavorite (const juce::String& pluginId, bool favorite)
{
    auto ids = getFavoriteIds();
    if (favorite)
        ids.addIfNotAlreadyThere (pluginId);
    else
        ids.removeString (pluginId);

    auto& props = engine.getPropertyStorage().getPropertiesFile();
    props.setValue ("nova.favoritePlugins", ids.joinIntoString ("\n"));
    props.saveIfNeeded();
}

juce::StringArray PluginCatalog::getFavoriteBrands() const
{
    auto raw = engine.getPropertyStorage().getPropertiesFile().getValue ("nova.favoriteBrands");
    juce::StringArray brands;
    brands.addLines (raw);
    brands.removeEmptyStrings (true);
    return brands;
}

bool PluginCatalog::isFavoriteBrand (const juce::String& brand) const
{
    for (auto& b : getFavoriteBrands())
        if (b.equalsIgnoreCase (brand.trim()))
            return true;
    return false;
}

void PluginCatalog::setFavoriteBrand (const juce::String& brand, bool favorite)
{
    auto trimmed = brand.trim();
    if (trimmed.isEmpty())
        return;

    auto brands = getFavoriteBrands();
    for (int i = brands.size() - 1; i >= 0; --i)
        if (brands[i].equalsIgnoreCase (trimmed))
            brands.remove (i);

    if (favorite)
        brands.add (trimmed);

    auto& props = engine.getPropertyStorage().getPropertiesFile();
    props.setValue ("nova.favoriteBrands", brands.joinIntoString ("\n"));
    props.saveIfNeeded();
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

juce::File PluginCatalog::findScanHelper()
{
    if (auto env = juce::SystemStats::getEnvironmentVariable ("NOVA_SCAN_HELPER", {}); env.isNotEmpty())
        return juce::File (env);

    auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    for (auto candidate : { exe.getSiblingFile ("../Resources/nova-scan"),
                            exe.getSiblingFile ("nova-scan"),
                            exe.getSiblingFile ("NovaScan") })
        if (candidate.existsAsFile())
            return candidate;
    return {};
}

juce::Result PluginCatalog::probeExternalPlugin (const juce::PluginDescription& desc, int timeoutSeconds) const
{
    auto id = desc.createIdentifierString();
    if (id.isNotEmpty() && verifiedPlugins.contains (id))
        return juce::Result::ok();

    auto helper = findScanHelper();
    if (! helper.existsAsFile())
        return juce::Result::ok();   // no helper available (e.g. minimal headless build); fall back to direct load

    if (auto envTimeout = juce::SystemStats::getEnvironmentVariable ("NOVA_PLUGIN_LOAD_TIMEOUT_SEC", {}); envTimeout.isNotEmpty())
        timeoutSeconds = juce::jlimit (1, 120, envTimeout.getIntValue());

    auto tmpDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("nova-probe");
    tmpDir.createDirectory();
    auto descFile = tmpDir.getChildFile (juce::String (juce::Random::getSystemRandom().nextInt64()) + ".xml");

    auto xml = desc.createXml();
    if (xml == nullptr || ! xml->writeTo (descFile))
        return juce::Result::ok();

    juce::ChildProcess child;
    if (! child.start (juce::StringArray { helper.getFullPathName(), "--probe", descFile.getFullPathName() }))
    {
        descFile.deleteFile();
        return juce::Result::ok();
    }

    auto limitMs = (juce::uint32) juce::jmax (1, timeoutSeconds) * 1000u;
    auto started = juce::Time::getMillisecondCounter();
    bool timedOut = false;

    while (child.isRunning())
    {
        if (juce::Time::getMillisecondCounter() - started > limitMs)
        {
            timedOut = true;
            child.kill();
            break;
        }
        juce::Thread::sleep (20);
    }

    auto output = child.readAllProcessOutput().trim();
    auto exitCode = timedOut ? -1 : (int) child.getExitCode();
    descFile.deleteFile();

    if (timedOut)
        return juce::Result::fail ("'" + desc.name + "' timed out after " + juce::String (timeoutSeconds)
                                   + " s while loading and was aborted so Nova would not hang.");

    if (exitCode != 0)
        return juce::Result::fail ("'" + desc.name + "' failed safety check before loading"
                                   + (output.isNotEmpty() ? ": " + output : " (exit code " + juce::String (exitCode) + ")"));

    if (id.isNotEmpty())
        verifiedPlugins.addIfNotAlreadyThere (id);

    return juce::Result::ok();
}

te::Plugin::Ptr PluginCatalog::create (te::Edit& edit, const PluginEntry& entry) const
{
    juce::String ignored;
    return create (edit, entry, ignored);
}

te::Plugin::Ptr PluginCatalog::create (te::Edit& edit, const PluginEntry& entry, juce::String& errorOut, int timeoutSeconds) const
{
    if (entry.format != "Built-in")
    {
        auto probe = probeExternalPlugin (entry.description, timeoutSeconds);
        if (probe.failed())
        {
            errorOut = probe.getErrorMessage();
            return nullptr;
        }
    }

    return edit.getPluginCache().createNewPlugin (entry.xmlType, entry.description);
}

} // namespace nova
