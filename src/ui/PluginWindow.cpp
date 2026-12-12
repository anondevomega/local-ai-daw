#include "PluginWindow.h"
#include "../core/Session.h"

namespace nova
{
namespace
{
/** A simple generic editor for devices that have no window of their own (Nova's built-in instruments and effects):
    one labelled slider per parameter, kept in sync with automation and the command API. */
class ParameterEditor : public te::Plugin::EditorComponent, private juce::Timer
{
public:
    explicit ParameterEditor (te::Plugin& p)
    {
        auto& panel = content;
        for (auto* ap : p.getAutomatableParameters())
            rows.add (new Row (*ap, panel));

        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport);
        setSize (560, juce::jlimit (240, 640, 40 + ((rows.size() + 1) / 2) * 34));
        startTimerHz (15);
    }

    bool allowWindowResizing() override                         { return true; }
    juce::ComponentBoundsConstrainer* getBoundsConstrainer() override   { return &constrainer; }
    bool isEditorResizable() override                           { return true; }

    void resized() override
    {
        viewport.setBounds (getLocalBounds());
        auto w = viewport.getMaximumVisibleWidth();
        const int cols = w > 700 ? 3 : 2, rowH = 34, gap = 14;
        auto colW = (w - gap * (cols + 1)) / cols;

        for (int i = 0; i < rows.size(); ++i)
            rows[i]->setBounds (gap + (i % cols) * (colW + gap), gap + (i / cols) * rowH, colW, rowH - 4);

        content.setSize (w, gap * 2 + ((rows.size() + cols - 1) / cols) * rowH);
    }

    void paint (juce::Graphics& g) override  { g.fillAll (juce::Colour (0xff1a171e)); }

private:
    struct Row : public juce::Component
    {
        Row (te::AutomatableParameter& p, juce::Component& parent) : param (p)
        {
            parent.addAndMakeVisible (this);
            name.setText (p.getParameterName(), juce::dontSendNotification);
            name.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.75f));
            name.setFont (juce::FontOptions (12.0f));
            addAndMakeVisible (name);
            slider.setSliderStyle (juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 78, 20);
            slider.setRange (0.0, 1.0, 0.0);
            slider.setValue (p.getCurrentNormalisedValue(), juce::dontSendNotification);
            slider.textFromValueFunction = [this] (double v) { return param.valueToString (param.valueRange.convertFrom0to1 ((float) v)); };
            slider.onValueChange = [this] { if (! syncing) param.setNormalisedParameter ((float) slider.getValue(), juce::sendNotification); };
            slider.setColour (juce::Slider::trackColourId, juce::Colour (0xffff7018));
            slider.setColour (juce::Slider::thumbColourId, juce::Colour (0xffffa060));
            addAndMakeVisible (slider);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            name.setBounds (r.removeFromLeft (juce::jmin (130, r.getWidth() / 3)));
            slider.setBounds (r);
        }

        void sync()
        {
            auto v = (double) param.getCurrentNormalisedValue();
            if (std::abs (v - slider.getValue()) > 1.0e-4 && ! slider.isMouseButtonDown())
            {
                juce::ScopedValueSetter<bool> s (syncing, true);
                slider.setValue (v, juce::sendNotificationSync);
            }
        }

        te::AutomatableParameter& param;
        juce::Label name;
        juce::Slider slider;
        bool syncing = false;
    };

    void timerCallback() override   { for (auto* r : rows) r->sync(); }

    juce::Component content;
    juce::Viewport viewport;
    juce::OwnedArray<Row> rows;
    juce::ComponentBoundsConstrainer constrainer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ParameterEditor)
};

std::unique_ptr<te::Plugin::EditorComponent> makeEditor (te::Plugin& p)
{
    if (auto e = p.createEditor())
        return e;

    if (dynamic_cast<te::ExternalPlugin*> (&p) == nullptr && ! p.getAutomatableParameters().isEmpty())
        return std::make_unique<ParameterEditor> (p);

    return {};
}
} // namespace

PluginWindow::PluginWindow (te::Plugin& p)
    : DocumentWindow (p.getName(), juce::Colours::black, DocumentWindow::closeButton), plugin (p)
{
    setUsingNativeTitleBar (true);
    getConstrainer()->setMinimumOnscreenAmounts (0x10000, 50, 30, 50);
    setEditor (makeEditor (plugin));
    setBoundsConstrained (getLocalBounds() + plugin.windowState->choosePositionForPluginWindow());
    trackBounds = true;
}

PluginWindow::~PluginWindow()
{
    trackBounds = false;
    Session::flushPluginState (plugin);
    setEditor (nullptr);
}

std::unique_ptr<juce::Component> PluginWindow::create (te::Plugin& plugin)
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&plugin))
        if (ext->getAudioPluginInstance() == nullptr)
            return nullptr;

    auto w = std::make_unique<PluginWindow> (plugin);

    if (w->editor == nullptr)
        return nullptr;

    w->setVisible (true);
    w->toFront (true);
    return w;
}

void PluginWindow::setEditor (std::unique_ptr<te::Plugin::EditorComponent> newEditor)
{
    JUCE_AUTORELEASEPOOL
    {
        setConstrainer (nullptr);
        editor = std::move (newEditor);

        if (editor != nullptr)
        {
            setContentNonOwned (editor.get(), true);
            setResizable (editor->allowWindowResizing(), false);

            if (editor->allowWindowResizing())
                setConstrainer (editor->getBoundsConstrainer());
        }
        else
        {
            clearContentComponent();
        }
    }
}

void PluginWindow::recreateEditorAsync()
{
    setEditor (nullptr);
    juce::Timer::callAfterDelay (50, [sp = juce::Component::SafePointer<PluginWindow> (this)]
    {
        if (sp != nullptr)
            sp->setEditor (makeEditor (sp->plugin));
    });
}

void PluginWindow::moved()
{
    if (trackBounds)
    {
        plugin.windowState->lastWindowBounds = getBounds();
        plugin.edit.pluginChanged (plugin);
    }
}

//==============================================================================
std::unique_ptr<juce::Component> AppUIBehaviour::createPluginWindow (te::PluginWindowState& state)
{
    if (auto* ws = dynamic_cast<te::Plugin::WindowState*> (&state))
        return PluginWindow::create (ws->plugin);

    return {};
}

void AppUIBehaviour::recreatePluginWindowContentAsync (te::Plugin& p)
{
    if (auto* w = dynamic_cast<PluginWindow*> (p.windowState->pluginWindow.get()))
        return w->recreateEditorAsync();

    UIBehaviour::recreatePluginWindowContentAsync (p);
}

} // namespace nova
