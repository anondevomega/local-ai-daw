#include "ArrangementView.h"
#include "KeyUtil.h"
#include "BrowserPanel.h"
#include "Appearance.h"

namespace nova
{
namespace
{
juce::var args (std::initializer_list<std::pair<const char*, juce::var>> items)
{
    auto* o = new juce::DynamicObject();
    for (auto& [k, v] : items)
        o->setProperty (k, v);
    return juce::var (o);
}

void drawBeatGrid (juce::Graphics& g, juce::Rectangle<int> area, double pixelsPerBeat, int originX, int beatsPerBar)
{
    auto firstBeat = juce::jmax (0, (int) std::floor ((area.getX() - originX) / pixelsPerBeat));
    auto lastBeat = (int) std::ceil ((area.getRight() - originX) / pixelsPerBeat);
    auto showBeats = pixelsPerBeat >= 10.0;

    for (int b = firstBeat; b <= lastBeat; ++b)
    {
        auto isBar = b % beatsPerBar == 0;
        if (! isBar && ! showBeats)
            continue;

        auto x = (float) (originX + b * pixelsPerBeat);
        g.setColour (isBar ? Palette::gridBar : Palette::grid);
        g.drawVerticalLine ((int) x, (float) area.getY(), (float) area.getBottom());
    }
}
} // namespace

//==============================================================================
class ArrangementView::Overview : public juce::Component
{
public:
    explicit Overview (ArrangementView& o) : owner (o) {}

    double totalBeats() const
    {
        auto& s = owner.session();
        return juce::jmax ((double) s.getBeatsPerBar() * 8.0, s.secondsToBeats (s.getEdit().getLength().inSeconds()) + s.getBeatsPerBar());
    }

    juce::Rectangle<int> area() const   { return getLocalBounds().withTrimmedLeft (headerWidth).reduced (0, 4); }
    int beatToX (double b) const        { auto a = area(); return a.getX() + juce::roundToInt (b / totalBeats() * a.getWidth()); }
    double xToBeat (int x) const        { auto a = area(); return (x - a.getX()) * totalBeats() / juce::jmax (1, a.getWidth()); }

    juce::Rectangle<int> viewRect() const
    {
        auto a = area();
        auto b0 = juce::jmax (0.0, owner.xToBeats (owner.viewport.getViewPositionX() + headerWidth));
        auto b1 = owner.xToBeats (owner.viewport.getViewPositionX() + owner.viewport.getViewWidth());
        auto x0 = beatToX (b0), x1 = juce::jmax (x0 + 6, beatToX (juce::jmin (b1, totalBeats())));
        return { x0, a.getY(), x1 - x0, a.getHeight() };
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Appearance::panel());
        auto a = area();
        g.setColour (Palette::textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText ("Overview", 10, 0, headerWidth - 10, getHeight(), juce::Justification::centredLeft, false);

        auto& s = owner.session();
        auto tracks = s.getTracks();
        auto n = juce::jmax (1, tracks.size());
        auto rowH = (float) a.getHeight() / (float) n;
        for (int t = 0; t < tracks.size(); ++t)
            for (auto* c : Session::getClipsInOrder (*tracks.getUnchecked (t)))
            {
                auto x0 = beatToX (c->getStartBeat().inBeats()), x1 = beatToX (c->getEndBeat().inBeats());
                g.setColour (Palette::trackColour (t).withAlpha (0.85f));
                g.fillRect ((float) x0, (float) a.getY() + t * rowH, (float) juce::jmax (1, x1 - x0), juce::jmax (1.0f, rowH - 0.5f));
            }

        auto v = viewRect();
        g.setColour (Appearance::accent().withAlpha (0.22f));
        g.fillRect (v);
        g.setColour (Appearance::accent());
        g.drawRect (v, 1);

        auto px = beatToX (owner.playheadBeats());
        g.setColour (Palette::text);
        g.drawVerticalLine (px, (float) a.getY(), (float) a.getBottom());
        g.setColour (Palette::outline);
        g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto v = viewRect();
        mode = std::abs (e.x - v.getX()) < 6 ? leftEdge : std::abs (e.x - v.getRight()) < 6 ? rightEdge : v.contains (e.getPosition()) ? move : jump;
        grabOffset = xToBeat (e.x) - owner.xToBeats (owner.viewport.getViewPositionX() + headerWidth);
        if (mode == jump)
        {
            // Centre the view on the clicked spot.
            grabOffset = (owner.xToBeats (owner.viewport.getViewPositionX() + owner.viewport.getViewWidth()) - owner.xToBeats (owner.viewport.getViewPositionX() + headerWidth)) / 2.0;
            mode = move;
            mouseDrag (e);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto beat = xToBeat (e.x);
        auto& vp = owner.viewport;
        auto firstVisible = owner.xToBeats (vp.getViewPositionX() + headerWidth);
        auto lastVisible = owner.xToBeats (vp.getViewPositionX() + vp.getViewWidth());

        if (mode == move)
        {
            vp.setViewPosition (juce::jmax (0, owner.beatsToX (juce::jmax (0.0, beat - grabOffset)) - headerWidth), vp.getViewPositionY());
        }
        else if (mode == leftEdge || mode == rightEdge)
        {
            auto first = mode == leftEdge ? juce::jmin (beat, lastVisible - 1.0) : firstVisible;
            auto last  = mode == rightEdge ? juce::jmax (beat, firstVisible + 1.0) : lastVisible;
            auto avail = (double) juce::jmax (100, vp.getViewWidth() - headerWidth);
            owner.pixelsPerBeat = juce::jlimit (2.0, 240.0, avail / juce::jmax (1.0, last - first));
            owner.updateContentSize();
            vp.setViewPosition (juce::jmax (0, owner.beatsToX (juce::jmax (0.0, first)) - headerWidth), vp.getViewPositionY());
        }
        owner.needsUpdate = true;
        repaint();
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        auto v = viewRect();
        setMouseCursor (std::abs (e.x - v.getX()) < 6 || std::abs (e.x - v.getRight()) < 6 ? juce::MouseCursor::LeftRightResizeCursor
                                                                                           : juce::MouseCursor::NormalCursor);
    }

private:
    enum Mode { jump, move, leftEdge, rightEdge };
    ArrangementView& owner;
    Mode mode = jump;
    double grabOffset = 0;
};

class ArrangementView::Ruler : public juce::Component
{
public:
    explicit Ruler (ArrangementView& o) : owner (o) {}

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Appearance::panel());
        auto viewX = owner.viewport.getViewPositionX();
        auto origin = headerWidth - viewX;
        auto& s = owner.session();
        auto perBar = s.getBeatsPerBar();
        auto& tc = s.getTransport();

