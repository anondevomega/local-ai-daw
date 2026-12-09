#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace loopwright
{
namespace te = tracktion;

/** A floating window that shows a plugin's own editor. */
class PluginWindow : public juce::DocumentWindow
{
public:
    explicit PluginWindow (te::Plugin&);
    ~PluginWindow() override;

    static std::unique_ptr<juce::Component> create (te::Plugin&);
    void recreateEditorAsync();

private:
    te::Plugin& plugin;
    std::unique_ptr<te::Plugin::EditorComponent> editor;
    bool trackBounds = false;

    void setEditor (std::unique_ptr<te::Plugin::EditorComponent>);
    void moved() override;
    void closeButtonPressed() override  { plugin.windowState->closeWindowExplicitly(); }
};

/** Tells Tracktion how to open plugin windows. */
class AppUIBehaviour : public te::UIBehaviour
{
public:
    std::unique_ptr<juce::Component> createPluginWindow (te::PluginWindowState&) override;
    void recreatePluginWindowContentAsync (te::Plugin&) override;
};

} // namespace loopwright
