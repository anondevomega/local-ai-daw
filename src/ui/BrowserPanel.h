#pragma once

#include "core/CommandApi.h"
#include "Theme.h"

namespace loopwright
{
/** Left-hand browser: built-in and scanned plugins, searchable.
    Double-click loads onto the selected track; drag onto a track or the device chain. */
class BrowserPanel : public juce::Component,
                     private juce::ListBoxModel,
                     private juce::ChangeListener
{
public:
    explicit BrowserPanel (PluginCatalog&);
    ~BrowserPanel() override;

    std::function<void (const PluginEntry&)> onLoad;
    std::function<void()> onScanPlugins;

    /** Drag descriptions start with this prefix, followed by the plugin id. */
    static constexpr const char* dragPrefix = "plugin:";

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    enum class Filter { all, instruments, effects };

    PluginCatalog& catalog;
    juce::TextEditor search;
    juce::TextButton allButton { "All" }, instrumentsButton { "Instruments" }, effectsButton { "Effects" },
                     scanButton { "Scan plugins..." };
    juce::ListBox list { {}, this };
    std::vector<PluginEntry> visible;
    Filter filter = Filter::all;
    int scannedCount = 0;

    void refresh();
    void setFilter (Filter);

    int getNumRows() override   { return (int) visible.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void returnKeyPressed (int row) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>&) override;
    juce::String getTooltipForRow (int row) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
};

} // namespace loopwright
