#include "BrowserPanel.h"
#include "Appearance.h"
#include "core/PluginClassifier.h"

namespace nova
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

    for (auto* b : { &typeButton, &brandButton, &azButton })
        addAndMakeVisible (b);
    typeButton.onClick = [this] { setGroup (Group::type); };
    brandButton.onClick = [this] { setGroup (Group::brand); };
    azButton.onClick = [this] { setGroup (Group::az); };
    typeButton.setTooltip ("Group by what the plugin does: EQ, compressor, reverb, synth...");
    brandButton.setTooltip ("Group by company");

    addAndMakeVisible (scanButton);
    scanButton.onClick = [this] { if (onScanPlugins) onScanPlugins(); };

    addAndMakeVisible (list);
    list.setRowHeight (34);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list.setMultipleSelectionEnabled (false);

    catalog.getKnownPluginList().addChangeListener (this);
    setGroup (Group::type);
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

void BrowserPanel::setGroup (Group g)
{
    group = g;
    typeButton.setToggleState (g == Group::type, juce::dontSendNotification);
    brandButton.setToggleState (g == Group::brand, juce::dontSendNotification);
    azButton.setToggleState (g == Group::az, juce::dontSendNotification);
    refresh();
}

void BrowserPanel::refresh()
{
    auto query = search.getText().trim();
    visible.clear();
    scannedCount = 0;

    std::vector<PluginEntry> matches;
    for (auto& e : catalog.getEntries())
    {
        if (e.format != "Built-in")
            ++scannedCount;
        if (filter == Filter::instruments && ! e.instrument) continue;
        if (filter == Filter::effects && e.instrument) continue;
        if (query.isNotEmpty() && ! (e.name.containsIgnoreCase (query) || e.vendor.containsIgnoreCase (query)
                                     || e.category.containsIgnoreCase (query) || e.type.containsIgnoreCase (query)
                                     || e.brand.containsIgnoreCase (query)))
            continue;
        matches.push_back (e);
    }

    // Favorites first, in every grouping. Open by default: it is the shortlist.
    {
        juce::Array<int> favs;
        for (int i = 0; i < (int) matches.size(); ++i)
            if (catalog.isFavorite (matches[(size_t) i].id))
                favs.add (i);
        if (! favs.isEmpty())
        {
            visible.push_back ({ true, "Favorites", favs.size(), {} });
            if (query.isNotEmpty() || ! collapsed.contains ("Favorites"))
                for (auto i : favs)
                    visible.push_back ({ false, {}, 0, matches[(size_t) i] });
        }
    }

    if (group == Group::az)
    {
        for (auto& e : matches)
            visible.push_back ({ false, {}, 0, e });
    }
    else
    {
        auto keyOf = [this] (const PluginEntry& e) { return group == Group::type ? e.type : e.brand; };
        juce::StringArray keys;
        for (auto& e : matches)
            keys.addIfNotAlreadyThere (keyOf (e));

        if (group == Group::type)
        {
            auto order = [] (const juce::String& k) { auto i = PluginClassifier::allTypes().indexOf (k); return i < 0 ? 999 : i; };
            std::stable_sort (keys.strings.begin(), keys.strings.end(), [&] (auto& x, auto& y) { return order (x) < order (y); });
        }
        else
            keys.sortNatural();

        for (auto& k : keys)
        {
            // Every section starts folded; the user opens the ones they want.
            if (! seenGroups.contains (k))
            {
                seenGroups.add (k);
                collapsed.addIfNotAlreadyThere (k);
            }

            int n = 0;
            for (auto& e : matches) if (keyOf (e) == k) ++n;
            visible.push_back ({ true, k, n, {} });
            if (query.isEmpty() && collapsed.contains (k))
                continue;
            for (auto& e : matches)
                if (keyOf (e) == k)
                    visible.push_back ({ false, {}, 0, e });
        }
    }

    list.updateContent();
    list.repaint();
    resized();
    repaint();
}

