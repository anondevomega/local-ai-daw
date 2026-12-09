#pragma once

// Small helpers shared by the command files.

#include "CommandApi.h"

namespace loopwright::detail
{
inline juce::var obj (std::initializer_list<std::pair<const char*, juce::var>> items)
{
    auto* o = new juce::DynamicObject();
    for (auto& [k, v] : items)
        o->setProperty (k, v);
    return juce::var (o);
}

inline juce::var range (double lo, double hi)  { return obj ({ { "minimum", lo }, { "maximum", hi } }); }

inline te::AudioTrack* trackFrom (Session& s, const Args& a, juce::String& error)
{
    auto index = a.integer ("track", -1);

    if (auto* t = s.getTrack (index))
        return t;

    error = "No track at index " + juce::String (index) + " (the song has " + juce::String (s.getTracks().size()) + " tracks)";
    return nullptr;
}

#define FAIL_IF_NULL(ptr) if ((ptr) == nullptr) return CommandResult::failure (error);

} // namespace loopwright::detail
