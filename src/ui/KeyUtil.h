#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace nova
{
/** The lower-case letter of a key press, whatever the platform reports for Cmd/Ctrl combinations
    (some report the letter, some a control code). Returns the typed character for other keys. */
inline juce::juce_wchar keyLetter (const juce::KeyPress& key)
{
    auto code = key.getKeyCode();

    if (code >= 'a' && code <= 'z')
        return (juce::juce_wchar) code;

    if (code >= 'A' && code <= 'Z')
        return (juce::juce_wchar) (code + 32);

    if (code >= 1 && code <= 26)
        return (juce::juce_wchar) ('a' + code - 1);

    return juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
}
} // namespace nova
