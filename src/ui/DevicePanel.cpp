#include "DevicePanel.h"
#include "BrowserPanel.h"
#include "Appearance.h"

namespace nova
{
static juce::var trackDevice (int track, int device)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("track", track);
    o->setProperty ("device", device);
    return juce::var (o);
}

//==============================================================================
class DevicePanel::Card : public juce::Component
{
public:
    Card (DevicePanel& o, te::Plugin& p, int deviceIndex) : owner (o), index (deviceIndex)
    {
        name = p.getName();
        instrument = p.isSynth();
        enabled = p.isEnabled();
        windowOpen = p.windowState != nullptr && p.windowState->isWindowShowing();

        if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&p))
        {
            detail = ext->getVendor() + "  " + (ext->isAU() ? "AU" : ext->isVST3() ? "VST3" : "");
            failed = ext->getAudioPluginInstance() == nullptr;
            if (failed)
                detail = "Failed to load";
        }
        else
        {
            detail = "Built-in";
        }

        for (auto* b : { &powerButton, &openButton, &removeButton })
            addAndMakeVisible (b);

        powerButton.setToggleState (enabled, juce::dontSendNotification);
        powerButton.onClick = [this]
        {
            auto a = trackDevice (owner.track, index);
            a.getDynamicObject()->setProperty ("enabled", ! enabled);
            owner.api.execute ("set_device_enabled", a);
        };
        openButton.setButtonText (windowOpen ? "Close editor" : "Open editor");
        openButton.setToggleState (windowOpen, juce::dontSendNotification);
        openButton.onClick = [this]
        {
            owner.api.execute (windowOpen ? "close_device_window" : "open_device_window", trackDevice (owner.track, index));
            owner.rebuild();
        };
        removeButton.onClick = [this] { owner.api.execute ("remove_device", trackDevice (owner.track, index)); };
        openButton.setEnabled (! failed);
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (Palette::panelRaised);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (instrument ? Appearance::accent() : Palette::outline);
        g.drawRoundedRectangle (r, 5.0f, instrument ? 1.5f : 1.0f);

        g.setColour (enabled ? Palette::text : Palette::textDim);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (name, 36, 8, getWidth() - 66, 18, juce::Justification::centredLeft, true);

        g.setColour (failed ? Palette::record : Palette::textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (detail, 12, 32, getWidth() - 24, 14, juce::Justification::centredLeft, true);
        g.drawText (instrument ? "Instrument" : "Effect", 12, 48, getWidth() - 24, 14, juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        powerButton.setBounds (8, 8, 22, 18);
        removeButton.setBounds (getWidth() - 28, 8, 20, 18);
        openButton.setBounds (12, getHeight() - 32, getWidth() - 24, 24);
    }

    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        if (! failed)
        {
            owner.api.execute (windowOpen ? "close_device_window" : "open_device_window", trackDevice (owner.track, index));
            owner.rebuild();
        }
    }

private:
    DevicePanel& owner;
    int index;
    juce::String name, detail;
    bool instrument = false, enabled = true, failed = false, windowOpen = false;
    juce::TextButton powerButton { juce::String::fromUTF8 ("\xe2\x97\x8f") }, openButton { "Open editor" }, removeButton { "x" };
};

//==============================================================================
DevicePanel::DevicePanel (CommandApi& a) : api (a)
{
    addAndMakeVisible (viewport);
    viewport.setViewedComponent (&strip, false);
    viewport.setScrollBarsShown (false, true);
    startTimerHz (8);
}

DevicePanel::~DevicePanel() = default;

void DevicePanel::setTrack (int t)
{
    track = t;
    signature = {};
    rebuild();
}

juce::String DevicePanel::computeSignature()
{
    auto* t = api.getSession().getTrack (track);
    if (t == nullptr)
        return "none";

    juce::String s = t->itemID.toString() + t->getName();
    for (auto* d : Session::getDevices (*t))
        s << "|" << d->itemID.toString() << (d->isEnabled() ? "1" : "0")
          << (d->windowState != nullptr && d->windowState->isWindowShowing() ? "W" : "w");
    return s;
}

void DevicePanel::timerCallback()
{
    if (computeSignature() != signature)
        rebuild();
}

void DevicePanel::rebuild()
{
    signature = computeSignature();
    cards.clear();

    if (auto* t = api.getSession().getTrack (track))
    {
        int i = 0;
        for (auto* d : Session::getDevices (*t))
            strip.addAndMakeVisible (cards.add (new Card (*this, *d, i++)));
    }

    resized();
    repaint();
}

void DevicePanel::paint (juce::Graphics& g)
{
    g.fillAll (Appearance::panel());
    g.setColour (Palette::outline);
    g.drawHorizontalLine (0, 0.0f, (float) getWidth());

    auto* t = api.getSession().getTrack (track);
    g.setColour (Palette::text);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText (t != nullptr ? t->getName() : juce::String ("Device chain"), 14, 8, 300, 18, juce::Justification::centredLeft);

    g.setColour (Palette::textDim);
    g.setFont (juce::FontOptions (12.0f));
    juce::String hint;
    if (t == nullptr)
        hint = "Select a track to see its instruments and effects.";
    else if (cards.isEmpty())
        hint = Session::getKind (*t) == TrackKind::midi
                 ? "Drop an instrument here from the browser, or double-click one there."
                 : "Drop an effect here from the browser, or double-click one there.";
    if (hint.isNotEmpty())
        g.drawText (hint, 14, 44, getWidth() - 28, 20, juce::Justification::centredLeft);

    if (dragHover)
    {
        g.setColour (Appearance::accent());
        g.drawRect (getLocalBounds().reduced (2), 2);
    }
}

void DevicePanel::resized()
{
    viewport.setBounds (getLocalBounds().withTrimmedTop (32).reduced (10, 4));
    int x = 0;
    auto h = juce::jmax (0, viewport.getHeight() - 10);
    for (auto* c : cards)
    {
        c->setBounds (x, 0, 200, h);
        x += 208;
    }
    strip.setSize (juce::jmax (x, viewport.getWidth()), h);
}

bool DevicePanel::isInterestedInDragSource (const SourceDetails& d)
{
    return track >= 0 && d.description.toString().startsWith (BrowserPanel::dragPrefix);
}

void DevicePanel::itemDropped (const SourceDetails& d)
{
    dragHover = false;
    repaint();
    if (onPluginDropped)
        onPluginDropped (d.description.toString().fromFirstOccurrenceOf (BrowserPanel::dragPrefix, false, false));
}

} // namespace nova
