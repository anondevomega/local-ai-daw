#include "PluginWindow.h"

namespace loopwright
{
PluginWindow::PluginWindow (te::Plugin& p)
    : DocumentWindow (p.getName(), juce::Colours::black, DocumentWindow::closeButton), plugin (p)
{
    setUsingNativeTitleBar (true);
    getConstrainer()->setMinimumOnscreenAmounts (0x10000, 50, 30, 50);
    setEditor (plugin.createEditor());
    setBoundsConstrained (getLocalBounds() + plugin.windowState->choosePositionForPluginWindow());
    trackBounds = true;
}

PluginWindow::~PluginWindow()
{
    trackBounds = false;
    plugin.edit.flushPluginStateIfNeeded (plugin);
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
            sp->setEditor (sp->plugin.createEditor());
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

} // namespace loopwright