        // Loop region
        auto loop = tc.getLoopRange();
        if (loop.getLength().inSeconds() > 0.0)
        {
            auto x1 = origin + (int) (s.secondsToBeats (loop.getStart().inSeconds()) * owner.pixelsPerBeat);
            auto x2 = origin + (int) (s.secondsToBeats (loop.getEnd().inSeconds()) * owner.pixelsPerBeat);
            g.setColour (Appearance::accent().withAlpha (tc.looping.get() ? 0.35f : 0.12f));
            g.fillRect (juce::Rectangle<int> (x1, 0, x2 - x1, 6));
        }

        // Bar numbers
        g.setFont (juce::FontOptions (11.0f));
        auto barWidth = owner.pixelsPerBeat * perBar;
        auto step = juce::jmax (1, (int) std::ceil (36.0 / barWidth));
        auto firstBar = juce::jmax (0, (int) std::floor ((headerWidth - origin) / barWidth));

        for (int bar = firstBar;; ++bar)
        {
            auto x = origin + (int) (bar * barWidth);
            if (x > getWidth())
                break;
            if (bar % step != 0 || x < headerWidth)
                continue;

            g.setColour (Palette::gridBar);
            g.drawVerticalLine (x, (float) getHeight() - 8.0f, (float) getHeight());
            g.setColour (Palette::textDim);
            g.drawText (juce::String (bar + 1), x + 3, 6, 40, getHeight() - 8, juce::Justification::centredLeft, false);
        }

        // Playhead marker
        auto px = origin + (int) (owner.playheadBeats() * owner.pixelsPerBeat);
        if (px >= headerWidth)
        {
            juce::Path tri;
            tri.addTriangle ((float) px - 5.0f, 0.0f, (float) px + 5.0f, 0.0f, (float) px, 8.0f);
            g.setColour (Palette::text);
            g.fillPath (tri);
        }

        g.setColour (Palette::textDim);
        g.drawText ("Arrangement", 10, 0, headerWidth - 10, getHeight(), juce::Justification::centredLeft, false);
        g.setColour (Palette::outline);
        g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
    }

    void mouseDown (const juce::MouseEvent& e) override   { seek (e); }
    void mouseDrag (const juce::MouseEvent& e) override   { seek (e); }

private:
    ArrangementView& owner;

    void seek (const juce::MouseEvent& e)
    {
        if (e.x < headerWidth)
            return;
        auto beats = owner.xToBeats (e.x + owner.viewport.getViewPositionX());
        owner.api.execute ("set_position", args ({ { "beats", juce::jmax (0.0, std::round (beats * 4.0) / 4.0) } }));
        repaint();
    }
};

