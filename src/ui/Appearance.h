#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace loopwright
{
/** User-chosen look: backdrop (procedural scenes or your own image), how see-through the
    panels are, and the accent colour. Saved between runs. Everything that paints asks this. */
class Appearance : public juce::ChangeBroadcaster
{
public:
    enum class Backdrop { plain = 1, aurora, synthwave, midnight, custom };

    static Appearance& get();

    void load (juce::PropertiesFile*);

    Backdrop getBackdrop() const noexcept       { return backdrop; }
    juce::File getCustomImage() const           { return customImagePath; }
    float getBackdropDim() const noexcept       { return dim; }           // 0 = full brightness, 1 = black
    float getPanelOpacity() const noexcept      { return panelOpacity; }  // 0.35 (glass) .. 1 (solid)
    int getAccentIndex() const noexcept         { return accentIndex; }

    void setBackdrop (Backdrop);
    void setCustomImage (const juce::File&);
    void setBackdropDim (float);
    void setPanelOpacity (float);
    void setAccentIndex (int);

    static const juce::StringArray& accentNames();

    // Colours that follow the settings.
    static juce::Colour accent();
    static juce::Colour panel();          // big surfaces: transport, browser, device chain
    static juce::Colour lane();           // empty arrangement area
    static juce::Colour laneSelected();
    bool hasBackdrop() const noexcept     { return backdrop != Backdrop::plain; }

    /** Renders the backdrop (scene or image, dimmed) at the given size. */
    juce::Image render (int width, int height) const;

private:
    Appearance() = default;

    juce::PropertiesFile* props = nullptr;
    Backdrop backdrop = Backdrop::aurora;
    juce::File customImagePath;
    float dim = 0.2f, panelOpacity = 0.55f;
    int accentIndex = 0;

    void changed();
};

} // namespace loopwright
