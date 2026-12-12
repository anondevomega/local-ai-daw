#pragma once

#include "core/CommandApi.h"
#include "Theme.h"

namespace nova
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
    enum class Group { type, brand, az };
    struct Row { bool header = false; juce::String title; int count = 0; PluginEntry entry; };

    PluginCatalog& catalog;
    juce::TextEditor search;
    juce::TextButton allButton { "All" }, instrumentsButton { "Instruments" }, effectsButton { "Effects" },
                     scanButton { "Scan plugins..." },
                     typeButton { "By type" }, brandButton { "By brand" }, azButton { "A-Z" };
    juce::ListBox list { {}, this };
    std::vector<Row> visible;
    Group group = Group::type;
    juce::StringArray seenGroups;   // groups already shown once, so new ones start folded
    juce::StringArray collapsed;   // group titles the user folded away
    Filter filter = Filter::all;
    int scannedCount = 0;

    void refresh();
    void setFilter (Filter);
    void setGroup (Group);

    int getNumRows() override   { return (int) visible.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void returnKeyPressed (int row) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>&) override;
    juce::String getTooltipForRow (int row) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
};

} // namespace nova