void BrowserPanel::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (juce::isPositiveAndBelow (row, (int) visible.size()) && ! visible[(size_t) row].header)
    {
        auto id = visible[(size_t) row].entry.id;
        auto fav = catalog.isFavorite (id);
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu m;
            m.addItem (fav ? "Remove from Favorites" : "Add to Favorites", [this, id, fav] { catalog.setFavorite (id, ! fav); refresh(); });
            m.showMenuAsync ({});
        }
        else if (e.x >= list.getWidth() - 30)
        {
            catalog.setFavorite (id, ! fav);
            refresh();
        }
        return;
    }

    if (juce::isPositiveAndBelow (row, (int) visible.size()) && visible[(size_t) row].header)
    {
        auto& t = visible[(size_t) row].title;
        if (collapsed.contains (t)) collapsed.removeString (t); else collapsed.add (t);
        refresh();
    }
}

void BrowserPanel::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) visible.size()))
        return;

    auto& r = visible[(size_t) row];

    if (r.header)
    {
        g.setColour (Palette::panelRaised.withAlpha (0.8f));
        g.fillRect (0, 1, w, h - 2);
        g.setColour (Appearance::accent());
        juce::Path tri;
        if (! collapsed.contains (r.title) || search.getText().isNotEmpty())
            tri.addTriangle (8.0f, h * 0.5f - 3.0f, 16.0f, h * 0.5f - 3.0f, 12.0f, h * 0.5f + 3.0f);
        else
            tri.addTriangle (9.0f, h * 0.5f - 4.0f, 9.0f, h * 0.5f + 4.0f, 15.0f, h * 0.5f);
        g.fillPath (tri);
        g.setColour (Palette::text.withAlpha (0.85f));
        g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        g.drawText (r.title.toUpperCase(), 24, 0, w - 60, h, juce::Justification::centredLeft, true);
        g.setColour (Palette::textDim);
        g.drawText (juce::String (r.count), w - 40, 0, 32, h, juce::Justification::centredRight);
        return;
    }

    auto& e = r.entry;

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
    auto fmt = e.format == "AudioUnit" ? juce::String ("AU") : e.format;
    auto detail = e.format == "Built-in" ? juce::String ("Built-in  ") + e.type
                : (group == Group::brand ? e.type : e.brand) + "  " + fmt;
    g.drawText (detail, 24, 18, w - 30, 13, juce::Justification::centredLeft, true);

    // A star on the right: filled when favourite. Click it to toggle.
    if (e.format != "Built-in" || true)
    {
        auto fav = catalog.isFavorite (e.id);
        juce::Path star;
        star.addStar ({ (float) w - 16.0f, (float) h * 0.5f }, 5, 3.0f, 7.0f);
        g.setColour (fav ? juce::Colour (0xffe8c25a) : Palette::textDim.withAlpha (0.35f));
        if (fav) g.fillPath (star); else g.strokePath (star, juce::PathStrokeType (1.0f));
    }
}

void BrowserPanel::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    returnKeyPressed (row);
}

void BrowserPanel::returnKeyPressed (int row)
{
    if (juce::isPositiveAndBelow (row, (int) visible.size()) && ! visible[(size_t) row].header && onLoad)
        onLoad (visible[(size_t) row].entry);
}

juce::var BrowserPanel::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    auto row = rows.isEmpty() ? -1 : rows[0];
    return juce::isPositiveAndBelow (row, (int) visible.size()) && ! visible[(size_t) row].header ? juce::var (dragPrefix + visible[(size_t) row].entry.id) : juce::var();
}

juce::String BrowserPanel::getTooltipForRow (int row)
{
    return juce::isPositiveAndBelow (row, (int) visible.size()) && ! visible[(size_t) row].header ? visible[(size_t) row].entry.type + (visible[(size_t) row].entry.category.isNotEmpty() ? " (" + visible[(size_t) row].entry.category + ")" : juce::String()) : juce::String();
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

    r.removeFromTop (4);
    auto groups = r.removeFromTop (22);
    auto gw = groups.getWidth() / 3;
    typeButton.setBounds (groups.removeFromLeft (gw - 2));
    groups.removeFromLeft (3);
    brandButton.setBounds (groups.removeFromLeft (gw - 2));
    groups.removeFromLeft (3);
    azButton.setBounds (groups);

    r.removeFromTop (6);
    scanButton.setBounds (r.removeFromBottom (28).withTrimmedBottom (4));
    if (scannedCount == 0)
        r.removeFromBottom (48);
    list.setBounds (r.withTrimmedBottom (6));
}

} // namespace nova