//==============================================================================
class ArrangementView::Lanes : public juce::Component,
                               public juce::DragAndDropTarget
{
public:
    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        return d.description.toString().startsWith (BrowserPanel::dragPrefix);
    }

    void itemDragMove (const SourceDetails& d) override
    {
        dropTrack = d.localPosition.y / laneHeight;
        repaint();
    }

    void itemDragExit (const SourceDetails&) override   { dropTrack = -2; repaint(); }

    void itemDropped (const SourceDetails& d) override
    {
        auto t = d.localPosition.y / laneHeight;
        dropTrack = -2;
        repaint();
        if (owner.onPluginDropped)
            owner.onPluginDropped (t < owner.session().getTracks().size() ? t : -1,
                                   d.description.toString().fromFirstOccurrenceOf (BrowserPanel::dragPrefix, false, false));
    }

    explicit Lanes (ArrangementView& o) : owner (o) { setWantsKeyboardFocus (false); }

    void paint (juce::Graphics& g) override
    {
        auto& s = owner.session();
        auto tracks = s.getTracks();
        auto clip = g.getClipBounds();
        auto viewX = owner.viewport.getViewPositionX();
        auto ppb = owner.pixelsPerBeat;

        g.fillAll (Appearance::lane());

        // Everything that scrolls is drawn only right of the sticky track headers.
        g.saveState();
        g.reduceClipRegion (juce::Rectangle<int> (viewX + headerWidth, 0, getWidth(), getHeight()));

        for (int i = 0; i < tracks.size(); ++i)
        {
            auto lane = juce::Rectangle<int> (0, i * laneHeight, getWidth(), laneHeight);
            if (! lane.intersects (clip))
                continue;

            if (i == owner.selectedTrack)
            {
                g.setColour (Appearance::laneSelected());
                g.fillRect (lane);
            }
            drawBeatGrid (g, lane.withTrimmedLeft (headerWidth), ppb, headerWidth, s.getBeatsPerBar());
            g.setColour (Palette::outline.withAlpha (0.6f));
            g.drawHorizontalLine (lane.getBottom() - 1, 0.0f, (float) getWidth());

            for (auto* c : Session::getClipsInOrder (*tracks.getUnchecked (i)))
                drawClip (g, *c, i);
        }

        auto below = juce::Rectangle<int> (0, tracks.size() * laneHeight, getWidth(), getHeight());
        drawBeatGrid (g, below.withTrimmedLeft (headerWidth).withHeight (getHeight()), ppb, headerWidth, s.getBeatsPerBar());

        if (tracks.isEmpty())
        {
            g.setColour (Palette::textDim);
            g.setFont (juce::FontOptions (15.0f));
            g.drawText ("Double-click here or right-click to add a track",
                        juce::Rectangle<int> (viewX + headerWidth, 40, owner.viewport.getViewWidth() - headerWidth, 30),
                        juce::Justification::centred, false);
        }

        // Playhead with a soft glow
        auto px = owner.beatsToX (owner.playheadBeats());
        for (int i = 3; i >= 1; --i)
        {
            g.setColour (Appearance::accent().withAlpha (0.07f * (float) (4 - i)));
            g.fillRect (px - i * 2, 0, i * 4 + 1, getHeight());
        }
        g.setColour (Appearance::accent().brighter (0.5f));
        g.drawVerticalLine (px, 0.0f, (float) getHeight());
        g.restoreState();

        // Sticky headers, drawn last so clips scroll under them.
        for (int i = 0; i < tracks.size(); ++i)
            drawHeader (g, *tracks.getUnchecked (i), i, viewX);

        if (dropTrack >= 0)
        {
            g.setColour (Appearance::accent());
            g.drawRect (juce::Rectangle<int> (viewX, juce::jmin (dropTrack, tracks.size()) * laneHeight,
                                              owner.viewport.getViewWidth(), laneHeight), 2);
        }

        g.setColour (Appearance::panel());
        g.fillRect (viewX, tracks.size() * laneHeight, headerWidth, getHeight());
        g.setColour (Palette::outline);
        g.drawVerticalLine (viewX + headerWidth - 1, 0.0f, (float) getHeight());
    }

    //==============================================================================
    void mouseDown (const juce::MouseEvent& e) override
    {
        grabOwnerFocus();
        drag = {};
        auto viewX = owner.viewport.getViewPositionX();
        auto trackIndex = e.y / laneHeight;
        auto* track = owner.session().getTrack (trackIndex);

        if (e.x - viewX < headerWidth)
        {
            if (track == nullptr)
            {
                owner.setSelection (-1, {});
                if (e.mods.isPopupMenu())
                    owner.showAddTrackMenu();
                return;
            }

            owner.setSelection (trackIndex, {});
            auto local = e.getPosition().translated (-viewX, -trackIndex * laneHeight);

            if (! compact() && (volRect().contains (local) || panRect().contains (local)))
            {
                auto* vp = track->getVolumePlugin();
                bool isPan = panRect().contains (local);
                if (e.mods.isAltDown())          // Option-click resets
                {
                    if (isPan) setPan (trackIndex, 0.0); else setVolume (trackIndex, 0.0);
                    return;
                }
                hdrDrag = { trackIndex, isPan, vp == nullptr ? 0.0 : (isPan ? (double) vp->getPan() : (double) vp->getVolumeDb()) };
            }
            else if (muteRect().contains (local))
                owner.api.execute ("set_track_mute", args ({ { "track", trackIndex }, { "mute", ! track->isMuted (false) } }));
            else if (soloRect().contains (local))
                owner.api.execute ("set_track_solo", args ({ { "track", trackIndex }, { "solo", ! track->isSolo (false) } }));
            else if (e.mods.isPopupMenu())
                showTrackMenu (trackIndex);
            return;
        }

        if (track == nullptr)
        {
            owner.setSelection (-1, {});
            if (e.mods.isPopupMenu())
                owner.showAddTrackMenu();
            repaint();
            return;
        }

        auto* hit = clipAt (*track, e.x);

        if (hit != nullptr && e.mods.isShiftDown() && ! e.mods.isPopupMenu())
        {
            // Shift-click adds or removes a clip from the selection.
            if (owner.selectedClips.contains (hit->itemID)) owner.selectedClips.removeFirstMatchingValue (hit->itemID);
            else                                            owner.selectedClips.addIfNotAlreadyThere (hit->itemID);
            owner.selectedTrack = trackIndex;
            owner.selectedClip = hit->itemID;
            repaint();
            if (owner.onSelectionChanged)
                owner.onSelectionChanged();
            return;
        }

        // Clicking a clip that is already part of a multi-selection keeps the selection.
        if (hit != nullptr && owner.selectedClips.size() > 1 && owner.selectedClips.contains (hit->itemID))
        {
            owner.selectedTrack = trackIndex;
            owner.selectedClip = hit->itemID;
        }
        else
        {
            owner.setSelection (trackIndex, hit != nullptr ? hit->itemID : te::EditItemID());
        }

        // Like Ableton: a click anywhere in the lanes moves the play position, so Space starts from there.
        if (! e.mods.isPopupMenu())
            owner.api.execute ("set_position", args ({ { "beats", juce::jmax (0.0, std::round (owner.xToBeats (e.x) * 4.0) / 4.0) } }));

        if (hit != nullptr)
        {
            drag.clip = hit->itemID;
            drag.startBeats = hit->getStartBeat().inBeats();
            drag.track = trackIndex;
            drag.grabOffsetBeats = owner.xToBeats (e.x) - drag.startBeats;

            if (e.mods.isPopupMenu())
                showClipMenu();
        }
        else if (e.mods.isPopupMenu())
        {
            owner.showAddTrackMenu();
        }

        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (hdrDrag.track >= 0)
        {
            auto steps = (double) -e.getDistanceFromDragStartY();
            if (hdrDrag.pan) setPan (hdrDrag.track, hdrDrag.start + steps * (e.mods.isShiftDown() ? 0.002 : 0.02));
            else             setVolume (hdrDrag.track, hdrDrag.start + steps * (e.mods.isShiftDown() ? 0.05 : 0.25));
            return;
        }

        if (! drag.clip.isValid() || e.mods.isPopupMenu())
            return;

        auto snap = e.mods.isAltDown() ? 0.25 : 1.0;
        auto beats = std::round ((owner.xToBeats (e.x) - drag.grabOffsetBeats) / snap) * snap;
        drag.previewStart = juce::jmax (0.0, beats);
        drag.previewTrack = juce::jlimit (0, juce::jmax (0, owner.session().getTracks().size() - 1), e.y / laneHeight);
        drag.moved = drag.moved || e.getDistanceFromDragStart() > 3;
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (hdrDrag.track >= 0) { hdrDrag = {}; return; }

        if (drag.clip.isValid() && drag.moved)
        {
            auto [t, c] = owner.locateClip (drag.clip);
            if (t >= 0)
            {
                auto a = args ({ { "track", t }, { "clip", c }, { "start_beats", drag.previewStart } });
                if (drag.previewTrack != t)
                    a.getDynamicObject()->setProperty ("to_track", drag.previewTrack);
                owner.api.execute ("move_clip", a);
            }
        }
        drag = {};
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        auto viewX = owner.viewport.getViewPositionX();
        auto trackIndex = e.y / laneHeight;
        auto* track = owner.session().getTrack (trackIndex);

        if (track == nullptr)
        {
            owner.api.execute ("create_track", args ({ { "kind", "midi" } }));
            return;
        }

        if (e.x - viewX < headerWidth)
        {
            auto local = e.getPosition().translated (-viewX, -trackIndex * laneHeight);
            if (! compact() && volRect().contains (local))
                promptVolume (trackIndex);
            else if (! compact() && panRect().contains (local))
                setPan (trackIndex, 0.0);
            else if (nameRect().contains (local))
                renameTrack (trackIndex);
            return;
        }

        if (clipAt (*track, e.x) == nullptr && Session::getKind (*track) == TrackKind::midi)
        {
            auto perBar = owner.session().getBeatsPerBar();
            auto bar = std::floor (juce::jmax (0.0, owner.xToBeats (e.x)) / perBar) * perBar;
            auto r = owner.api.execute ("create_midi_clip", args ({ { "track", trackIndex }, { "start_beats", bar }, { "length_beats", (double) perBar } }));
            if (r.ok)
                if (auto* c = Session::getClipsInOrder (*track)[(size_t) (int) r.data["index"]])
                    owner.setSelection (trackIndex, c->itemID);
        }
    }

    void mouseMagnify (const juce::MouseEvent& e, float scale) override
    {
        // Pinch zooms time; hold Option/Alt or Shift while pinching to zoom the track heights instead.
        if (e.mods.isAltDown() || e.mods.isShiftDown())
            owner.setLaneHeight ((int) std::round (laneHeight * scale), e.y);
        else
            owner.setZoom (owner.pixelsPerBeat * scale, e.x - owner.viewport.getViewPositionX());
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        {
            auto viewX = owner.viewport.getViewPositionX();
            auto ti = e.y / laneHeight;
            auto local = e.getPosition().translated (-viewX, -ti * laneHeight);
            auto* tr = owner.session().getTrack (ti);
            if (tr != nullptr && ! compact() && e.x - viewX < headerWidth && (volRect().contains (local) || panRect().contains (local)))
            {
                if (auto* vp = tr->getVolumePlugin())
                {
                    auto notches = (w.deltaY > 0 ? 1.0 : -1.0) * std::ceil (std::abs (w.deltaY) * 10.0);
                    if (volRect().contains (local)) setVolume (ti, (double) vp->getVolumeDb() + notches * (e.mods.isShiftDown() ? 0.1 : 0.5));
                    else                            setPan (ti, (double) vp->getPan() + notches * (e.mods.isShiftDown() ? 0.02 : 0.04));
                }
                return;
            }
        }

        if (e.mods.isAltDown())
            owner.setLaneHeight ((int) std::round (laneHeight * (w.deltaY > 0 ? 1.1 : 1.0 / 1.1)) + (w.deltaY > 0 ? 1 : -1), e.y);
        else if (e.mods.isCommandDown())
            owner.setZoom (owner.pixelsPerBeat * (w.deltaY > 0 ? 1.15 : 1.0 / 1.15), e.x - owner.viewport.getViewPositionX());
        else
            Component::mouseWheelMove (e, w);
    }

