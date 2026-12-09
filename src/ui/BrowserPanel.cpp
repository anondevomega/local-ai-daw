#include "BrowserPanel.h"
#include "Appearance.h"

namespace loopwright
{
BrowserPanel::BrowserPanel (PluginCatalog& c) : catalog (c)
{
    addAndMakeVisible (search);
    search.setTextToShowWhenEmpty ("Search plugins", Palette::textDim);
    search.onTextChange = [this] { refresh(); };
    search.onEscapeKey = [this] { search.clear(); refresh(); };

    for (auto* b : { &allButton, &instrumentsButton, &effectsButton })
    {
        addAndMakeVisible (b);
        b->setClickingTogglesState (false);
    }
    allButton.onClick = [this] { setFilter (Filter::all); };
    instrumentsButton.onClick = [this] { setFilter (Filter::instruments); };
    effectsButton.onClick = [this] { setFilter (Filter::effects); };

    addAndMakeVisible (scanButton);
    scanButton.onClick = [this] { if (onScanPlugins) onScanPlugins(); };

    addAndMakeVisible (list);
    list.setRowHeight (34);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list.setMultipleSelectionEnabled (false);

    catalog.getKnownPluginList().addChangeListener (this);
    setFilter (Filter::all);
}

BrowserPanel::~BrowserPanel()
{
    catalog.getKnownPluginList().removeChangeListener (this);
}

void BrowserPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refresh();
}

void BrowserPanel::setFilter (Filter f)
{
    filter = f;
    allButton.setToggleState (f == Filter::all, juce::dontSendNotification);
    instrumentsButton.setToggleState (f == Filter::instruments, juce::dontSendNotification);
    effectsButton.setToggleState (f == Filter::effects, juce::dontSendNotification);
    refresh();
}

void BrowserPanel::refresh()
{
    auto query = search.getText().trim();
    visible.clear();
    scannedCount = 0;

    for (auto& e : catalog.getEntries())
    {
        if (e.format != "Built-in")
            ++scannedCount;
        if (filter == Filter::instruments && ! e.instrument) continue;
        if (filter == Filter::effects && e.instrument) continue;
        if (query.isNotEmpty() && ! (e.name.containsIgnoreCase (query) || e.vendor.containsIgnoreCase (query)
                                     || e.category.containsIgnoreCase (query)))
            continue;
        visible.push_back (e);
    }

    list.updateContent();
    list.repaint();
    resized();
    repaint();
}

void BrowserPanel::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) visible.size()))
        return;

    auto& e = visible[(size_t) row];

    if (selected)
    {
        g.setColour (Appearance::accent().withAlpha (0.2f));
        g.fillRect (0, 0, w, h);
    }

    g.setColour (e.instrument ? Appearance::accent() : Palette::textDim);
    g.fillEllipse (10.0f, (float) h * 0.5f - 3.0f, 6.0f, 6.0f);

    g.setColour (Palette::text);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (e.name, 24, 3, w - 30, 16, juce::Justification::centredLeft, true);

    g.setColour (Palette::textDim);
    g.setFont (juce::FontOptions (10.5f));
    auto detail = e.format == "Built-in" ? juce::String ("Built-in") : e.vendor + "  " + (e.format == "AudioUnit" ? "AU" : e.format);
    g.drawText (detail, 24, 18, w - 30, 13, juce::Justification::centredLeft, true);
}

void BrowserPanel::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    returnKeyPressed (row);
}

void BrowserPanel::returnKeyPressed (int row)
{
    if (juce::isPositiveAndBelow (row, (int) visible.size()) && onLoad)
        onLoad (visible[(size_t) row]);
}

juce::var BrowserPanel::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    auto row = rows.isEmpty() ? -1 : rows[0];
    return juce::isPositiveAndBelow (row, (int) visible.size()) ? juce::var (dragPrefix + visible[(size_t) row].id) : juce::var();
}

juce::String BrowserPanel::getTooltipForRow (int row)
{
    return juce::isPositiveAndBelow (row, (int) visible.size()) ? visible[(size_t) row].category : juce::String();
}

void BrowserPanel::paint (juce::Graphics& g)
{
    g.fillAll (Appearance::panel());
    g.setColour (Palette::outline);
    g.drawVerticalLine (getWidth() - 1, 0.0f, (float) getHeight());

    g.setColour (Palette::text);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText ("Browser", 12, 8, getWidth() - 24, 20, juce::Justification::centredLeft);

    if (scannedCount == 0)
    {
        g.setColour (Palette::textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawFittedText ("Only built-ins so far. Click Scan plugins to find your VST3 and Audio Units.",
                          juce::Rectangle<int> (12, getHeight() - 82, getWidth() - 24, 40), juce::Justification::topLeft, 3);
    }
}

void BrowserPanel::resized()
{
    auto r = getLocalBounds().reduced (10, 0);
    r.removeFromTop (32);
    search.setBounds (r.removeFromTop (26));
    r.removeFromTop (6);

    auto filters = r.removeFromTop (24);
    auto w = filters.getWidth() / 3;
    allButton.setBounds (filters.removeFromLeft (w - 2));
    filters.removeFromLeft (3);
    instrumentsButton.setBounds (filters.removeFromLeft (w + 4));
    filters.removeFromLeft (3);
    effectsButton.setBounds (filters);

    r.removeFromTop (6);
    scanButton.setBounds (r.removeFromBottom (28).withTrimmedBottom (4));
    if (scannedCount == 0)
        r.removeFromBottom (48);
    list.setBounds (r.withTrimmedBottom (6));
}

} // namespace loopwright
