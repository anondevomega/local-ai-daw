#include "AppearanceDialog.h"
#include "Theme.h"

namespace loopwright
{
static const juce::Colour swatchColours[] = { juce::Colour (0xff38c9b4), juce::Colour (0xff9b7ae0), juce::Colour (0xffff6f91),
                                              juce::Colour (0xff8fd14f), juce::Colour (0xff4f9dff), juce::Colour (0xffffb347) };

AppearanceDialog::AppearanceDialog()
{
    auto& a = Appearance::get();

    auto label = [this] (juce::Label& l, const juce::String& text)
    {
        addAndMakeVisible (l);
        l.setText (text, juce::dontSendNotification);
        l.setColour (juce::Label::textColourId, Palette::text);
    };
    label (backdropLabel, "Backdrop");
    label (dimLabel, "Backdrop dimming");
    label (opacityLabel, "Panel see-through");
    label (accentLabel, "Accent colour");

    addAndMakeVisible (backdropBox);
    backdropBox.addItem ("Plain (solid)", 1);
    backdropBox.addItem ("Aurora", 2);
    backdropBox.addItem ("Synthwave", 3);
    backdropBox.addItem ("Midnight", 4);
    backdropBox.addItem ("My image", 5);
    backdropBox.onChange = [this]
    {
        auto id = backdropBox.getSelectedId();
        if (id == 5 && ! Appearance::get().getCustomImage().existsAsFile())
        {
            chooseImage.triggerClick();
            return;
        }
        Appearance::get().setBackdrop ((Appearance::Backdrop) id);
        syncControls();
    };

    addAndMakeVisible (chooseImage);
    chooseImage.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose a background image",
                                                       juce::File::getSpecialLocation (juce::File::userPicturesDirectory),
                                                       "*.png;*.jpg;*.jpeg;*.gif");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f.existsAsFile() && juce::ImageFileFormat::loadFrom (f).isValid())
                Appearance::get().setCustomImage (f);
            syncControls();
        });
    };

    for (auto* s : { &dimSlider, &opacitySlider })
    {
        addAndMakeVisible (s);
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 22);
    }
    dimSlider.setRange (0.0, 0.9, 0.01);
    dimSlider.setNumDecimalPlacesToDisplay (2);
    dimSlider.onValueChange = [this] { Appearance::get().setBackdropDim ((float) dimSlider.getValue()); };
    opacitySlider.setRange (0.3, 1.0, 0.01);
    opacitySlider.setNumDecimalPlacesToDisplay (2);
    opacitySlider.onValueChange = [this] { Appearance::get().setPanelOpacity ((float) opacitySlider.getValue()); };

    for (int i = 0; i < (int) std::size (swatchColours); ++i)
    {
        auto* b = swatches.add (new juce::TextButton (""));
        b->setTooltip (Appearance::accentNames()[i]);
        b->setColour (juce::TextButton::buttonColourId, swatchColours[i]);
        b->setColour (juce::TextButton::buttonOnColourId, swatchColours[i]);
        b->onClick = [i] { Appearance::get().setAccentIndex (i); };
        addAndMakeVisible (b);
    }

    addAndMakeVisible (hint);
    hint.setText ("Tip: lower panel opacity for a glass look over your image. Raise dimming if the image makes text hard to read.",
                  juce::dontSendNotification);
    hint.setColour (juce::Label::textColourId, Palette::textDim);
    hint.setFont (juce::FontOptions (12.0f));

    backdropBox.setSelectedId ((int) a.getBackdrop(), juce::dontSendNotification);
    syncControls();
    setSize (460, 300);
}

void AppearanceDialog::syncControls()
{
    auto& a = Appearance::get();
    backdropBox.setSelectedId ((int) a.getBackdrop(), juce::dontSendNotification);
    dimSlider.setValue (a.getBackdropDim(), juce::dontSendNotification);
    opacitySlider.setValue (a.getPanelOpacity(), juce::dontSendNotification);
    auto fancy = a.hasBackdrop();
    dimSlider.setEnabled (fancy);
    opacitySlider.setEnabled (fancy);
    chooseImage.setButtonText (a.getCustomImage().existsAsFile() ? "Change image..." : "Choose image...");
    for (int i = 0; i < swatches.size(); ++i)
        swatches[i]->setToggleState (i == a.getAccentIndex(), juce::dontSendNotification);
    repaint();
}

void AppearanceDialog::paint (juce::Graphics& g)
{
    g.fillAll (Palette::panel);

    // Ring around the chosen accent swatch
    if (auto* s = swatches[Appearance::get().getAccentIndex()])
    {
        g.setColour (Palette::text);
        g.drawRoundedRectangle (s->getBounds().toFloat().expanded (3.0f), 6.0f, 2.0f);
    }
}

void AppearanceDialog::resized()
{
    auto r = getLocalBounds().reduced (18, 16);
    auto row = [&r] (int h) { auto x = r.removeFromTop (h); r.removeFromTop (10); return x; };

    auto a = row (28);
    backdropLabel.setBounds (a.removeFromLeft (140));
    chooseImage.setBounds (a.removeFromRight (130));
    a.removeFromRight (8);
    backdropBox.setBounds (a);

    auto b = row (28);
    dimLabel.setBounds (b.removeFromLeft (140));
    dimSlider.setBounds (b);

    auto c = row (28);
    opacityLabel.setBounds (c.removeFromLeft (140));
    opacitySlider.setBounds (c);

    auto d = row (30);
    accentLabel.setBounds (d.removeFromLeft (140));
    for (auto* s : swatches)
    {
        s->setBounds (d.removeFromLeft (30).reduced (0, 2));
        d.removeFromLeft (10);
    }

    r.removeFromTop (6);
    hint.setBounds (r.removeFromTop (50));
}

} // namespace loopwright
