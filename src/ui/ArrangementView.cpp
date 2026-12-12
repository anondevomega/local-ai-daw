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

        // Subtle grab handles on left/right edges so the draggable viewport window reads clearly.
        if (v.getWidth() >= 14)
        {
            g.setColour (Appearance::accent().brighter (0.25f));
            const float cy = (float) v.getCentreY();
            g.fillRoundedRectangle ((float) v.getX() + 2.0f, cy - 5.0f, 2.0f, 10.0f, 1.0f);
            g.fillRoundedRectangle ((float) v.getRight() - 4.0f, cy - 5.0f, 2.0f, 10.0f, 1.0f);
        }

        auto px = beatToX (owner.playheadBeats());
        g.setColour (Palette::text);
        g.drawVerticalLine (px, (float) a.getY(), (float) a.getBottom());
        g.setColour (Palette::outline);
        g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto a = area();
        if (e.x < a.getX())
        {
            mode = none;
            return;
        }

        auto v = viewRect();
        auto& vp = owner.viewport;
        auto availPx = (double) juce::jmax (100, vp.getViewWidth() - headerWidth);
        auto firstVisible = owner.xToBeats (vp.getViewPositionX() + headerWidth);
        auto visBeats = availPx / juce::jmax (0.1, owner.pixelsPerBeat);

        dragStartY = e.y;
        dragStartPpb = owner.pixelsPerBeat;

        // Only treat edge hits as resize when the box isn't too narrow to grab.
        const int edgeTol = v.getWidth() >= 18 ? 6 : 3;
        if (std::abs (e.x - v.getX()) < edgeTol)
        {
            mode = leftEdge;
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        }
        else if (std::abs (e.x - v.getRight()) < edgeTol)
        {
            mode = rightEdge;
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        }
        else if (v.contains (e.getPosition()))
        {
            mode = move;
            anchorFrac = juce::jlimit (0.0, 1.0, (xToBeat (e.x) - firstVisible) / juce::jmax (0.001, visBeats));
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        }
        else
        {
            // Clicked outside the visible box: centre on the clicked beat and allow immediate pan/zoom.
            mode = move;
            anchorFrac = 0.5;
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
            mouseDrag (e);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (mode == none)
            return;

        auto beat = xToBeat (e.x);
        auto& vp = owner.viewport;
        auto availPx = (double) juce::jmax (100, vp.getViewWidth() - headerWidth);
        auto firstVisible = owner.xToBeats (vp.getViewPositionX() + headerWidth);
        auto lastVisible = owner.xToBeats (vp.getViewPositionX() + vp.getViewWidth());

        if (mode == move)
        {
            // Ableton-style overview drag: vertical drags zoom in (down) / out (up)
            // while horizontal drags pan the viewport smoothly across the arrangement.
            auto dy = e.y - dragStartY;
            if (std::abs (dy) >= 2)
            {
                owner.pixelsPerBeat = juce::jlimit (2.0, 240.0, dragStartPpb * std::pow (1.016, (double) dy));
                owner.updateContentSize();
            }

            auto newVisBeats = availPx / juce::jmax (0.1, owner.pixelsPerBeat);
            auto targetFirst = juce::jmax (0.0, beat - anchorFrac * newVisBeats);
            vp.setViewPosition (juce::jmax (0, owner.beatsToX (targetFirst) - headerWidth), vp.getViewPositionY());
        }
        else if (mode == leftEdge || mode == rightEdge)
        {
            auto first = mode == leftEdge ? juce::jmin (beat, lastVisible - 1.0) : firstVisible;
            auto last  = mode == rightEdge ? juce::jmax (beat, firstVisible + 1.0) : lastVisible;
            owner.pixelsPerBeat = juce::jlimit (2.0, 240.0, availPx / juce::jmax (1.0, last - first));
            owner.updateContentSize();
            vp.setViewPosition (juce::jmax (0, owner.beatsToX (juce::jmax (0.0, first)) - headerWidth), vp.getViewPositionY());
        }
        owner.needsUpdate = true;
        repaint();
        owner.viewport.repaint();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        mode = none;
        mouseMove (e);
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.x >= area().getX())
            owner.fitAll();
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        auto a = area();
        if (e.x < a.getX())
        {
            setMouseCursor (juce::MouseCursor::NormalCursor);
            return;
        }
        auto v = viewRect();
        const int edgeTol = v.getWidth() >= 18 ? 6 : 3;
        if (std::abs (e.x - v.getX()) < edgeTol || std::abs (e.x - v.getRight()) < edgeTol)
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        else
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

