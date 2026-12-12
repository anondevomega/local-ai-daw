#pragma once

#include "core/CommandApi.h"
#include "Theme.h"

namespace nova
{
/** Left-hand browser: built-in and scanned plugins plus local audio samples, searchable.
    Double-click loads onto the selected track; drag onto a track or the device chain. */
class BrowserPanel : public juce::Component,
                     private juce::ListBoxModel,
                     private juce::ChangeListener
{
public:
    explicit BrowserPanel (CommandApi&);
    ~BrowserPanel() override;

    std::function<void (const PluginEntry&)> onLoad;
    std::function<void (const juce::String& samplePath)> onLoadSample;
    std::function<void()> onScanPlugins;

    /** Drag descriptions start with these prefixes, followed by the plugin id or sample path. */
    static constexpr const char* dragPrefix = "plugin:";
    static constexpr const char* sampleDragPrefix = "sample:";

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    enum class Filter { all, instruments, effects, samples };
    enum class Group { type, brand, az };
    struct Row
    {
        bool header = false;
        bool isSample = false;
        bool isBrandHeader = false;
        bool brandFavorite = false;
        juce::String title;
        juce::String collapseKey;
        int count = 0;
        PluginEntry entry;
        juce::String sampleName, samplePath, sampleFolder, sampleExt;
    };

    CommandApi& api;
    PluginCatalog& catalog;
    juce::TextEditor search;
    juce::TextButton favFilterButton { "Favorites" },
                     allButton { "All" }, instrumentsButton { "Inst" }, effectsButton { "FX" }, samplesButton { "Samples" },
                     scanButton { "Scan plugins..." }, folderButton { "Sample folder..." },
                     typeButton { "By type" }, brandButton { "By brand" }, azButton { "A-Z" };
    juce::ListBox list { {}, this };
    std::vector<Row> visible;
    Group group = Group::type;
    juce::StringArray seenGroups;   // groups already shown once, so new ones start folded
    juce::StringArray collapsed;   // group titles the user folded away
    Filter filter = Filter::all;
    bool favoritesOnly = false;
    int scannedCount = 0;
    juce::String sampleFolder;
    std::unique_ptr<juce::FileChooser> folderChooser;

    void refresh();
    void setFilter (Filter);
    void setGroup (Group);
    void toggleFavorite (const PluginEntry&);
    void toggleFavoriteBrand (const juce::String& brand);
    void chooseSampleFolder();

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
