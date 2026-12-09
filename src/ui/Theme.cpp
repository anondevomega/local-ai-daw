#include "Theme.h"
#include "Appearance.h"

namespace loopwright
{
juce::Colour Palette::trackColour (int index)
{
    static const juce::Colour colours[] = { juce::Colour (0xff38c9b4), juce::Colour (0xffe08a3c), juce::Colour (0xff9b7ae0),
                                            juce::Colour (0xff5fb85a), juce::Colour (0xffe0607e), juce::Colour (0xff4f8fe6),
                                            juce::Colour (0xffd9c23a), juce::Colour (0xff7f8c99) };
    return colours[(size_t) (juce::jmax (0, index) % 8)];
}

Theme::Theme()
{
    refresh();
}

void Theme::refresh()
{
    using namespace Palette;
    auto accent = Appearance::accent();
    auto scheme = LookAndFeel_V4::ColourScheme (background, panel, panelRaised, outline, text, panelRaised,
                                                text, accent, text);
    setColourScheme (scheme);

    setColour (juce::ResizableWindow::backgroundColourId, background);
    setColour (juce::DocumentWindow::backgroundColourId, background);
    setColour (juce::TextButton::buttonColourId, panelRaised);
    setColour (juce::TextButton::buttonOnColourId, accent);
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, background);
    setColour (juce::Label::textColourId, text);
    setColour (juce::TextEditor::backgroundColourId, panelRaised);
    setColour (juce::TextEditor::outlineColourId, outline);
    setColour (juce::TextEditor::focusedOutlineColourId, accent);
    setColour (juce::PopupMenu::backgroundColourId, panelRaised);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.25f));
    setColour (juce::ScrollBar::thumbColourId, outline);
    setColour (juce::AlertWindow::backgroundColourId, panel);
}

void Theme::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& base, bool highlighted, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    auto c = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : base;

    if (down)              c = c.brighter (0.15f);
    else if (highlighted)  c = c.brighter (0.07f);

    g.setColour (c);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (Palette::outline);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
}

juce::Font Theme::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return juce::Font (juce::FontOptions (juce::jmin (14.0f, (float) buttonHeight * 0.55f)));
}

} // namespace loopwright
