#include "BrowserPanel.h"
#include "Appearance.h"
#include "core/PluginClassifier.h"

namespace nova
{
BrowserPanel::BrowserPanel (CommandApi& a) : api (a), catalog (a.getCatalog())
{
    addAndMakeVisible (search);
    search.setTextToShowWhenEmpty ("Search plugins & samples", Palette::textDim);
    search.onTextChange = [this] { refresh(); };
    search.onEscapeKey = [this] { search.clear(); refresh(); };

    addAndMakeVisible (favFilterButton);
    favFilterButton.setTooltip ("Show only favorite plugins and audio effects");
    favFilterButton.onClick = [this]
    {
        favoritesOnly = ! favoritesOnly;
        favFilterButton.setToggleState (favoritesOnly, juce::dontSendNotification);
        if (favoritesOnly && filter == Filter::samples)
            setFilter (Filter::all);
        else
            refresh();
    };

    for (auto* b : { &allButton, &instrumentsButton, &effectsButton, &samplesButton })
    {
        addAndMakeVisible (b);
        b->setClickingTogglesState (false);
    }
    allButton.onClick = [this] { setFilter (Filter::all); };
    instrumentsButton.onClick = [this] { setFilter (Filter::instruments); };
    effectsButton.onClick = [this] { setFilter (Filter::effects); };
    samplesButton.onClick = [this] { setFilter (Filter::samples); };

    for (auto* b : { &typeButton, &brandButton, &azButton })
        addAndMakeVisible (b);
    typeButton.onClick = [this] { setGroup (Group::type); };
    brandButton.onClick = [this] { setGroup (Group::brand); };
    azButton.onClick = [this] { setGroup (Group::az); };
    typeButton.setTooltip ("Group by what the plugin does: EQ, compressor, reverb, synth...");
    brandButton.setTooltip ("Group by company");

    addAndMakeVisible (scanButton);
    scanButton.onClick = [this] { if (onScanPlugins) onScanPlugins(); };

    addChildComponent (folderButton);
    folderButton.onClick = [this] { chooseSampleFolder(); };
    folderButton.setTooltip ("Choose a folder of audio samples (WAV, AIFF, AIFC, FLAC, MP3, M4A)");

    addAndMakeVisible (list);
    list.setRowHeight (34);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list.setMultipleSelectionEnabled (false);

    catalog.getKnownPluginList().addChangeListener (this);
    setFilter (Filter::all);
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
    samplesButton.setToggleState (f == Filter::samples, juce::dontSendNotification);
    bool isSamples = (f == Filter::samples);
    if (isSamples && favoritesOnly)
    {
        favoritesOnly = false;
        favFilterButton.setToggleState (false, juce::dontSendNotification);
    }
    typeButton.setVisible (! isSamples);
    brandButton.setVisible (! isSamples);
    azButton.setVisible (! isSamples);
    scanButton.setVisible (! isSamples);
    folderButton.setVisible (isSamples);
    refresh();
}

void BrowserPanel::toggleFavorite (const PluginEntry& entry)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("plugin", entry.id);
    o->setProperty ("favorite", ! entry.favorite);
    api.execute ("set_favorite_plugin", juce::var (o));
    refresh();
}

void BrowserPanel::toggleFavoriteBrand (const juce::String& brand)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("brand", brand);
    o->setProperty ("favorite", ! catalog.isFavoriteBrand (brand));
    api.execute ("set_favorite_brand", juce::var (o));
    refresh();
}

