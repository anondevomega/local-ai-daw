#pragma once

#include <juce_core/juce_core.h>

namespace nova
{
/** Works out what a plugin is (EQ, Compressor, Reverb, Synth...) and a tidy brand name, from its
    name, its host-reported category and a table of plugins people commonly own. */
namespace PluginClassifier
{
    /** One of the fixed type names, see allTypes(). */
    juce::String classify (const juce::String& name, const juce::String& vendor, const juce::String& hostCategory, bool isInstrument);

    /** Vendor with the usual clutter removed ("Arturia", not "Arturia SA"), or "Unknown". */
    juce::String tidyBrand (const juce::String& vendor, const juce::String& name);

    const juce::StringArray& allTypes();
}
}