private:
    ArrangementView& owner;
    int dropTrack = -2;

    struct Drag
    {
        te::EditItemID clip;
        int track = -1, previewTrack = -1;
        double startBeats = 0, previewStart = 0, grabOffsetBeats = 0;
        bool moved = false;
    } drag;

    static bool compact()  { return laneHeight < 52; }
    static juce::Rectangle<int> nameRect()  { return compact() ? juce::Rectangle<int> { 12, (laneHeight - 18) / 2, headerWidth - 84, 18 } : juce::Rectangle<int> { 14, 8, headerWidth - 24, 20 }; }
    static juce::Rectangle<int> muteRect()  { return compact() ? juce::Rectangle<int> { headerWidth - 66, (laneHeight - 18) / 2, 26, 18 } : juce::Rectangle<int> { 14, laneHeight - 30, 24, 20 }; }
    static juce::Rectangle<int> volRect()   { return { 72, laneHeight - 30, 58, 20 }; }
    static juce::Rectangle<int> panRect()   { return { 134, laneHeight - 30, 50, 20 }; }

    // Dragging a header's volume or pan (like the BPM box: drag up/down, Shift = fine).
    struct HeaderDrag { int track = -1; bool pan = false; double start = 0.0; } hdrDrag;

    static juce::String panText (double p)
    {
        auto n = juce::roundToInt (std::abs (p) * 50.0);
        return n == 0 ? juce::String ("C") : (p < 0 ? "L" : "R") + juce::String (n);
    }

    void setVolume (int track, double db)
    {
        owner.api.execute ("set_track_volume", args ({ { "track", track }, { "volume_db", std::round (juce::jlimit (-70.0, 6.0, db) * 10.0) / 10.0 } }));
        repaint();
    }

    void setPan (int track, double p)
    {
        owner.api.execute ("set_track_pan", args ({ { "track", track }, { "pan", std::round (juce::jlimit (-1.0, 1.0, p) * 50.0) / 50.0 } }));
        repaint();
    }

    static juce::Rectangle<int> soloRect()  { return compact() ? juce::Rectangle<int> { headerWidth - 36, (laneHeight - 18) / 2, 26, 18 } : juce::Rectangle<int> { 42, laneHeight - 30, 24, 20 }; }

    void grabOwnerFocus()   { owner.grabKeyboardFocus(); }

    te::Clip* clipAt (te::AudioTrack& t, int x)
    {
        auto beats = owner.xToBeats (x);
        for (auto* c : Session::getClipsInOrder (t))
        {
            auto r = c->getEditBeatRange();
            if (beats >= r.getStart().inBeats() && beats < r.getEnd().inBeats())
                return c;
        }
        return nullptr;
    }

    void drawClip (juce::Graphics& g, te::Clip& c, int trackIndex)
    {
        auto range = c.getEditBeatRange();
        auto start = range.getStart().inBeats();
        auto laneY = trackIndex * laneHeight;
        auto beingDragged = drag.moved && drag.clip == c.itemID;

        if (beingDragged)
        {
            start = drag.previewStart;
            laneY = drag.previewTrack * laneHeight;
        }

        auto x = owner.beatsToX (start);
        auto w = juce::jmax (4, juce::roundToInt (range.getLength().inBeats() * owner.pixelsPerBeat));
        auto r = juce::Rectangle<int> (x, laneY + 3, w, laneHeight - 7);
        auto colour = Palette::trackColour (trackIndex);
        auto selected = owner.isClipSelected (c.itemID);

        if (selected)
        {
            for (int i = 3; i >= 1; --i)
            {
                g.setColour (colour.withAlpha (0.10f));
                g.fillRoundedRectangle (r.expanded (i * 2).toFloat(), 6.0f);
            }
        }

        auto body = r.toFloat();
        g.setGradientFill (juce::ColourGradient (colour.withAlpha (beingDragged ? 0.6f : 0.42f), 0.0f, body.getY(),
                                                 colour.withAlpha (beingDragged ? 0.35f : 0.18f), 0.0f, body.getBottom(), false));
        g.fillRoundedRectangle (body, 4.0f);
        g.setGradientFill (juce::ColourGradient (colour.brighter (0.15f), 0.0f, body.getY(),
                                                 colour.darker (0.2f), 0.0f, body.getY() + 16.0f, false));
        g.fillRoundedRectangle (r.removeFromTop (16).toFloat(), 4.0f);
        g.setColour (Palette::background);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (c.getName(), juce::Rectangle<int> (x + 4, laneY + 3, w - 8, 16), juce::Justification::centredLeft, true);

        if (auto* mc = dynamic_cast<te::MidiClip*> (&c))
        {
            auto& notes = mc->getSequence().getNotes();
            if (! notes.isEmpty())
            {
                int lo = 127, hi = 0;
                for (auto* n : notes)
                {
                    lo = juce::jmin (lo, n->getNoteNumber());
                    hi = juce::jmax (hi, n->getNoteNumber());
                }
                auto span = juce::jmax (12, hi - lo + 1);
                auto area = r.reduced (2, 4).toFloat();
                auto noteH = juce::jmax (2.0f, area.getHeight() / (float) span);

                g.setColour (colour.brighter (0.4f));
                for (auto* n : notes)
                {
                    auto nx = area.getX() + (float) (n->getStartBeat().inBeats() * owner.pixelsPerBeat);
                    auto nw = juce::jmax (2.0f, (float) (n->getLengthBeats().inBeats() * owner.pixelsPerBeat) - 1.0f);
                    auto ny = area.getBottom() - (float) (n->getNoteNumber() - lo + 1) * area.getHeight() / (float) span;
                    if (nx < area.getRight())
                        g.fillRect (nx, ny, juce::jmin (nw, area.getRight() - nx), noteH);
                }
            }
        }

        if (selected)
        {
            g.setColour (Palette::text);
            g.drawRoundedRectangle (juce::Rectangle<int> (x, laneY + 3, w, laneHeight - 7).toFloat(), 3.0f, 1.5f);
        }
    }

    void drawHeader (juce::Graphics& g, te::AudioTrack& t, int index, int viewX)
    {
        auto r = juce::Rectangle<int> (viewX, index * laneHeight, headerWidth, laneHeight);
        g.setColour (index == owner.selectedTrack ? Palette::panelRaised.withAlpha (juce::jmax (0.85f, Appearance::get().getPanelOpacity()))
                                                  : Appearance::panel());
        g.fillRect (r);
        g.setGradientFill (juce::ColourGradient (Palette::trackColour (index), 0.0f, (float) r.getY(),
                                                 Palette::trackColour (index).withAlpha (0.45f), 0.0f, (float) r.getBottom(), false));
        g.fillRect (r.withWidth (5));
        g.setColour (Palette::outline);
        g.drawHorizontalLine (r.getBottom() - 1, (float) r.getX(), (float) r.getRight());

        auto local = [&] (juce::Rectangle<int> lr) { return lr.translated (r.getX(), r.getY()); };

        g.setColour (Palette::text);
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawText (t.getName(), local (nameRect()), juce::Justification::centredLeft, true);

        g.setColour (Palette::textDim);
        g.setFont (juce::FontOptions (11.0f));
        auto* vol = t.getVolumePlugin();
        juce::String instrumentName;
        for (auto* d : Session::getDevices (t))
            if (d->isSynth())
                instrumentName = d->getName();
        auto info = (instrumentName.isNotEmpty() ? instrumentName
                                                 : juce::String (Session::getKind (t) == TrackKind::midi ? "MIDI, no instrument" : "Audio"))
;
        if (! compact())
            g.drawText (info, local ({ 14, 28, headerWidth - 24, 14 }), juce::Justification::centredLeft, true);

        auto drawToggle = [&] (juce::Rectangle<int> lr, const juce::String& label, bool on, juce::Colour onColour)
        {
            auto b = local (lr).toFloat();
            g.setColour (on ? onColour : Palette::panelRaised);
            g.fillRoundedRectangle (b, 3.0f);
            g.setColour (Palette::outline);
            g.drawRoundedRectangle (b, 3.0f, 1.0f);
            g.setColour (on ? Palette::background : Palette::textDim);
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText (label, b, juce::Justification::centred, false);
        };
        if (! compact())
        {
            auto db = vol != nullptr ? (double) vol->getVolumeDb() : 0.0;
            auto pan = vol != nullptr ? (double) vol->getPan() : 0.0;
            auto vr = local (volRect()).toFloat(), pr = local (panRect()).toFloat();
            for (auto b : { vr, pr })
            {
                g.setColour (Palette::background.withAlpha (0.75f));
                g.fillRoundedRectangle (b, 3.0f);
                g.setColour (Palette::outline);
                g.drawRoundedRectangle (b, 3.0f, 1.0f);
            }
            // Level fill: -60 dB .. +6 dB across the box; pan fills from the centre.
            g.setColour (Palette::trackColour (index).withAlpha (0.55f));
            g.fillRoundedRectangle (vr.withWidth (vr.getWidth() * (float) juce::jlimit (0.0, 1.0, (db + 60.0) / 66.0)).reduced (1.0f), 2.0f);
            auto mid = pr.getCentreX();
            g.fillRect (juce::Rectangle<float> (pan < 0 ? mid + (float) pan * pr.getWidth() * 0.5f : mid, pr.getY() + 1.0f,
                                                (float) std::abs (pan) * pr.getWidth() * 0.5f, pr.getHeight() - 2.0f));
            g.setColour (Palette::text);
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText (juce::String (db, 1) + " dB", vr, juce::Justification::centred, false);
            g.drawText (panText (pan), pr, juce::Justification::centred, false);
        }
        drawToggle (muteRect(), "M", t.isMuted (false), Palette::mute);
        drawToggle (soloRect(), "S", t.isSolo (false), Palette::solo);
    }

    void showTrackMenu (int trackIndex)
    {
        juce::PopupMenu m;
        m.addItem ("Rename...", [this, trackIndex] { renameTrack (trackIndex); });
        m.addItem ("Delete track", [this, trackIndex]
        {
            owner.api.execute ("delete_track", args ({ { "track", trackIndex } }));
            owner.selectTrack (-1);
        });
        m.addSeparator();
        m.addItem ("Add MIDI track", [this] { owner.api.execute ("create_track", args ({ { "kind", "midi" } })); });
        m.addItem ("Add audio track", [this] { owner.api.execute ("create_track", args ({ { "kind", "audio" } })); });
        m.showMenuAsync ({});
    }

    void showClipMenu()
    {
        juce::PopupMenu m;
        m.addItem ("Delete clip", [this] { owner.deleteSelectedClip(); });
        m.showMenuAsync ({});
    }

    void promptVolume (int trackIndex)
    {
        auto* track = owner.session().getTrack (trackIndex);
        if (track == nullptr || track->getVolumePlugin() == nullptr)
            return;

        auto* w = new juce::AlertWindow ("Track volume (dB)", {}, juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("db", juce::String (track->getVolumePlugin()->getVolumeDb(), 1));
        w->addButton ("Set", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, trackIndex] (int result)
        {
            if (result == 1)
                setVolume (trackIndex, w->getTextEditorContents ("db").getDoubleValue());
        }), true);
    }

    void renameTrack (int trackIndex)
    {
        auto* track = owner.session().getTrack (trackIndex);
        if (track == nullptr)
            return;

        auto* w = new juce::AlertWindow ("Rename track", {}, juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", track->getName());
        w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, trackIndex] (int result)
        {
            if (result == 1)
                owner.api.execute ("rename_track", args ({ { "track", trackIndex }, { "name", w->getTextEditorContents ("name") } }));
        }), true);
    }
};