void BrowserPanel::chooseSampleFolder()
{
    auto startDir = sampleFolder.isNotEmpty() ? juce::File (sampleFolder)
                                              : juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    folderChooser = std::make_unique<juce::FileChooser> ("Choose sample folder", startDir);
    folderChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                [this] (const juce::FileChooser& fc)
                                {
                                    auto dir = fc.getResult();
                                    if (dir.isDirectory())
                                    {
                                        sampleFolder = dir.getFullPathName();
                                        refresh();
                                    }
                                });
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

    if (filter == Filter::samples)
    {
        auto* o = new juce::DynamicObject();
        if (sampleFolder.isNotEmpty())
            o->setProperty ("folder", sampleFolder);
        if (query.isNotEmpty())
            o->setProperty ("query", query);
        o->setProperty ("limit", 500);

        auto r = api.execute ("list_samples", juce::var (o));
        if (r.ok)
        {
            if (sampleFolder.isEmpty())
                sampleFolder = r.data.getProperty ("folder", {}).toString();
            if (auto* arr = r.data.getProperty ("samples", {}).getArray())
            {
                juce::StringArray folders;
                for (auto& v : *arr)
                    folders.addIfNotAlreadyThere (v.getProperty ("folder", "Samples").toString());
                folders.sortNatural();

                for (auto& folder : folders)
                {
                    auto key = "sample:" + folder;
                    if (! seenGroups.contains (key))
                    {
                        seenGroups.add (key);
                        collapsed.addIfNotAlreadyThere (key);
                    }
                    int count = 0;
                    for (auto& v : *arr)
                        if (v.getProperty ("folder", "Samples").toString() == folder) ++count;
                    Row hdr;
                    hdr.header = true;
                    hdr.isSample = true;
                    hdr.title = folder;
                    hdr.sampleFolder = key;
                    hdr.count = count;
                    visible.push_back (std::move (hdr));

                    if (query.isEmpty() && collapsed.contains (key))
                        continue;

                    for (auto& v : *arr)
                        if (v.getProperty ("folder", "Samples").toString() == folder)
                        {
                            Row row;
                            row.isSample = true;
                            row.sampleName = v.getProperty ("name", {}).toString();
                            row.samplePath = v.getProperty ("path", {}).toString();
                            row.sampleFolder = folder;
                            row.sampleExt = v.getProperty ("extension", {}).toString().trimCharactersAtStart (".").toUpperCase();
                            visible.push_back (std::move (row));
                        }
                }
            }
        }

        list.updateContent();
        list.repaint();
        resized();
        repaint();
        return;
    }

    auto makePluginRow = [] (const PluginEntry& e)
    {
        Row row;
        row.entry = e;
        return row;
    };
    auto makeHeaderRow = [] (const juce::String& title, const juce::String& key, int count, bool isBrand, bool brandFav)
    {
        Row row;
        row.header = true;
        row.isBrandHeader = isBrand;
        row.brandFavorite = brandFav;
        row.title = title;
        row.collapseKey = key;
        row.count = count;
        return row;
    };

    std::vector<PluginEntry> matches, favMatches;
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
        if (e.favorite)
            favMatches.push_back (e);
        matches.push_back (e);
    }

    auto favBrands = catalog.getFavoriteBrands();
    auto appendFavBrands = [&] (const juce::String& keyPrefix)
    {
        for (auto& b : favBrands)
        {
            int n = 0;
            for (auto& e : matches)
                if (e.brand.equalsIgnoreCase (b)) ++n;
            if (n == 0)
                continue;
            auto key = keyPrefix + b;
            if (! seenGroups.contains (key))
            {
                seenGroups.add (key);
                collapsed.addIfNotAlreadyThere (key);
            }
            visible.push_back (makeHeaderRow (b, key, n, true, true));
            if (! collapsed.contains (key) || query.isNotEmpty())
                for (auto& e : matches)
                    if (e.brand.equalsIgnoreCase (b))
                        visible.push_back (makePluginRow (e));
        }
    };

    if (favoritesOnly)
    {
        if (! favMatches.empty())
        {
            const juce::String favKey ("favonly:plugins");
            seenGroups.addIfNotAlreadyThere (favKey);
            visible.push_back (makeHeaderRow ("Favorite Plugins", favKey, (int) favMatches.size(), false, false));
            if (! collapsed.contains (favKey) || query.isNotEmpty())
                for (auto& e : favMatches)
                    visible.push_back (makePluginRow (e));
        }
        appendFavBrands ("favonly:brand:");
    }
    else
    {
        // Show pinned Favorites plugins & favorite brands at the top whenever any exist.
        if (! favMatches.empty())
        {
            const juce::String favKey ("Favorites");
            seenGroups.addIfNotAlreadyThere (favKey);   // starts expanded so favorites are immediately accessible
            visible.push_back (makeHeaderRow ("Favorites", favKey, (int) favMatches.size(), false, false));
            if (! collapsed.contains (favKey) || query.isNotEmpty())
                for (auto& e : favMatches)
                    visible.push_back (makePluginRow (e));
        }
        appendFavBrands ("favbrand:");

        if (group == Group::az)
        {
            for (auto& e : matches)
                visible.push_back (makePluginRow (e));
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
                bool isBrand = (group == Group::brand);
                visible.push_back (makeHeaderRow (k, k, n, isBrand, isBrand && catalog.isFavoriteBrand (k)));
                if (query.isEmpty() && collapsed.contains (k))
                    continue;
                for (auto& e : matches)
                    if (keyOf (e) == k)
                        visible.push_back (makePluginRow (e));
            }
        }
    }

    list.updateContent();
    list.repaint();
    resized();
    repaint();
}

