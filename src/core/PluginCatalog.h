#pragma once

#include "Session.h"

namespace nova
{
/** Everything that can go in a device chain: Tracktion's built-in instruments and
    effects plus every scanned VST3 and Audio Unit. */
struct PluginEntry
{
    juce::String id;        // stable id: "builtin:<type>" or the plugin's identifier string
    juce::String name, vendor, format, category;
    juce::String type, brand;   // what it is (EQ, Reverb...) and a tidy brand name; filled by the catalog
    bool instrument = false;
    bool favorite = false;
    juce::String xmlType;   // Tracktion plugin type to create
    juce::PluginDescription description;

    juce::var toVar() const;
};

class PluginCatalog
{
public:
    explicit PluginCatalog (te::Engine&);

    /** Built-ins first, then scanned plugins sorted by name. Rebuilt when the scan list changes. */
    std::vector<PluginEntry> getEntries() const;

    /** Finds by exact id, then exact name, then a unique name match ("serum" finds "Serum 2"). */
    std::optional<PluginEntry> find (const juce::String& idOrName) const;

    te::Plugin::Ptr create (te::Edit&, const PluginEntry&) const;
    te::Plugin::Ptr create (te::Edit&, const PluginEntry&, juce::String& errorOut, int timeoutSeconds = 15) const;

    /** Pre-flight tests instantiating an external plugin in the out-of-process nova-scan helper with a timeout,
        so a hanging or crashing plugin cannot freeze the app. Successful ids are cached for this session. */
    juce::Result probeExternalPlugin (const juce::PluginDescription&, int timeoutSeconds = 15) const;
    void clearProbeCache() const { verifiedPlugins.clear(); }

    /** Locates the nova-scan helper binary (honouring NOVA_SCAN_HELPER if set). */
    static juce::File findScanHelper();

    juce::KnownPluginList& getKnownPluginList()  { return engine.getPluginManager().knownPluginList; }

    /** Persistent favorite plugin IDs and brands (stored in Nova's properties file). */
    juce::StringArray getFavoriteIds() const;
    bool isFavorite (const juce::String& pluginId) const;
    void setFavorite (const juce::String& pluginId, bool favorite);

    juce::StringArray getFavoriteBrands() const;
    bool isFavoriteBrand (const juce::String& brand) const;
    void setFavoriteBrand (const juce::String& brand, bool favorite);

private:
    te::Engine& engine;
    mutable juce::StringArray verifiedPlugins;
};

} // namespace nova