//==============================================================================
ArrangementView::ArrangementView (CommandApi& a) : api (a)
{
    ruler = std::make_unique<Ruler> (*this);
    lanes = std::make_unique<Lanes> (*this);
    overview = std::make_unique<Overview> (*this);
    addAndMakeVisible (*overview);
    addAndMakeVisible (*ruler);
    addAndMakeVisible (viewport);
    viewport.setViewedComponent (lanes.get(), false);
    viewport.setScrollBarsShown (true, true);
    setWantsKeyboardFocus (true);

    session().addListener (this);
    songReplaced();
    startTimerHz (30);
}

ArrangementView::~ArrangementView()
{
    session().removeListener (this);
    watchedState.removeListener (this);
}

void ArrangementView::songReplaced()
{
    watchedState.removeListener (this);
    watchedState = session().getEdit().state;
    watchedState.addListener (this);
    selectedTrack = -1;
    selectedClip = {};
    needsUpdate = true;
    fitPending = true;
    if (onSelectionChanged)
        onSelectionChanged();
}

double ArrangementView::playheadBeats()
{
    return session().secondsToBeats (session().getTransport().getPosition().inSeconds());
}

void ArrangementView::timerCallback()
{
    if (fitPending && viewport.getViewWidth() > 300 && viewport.getViewHeight() > 100)
    {
        fitPending = false;
        if (session().getEdit().getLength().inSeconds() > 1.0)
            fitAll();
    }

    if (needsUpdate)
    {
        needsUpdate = false;
        updateContentSize();
        lanes->repaint();
    }
    else if (session().getTransport().isPlaying())
    {
        lanes->repaint();

        // Keep the playhead in view while playing.
        auto px = beatsToX (playheadBeats());
        auto viewX = viewport.getViewPositionX();
        if (px > viewX + viewport.getViewWidth() - 40 || px < viewX + headerWidth)
            viewport.setViewPosition (juce::jmax (0, px - headerWidth - 40), viewport.getViewPositionY());
    }

    ruler->repaint();
    overview->repaint();

    auto* o = new juce::DynamicObject();
    o->setProperty ("window", true);
    o->setProperty ("view", viewName);
    o->setProperty ("first_visible_beat", juce::jmax (0.0, xToBeats (viewport.getViewPositionX() + headerWidth)));
    o->setProperty ("last_visible_beat", xToBeats (viewport.getViewPositionX() + viewport.getViewWidth()));
    o->setProperty ("pixels_per_beat", pixelsPerBeat);
    o->setProperty ("lane_height", laneHeight);
    o->setProperty ("first_visible_track", viewport.getViewPositionY() / juce::jmax (1, laneHeight));
    o->setProperty ("last_visible_track", (viewport.getViewPositionY() + viewport.getViewHeight()) / juce::jmax (1, laneHeight));
    o->setProperty ("selected_track", selectedTrack);
    o->setProperty ("selected_clips", selectedClips.size());
    o->setProperty ("playhead_beats", playheadBeats());
    session().setViewInfo (juce::var (o));
}