void BrowserPanel::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (row, (int) visible.size()))
        return;

    auto& r = visible[(size_t) row];
    if (r.header)
    {
        if (r.isBrandHeader)
        {
            auto brand = r.title;
            bool isFav = r.brandFavorite;
            if (! e.mods.isPopupMenu() && e.x >= list.getWidth() - 32)
            {
                toggleFavoriteBrand (brand);
                return;
            }
            if (e.mods.isPopupMenu())
            {
                juce::PopupMenu m;
                m.addItem (isFav ? "Remove brand from Favorites" : "Add brand to Favorites",
                           [this, brand] { toggleFavoriteBrand (brand); });
                m.showMenuAsync ({});
                return;
            }
        }

        auto key = r.isSample ? r.sampleFolder : (r.collapseKey.isNotEmpty() ? r.collapseKey : r.title);
        if (collapsed.contains (key)) collapsed.removeString (key); else collapsed.add (key);
        refresh();
        return;
    }

    if (! r.isSample)
    {
        auto entry = r.entry;
        // Clicking the star on the right edge toggles favorite directly.
        if (! e.mods.isPopupMenu() && e.x >= list.getWidth() - 32)
        {
            toggleFavorite (entry);
            return;
        }
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu m;
            m.addItem (entry.favorite ? "Remove from Favorites" : "Add to Favorites", [this, entry] { toggleFavorite (entry); });
            if (entry.brand.isNotEmpty())
            {
                bool bFav = catalog.isFavoriteBrand (entry.brand);
                m.addItem (bFav ? ("Remove " + entry.brand + " from Favorite Brands")
                                : ("Add " + entry.brand + " to Favorite Brands"),
                           [this, brand = entry.brand] { toggleFavoriteBrand (brand); });
            }
            if (onLoad)
            {
                m.addSeparator();
                m.addItem ("Load onto track", [this, entry] { onLoad (entry); });
            }
            m.showMenuAsync ({});
        }
    }
}

static juce::Path makeStarPath (float cx, float cy, float outerR, float innerR)
{
    juce::Path p;
    for (int i = 0; i < 10; ++i)
    {
        float angle = -juce::MathConstants<float>::halfPi + (float) i * juce::MathConstants<float>::pi / 5.0f;
        float rad = (i % 2 == 0) ? outerR : innerR;
        float x = cx + std::cos (angle) * rad;
        float y = cy + std::sin (angle) * rad;
        if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
    }
    p.closeSubPath();
    return p;
}

void BrowserPanel::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) visible.size()))
        return;

    auto& r = visible[(size_t) row];

    if (r.header)
    {
        auto key = r.isSample ? r.sampleFolder : (r.collapseKey.isNotEmpty() ? r.collapseKey : r.title);
        g.setColour (Palette::panelRaised.withAlpha (0.8f));
        g.fillRect (0, 1, w, h - 2);
        g.setColour (Appearance::accent());
        juce::Path tri;
        if (! collapsed.contains (key) || search.getText().isNotEmpty())
            tri.addTriangle (8.0f, (float) h * 0.5f - 3.0f, 16.0f, (float) h * 0.5f - 3.0f, 12.0f, (float) h * 0.5f + 3.0f);
        else
            tri.addTriangle (9.0f, (float) h * 0.5f - 4.0f, 9.0f, (float) h * 0.5f + 4.0f, 15.0f, (float) h * 0.5f);
        g.fillPath (tri);
        g.setColour (Palette::text.withAlpha (0.85f));
        g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        int rightReserve = r.isBrandHeader ? 62 : 40;
        g.drawText (r.title.toUpperCase(), 24, 0, w - 24 - rightReserve, h, juce::Justification::centredLeft, true);
        g.setColour (Palette::textDim);
        g.drawText (juce::String (r.count), w - rightReserve, 0, 28, h, juce::Justification::centredRight);

        if (r.isBrandHeader)
        {
            auto star = makeStarPath ((float) w - 16.0f, (float) h * 0.5f, 5.8f, 2.5f);
            if (r.brandFavorite)
            {
                g.setColour (juce::Colour (0xfffbbf24));
                g.fillPath (star);
            }
            else
            {
                g.setColour (Palette::textDim.withAlpha (0.45f));
                g.strokePath (star, juce::PathStrokeType (1.1f));
            }
        }
        return;
    }

    if (selected)
    {
        g.setColour (Appearance::accent().withAlpha (0.2f));
        g.fillRect (0, 0, w, h);
    }

    if (r.isSample)
    {
        g.setColour (juce::Colour (0xff38bdf8));
        g.fillRoundedRectangle (8.0f, (float) h * 0.5f - 4.0f, 8.0f, 8.0f, 2.0f);
        g.setColour (Palette::text);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (r.sampleName, 24, 3, w - 30, 16, juce::Justification::centredLeft, true);
        g.setColour (Palette::textDim);
        g.setFont (juce::FontOptions (10.5f));
        g.drawText (r.sampleExt + "  " + r.sampleFolder, 24, 18, w - 30, 13, juce::Justification::centredLeft, true);
        return;
    }

    auto& e = r.entry;

    g.setColour (e.instrument ? Appearance::accent() : Palette::textDim);
    g.fillEllipse (10.0f, (float) h * 0.5f - 3.0f, 6.0f, 6.0f);

    g.setColour (Palette::text);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (e.name, 24, 3, w - 54, 16, juce::Justification::centredLeft, true);

    g.setColour (Palette::textDim);
    g.setFont (juce::FontOptions (10.5f));
    auto fmt = e.format == "AudioUnit" ? juce::String ("AU") : e.format;
    auto detail = e.format == "Built-in" ? juce::String ("Built-in  ") + e.type
                : (group == Group::brand ? e.type : e.brand) + "  " + fmt;
    g.drawText (detail, 24, 18, w - 54, 13, juce::Justification::centredLeft, true);

    // Favorite star icon on the right edge of every plugin / audio effect row
    auto star = makeStarPath ((float) w - 16.0f, (float) h * 0.5f, 6.2f, 2.7f);
    if (e.favorite)
    {
        g.setColour (juce::Colour (0xfffbbf24));
        g.fillPath (star);
    }
    else
    {
        g.setColour (Palette::textDim.withAlpha (0.45f));
        g.strokePath (star, juce::PathStrokeType (1.1f));
    }
}

