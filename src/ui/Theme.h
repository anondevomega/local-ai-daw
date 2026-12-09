#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace loopwright
{
/** Loopwright's own palette: graphite panels, a teal accent, warm record red. */
namespace Palette
{
    const juce::Colour background   { 0xff17191d };
    const juce::Colour panel        { 0xff21242a };
    const juce::Colour panelRaised  { 0xff2a2e35 };
    const juce::Colour outline      { 0xff363b44 };
    const juce::Colour grid         { 0xff2c3038 };
    const juce::Colour gridBar      { 0xff3d434d };
    const juce::Colour text         { 0xffe6e8eb };
    const juce::Colour textDim      { 0xff8a919c };
    const juce::Colour record       { 0xffe5534b };
    const juce::Colour mute         { 0xffd9a43a };
    const juce::Colour solo         { 0xff4f8fe6 };

    /** Track colours, picked by index. */
    juce::Colour trackColour (int index);
}

class Theme : public juce::LookAndFeel_V4
{
public:
    Theme();

    /** Re-applies colours that depend on the accent (call after the accent changes). */
    void refresh();

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
};

} // namespace loopwright