void ArrangementView::updateContentSize()
{
    auto& s = session();
    auto lengthBeats = s.secondsToBeats (s.getEdit().getLength().inSeconds());
    auto minBeats = juce::jmax (lengthBeats + s.getBeatsPerBar() * 16.0, s.getBeatsPerBar() * 64.0);
    auto width = juce::jmax (viewport.getMaximumVisibleWidth(), beatsToX (minBeats));
    auto height = juce::jmax (viewport.getMaximumVisibleHeight(), (s.getTracks().size() + 1) * laneHeight);
    lanes->setSize (width, height);
}

void ArrangementView::selectTrack (int index)
{
    if (selectedTrack != index || selectedClip.isValid())
        setSelection (index, {});
}

void ArrangementView::setSelection (int track, te::EditItemID clip)
{
    selectedTrack = track;
    selectedClip = clip;
    selectedClips.clearQuick();
    if (clip.isValid())
        selectedClips.add (clip);
    lanes->repaint();
    if (onSelectionChanged)
        onSelectionChanged();
}

void ArrangementView::setZoom (double newPixelsPerBeat, int anchorX)
{
    auto beatAtAnchor = xToBeats (viewport.getViewPositionX() + anchorX);
    pixelsPerBeat = juce::jlimit (0.5, 240.0, newPixelsPerBeat);
    updateContentSize();
    viewport.setViewPosition (juce::jmax (0, beatsToX (beatAtAnchor) - anchorX), viewport.getViewPositionY());
    lanes->repaint();
}