void BrowserPanel::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    returnKeyPressed (row);
}

void BrowserPanel::returnKeyPressed (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) visible.size()) || visible[(size_t) row].header)
        return;
    auto& r = visible[(size_t) row];
    if (r.isSample)
    {
        if (onLoadSample)
            onLoadSample (r.samplePath);
    }
    else if (onLoad)
    {
        onLoad (r.entry);
    }
}

juce::var BrowserPanel::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    auto row = rows.isEmpty() ? -1 : rows[0];
    if (! juce::isPositiveAndBelow (row, (int) visible.size()) || visible[(size_t) row].header)
        return {};
    auto& r = visible[(size_t) row];
    return r.isSample ? juce::var (sampleDragPrefix + r.samplePath)
                      : juce::var (dragPrefix + r.entry.id);
}

juce::String BrowserPanel::getTooltipForRow (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) visible.size()) || visible[(size_t) row].header)
        return {};
    auto& r = visible[(size_t) row];
    if (r.isSample)
        return r.samplePath;
    return r.entry.type + (r.entry.category.isNotEmpty() ? " (" + r.entry.category + ")" : juce::String());
}

void BrowserPanel::paint (juce::Graphics& g)
{
    g.fillAll (Appearance::panel());
    g.setColour (Palette::outline);
    g.drawVerticalLine (getWidth() - 1, 0.0f, (float) getHeight());

    g.setColour (Palette::text);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText ("Browser", 12, 8, getWidth() - 24, 20, juce::Justification::centredLeft);

    if (favoritesOnly && visible.empty())
    {
        g.setColour (Palette::textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawFittedText ("No favorites yet. Click the star on any plugin, audio effect, or brand to pin it here.",
                          juce::Rectangle<int> (12, 130, getWidth() - 24, 48), juce::Justification::topLeft, 3);
    }
    else if (filter == Filter::samples && visible.empty())
    {
        g.setColour (Palette::textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawFittedText ("No audio samples found in this folder. Click Sample folder... to choose one.",
                          juce::Rectangle<int> (12, 130, getWidth() - 24, 48), juce::Justification::topLeft, 3);
    }
    else if (filter != Filter::samples && scannedCount == 0)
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
    auto headerBar = r.removeFromTop (32);
    favFilterButton.setBounds (headerBar.removeFromRight (78).withTrimmedTop (5).withTrimmedBottom (5));
    search.setBounds (r.removeFromTop (26));
    r.removeFromTop (6);

    auto filters = r.removeFromTop (24);
    auto fw = (filters.getWidth() - 9) / 4;
    allButton.setBounds (filters.removeFromLeft (fw));
    filters.removeFromLeft (3);
    instrumentsButton.setBounds (filters.removeFromLeft (fw));
    filters.removeFromLeft (3);
    effectsButton.setBounds (filters.removeFromLeft (fw));
    filters.removeFromLeft (3);
    samplesButton.setBounds (filters);

    r.removeFromTop (4);
    auto groups = r.removeFromTop (22);
    if (filter == Filter::samples)
    {
        folderButton.setBounds (groups);
    }
    else
    {
        auto gw = groups.getWidth() / 3;
        typeButton.setBounds (groups.removeFromLeft (gw - 2));
        groups.removeFromLeft (3);
        brandButton.setBounds (groups.removeFromLeft (gw - 2));
        groups.removeFromLeft (3);
        azButton.setBounds (groups);
    }

    r.removeFromTop (6);
    if (filter != Filter::samples)
    {
        scanButton.setBounds (r.removeFromBottom (28).withTrimmedBottom (4));
        if (scannedCount == 0)
            r.removeFromBottom (48);
    }
    list.setBounds (r.withTrimmedBottom (6));
}

} // namespace nova
