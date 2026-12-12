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
    bool favorite = false;
    juce::String type, brand;   // what it is (EQ, Reverb...) and a tidy brand name; filled by the catalog
    bool instrument = false;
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

    /** Starred plugins (by id), kept between launches. */
    bool isFavorite (const juce::String& id) const;
    void setFavorite (const juce::String& id, bool favorite);

    juce::KnownPluginList& getKnownPluginList()  { return engine.getPluginManager().knownPluginList; }

private:
    te::Engine& engine;
};

} // namespace nova