void ArrangementView::setLaneHeight (int h, int anchorY)
{
    auto oldH = laneHeight;
    auto trackAtAnchor = (double) anchorY / oldH;
    laneHeight = juce::jlimit (18, 220, h);
    updateContentSize();
    viewport.setViewPosition (viewport.getViewPositionX(),
                              juce::jmax (0, juce::roundToInt (trackAtAnchor * laneHeight) - (anchorY - viewport.getViewPositionY())));
    lanes->repaint();
}

void ArrangementView::showAddTrackMenu()
{
    juce::PopupMenu m;
    m.addItem ("Add MIDI track", [this] { api.execute ("create_track", args ({ { "kind", "midi" } })); });
    m.addItem ("Add audio track", [this] { api.execute ("create_track", args ({ { "kind", "audio" } })); });
    m.showMenuAsync ({});
}

std::pair<int, int> ArrangementView::locateClip (te::EditItemID id)
{
    auto tracks = session().getTracks();
    for (int t = 0; t < tracks.size(); ++t)
    {
        auto clips = Session::getClipsInOrder (*tracks.getUnchecked (t));
        for (size_t c = 0; c < clips.size(); ++c)
            if (clips[c]->itemID == id)
                return { t, (int) c };
    }
    return { -1, -1 };
}

void ArrangementView::deleteSelectedClip()
{
    auto ids = selectedClips;
    if (ids.isEmpty())
        ids.add (selectedClip);

    for (auto id : ids)
    {
        auto [t, c] = locateClip (id);
        if (t >= 0)
            api.execute ("delete_clip", args ({ { "track", t }, { "clip", c } }));
    }

    setSelection (selectedTrack, {});
}

void ArrangementView::selectAllClips()
{
    selectedClips.clearQuick();
    for (auto* t : session().getTracks())
        for (auto* c : Session::getClipsInOrder (*t))
            selectedClips.add (c->itemID);
    selectedClip = selectedClips.isEmpty() ? te::EditItemID() : selectedClips.getLast();
    lanes->repaint();
    if (onSelectionChanged)
        onSelectionChanged();
}