private:
    enum Mode { none, move, leftEdge, rightEdge };
    ArrangementView& owner;
    Mode mode = none;
    int dragStartY = 0;
    double dragStartPpb = 24.0;
    double anchorFrac = 0.5;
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

        // Everything to the right of the header is clipped so scrolled bars/loops don't bleed over "Arrangement"
        g.saveState();
        g.reduceClipRegion (juce::Rectangle<int> (headerWidth, 0, getWidth() - headerWidth, getHeight()));

        // Loop brace bar (10px tall, easy to grab/resize/slide)
        auto loop = s.getLoopRange();
        if (loop.getLength().inSeconds() > 0.0)
        {
            auto x1 = origin + (int) (s.secondsToBeats (loop.getStart().inSeconds()) * owner.pixelsPerBeat);
            auto x2 = origin + (int) (s.secondsToBeats (loop.getEnd().inSeconds()) * owner.pixelsPerBeat);
            auto br = juce::Rectangle<float> ((float) x1, 1.0f, (float) juce::jmax (4, x2 - x1), 9.0f);
            auto on = s.isLooping();
            g.setColour (Appearance::accent().withAlpha (on ? 0.45f : 0.16f));
            g.fillRoundedRectangle (br, 3.0f);
            g.setColour (Appearance::accent().withAlpha (on ? 0.90f : 0.35f));
            g.drawRoundedRectangle (br, 3.0f, 1.0f);
            // Crisp left/right end handles
            g.fillRect ((float) x1, 1.0f, 2.5f, 9.0f);
            g.fillRect ((float) x2 - 2.5f, 1.0f, 2.5f, 9.0f);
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
            g.drawVerticalLine (x, (float) getHeight() - 7.0f, (float) getHeight());
            g.setColour (Palette::textDim);
            g.drawText (juce::String (bar + 1), x + 3, 10, 40, getHeight() - 11, juce::Justification::centredLeft, false);
        }

        // Playhead marker triangle (clickable & draggable right back to bar 1 / loop start)
        auto px = origin + (int) (owner.playheadBeats() * owner.pixelsPerBeat);
        if (px >= headerWidth - 6)
        {
            juce::Path tri;
            tri.addTriangle ((float) px - 6.0f, 0.0f, (float) px + 6.0f, 0.0f, (float) px, 10.0f);
            g.setColour (Palette::text);
            g.fillPath (tri);
        }
        g.restoreState();

        g.setColour (Palette::textDim);
        g.drawText ("Arrangement", 10, 0, headerWidth - 58, getHeight(), juce::Justification::centredLeft, false);

        // Automation mode toggle pill (Ableton 'A' shortcut)
        auto autoRect = autoButtonRect().toFloat();
        g.setColour (owner.automationMode ? Appearance::accent() : Palette::panelRaised.withAlpha (0.85f));
        g.fillRoundedRectangle (autoRect, 4.0f);
        g.setColour (owner.automationMode ? Appearance::accent().brighter (0.3f) : Palette::outline);
        g.drawRoundedRectangle (autoRect, 4.0f, 1.0f);
        g.setColour (owner.automationMode ? Palette::background : Palette::textDim);
        g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        g.drawText ("A", autoRect, juce::Justification::centred, false);

        g.setColour (Palette::outline);
        g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        if (e.x < headerWidth - 6)
        {
            setMouseCursor (juce::MouseCursor::NormalCursor);
            return;
        }
        auto hit = hitTestRuler (e.getPosition());
        if (hit == RulerMode::loopLeft || hit == RulerMode::loopRight)
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        else if (hit == RulerMode::loopMove || hit == RulerMode::scrubPlayhead)
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        else
            setMouseCursor (juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (autoButtonRect().contains (e.getPosition()))
        {
            owner.setAutomationMode (! owner.automationMode);
            return;
        }
        if (e.x < headerWidth - 6)
            return;

        auto& s = owner.session();
        auto loop = s.getLoopRange();
        loopOrigStart = s.secondsToBeats (loop.getStart().inSeconds());
        loopOrigEnd   = s.secondsToBeats (loop.getEnd().inSeconds());
        auto rawBeat  = juce::jmax (0.0, owner.xToBeats (e.x + owner.viewport.getViewPositionX()));
        rulerAnchorBeat = std::round (rawBeat * 4.0) / 4.0;
        loopGrabOffset  = rawBeat - loopOrigStart;
        rulerDragging = false;

        mode = hitTestRuler (e.getPosition());
        if (mode == RulerMode::scrubPlayhead)
        {
            owner.playheadScrubbing = true;
            owner.playheadScrubBeat = rulerAnchorBeat;
            owner.viewport.repaint();
        }
        else if (mode == RulerMode::seekOrDrawLoop)
        {
            owner.api.execute ("set_position", args ({ { "beats", rulerAnchorBeat } }));
        }

        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto snap = e.mods.isAltDown() ? 0.25 : 1.0;
        // Allow dragging slightly into the left header margin to cleanly snap all the way back to beat 0.
        auto curRaw = juce::jmax (0.0, owner.xToBeats (e.x + owner.viewport.getViewPositionX()));
        auto cur = std::round (curRaw / snap) * snap;

        if (mode == RulerMode::scrubPlayhead)
        {
            // Preview silently during drag; commit set_position once on mouseUp so swiping never triggers audio.
            owner.playheadScrubBeat = e.x <= headerWidth + 4 ? 0.0 : cur;
            owner.viewport.repaint();
            repaint();
            return;
        }

        if (mode == RulerMode::loopLeft)
        {
            auto newStart = juce::jlimit (0.0, juce::jmax (0.0, loopOrigEnd - 0.25), e.x <= headerWidth + 4 ? 0.0 : cur);
            owner.api.execute ("set_loop", args ({ { "start_beats", newStart }, { "length_beats", loopOrigEnd - newStart }, { "enabled", true } }));
            repaint();
            return;
        }

        if (mode == RulerMode::loopRight)
        {
            auto newEnd = juce::jmax (loopOrigStart + 0.25, cur);
            owner.api.execute ("set_loop", args ({ { "start_beats", loopOrigStart }, { "length_beats", newEnd - loopOrigStart }, { "enabled", true } }));
            repaint();
            return;
        }

        if (mode == RulerMode::loopMove)
        {
            auto len = juce::jmax (0.25, loopOrigEnd - loopOrigStart);
            auto newStart = juce::jmax (0.0, std::round ((curRaw - loopGrabOffset) / snap) * snap);
            owner.api.execute ("set_loop", args ({ { "start_beats", newStart }, { "length_beats", len }, { "enabled", true } }));
            repaint();
            return;
        }

        if (e.getDistanceFromDragStartX() > 5 || rulerDragging)
        {
            rulerDragging = true;
            auto lo = juce::jmin (rulerAnchorBeat, cur);
            auto hi = juce::jmax (rulerAnchorBeat, cur);
            if (hi - lo >= 0.25)
                owner.api.execute ("set_loop", args ({ { "start_beats", lo }, { "length_beats", hi - lo }, { "enabled", true } }));
            repaint();
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.x < headerWidth - 6)
            return;
        auto& s = owner.session();
        auto loop = s.getLoopRange();
        double target = (loop.getLength().inSeconds() > 0.0 && e.y <= 12)
                        ? s.secondsToBeats (loop.getStart().inSeconds())
                        : 0.0;
        owner.api.execute ("set_position", args ({ { "beats", target } }));
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (mode == RulerMode::scrubPlayhead && owner.playheadScrubbing)
        {
            auto target = owner.playheadScrubBeat;
            owner.playheadScrubbing = false;
            owner.api.execute ("set_position", args ({ { "beats", target } }));
            owner.viewport.repaint();
            repaint();
        }
        else if (rulerDragging)
        {
            auto& s = owner.session();
            auto loopStart = s.secondsToBeats (s.getLoopRange().getStart().inSeconds());
            owner.api.execute ("set_position", args ({ { "beats", loopStart } }));
        }
        rulerDragging = false;
        mode = RulerMode::seekOrDrawLoop;
    }

