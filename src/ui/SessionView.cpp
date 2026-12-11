#include "SessionView.h"

namespace nova
{
static juce::var sargs (std::initializer_list<std::pair<const char*, juce::var>> items)
{
    auto* o = new juce::DynamicObject();
    for (auto& i : items)
        o->setProperty (i.first, i.second);
    return o;
}

SessionView::SessionView (CommandApi& a) : api (a)
{
    setWantsKeyboardFocus (true);
}

void SessionView::visibilityChanged()
{
    if (isVisible()) { refresh(); startTimerHz (8); }
    else stopTimer();
}

void SessionView::timerCallback()  { refresh(); }

void SessionView::refresh()
{
    trackNames.clear();
    for (auto* t : api.getSession().getTracks())
        trackNames.add (t->getName());

    grid.clear();
    auto r = api.execute ("get_scenes");
    if (r.ok)
        if (auto* scenes = r.data.getProperty ("scenes", {}).getArray())
            for (auto& sc : *scenes)
            {
                juce::Array<Cell> row;
                if (auto* slots = sc.getProperty ("slots", {}).getArray())
                    for (auto& s : *slots)
                    {
                        Cell c;
                        c.empty = (bool) s.getProperty ("empty", true);
                        c.name  = s.getProperty ("name", "").toString();
                        c.state = s.getProperty ("state", "").toString();
                        row.add (c);
                    }
                grid.add (row);
            }
    repaint();
}

juce::Rectangle<int> SessionView::cellBounds (int track, int scene) const
{
    return { track * cellWidth, headerHeight + scene * cellHeight, cellWidth, cellHeight };
}

bool SessionView::hit (juce::Point<int> p, int& track, int& scene) const
{
    track = p.x / cellWidth;
    scene = (p.y - headerHeight) / cellHeight;
    return p.y >= headerHeight && track >= 0 && track < trackNames.size() && scene >= 0;
}

void SessionView::paint (juce::Graphics& g)
{
    g.fillAll (Palette::background.withAlpha (0.85f));
    g.setFont (juce::FontOptions (13.0f));

    auto sceneX = trackNames.size() * cellWidth;
    for (int t = 0; t < trackNames.size(); ++t)
    {
        auto h = juce::Rectangle<int> (t * cellWidth, 0, cellWidth, headerHeight).reduced (2);
        g.setColour (Palette::trackColour (t).withAlpha (0.85f));
        g.fillRoundedRectangle (h.toFloat(), 4.0f);
        g.setColour (juce::Colours::black.withAlpha (0.85f));
        g.drawText (trackNames[t], h.reduced (6, 0), juce::Justification::centredLeft, true);
    }

    // Always show a few extra empty rows so there is somewhere to create clips.
    auto rows = juce::jmax (grid.size() + 2, 8);
    for (int s = 0; s < rows; ++s)
    {
        for (int t = 0; t < trackNames.size(); ++t)
        {
            auto b = cellBounds (t, s).reduced (2).toFloat();
            const Cell* c = (s < grid.size() && t < grid[s].size()) ? &grid.getReference (s).getReference (t) : nullptr;

            if (c == nullptr || c->empty)
            {
                g.setColour (Palette::panel.withAlpha (0.7f));
                g.fillRoundedRectangle (b, 4.0f);
            }
            else
            {
                auto col = Palette::trackColour (t);
                bool playing = c->state == "playing", queued = c->state == "queued";
                g.setColour (playing ? col : col.withAlpha (0.55f));
                g.fillRoundedRectangle (b, 4.0f);
                g.setColour (juce::Colours::black.withAlpha (0.85f));
                auto icon = b.removeFromLeft (26).reduced (7);
                if (playing || queued)
                    g.fillRect (icon);                                   // stop square
                else
                {
                    juce::Path p; p.addTriangle (icon.getX(), icon.getY(), icon.getX(), icon.getBottom(), icon.getRight(), icon.getCentreY());
                    g.fillPath (p);
                }
                g.drawText (c->name, b.reduced (2, 0), juce::Justification::centredLeft, true);
            }

            if (s == selScene && t == selTrack)
            {
                g.setColour (Palette::text);
                g.drawRoundedRectangle (cellBounds (t, s).reduced (2).toFloat(), 4.0f, 1.5f);
            }
        }

        auto sb = juce::Rectangle<int> (sceneX, headerHeight + s * cellHeight, sceneWidth, cellHeight).reduced (2).toFloat();
        g.setColour (Palette::panelRaised);
        g.fillRoundedRectangle (sb, 4.0f);
        g.setColour (Palette::textDim);
        juce::Path p; auto ic = sb.withSizeKeepingCentre (12, 12);
        p.addTriangle (ic.getX(), ic.getY(), ic.getX(), ic.getBottom(), ic.getRight(), ic.getCentreY());
        g.fillPath (p);
    }

    auto y = headerHeight + rows * cellHeight + 6;
    g.setColour (Palette::textDim);
    g.drawText ("Stop all", juce::Rectangle<int> (0, y, 90, stopRow), juce::Justification::centredLeft);
    g.drawText ("Click: launch   Double-click an empty slot: new clip   Right-click: delete",
                juce::Rectangle<int> (100, y, 600, stopRow), juce::Justification::centredLeft);
}

void SessionView::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    auto rows = juce::jmax (grid.size() + 2, 8);
    auto sceneX = trackNames.size() * cellWidth;

    if (e.y > headerHeight + rows * cellHeight)
    {
        api.execute ("stop_all_clips");
        return;
    }

    if (e.x >= sceneX && e.x < sceneX + sceneWidth && e.y >= headerHeight)
    {
        auto scene = (e.y - headerHeight) / cellHeight;
        if (scene < grid.size())
            api.execute ("launch_scene", sargs ({ { "scene", scene } }));
        return;
    }

    int t, s;
    if (! hit (e.getPosition(), t, s))
        return;

    selTrack = t; selScene = s;
    bool filled = s < grid.size() && t < grid[s].size() && ! grid[s][t].empty;

    if (filled && e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addItem ("Delete clip", [this, t, s]
        {
            api.execute ("delete_slot_clip", sargs ({ { "track", t }, { "scene", s } }));
            refresh();
        });
        m.showMenuAsync ({});
        return;
    }

    if (filled)
    {
        auto playing = grid[s][t].state == "playing" || grid[s][t].state == "queued";
        api.execute (playing ? "stop_clip" : "launch_clip", sargs ({ { "track", t }, { "scene", s } }));

        auto tracks = api.getSession().getTracks();
        if (onClipSelected && juce::isPositiveAndBelow (t, tracks.size()))
        {
            auto slots = tracks.getUnchecked (t)->getClipSlotList().getClipSlots();
            if (juce::isPositiveAndBelow (s, slots.size()))
                if (auto* clip = slots.getUnchecked (s)->getClip())
                    onClipSelected (clip->itemID);
        }
    }
    refresh();
}

void SessionView::mouseDoubleClick (const juce::MouseEvent& e)
{
    int t, s;
    if (! hit (e.getPosition(), t, s) || (s < grid.size() && t < grid[s].size() && ! grid[s][t].empty))
        return;

    api.execute ("create_slot_clip", sargs ({ { "track", t }, { "scene", s }, { "length_beats", 16.0 } }));
    refresh();
}

} // namespace nova