// Cmd+D: the copy lands right after the selection (after the clip itself when only one is selected).
void ArrangementView::duplicateSelection()
{
    auto ids = selectedClips;
    if (ids.isEmpty())
        return;

    double first = 1.0e9, last = 0.0;
    for (auto id : ids)
        if (auto loc = session().findClip (id); loc.ptr != nullptr)
        {
            first = juce::jmin (first, loc.ptr->getStartBeat().inBeats());
            last = juce::jmax (last, loc.ptr->getEndBeat().inBeats());
        }

    auto span = last - first;
    juce::Array<te::EditItemID> created;

    for (auto id : ids)
    {
        auto [t, c] = locateClip (id);
        if (t < 0)
            continue;
        auto start = session().findClip (id).ptr->getStartBeat().inBeats();
        auto r = api.execute ("duplicate_clip", args ({ { "track", t }, { "clip", c } }));
        if (! r.ok)
            continue;
        if (ids.size() > 1)
            api.execute ("move_clip", args ({ { "track", t }, { "clip", (int) r.data["clip"] }, { "start_beats", start + span } }));
        // Remember the copy by looking at the clip that now starts there.
        for (auto* clip : Session::getClipsInOrder (*session().getTrack (t)))
            if (std::abs (clip->getStartBeat().inBeats() - (start + (ids.size() > 1 ? span : session().findClip (id).ptr->getEndBeat().inBeats() - start))) < 1.0e-6
                 && clip->itemID != id && ! ids.contains (clip->itemID))
                created.addIfNotAlreadyThere (clip->itemID);
    }

    if (! created.isEmpty())
    {
        selectedClips = created;
        selectedClip = created.getLast();
        lanes->repaint();
    }
}

// Cmd+E: cut the selected clips at the playhead.
void ArrangementView::splitSelectionAtPlayhead()
{
    auto at = playheadBeats();

    for (auto id : selectedClips)
    {
        auto [t, c] = locateClip (id);
        if (t >= 0)
            api.execute ("split_clip", args ({ { "track", t }, { "clip", c }, { "at_beats", at } }));
    }
}

// Cmd+L: loop the selected clips.
void ArrangementView::loopSelection()
{
    double first = 1.0e9, last = 0.0;
    for (auto id : selectedClips)
        if (auto loc = session().findClip (id); loc.ptr != nullptr)
        {
            first = juce::jmin (first, loc.ptr->getStartBeat().inBeats());
            last = juce::jmax (last, loc.ptr->getEndBeat().inBeats());
        }

    if (last > first)
        api.execute ("set_loop", args ({ { "start_beats", first }, { "length_beats", last - first }, { "enabled", true } }));
}

// Z fits the selected clips on screen, Shift+Z (or nothing selected) fits the whole song.
void ArrangementView::fitAll()
{
    zoomToFit (false);
    viewport.setViewPosition (0, 0);
}

void ArrangementView::zoomToFit (bool selectionOnly)
{
    double first = 1.0e9, last = 0.0;

    if (selectionOnly)
        for (auto id : selectedClips)
            if (auto loc = session().findClip (id); loc.ptr != nullptr)
            {
                first = juce::jmin (first, loc.ptr->getStartBeat().inBeats());
                last = juce::jmax (last, loc.ptr->getEndBeat().inBeats());
            }

    if (last <= first)
    {
        first = 0.0;
        last = juce::jmax ((double) session().getBeatsPerBar() * 4.0, session().secondsToBeats (session().getEdit().getLength().inSeconds()));
    }

    if (! selectionOnly)
        laneHeight = juce::jlimit (22, defaultLaneHeight, (viewport.getMaximumVisibleHeight() - 2) / (session().getTracks().size() + 1));
    else
        laneHeight = defaultLaneHeight;

    auto avail = (double) juce::jmax (100, viewport.getViewWidth() - headerWidth - 40);
    pixelsPerBeat = juce::jlimit (0.5, 240.0, avail / (last - first));
    updateContentSize();
    viewport.setViewPosition (juce::jmax (0, beatsToX (first) - headerWidth - 8), viewport.getViewPositionY());
    lanes->repaint();
}

bool ArrangementView::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        if (selectedClip.isValid())
            deleteSelectedClip();
        else if (selectedTrack >= 0)
        {
            api.execute ("delete_track", args ({ { "track", selectedTrack } }));
            selectTrack (-1);
        }
        return true;
    }

    if (computerKeyboardActive && ! key.getModifiers().isCommandDown())
        return false;   // let the window turn letters into notes

    auto cmd = key.getModifiers().isCommandDown();
    // Match by key code so Cmd/Ctrl combinations work whatever character they produce.
    auto ch = keyLetter (key);

    if (cmd && ch == 'a')   { selectAllClips(); return true; }
    if (cmd && ch == 'd')   { duplicateSelection(); return true; }
    if (cmd && ch == 'e')   { splitSelectionAtPlayhead(); return true; }
    if (cmd && ch == 'l')   { loopSelection(); return true; }
    if (! cmd && ch == 'z') { zoomToFit (! key.getModifiers().isShiftDown() && ! selectedClips.isEmpty()); return true; }

    if (key.getModifiers().isCommandDown() && (key.getTextCharacter() == '=' || key.getTextCharacter() == '+'))
    {
        setZoom (pixelsPerBeat * 1.25, viewport.getViewWidth() / 2);
        return true;
    }

    if (key.getModifiers().isCommandDown() && key.getTextCharacter() == '-')
    {
        setZoom (pixelsPerBeat / 1.25, viewport.getViewWidth() / 2);
        return true;
    }

    return false;
}

void ArrangementView::paint (juce::Graphics&)
{
}

void ArrangementView::resized()
{
    auto r = getLocalBounds();
    overview->setBounds (r.removeFromTop (overviewHeight));
    ruler->setBounds (r.removeFromTop (rulerHeight));
    viewport.setBounds (r);
    updateContentSize();
}

} // namespace nova