private:
    enum class RulerMode { seekOrDrawLoop, scrubPlayhead, loopLeft, loopRight, loopMove };

    ArrangementView& owner;
    RulerMode mode = RulerMode::seekOrDrawLoop;
    bool rulerDragging = false;
    double rulerAnchorBeat = 0.0, loopOrigStart = 0.0, loopOrigEnd = 0.0, loopGrabOffset = 0.0;

    RulerMode hitTestRuler (juce::Point<int> p) const
    {
        auto origin = headerWidth - owner.viewport.getViewPositionX();
        auto px = origin + (int) (owner.playheadBeats() * owner.pixelsPerBeat);
        if (p.y <= 13 && std::abs (p.x - px) <= 8)
            return RulerMode::scrubPlayhead;

        auto& s = owner.session();
        auto loop = s.getLoopRange();
        if (loop.getLength().inSeconds() > 0.0 && p.y <= 12)
        {
            auto x1 = origin + (int) (s.secondsToBeats (loop.getStart().inSeconds()) * owner.pixelsPerBeat);
            auto x2 = origin + (int) (s.secondsToBeats (loop.getEnd().inSeconds()) * owner.pixelsPerBeat);
            if (std::abs (p.x - x1) <= 7)           return RulerMode::loopLeft;
            if (std::abs (p.x - x2) <= 7)           return RulerMode::loopRight;
            if (p.x > x1 + 7 && p.x < x2 - 7)       return RulerMode::loopMove;
        }
        return RulerMode::seekOrDrawLoop;
    }

    juce::Rectangle<int> autoButtonRect() const  { return { headerWidth - 36, 4, 26, getHeight() - 8 }; }
};

