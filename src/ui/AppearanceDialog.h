#pragma once

#include "Appearance.h"

namespace loopwright
{
/** Options > Appearance: pick a backdrop (or your own image), how see-through the
    panels are, and the accent colour. Changes apply live. */
class AppearanceDialog : public juce::Component
{
public:
    AppearanceDialog();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::Label backdropLabel, dimLabel, opacityLabel, accentLabel, hint;
    juce::ComboBox backdropBox;
    juce::TextButton chooseImage { "Choose image..." };
    juce::Slider dimSlider, opacitySlider;
    juce::OwnedArray<juce::TextButton> swatches;
    std::unique_ptr<juce::FileChooser> chooser;

    void syncControls();
};

} // namespace loopwright