//==============================================================================
class ArrangementView::Lanes : public juce::Component,
                               public juce::DragAndDropTarget
{
public:
    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        auto s = d.description.toString();
        return s.startsWith (BrowserPanel::dragPrefix) || s.startsWith (BrowserPanel::sampleDragPrefix);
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
        auto desc = d.description.toString();
        auto trackIdx = t < owner.session().getTracks().size() ? t : -1;
        if (desc.startsWith (BrowserPanel::sampleDragPrefix))
        {
            auto path = desc.fromFirstOccurrenceOf (BrowserPanel::sampleDragPrefix, false, false);
            auto beats = juce::jmax (0.0, std::round (owner.xToBeats (d.localPosition.x) * 4.0) / 4.0);
            if (owner.onSampleDropped)
                owner.onSampleDropped (trackIdx, path, beats);
            return;
        }
        if (owner.onPluginDropped)
            owner.onPluginDropped (trackIdx, desc.fromFirstOccurrenceOf (BrowserPanel::dragPrefix, false, false));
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

            if (owner.automationMode)
                drawAutomationLane (g, *tracks.getUnchecked (i), i);

            // Live drag preview while drawing a new MIDI clip / loop range on an empty lane
            if (! owner.automationMode && owner.rangeSel.active && owner.rangeSel.track == i && owner.rangeSel.len() >= 0.25)
            {
                auto rx1 = owner.beatsToX (owner.rangeSel.lo());
                auto rx2 = owner.beatsToX (owner.rangeSel.hi());
                auto rr = juce::Rectangle<int> (rx1, i * laneHeight + 3, juce::jmax (4, rx2 - rx1), laneHeight - 7).toFloat();
                auto tint = Session::getKind (*tracks.getUnchecked (i)) == TrackKind::midi
                            ? Palette::trackColour (i) : Appearance::accent();
                g.setColour (tint.withAlpha (0.28f));
                g.fillRoundedRectangle (rr, 4.0f);
                g.setColour (tint.brighter (0.2f).withAlpha (0.9f));
                g.drawRoundedRectangle (rr, 4.0f, 1.5f);

                if (rr.getWidth() > 54.0f)
                {
                    auto len = owner.rangeSel.len();
                    auto lenStr = juce::String (len, len == std::floor (len) ? 0 : 2) + " beats";
                    auto isMidi = Session::getKind (*tracks.getUnchecked (i)) == TrackKind::midi;
                    auto hint = rr.getWidth() > 120.0f ? (lenStr + (isMidi ? " · L = MIDI loop" : " · L = loop")) : lenStr;
                    g.setColour (Palette::text);
                    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
                    g.drawText (hint, rr.reduced (6.0f, 2.0f), juce::Justification::centredLeft, true);
                }
            }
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

        // Always-visible + MIDI / + Audio buttons right under the last track header
        auto addY = tracks.size() * laneHeight + 8;
        auto drawAddBtn = [&] (juce::Rectangle<int> b, const juce::String& label, juce::Colour tint)
        {
            auto bf = b.translated (viewX, 0).toFloat();
            g.setColour (tint.withAlpha (0.16f));
            g.fillRoundedRectangle (bf, 4.0f);
            g.setColour (tint.withAlpha (0.55f));
            g.drawRoundedRectangle (bf, 4.0f, 1.0f);
            g.setColour (Palette::text);
            g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
            g.drawText (label, bf, juce::Justification::centred, false);
        };
        drawAddBtn (addMidiBtnRect (addY), "+ MIDI", Appearance::accent());
        drawAddBtn (addAudioBtnRect (addY), "+ Audio", juce::Colour (0xff38bdf8));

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
                auto addY = owner.session().getTracks().size() * laneHeight + 8;
                auto hdrPos = e.getPosition().translated (-viewX, 0);
                if (! e.mods.isPopupMenu() && addMidiBtnRect (addY).contains (hdrPos))
                {
                    owner.api.execute ("create_track", args ({ { "kind", "midi" } }));
                    return;
                }
                if (! e.mods.isPopupMenu() && addAudioBtnRect (addY).contains (hdrPos))
                {
                    owner.api.execute ("create_track", args ({ { "kind", "audio" } }));
                    return;
                }
                owner.setSelection (-1, {});
                if (e.mods.isPopupMenu())
                    owner.showAddTrackMenu();
                return;
            }

            owner.setSelection (trackIndex, {});
            auto local = e.getPosition().translated (-viewX, -trackIndex * laneHeight);

            if (owner.automationMode && ! compact() && autoParamRect().contains (local))
            {
                showAutoParamMenu (trackIndex);
                return;
            }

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

        if (owner.automationMode)
        {
            owner.setSelection (trackIndex, {});
            handleAutomationMouseDown (e, trackIndex, *track);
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
        auto clickBeat = juce::jmax (0.0, std::round (owner.xToBeats (e.x) * 4.0) / 4.0);
        if (! e.mods.isPopupMenu())
            owner.api.execute ("set_position", args ({ { "beats", clickBeat } }));

        if (hit != nullptr)
        {
            owner.rangeSel = {};
            auto r = hit->getEditBeatRange();
            auto clipX1 = owner.beatsToX (r.getStart().inBeats());
            auto clipX2 = owner.beatsToX (r.getEnd().inBeats());
            constexpr int edgePx = 7;

            drag.clip = hit->itemID;
            drag.startBeats = r.getStart().inBeats();
            drag.lengthBeats = r.getLength().inBeats();
            drag.previewStart = drag.startBeats;
            drag.previewLength = drag.lengthBeats;
            drag.track = trackIndex;
            drag.previewTrack = trackIndex;
            drag.grabOffsetBeats = owner.xToBeats (e.x) - drag.startBeats;

            if (! e.mods.isPopupMenu() && (clipX2 - clipX1) >= 16)
            {
                if (e.x >= clipX2 - edgePx)      drag.kind = Drag::Kind::resizeRight;
                else if (e.x <= clipX1 + edgePx) drag.kind = Drag::Kind::resizeLeft;
                else                             drag.kind = Drag::Kind::move;
            }
            else
            {
                drag.kind = Drag::Kind::move;
            }

            if (e.mods.isPopupMenu())
                showClipMenu();
        }
        else if (e.mods.isPopupMenu())
        {
            showLaneMenu (trackIndex, clickBeat);
        }
        else
        {
            // Normal left-click & drag on empty lane space highlights a range for a loop or MIDI clip.
            auto snap = e.mods.isAltDown() ? 0.25 : 1.0;
            auto anchor = juce::jmax (0.0, std::round (owner.xToBeats (e.x) / snap) * snap);
            owner.rangeSel = { trackIndex, anchor, anchor, false, true };
        }

        repaint();
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        auto viewX = owner.viewport.getViewPositionX();
        if (! owner.automationMode && e.x - viewX >= headerWidth)
        {
            auto trackIndex = e.y / laneHeight;
            if (auto* track = owner.session().getTrack (trackIndex))
                if (auto* c = clipAt (*track, e.x))
                {
                    auto r = c->getEditBeatRange();
                    auto x1 = owner.beatsToX (r.getStart().inBeats());
                    auto x2 = owner.beatsToX (r.getEnd().inBeats());
                    if ((x2 - x1) >= 16 && (e.x <= x1 + 7 || e.x >= x2 - 7))
                    {
                        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
                        return;
                    }
                }
        }
        setMouseCursor (juce::MouseCursor::NormalCursor);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (autoDrag.track >= 0)
        {
            auto snap = e.mods.isAltDown() ? 0.25 : 0.5;
            auto beat = juce::jmax (0.0, std::round (owner.xToBeats (e.x) / snap) * snap);
            auto laneY = autoDrag.track * laneHeight;
            auto norm = juce::jlimit (0.0, 1.0, 1.0 - (double) (e.y - (laneY + 8)) / (double) juce::jmax (1, laneHeight - 16));
            if (juce::isPositiveAndBelow (autoDrag.pointIndex, (int) autoDrag.points.size()))
            {
                autoDrag.points[(size_t) autoDrag.pointIndex].beat = beat;
                autoDrag.points[(size_t) autoDrag.pointIndex].value = norm;
                autoDrag.moved = true;
                repaint();
            }
            return;
        }

        if (hdrDrag.track >= 0)
        {
            auto steps = (double) -e.getDistanceFromDragStartY();
            if (hdrDrag.pan) setPan (hdrDrag.track, hdrDrag.start + steps * (e.mods.isShiftDown() ? 0.002 : 0.02));
            else             setVolume (hdrDrag.track, hdrDrag.start + steps * (e.mods.isShiftDown() ? 0.05 : 0.25));
            return;
        }

        if (owner.rangeSel.dragging && ! e.mods.isPopupMenu())
        {
            auto snap = e.mods.isAltDown() ? 0.25 : 1.0;
            auto cur = juce::jmax (0.0, std::round (owner.xToBeats (e.x) / snap) * snap);
            owner.rangeSel.endBeats = cur;
            owner.rangeSel.active = (owner.rangeSel.len() >= 0.25);
            repaint();
            return;
        }

        if (! drag.clip.isValid() || e.mods.isPopupMenu())
            return;

        auto snap = e.mods.isAltDown() ? 0.25 : 1.0;
        if (drag.kind == Drag::Kind::resizeRight)
        {
            auto endBeat = std::round (owner.xToBeats (e.x) / snap) * snap;
            drag.previewStart = drag.startBeats;
            drag.previewLength = juce::jmax (0.25, endBeat - drag.startBeats);
            drag.previewTrack = drag.track;
            drag.moved = drag.moved || e.getDistanceFromDragStart() > 2;
            repaint();
            return;
        }
        if (drag.kind == Drag::Kind::resizeLeft)
        {
            auto origEnd = drag.startBeats + drag.lengthBeats;
            auto newStart = juce::jlimit (0.0, juce::jmax (0.0, origEnd - 0.25), std::round (owner.xToBeats (e.x) / snap) * snap);
            drag.previewStart = newStart;
            drag.previewLength = juce::jmax (0.25, origEnd - newStart);
            drag.previewTrack = drag.track;
            drag.moved = drag.moved || e.getDistanceFromDragStart() > 2;
            repaint();
            return;
        }

        auto beats = std::round ((owner.xToBeats (e.x) - drag.grabOffsetBeats) / snap) * snap;
        drag.previewStart = juce::jmax (0.0, beats);
        drag.previewLength = drag.lengthBeats;
        drag.previewTrack = juce::jlimit (0, juce::jmax (0, owner.session().getTracks().size() - 1), e.y / laneHeight);
        drag.moved = drag.moved || e.getDistanceFromDragStart() > 3;
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (autoDrag.track >= 0)
        {
            if (autoDrag.moved)
                commitAutomationPoints (autoDrag.track, autoDrag.points);
            autoDrag = {};
            repaint();
            return;
        }

        if (owner.rangeSel.dragging)
        {
            owner.rangeSel.dragging = false;
            if (owner.rangeSel.active && owner.rangeSel.len() >= 0.25)
            {
                auto lo = owner.rangeSel.lo(), hi = owner.rangeSel.hi();
                owner.rangeSel.startBeats = lo;
                owner.rangeSel.endBeats = hi;
            }
            else
            {
                owner.rangeSel = {};
            }
            repaint();
            return;
        }

        if (hdrDrag.track >= 0) { hdrDrag = {}; return; }

        if (drag.clip.isValid() && drag.moved)
        {
            auto [t, c] = owner.locateClip (drag.clip);
            if (t >= 0)
            {
                if (drag.kind == Drag::Kind::resizeRight)
                {
                    owner.api.execute ("resize_clip", args ({ { "track", t }, { "clip", c }, { "length_beats", drag.previewLength } }));
                }
                else if (drag.kind == Drag::Kind::resizeLeft)
                {
                    owner.api.execute ("resize_clip", args ({ { "track", t }, { "clip", c },
                                                              { "start_beats", drag.previewStart },
                                                              { "length_beats", drag.previewLength } }));
                }
                else
                {
                    auto a = args ({ { "track", t }, { "clip", c }, { "start_beats", drag.previewStart } });
                    if (drag.previewTrack != t)
                        a.getDynamicObject()->setProperty ("to_track", drag.previewTrack);
                    owner.api.execute ("move_clip", a);
                }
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
        enum class Kind { none, move, resizeLeft, resizeRight };
        Kind kind = Kind::none;
        te::EditItemID clip;
        int track = -1, previewTrack = -1;
        double startBeats = 0, previewStart = 0, lengthBeats = 0, previewLength = 0, grabOffsetBeats = 0;
        bool moved = false;
    } drag;

    static bool compact()  { return laneHeight < 52; }
    static juce::Rectangle<int> nameRect()  { return compact() ? juce::Rectangle<int> { 12, (laneHeight - 18) / 2, headerWidth - 84, 18 } : juce::Rectangle<int> { 14, 8, headerWidth - 24, 20 }; }
    static juce::Rectangle<int> muteRect()  { return compact() ? juce::Rectangle<int> { headerWidth - 66, (laneHeight - 18) / 2, 26, 18 } : juce::Rectangle<int> { 14, laneHeight - 30, 24, 20 }; }
    static juce::Rectangle<int> autoParamRect() { return { 14, 25, headerWidth - 24, 17 }; }
    static juce::Rectangle<int> addMidiBtnRect (int y)  { return { 12, y, 78, 24 }; }
    static juce::Rectangle<int> addAudioBtnRect (int y) { return { 98, y, 78, 24 }; }
    static juce::Rectangle<int> volRect()   { return { 72, laneHeight - 30, 58, 20 }; }
    static juce::Rectangle<int> panRect()   { return { 134, laneHeight - 30, 50, 20 }; }

    struct AutoPoint { double beat = 0.0, value = 0.5, curve = 0.0; };
    struct AutoDrag { int track = -1, pointIndex = -1; bool moved = false; std::vector<AutoPoint> points; } autoDrag;
    std::unordered_map<juce::String, std::vector<float>> waveformCache;

    const std::vector<float>& waveformPeaks (const juce::File& file)
    {
        auto key = file.getFullPathName();
        auto it = waveformCache.find (key);
        if (it != waveformCache.end())
            return it->second;

        auto& peaks = waveformCache[key];
        constexpr int buckets = 256;
        peaks.assign (buckets, 0.0f);

        juce::AudioFormat* fmt = nullptr;
        std::unique_ptr<juce::AudioFormatReader> reader (te::AudioFileUtils::createReaderFindingFormat (owner.session().getEngine(), file, fmt));
        if (reader != nullptr && reader->lengthInSamples > 0 && reader->numChannels > 0)
        {
            const juce::int64 total = reader->lengthInSamples;
            const juce::int64 perBucket = juce::jmax ((juce::int64) 1, total / buckets);
            const int chunkSize = (int) juce::jmin ((juce::int64) 4096, perBucket);
            juce::AudioBuffer<float> buf ((int) juce::jmin ((unsigned) 2, reader->numChannels), chunkSize);

            for (int b = 0; b < buckets; ++b)
            {
                juce::int64 pos = (juce::int64) b * perBucket;
                if (pos >= total) break;
                int n = (int) juce::jmin ((juce::int64) chunkSize, total - pos);
                reader->read (&buf, 0, n, pos, true, true);
                float mag = 0.0f;
                for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                    mag = juce::jmax (mag, buf.getMagnitude (ch, 0, n));
                peaks[(size_t) b] = juce::jlimit (0.0f, 1.0f, mag);
            }
        }
        return peaks;
    }

    te::AutomatableParameter* resolveAutoParam (te::AudioTrack& t, int trackIndex)
    {
        auto target = owner.getTrackAutoTarget (trackIndex);
        if (target.device >= 0)
        {
            auto devs = Session::getDevices (t);
            if (juce::isPositiveAndBelow (target.device, devs.size()))
                for (auto* ap : devs.getUnchecked (target.device)->getAutomatableParameters())
                    if (ap->paramID == target.param || ap->getParameterName().equalsIgnoreCase (target.param))
                        return ap;
        }
        if (auto* vp = t.getVolumePlugin())
            return target.param == "pan" ? vp->panParam.get() : vp->volParam.get();
        return nullptr;
    }

    std::vector<AutoPoint> readAutoPoints (te::AudioTrack& t, int trackIndex)
    {
        std::vector<AutoPoint> pts;
        auto* ap = resolveAutoParam (t, trackIndex);
        if (ap == nullptr)
            return pts;
        auto& s = owner.session();
        auto& curve = ap->getCurve();
        pts.reserve ((size_t) curve.getNumPoints());
        for (int i = 0; i < curve.getNumPoints(); ++i)
        {
            auto beat = s.secondsToBeats (curve.getPointTime (i).inSeconds());
            auto norm = (double) juce::jlimit (0.0f, 1.0f, ap->valueRange.convertTo0to1 (curve.getPointValue (i)));
            pts.push_back ({ beat, norm, (double) curve.getPointCurve (i) });
        }
        return pts;
    }

    void commitAutomationPoints (int trackIndex, const std::vector<AutoPoint>& pts)
    {
        auto target = owner.getTrackAutoTarget (trackIndex);
        juce::Array<juce::var> arr;
        for (auto& pt : pts)
            arr.add (args ({ { "beat", pt.beat }, { "value", pt.value }, { "curve", pt.curve } }));

        auto a = args ({ { "track", trackIndex }, { "parameter", target.param }, { "points", arr }, { "replace", true } });
        if (target.device >= 0)
            a.getDynamicObject()->setProperty ("device", target.device);
        owner.api.execute ("set_automation_points", a);
    }

    void clearTrackAutomation (int trackIndex)
    {
        auto target = owner.getTrackAutoTarget (trackIndex);
        auto a = args ({ { "track", trackIndex }, { "parameter", target.param } });
        if (target.device >= 0)
            a.getDynamicObject()->setProperty ("device", target.device);
        owner.api.execute ("clear_automation", a);
        repaint();
    }

    void showAutoParamMenu (int trackIndex)
    {
        auto* t = owner.session().getTrack (trackIndex);
        if (t == nullptr)
            return;
        auto cur = owner.getTrackAutoTarget (trackIndex);
        juce::PopupMenu m;
        m.addSectionHeader ("Automate parameter");
        m.addItem ("Track Volume", true, cur.device < 0 && cur.param == "volume", [this, trackIndex]
        {
            owner.trackAutoTargets[trackIndex] = { -1, "volume", "Volume" };
            repaint();
        });
        m.addItem ("Track Pan", true, cur.device < 0 && cur.param == "pan", [this, trackIndex]
        {
            owner.trackAutoTargets[trackIndex] = { -1, "pan", "Pan" };
            repaint();
        });

        auto devs = Session::getDevices (*t);
        if (! devs.isEmpty())
            m.addSeparator();
        for (int di = 0; di < devs.size(); ++di)
        {
            auto* d = devs.getUnchecked (di);
            juce::PopupMenu sub;
            int shown = 0;
            for (auto* ap : d->getAutomatableParameters())
            {
                if (++shown > 40) break;
                auto pid = ap->paramID;
                auto pname = ap->getParameterName();
                auto label = d->getName() + ": " + pname;
                sub.addItem (pname, true, cur.device == di && cur.param == pid, [this, trackIndex, di, pid, label]
                {
                    owner.trackAutoTargets[trackIndex] = { di, pid, label };
                    repaint();
                });
            }
            if (shown > 0)
                m.addSubMenu (d->getName(), sub);
        }

        m.addSeparator();
        m.addItem ("Clear automation for " + cur.label, [this, trackIndex] { clearTrackAutomation (trackIndex); });
        m.showMenuAsync ({});
    }

    void handleAutomationMouseDown (const juce::MouseEvent& e, int trackIndex, te::AudioTrack& track)
    {
        auto pts = readAutoPoints (track, trackIndex);
        auto laneY = trackIndex * laneHeight;
        auto normToY = [laneY] (double norm) { return (float) (laneY + 8) + (float) (1.0 - norm) * (float) juce::jmax (1, laneHeight - 16); };

        int hitIdx = -1;
        float bestDist = 11.0f;
        for (int i = 0; i < (int) pts.size(); ++i)
        {
            auto px = (float) owner.beatsToX (pts[(size_t) i].beat);
            auto py = normToY (pts[(size_t) i].value);
            auto dist = std::hypot ((float) e.x - px, (float) e.y - py);
            if (dist < bestDist)
            {
                bestDist = dist;
                hitIdx = i;
            }
        }

        if (e.mods.isPopupMenu())
        {
            if (hitIdx >= 0)
            {
                pts.erase (pts.begin() + hitIdx);
                commitAutomationPoints (trackIndex, pts);
                repaint();
            }
            else
            {
                showAutoParamMenu (trackIndex);
            }
            return;
        }

        if (hitIdx >= 0)
        {
            autoDrag = { trackIndex, hitIdx, false, std::move (pts) };
            repaint();
            return;
        }

        // Click on empty lane adds a new breakpoint and lets the user drag it immediately.
        auto snap = e.mods.isAltDown() ? 0.25 : 0.5;
        auto beat = juce::jmax (0.0, std::round (owner.xToBeats (e.x) / snap) * snap);
        auto norm = juce::jlimit (0.0, 1.0, 1.0 - (double) (e.y - (laneY + 8)) / (double) juce::jmax (1, laneHeight - 16));
        pts.push_back ({ beat, norm, 0.0 });
        commitAutomationPoints (trackIndex, pts);
        auto refreshed = readAutoPoints (track, trackIndex);
        int newIdx = -1;
        double bestBeatDiff = 1e9;
        for (int i = 0; i < (int) refreshed.size(); ++i)
        {
            double diff = std::abs (refreshed[(size_t) i].beat - beat);
            if (diff < bestBeatDiff) { bestBeatDiff = diff; newIdx = i; }
        }
        if (newIdx >= 0)
            autoDrag = { trackIndex, newIdx, false, std::move (refreshed) };
        repaint();
    }

    void drawAutomationLane (juce::Graphics& g, te::AudioTrack& t, int trackIndex)
    {
        auto laneY = trackIndex * laneHeight;
        auto laneRect = juce::Rectangle<int> (headerWidth, laneY, getWidth() - headerWidth, laneHeight);

        // Soft dimmed scrim so the automation curve reads clearly over clips
        g.setColour (Palette::background.withAlpha (0.38f));
        g.fillRect (laneRect);

        auto topY = (float) (laneY + 8);
        auto usableH = (float) juce::jmax (1, laneHeight - 16);
        auto normToY = [topY, usableH] (double norm) { return topY + (float) (1.0 - juce::jlimit (0.0, 1.0, norm)) * usableH; };

        // Subtle 50% guide line
        g.setColour (Palette::text.withAlpha (0.12f));
        g.drawHorizontalLine (juce::roundToInt (normToY (0.5)), (float) headerWidth, (float) getWidth());

        auto pts = (autoDrag.track == trackIndex) ? autoDrag.points : readAutoPoints (t, trackIndex);
        std::sort (pts.begin(), pts.end(), [] (const AutoPoint& a, const AutoPoint& b) { return a.beat < b.beat; });

        auto curveColour = Appearance::accent().brighter (0.25f);

        if (pts.empty())
        {
            auto* ap = resolveAutoParam (t, trackIndex);
            double cur = ap != nullptr ? (double) ap->getCurrentNormalisedValue() : 0.5;
            auto y = normToY (cur);
            float dashes[2] = { 5.0f, 5.0f };
            g.setColour (curveColour.withAlpha (0.45f));
            g.drawDashedLine ({ (float) headerWidth, y, (float) getWidth(), y }, dashes, 2, 1.2f);
            return;
        }

        juce::Path linePath, fillPath;
        float firstX = (float) owner.beatsToX (pts.front().beat);
        float firstY = normToY (pts.front().value);
        linePath.startNewSubPath ((float) headerWidth, firstY);
        linePath.lineTo (firstX, firstY);
        fillPath.startNewSubPath ((float) headerWidth, (float) (laneY + laneHeight - 1));
        fillPath.lineTo ((float) headerWidth, firstY);
        fillPath.lineTo (firstX, firstY);

        for (size_t i = 1; i < pts.size(); ++i)
        {
            auto x = (float) owner.beatsToX (pts[i].beat);
            auto y = normToY (pts[i].value);
            linePath.lineTo (x, y);
            fillPath.lineTo (x, y);
        }

        float lastY = normToY (pts.back().value);
        linePath.lineTo ((float) getWidth(), lastY);
        fillPath.lineTo ((float) getWidth(), lastY);
        fillPath.lineTo ((float) getWidth(), (float) (laneY + laneHeight - 1));
        fillPath.closeSubPath();

        g.setColour (curveColour.withAlpha (0.14f));
        g.fillPath (fillPath);
        g.setColour (curveColour);
        g.strokePath (linePath, juce::PathStrokeType (2.0f));

        for (int i = 0; i < (int) pts.size(); ++i)
        {
            auto x = (float) owner.beatsToX (pts[(size_t) i].beat);
            auto y = normToY (pts[(size_t) i].value);
            bool active = (autoDrag.track == trackIndex && autoDrag.pointIndex == i);
            float rad = active ? 5.5f : 4.0f;
            g.setColour (active ? Palette::text : curveColour);
            g.fillEllipse (x - rad, y - rad, rad * 2.0f, rad * 2.0f);
            g.setColour (Palette::background);
            g.drawEllipse (x - rad, y - rad, rad * 2.0f, rad * 2.0f, 1.2f);
        }
    }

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
        auto length = range.getLength().inBeats();
        auto laneY = trackIndex * laneHeight;
        auto beingDragged = drag.moved && drag.clip == c.itemID;

        if (beingDragged)
        {
            start = drag.previewStart;
            length = drag.previewLength > 0.0 ? drag.previewLength : length;
            laneY = drag.previewTrack * laneHeight;
        }

        auto x = owner.beatsToX (start);
        auto w = juce::jmax (4, juce::roundToInt (length * owner.pixelsPerBeat));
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
        else if (auto* wc = dynamic_cast<te::WaveAudioClip*> (&c))
        {
            // Warp & pitch badges in the header bar
            bool warped = wc->getAutoTempo() || wc->getTimeStretchMode() != te::TimeStretcher::disabled;
            float pitch = wc->getPitchChange();
            if ((warped || std::abs (pitch) > 0.05f) && w > 54)
            {
                juce::String badge = warped ? "WARP" : "";
                if (std::abs (pitch) > 0.05f)
                    badge += (badge.isNotEmpty() ? " " : "") + juce::String (pitch > 0 ? "+" : "") + juce::String (pitch, 0) + "st";
                auto bw = juce::jmin (w - 8, 66);
                auto br = juce::Rectangle<float> ((float) (x + w - bw - 3), (float) (laneY + 5), (float) bw, 12.0f);
                g.setColour (Palette::background.withAlpha (0.55f));
                g.fillRoundedRectangle (br, 3.0f);
                g.setColour (Palette::text);
                g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
                g.drawText (badge, br, juce::Justification::centred, false);
            }

            // Cached waveform preview
            auto area = r.reduced (2, 4).toFloat();
            if (area.getWidth() > 4.0f && area.getHeight() > 6.0f)
            {
                const auto& peaks = waveformPeaks (wc->getSourceFileReference().getFile());
                const int cols = juce::jmax (1, (int) area.getWidth());
                const float midY = area.getCentreY();
                const float halfH = area.getHeight() * 0.46f;
                const float gainLin = juce::jlimit (0.1f, 2.5f, juce::Decibels::decibelsToGain (wc->getGainDB()));

                g.setColour (colour.brighter (0.5f).withAlpha (0.85f));
                for (int px = 0; px < cols; px += 2)
                {
                    int b = juce::jlimit (0, (int) peaks.size() - 1, (int) ((double) px / (double) cols * (double) peaks.size()));
                    float h = juce::jmax (1.5f, juce::jmin (1.0f, peaks[(size_t) b] * gainLin) * halfH);
                    g.fillRect (area.getX() + (float) px, midY - h, 1.5f, h * 2.0f);
                }

                // Fade-in / fade-out visual shading
                auto& s = owner.session();
                auto startSec = wc->getPosition().getStart().inSeconds();
                auto fiBeats = s.secondsToBeats (startSec + wc->getFadeIn().inSeconds()) - s.secondsToBeats (startSec);
                auto foBeats = s.secondsToBeats (startSec + wc->getFadeOut().inSeconds()) - s.secondsToBeats (startSec);
                if (fiBeats > 0.01)
                {
                    float fw = juce::jmin (area.getWidth() * 0.5f, (float) (fiBeats * owner.pixelsPerBeat));
                    juce::Path fp;
                    fp.addTriangle (area.getX(), area.getY(), area.getX() + fw, area.getY(), area.getX(), area.getBottom());
                    g.setColour (Palette::background.withAlpha (0.35f));
                    g.fillPath (fp);
                }
                if (foBeats > 0.01)
                {
                    float fw = juce::jmin (area.getWidth() * 0.5f, (float) (foBeats * owner.pixelsPerBeat));
                    juce::Path fp;
                    fp.addTriangle (area.getRight() - fw, area.getY(), area.getRight(), area.getY(), area.getRight(), area.getBottom());
                    g.setColour (Palette::background.withAlpha (0.35f));
                    g.fillPath (fp);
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
        {
            if (owner.automationMode)
            {
                auto target = owner.getTrackAutoTarget (index);
                auto ar = local (autoParamRect()).toFloat();
                g.setColour (Appearance::accent().withAlpha (0.22f));
                g.fillRoundedRectangle (ar, 3.0f);
                g.setColour (Appearance::accent().withAlpha (0.7f));
                g.drawRoundedRectangle (ar, 3.0f, 1.0f);
                g.setColour (Palette::text);
                g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
                g.drawText (target.label + " v", ar.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true);
            }
            else
            {
                g.drawText (info, local ({ 14, 28, headerWidth - 24, 14 }), juce::Justification::centredLeft, true);
            }
        }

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
        m.addItem ("Insert MIDI track", [this] { owner.api.execute ("create_track", args ({ { "kind", "midi" } })); });
        m.addItem ("Insert Audio track", [this] { owner.api.execute ("create_track", args ({ { "kind", "audio" } })); });
        m.showMenuAsync ({});
    }

    void showLaneMenu (int trackIndex, double clickBeat)
    {
        auto* track = owner.session().getTrack (trackIndex);
        if (track == nullptr)
        {
            owner.showAddTrackMenu();
            return;
        }

        juce::PopupMenu m;
        auto isMidi = Session::getKind (*track) == TrackKind::midi;
        auto perBar = (double) owner.session().getBeatsPerBar();
        auto barStart = std::floor (clickBeat / perBar) * perBar;

        if (owner.rangeSel.active && owner.rangeSel.track == trackIndex && owner.rangeSel.len() >= 0.25)
        {
            auto start = owner.rangeSel.lo(), len = owner.rangeSel.len();
            auto lenLabel = juce::String (len, len == std::floor (len) ? 0 : 2) + " beats";
            if (isMidi)
            {
                m.addItem ("Create MIDI loop here (" + lenLabel + ")", [this, trackIndex, start, len]
                {
                    owner.createMidiClipInRange (trackIndex, start, len, true);
                });
                m.addItem ("Create MIDI clip here (" + lenLabel + ")", [this, trackIndex, start, len]
                {
                    owner.createMidiClipInRange (trackIndex, start, len, false);
                });
            }
            m.addItem ("Set loop region here (" + lenLabel + ")", [this, start, len]
            {
                owner.api.execute ("set_loop", args ({ { "start_beats", start }, { "length_beats", len }, { "enabled", true } }));
            });
            m.addSeparator();
        }
        else if (isMidi)
        {
            m.addItem ("Create 4-bar MIDI loop here", [this, trackIndex, barStart, perBar]
            {
                owner.createMidiClipInRange (trackIndex, barStart, perBar * 4.0, true);
            });
            m.addItem ("Create 1-bar MIDI clip here", [this, trackIndex, barStart, perBar]
            {
                owner.createMidiClipInRange (trackIndex, barStart, perBar, false);
            });
            m.addSeparator();
        }

        m.addItem ("Insert MIDI track", [this] { owner.api.execute ("create_track", args ({ { "kind", "midi" } })); });
        m.addItem ("Insert Audio track", [this] { owner.api.execute ("create_track", args ({ { "kind", "audio" } })); });
        m.showMenuAsync ({});
    }

    void showClipMenu()
    {
        juce::PopupMenu m;
        if (auto loc = owner.session().findClip (owner.selectedClip); loc.ptr != nullptr)
        {
            if (auto* wc = dynamic_cast<te::WaveAudioClip*> (loc.ptr))
            {
                int t = loc.track, c = loc.clip;
                bool warped = wc->getAutoTempo() || wc->getTimeStretchMode() != te::TimeStretcher::disabled;
                float pitch = wc->getPitchChange();
                float gain = wc->getGainDB();

                m.addItem ("Warp (tempo sync)", true, warped, [this, t, c, warped]
                {
                    owner.api.execute ("set_audio_clip", args ({ { "track", t }, { "clip", c }, { "warp", ! warped } }));
                });
                m.addItem ("Pitch +1 semitone", [this, t, c, pitch]
                {
                    owner.api.execute ("set_audio_clip", args ({ { "track", t }, { "clip", c }, { "pitch_semitones", (double) pitch + 1.0 } }));
                });
                m.addItem ("Pitch -1 semitone", [this, t, c, pitch]
                {
                    owner.api.execute ("set_audio_clip", args ({ { "track", t }, { "clip", c }, { "pitch_semitones", (double) pitch - 1.0 } }));
                });
                if (std::abs (pitch) > 0.05f)
                    m.addItem ("Reset pitch (0 st)", [this, t, c]
                    {
                        owner.api.execute ("set_audio_clip", args ({ { "track", t }, { "clip", c }, { "pitch_semitones", 0.0 } }));
                    });
                m.addSeparator();
                m.addItem ("Gain +3 dB", [this, t, c, gain]
                {
                    owner.api.execute ("set_audio_clip", args ({ { "track", t }, { "clip", c }, { "gain_db", (double) gain + 3.0 } }));
                });
                m.addItem ("Gain -3 dB", [this, t, c, gain]
                {
                    owner.api.execute ("set_audio_clip", args ({ { "track", t }, { "clip", c }, { "gain_db", (double) gain - 3.0 } }));
                });
                m.addItem ("Fade in / out (0.5 beat)", [this, t, c]
                {
                    owner.api.execute ("set_audio_clip", args ({ { "track", t }, { "clip", c }, { "fade_in_beats", 0.5 }, { "fade_out_beats", 0.5 } }));
                });
                m.addSeparator();
            }
        }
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
    if (playheadScrubbing)
        return playheadScrubBeat;
    return session().secondsToBeats (session().getTransportPosition().inSeconds());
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
    else if (session().isPlaying())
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
    m.addItem ("Insert MIDI track", [this] { api.execute ("create_track", args ({ { "kind", "midi" } })); });
    m.addItem ("Insert Audio track", [this] { api.execute ("create_track", args ({ { "kind", "audio" } })); });
    m.showMenuAsync ({});
}

void ArrangementView::createMidiClipInRange (int trackIndex, double startBeats, double lengthBeats, bool alsoLoop)
{
    auto* track = session().getTrack (trackIndex);
    if (track == nullptr || Session::getKind (*track) != TrackKind::midi)
        return;
    auto r = api.execute ("create_midi_clip", args ({ { "track", trackIndex }, { "start_beats", startBeats }, { "length_beats", lengthBeats } }));
    if (r.ok)
    {
        if (alsoLoop)
            api.execute ("set_loop", args ({ { "start_beats", startBeats }, { "length_beats", lengthBeats }, { "enabled", true } }));
        rangeSel = {};
        auto clips = Session::getClipsInOrder (*track);
        auto idx = (int) r.data["index"];
        if (juce::isPositiveAndBelow (idx, (int) clips.size()))
            setSelection (trackIndex, clips[(size_t) idx]->itemID);
    }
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

// Cmd+L: loop the highlighted range (if any) or the selected clips.
void ArrangementView::loopSelection()
{
    if (rangeSel.active && rangeSel.len() >= 0.25)
    {
        api.execute ("set_loop", args ({ { "start_beats", rangeSel.lo() }, { "length_beats", rangeSel.len() }, { "enabled", true } }));
        return;
    }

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
    if (! cmd && ch == 'a') { setAutomationMode (! automationMode); return true; }
    if (cmd && ch == 'd')   { duplicateSelection(); return true; }
    if (cmd && ch == 'e')   { splitSelectionAtPlayhead(); return true; }
    if (cmd && ch == 'l')   { loopSelection(); return true; }
    if (! cmd && ch == 'l')
    {
        if (rangeSel.active && rangeSel.len() >= 0.25)
        {
            if (auto* tr = session().getTrack (rangeSel.track); tr != nullptr && Session::getKind (*tr) == TrackKind::midi)
                createMidiClipInRange (rangeSel.track, rangeSel.lo(), rangeSel.len(), true);
            else
                loopSelection();
            return true;
        }
        loopSelection();
        return true;
    }
    if (cmd && key.getModifiers().isShiftDown() && ch == 'm')
    {
        if (rangeSel.active && rangeSel.len() >= 0.25)
            createMidiClipInRange (rangeSel.track, rangeSel.lo(), rangeSel.len(), false);
        else if (selectedTrack >= 0)
        {
            auto perBar = (double) session().getBeatsPerBar();
            auto start = std::floor (playheadBeats() / perBar) * perBar;
            createMidiClipInRange (selectedTrack, start, perBar * 4.0, false);
        }
        return true;
    }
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

void ArrangementView::setAutomationMode (bool on)
{
    automationMode = on;
    ruler->repaint();
    lanes->repaint();
}

ArrangementView::AutoTarget ArrangementView::getTrackAutoTarget (int trackIndex) const
{
    auto it = trackAutoTargets.find (trackIndex);
    return it != trackAutoTargets.end() ? it->second : AutoTarget {};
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
