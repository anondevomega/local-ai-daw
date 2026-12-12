#include "PianoRoll.h"
#include "KeyUtil.h"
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

bool isBlackKey (int pitch)
{
    switch (pitch % 12) { case 1: case 3: case 6: case 8: case 10: return true; default: return false; }
}

juce::String pitchName (int pitch)   { return juce::MidiMessage::getMidiNoteName (pitch, true, true, 3); }
} // namespace

//==============================================================================
PianoRoll::PianoRoll (CommandApi& a) : api (a)
{
    addAndMakeVisible (gridBox);
    addAndMakeVisible (drawButton);
    drawButton.setClickingTogglesState (true);
    drawButton.setTooltip ("Draw mode (B): click to add notes. Off: drag to select, double-click to add.");
    drawButton.onClick = [this] { setDrawMode (drawButton.getToggleState()); };
    gridBox.addItem ("Grid 1/4", 1);
    gridBox.addItem ("Grid 1/8", 2);
    gridBox.addItem ("Grid 1/16", 3);
    gridBox.addItem ("Grid 1/32", 4);
    gridBox.setSelectedId (3, juce::dontSendNotification);
    gridBox.onChange = [this]
    {
        static const double steps[] = { 1.0, 0.5, 0.25, 0.125 };
        gridStep = steps[juce::jlimit (0, 3, gridBox.getSelectedId() - 1)];
        grabKeyboardFocus();
        repaint();
    };

    addAndMakeVisible (hint);
    hint.setText ("B = draw mode. Drag empty space to select, double-click adds a note, Cmd+A selects all, Delete removes.", juce::dontSendNotification);
    hint.setColour (juce::Label::textColourId, Palette::textDim);
    hint.setFont (juce::FontOptions (12.0f));

    setWantsKeyboardFocus (true);
    watched = session().getEdit().state;
    watched.addListener (this);
    startTimerHz (30);
}

PianoRoll::~PianoRoll()
{
    watched.removeListener (this);
}

te::MidiClip* PianoRoll::getClip (int* trackIndex, int* clipIndex)
{
    auto loc = session().findClip (clipId);
    if (trackIndex != nullptr) *trackIndex = loc.track;
    if (clipIndex != nullptr)  *clipIndex = loc.clip;
    return dynamic_cast<te::MidiClip*> (loc.ptr);
}

juce::var PianoRoll::withScene (juce::var a)
{
    // Clips in the clip grid are addressed by scene instead of by arrangement position.
    if (auto scene = session().findClip (clipId).scene; scene >= 0)
        a.getDynamicObject()->setProperty ("scene", scene);
    return a;
}

te::AudioTrack* PianoRoll::getTrack()
{
    return session().getTrack (session().findClip (clipId).track);
}

void PianoRoll::setClip (te::EditItemID id)
{
    if (id == clipId)
        return;

    clipId = id;
    selection.clear();
    drag = {};
    scrollBeats = 0.0;
    revealNotes();
    repaint();
}

void PianoRoll::revealNotes()
{
    scrollPitch = 77.0;
    if (auto* mc = getClip())
    {
        auto& notes = mc->getSequence().getNotes();
        if (! notes.isEmpty())
        {
            int lo = 127, hi = 0;
            for (auto* n : notes) { lo = juce::jmin (lo, n->getNoteNumber()); hi = juce::jmax (hi, n->getNoteNumber()); }
            auto rows = juce::jmax (8, (getHeight() - toolbarHeight - rulerHeight) / rowHeight);
            scrollPitch = juce::jlimit ((double) rows, 127.0, (double) (lo + hi) * 0.5 + rows * 0.5);
        }
    }
}

void PianoRoll::clampScroll()
{
    auto rows = (double) (getHeight() - toolbarHeight - rulerHeight) / rowHeight;
    scrollPitch = juce::jlimit (juce::jmin (127.0, rows), 127.0, scrollPitch);
    scrollBeats = juce::jmax (0.0, scrollBeats);
}

void PianoRoll::zoomRows (int delta)
{
    // Keep the pitch under the middle of the view where it was.
    auto rows = (double) (getHeight() - toolbarHeight - rulerHeight) / rowHeight;
    auto centre = scrollPitch - rows * 0.5;
    rowHeight = juce::jlimit (8, 40, rowHeight + delta);
    rows = (double) (getHeight() - toolbarHeight - rulerHeight) / rowHeight;
    scrollPitch = centre + rows * 0.5;
    clampScroll();
    repaint();
}

void PianoRoll::resized()
{
    gridBox.setBounds (keyWidth + 4, 4, 92, 22);
    drawButton.setBounds (keyWidth + 104, 4, 78, 22);
    hint.setBounds (keyWidth + 190, 4, juce::jmax (0, getWidth() - keyWidth - 190 - 260), 22);
    clampScroll();
}

void PianoRoll::timerCallback()
{
    if (! clipId.isValid())
        return;

    if (getClip() == nullptr)
    {
        clipId = {};
        selection.clear();
        repaint();
        return;
    }

    selection.removeIf ([] (const juce::ValueTree& v) { return ! v.getParent().isValid(); });

    auto [lo, hi] = session().getLiveMidiNoteMask();
    bool liveChanged = (lo != lastLiveMaskLo || hi != lastLiveMaskHi);
    lastLiveMaskLo = lo;
    lastLiveMaskHi = hi;

    if (needsRepaint || liveChanged || session().isPlaying())
    {
        needsRepaint = false;
        repaint();
    }
}

//==============================================================================
bool PianoRoll::isSelected (const te::MidiNote& n) const
{
    return selection.contains (n.state);
}

int PianoRoll::indexOf (te::MidiClip& mc, const te::MidiNote& n)
{
    return mc.getSequence().getNotes().indexOf (const_cast<te::MidiNote*> (&n));
}

juce::Rectangle<int> PianoRoll::noteRect (const te::MidiNote& n, bool withDrag) const
{
    auto start = n.getStartBeat().inBeats();
    auto length = n.getLengthBeats().inBeats();
    auto pitch = n.getNoteNumber();

    if (withDrag && drag.moved && selection.contains (n.state))
    {
        if (drag.mode == Mode::move)        { start += drag.dBeats; pitch += drag.dPitch; }
        else if (drag.mode == Mode::resize) { length = juce::jmax (gridStep, length + drag.dLength); }
    }

    return { beatToX (start), pitchToY (pitch) + 1, juce::jmax (3, juce::roundToInt (length * pixelsPerBeat) - 1), rowHeight - 2 };
}

te::MidiNote* PianoRoll::noteAt (juce::Point<int> p)
{
    if (auto* mc = getClip())
    {
        auto& notes = mc->getSequence().getNotes();
        for (int i = notes.size(); --i >= 0;)
            if (noteRect (*notes.getUnchecked (i), false).expanded (1, 0).contains (p))
                return notes.getUnchecked (i);
    }
    return nullptr;
}

//==============================================================================
void PianoRoll::paint (juce::Graphics& g)
{
    g.fillAll (Appearance::panel());
    g.setColour (Palette::outline);
    g.drawHorizontalLine (0, 0.0f, (float) getWidth());

    int trackIndex = -1;
    auto* mc = getClip (&trackIndex);

    if (mc == nullptr)
    {
        g.setColour (Palette::textDim);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("Click a MIDI clip in the arrangement to edit its notes. Double-click an empty spot on a MIDI track to make a clip.",
                    getLocalBounds().reduced (20), juce::Justification::centred);
        return;
    }

    auto area = gridArea();
    auto colour = Palette::trackColour (trackIndex);
    auto perBar = session().getBeatsPerBar();
    auto clipLen = mc->getLengthInBeats().inBeats();
    auto firstBeat = scrollBeats, lastBeat = xToBeat (getWidth());
    const auto playBlue = juce::Colour (0xff2e8bff);
    const bool isPlayingNow = session().isPlaying();
    const double head = session().secondsToBeats (session().getTransportPosition().inSeconds()) - mc->getStartBeat().inBeats();

    bool liveActive[128] {};
    bool clipPlaying[128] {};
    for (int p = 0; p < 128; ++p)
        liveActive[p] = session().isLiveMidiNoteActive (p) || (drag.mode == Mode::keys && drag.keyPitch == p);

    if (isPlayingNow && head >= 0.0 && head <= clipLen)
        for (auto* n : mc->getSequence().getNotes())
            if (head >= n->getStartBeat().inBeats() && head < n->getEndBeat().inBeats())
                if (juce::isPositiveAndBelow (n->getNoteNumber(), 128))
                    clipPlaying[n->getNoteNumber()] = true;

    g.saveState();
    g.reduceClipRegion (area);

    // Rows
    for (int pitch = 127; pitch >= 0; --pitch)
    {
        auto y = pitchToY (pitch);
        if (y + rowHeight < area.getY()) continue;
        if (y > area.getBottom()) break;
        g.setColour (isBlackKey (pitch) ? Palette::background.withAlpha (0.5f) : Palette::panelRaised.withAlpha (0.28f));
        g.fillRect (area.getX(), y, area.getWidth(), rowHeight);
        if (liveActive[pitch])
        {
            g.setColour (playBlue.withAlpha (0.24f));
            g.fillRect (area.getX(), y, area.getWidth(), rowHeight);
        }
        if (pitch % 12 == 0)
        {
            g.setColour (Palette::gridBar);
            g.drawHorizontalLine (y + rowHeight - 1, (float) area.getX(), (float) area.getRight());
        }
    }

    // Past the end of the clip
    auto endX = beatToX (clipLen);
    if (endX < area.getRight())
    {
        g.setColour (juce::Colours::black.withAlpha (0.28f));
        g.fillRect (juce::jmax (endX, area.getX()), area.getY(), area.getRight() - endX, area.getHeight());
    }

    // Vertical lines
    auto lineStep = gridStep;
    while (lineStep * pixelsPerBeat < 9.0)
        lineStep *= 2.0;
    for (auto t = std::floor (firstBeat / lineStep) * lineStep; t <= lastBeat; t += lineStep)
    {
        auto isBar = std::fmod (t, (double) perBar) < 1.0e-6;
        auto isBeat = std::fmod (t, 1.0) < 1.0e-6;
        g.setColour (isBar ? Palette::gridBar.brighter (0.3f) : isBeat ? Palette::gridBar : Palette::grid.withAlpha (0.7f));
        g.drawVerticalLine (beatToX (t), (float) area.getY(), (float) area.getBottom());
    }
    g.setColour (colour.withAlpha (0.8f));
    g.drawVerticalLine (endX, (float) area.getY(), (float) area.getBottom());

    // Notes
    for (auto* n : mc->getSequence().getNotes())
    {
        auto r = noteRect (*n, true);
        if (! r.intersects (area))
            continue;
        auto sel = isSelected (*n);
        bool sounding = isPlayingNow && head >= n->getStartBeat().inBeats() && head < n->getEndBeat().inBeats();
        auto vel = (float) n->getVelocity() / 127.0f;
        auto c = sounding ? playBlue.brighter (0.15f) : colour.withMultipliedBrightness (0.7f + 0.5f * vel);
        g.setColour (sel && ! sounding ? c.brighter (0.5f) : c);
        g.fillRoundedRectangle (r.toFloat(), 2.5f);
        g.setColour (sounding ? juce::Colours::white : sel ? juce::Colours::white : colour.brighter (0.6f).withAlpha (0.8f));
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 2.5f, (sel || sounding) ? 1.6f : 1.0f);
        if (r.getWidth() > 30)
        {
            g.setColour (sounding ? juce::Colours::white : Palette::background.withAlpha (0.9f));
            g.setFont (juce::FontOptions (10.0f));
            g.drawText (pitchName (n->getNoteNumber()), r.reduced (3, 0), juce::Justification::centredLeft, false);
        }
    }

    // New note being drawn
    if (drag.mode == Mode::create)
    {
        juce::Rectangle<int> r (beatToX (drag.newStart), pitchToY (drag.newPitch) + 1,
                                juce::jmax (3, juce::roundToInt (drag.newLength * pixelsPerBeat) - 1), rowHeight - 2);
        g.setColour (colour.brighter (0.4f).withAlpha (0.85f));
        g.fillRoundedRectangle (r.toFloat(), 2.5f);
    }

    if (drag.mode == Mode::marquee)
    {
        g.setColour (Appearance::accent().withAlpha (0.18f));
        g.fillRect (marquee);
        g.setColour (Appearance::accent());
        g.drawRect (marquee, 1);
    }

    // Playhead
    auto hx = beatToX (head);
    if (hx >= area.getX() && hx <= area.getRight())
    {
        g.setColour (Appearance::accent().brighter (0.5f));
        g.drawVerticalLine (hx, (float) area.getY(), (float) area.getBottom());
    }
    g.restoreState();

    // Ruler
    auto ruler = juce::Rectangle<int> (keyWidth, toolbarHeight, getWidth() - keyWidth, rulerHeight);
    g.setColour (Palette::panelRaised.withAlpha (0.6f));
    g.fillRect (ruler);
    g.saveState();
    g.reduceClipRegion (ruler);
    g.setFont (juce::FontOptions (10.5f));
    for (auto t = std::floor (firstBeat); t <= lastBeat; t += 1.0)
    {
        auto isBar = std::fmod (t, (double) perBar) < 1.0e-6;
        if (! isBar && pixelsPerBeat < 40.0)
            continue;
        auto x = beatToX (t);
        g.setColour (isBar ? Palette::textDim : Palette::gridBar);
        g.drawVerticalLine (x, (float) ruler.getY() + (isBar ? 2.0f : 9.0f), (float) ruler.getBottom());
        if (isBar)
            g.drawText (juce::String ((int) (t / perBar) + 1), x + 4, ruler.getY(), 40, rulerHeight, juce::Justification::centredLeft, false);
    }
    g.restoreState();

    // Piano keys
    auto keys = juce::Rectangle<int> (0, toolbarHeight + rulerHeight, keyWidth, getHeight() - toolbarHeight - rulerHeight);
    g.saveState();
    g.reduceClipRegion (keys);
    for (int pitch = 127; pitch >= 0; --pitch)
    {
        auto y = pitchToY (pitch);
        if (y + rowHeight < keys.getY()) continue;
        if (y > keys.getBottom()) break;
        auto black = isBlackKey (pitch);
        auto active = liveActive[pitch] || clipPlaying[pitch];
        auto keyCol = liveActive[pitch] ? playBlue.brighter (0.15f)
                    : clipPlaying[pitch] ? playBlue
                    : black ? juce::Colour (0xff15171b) : juce::Colour (0xffd9dde3);
        g.setColour (keyCol);
        g.fillRect (0, y, black ? keyWidth * 6 / 10 : keyWidth, rowHeight);
        if (active && black)
        {
            g.setColour (playBlue.withAlpha (0.45f));
            g.fillRect (keyWidth * 6 / 10, y, keyWidth - keyWidth * 6 / 10, rowHeight);
        }
        g.setColour (Palette::outline);
        g.drawHorizontalLine (y + rowHeight - 1, 0.0f, (float) keyWidth);
        if (pitch % 12 == 0)
        {
            g.setColour (active ? juce::Colours::white : Palette::background);
            g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
            g.drawText (pitchName (pitch), 0, y, keyWidth - 4, rowHeight, juce::Justification::centredRight, false);
        }
    }
    g.restoreState();
    g.setColour (Palette::outline);
    g.drawVerticalLine (keyWidth - 1, (float) toolbarHeight, (float) getHeight());
}

//==============================================================================
void PianoRoll::preview (int pitch, int velocity, bool hold)
{
    if (auto* mc = getClip())
        if (auto* t = getTrack())
        {
            // The selected track is the one the keyboard plays, so audition through that same live path:
            // it is what already sounds when you play a MIDI keyboard.
            if (session().getLiveMidiTrack() == t)
            {
                session().sendKeyboardNote (pitch, juce::jlimit (1, 127, velocity));
                if (hold)
                    heldPreviewPitch = pitch;
                else
                    juce::Timer::callAfterDelay (350, [this, pitch, safe = juce::Component::SafePointer<PianoRoll> (this)]
                    {
                        if (safe != nullptr)
                            session().sendKeyboardNote (pitch, 0);
                    });
                return;
            }

            t->playGuideNote (pitch, mc->getMidiChannel(), velocity, true, false, ! hold);
        }
}

void PianoRoll::mouseMove (const juce::MouseEvent& e)
{
    auto* n = noteAt (e.getPosition());
    auto onEdge = n != nullptr && noteRect (*n, false).getWidth() >= 12 && e.x >= noteRect (*n, false).getRight() - 6;
    setMouseCursor (onEdge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void PianoRoll::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    drag = {};
    auto* mc = getClip();
    auto p = e.getPosition();

    if (mc == nullptr || p.y < toolbarHeight)
        return;

    if (p.y < toolbarHeight + rulerHeight)
    {
        if (p.x >= keyWidth)
            api.execute ("set_position", args ({ { "beats", juce::jmax (0.0, mc->getStartBeat().inBeats() + snap (xToBeat (p.x))) } }));
        return;
    }

    if (p.x < keyWidth)
    {
        drag.mode = Mode::keys;
        drag.keyPitch = yToPitch (p.y);
        preview (drag.keyPitch, 100, true);
        repaint();
        return;
    }

    auto beat = xToBeat (p.x);
    auto pitch = yToPitch (p.y);
    auto* n = noteAt (p);

    if (e.mods.isPopupMenu())
    {
        if (n != nullptr)
        {
            if (! isSelected (*n))
                selection = { n->state };
            deleteSelected();
        }
        return;
    }

    if (n != nullptr)
    {
        if (e.mods.isShiftDown())
        {
            if (isSelected (*n)) selection.removeAllInstancesOf (n->state);
            else                 selection.add (n->state);
        }
        else if (! isSelected (*n))
        {
            selection = { n->state };
        }

        auto r = noteRect (*n, false);
        drag.mode = (r.getWidth() >= 12 && p.x >= r.getRight() - 6) ? Mode::resize : Mode::move;
        drag.grabbed = n;
        drag.grabBeat = beat;
        drag.grabPitch = pitch;
        preview (n->getNoteNumber(), n->getVelocity());
    }
    else
    {
        if (! e.mods.isShiftDown())
            selection.clear();

        if (! drawMode)
        {
            drag.mode = Mode::marquee;
            marqueeStart = p;
            marquee = { p.x, p.y, 0, 0 };
            repaint();
            return;
        }

        drag.mode = Mode::create;
        drag.newPitch = pitch;
        drag.newStart = juce::jmax (0.0, snapDown (beat));
        drag.newLength = gridStep;
        preview (pitch, 100);
    }

    repaint();
}

void PianoRoll::mouseDrag (const juce::MouseEvent& e)
{
    if (drag.mode == Mode::none || drag.mode == Mode::keys)
        return;

    auto* mc = getClip();
    if (mc == nullptr)
        return;

    auto beat = xToBeat (e.x);
    auto pitch = yToPitch (e.y);
    auto movedEnough = e.getDistanceFromDragStart() > 3;

    if (drag.mode == Mode::move && drag.grabbed != nullptr && movedEnough)
    {
        auto target = snap (drag.grabbed->getStartBeat().inBeats() + (beat - drag.grabBeat));
        auto dBeats = target - drag.grabbed->getStartBeat().inBeats();
        auto dPitch = pitch - drag.grabPitch;

        for (auto* n : mc->getSequence().getNotes())
        {
            if (! isSelected (*n))
                continue;
            dBeats = juce::jmax (dBeats, -n->getStartBeat().inBeats());
            dPitch = juce::jlimit (-n->getNoteNumber(), 127 - n->getNoteNumber(), dPitch);
        }

        if (dPitch != drag.dPitch)
            preview (drag.grabbed->getNoteNumber() + dPitch, drag.grabbed->getVelocity());

        drag.dBeats = dBeats;
        drag.dPitch = dPitch;
        drag.moved = true;
    }
    else if (drag.mode == Mode::resize && drag.grabbed != nullptr && movedEnough)
    {
        auto start = drag.grabbed->getStartBeat().inBeats();
        auto newLength = juce::jmax (gridStep, snap (start + drag.grabbed->getLengthBeats().inBeats() + (beat - drag.grabBeat)) - start);
        drag.dLength = newLength - drag.grabbed->getLengthBeats().inBeats();
        drag.moved = true;
    }
    else if (drag.mode == Mode::marquee)
    {
        marquee = juce::Rectangle<int>::leftTopRightBottom (juce::jmin (marqueeStart.x, e.x), juce::jmin (marqueeStart.y, e.y),
                                                             juce::jmax (marqueeStart.x, e.x), juce::jmax (marqueeStart.y, e.y))
                      .getIntersection (juce::Rectangle<int> (keyWidth, toolbarHeight + rulerHeight, getWidth() - keyWidth, getHeight()));
        drag.moved = true;
    }
    else if (drag.mode == Mode::create)
    {
        drag.newLength = juce::jmax (gridStep, snap (beat) - drag.newStart);
        drag.moved = true;
    }

    repaint();
}

void PianoRoll::mouseUp (const juce::MouseEvent& e)
{
    auto mode = drag.mode;
    auto moved = drag.moved;

    if (mode == Mode::keys)
    {
        if (heldPreviewPitch >= 0)
            session().sendKeyboardNote (heldPreviewPitch, 0);
        heldPreviewPitch = -1;
        if (auto* t = getTrack())
            t->turnOffGuideNotes();
    }
    else if (mode == Mode::marquee)
    {
        if (auto* mc = getClip())
            for (auto* n : mc->getSequence().getNotes())
                if (marquee.intersects (noteRect (*n, false)) && ! isSelected (*n))
                    selection.add (n->state);
        marquee = {};
    }
    else if (mode == Mode::create)
    {
        createNoteAt (drag.newStart, drag.newPitch, drag.newLength);
    }
    else if ((mode == Mode::move || mode == Mode::resize) && moved)
    {
        commitDrag();
    }
    else if (mode == Mode::move && ! e.mods.isShiftDown() && drag.grabbed != nullptr && selection.size() > 1)
    {
        selection = { drag.grabbed->state };   // plain click on one of several selected notes narrows to it
    }

    drag = {};
    needsRepaint = true;
    repaint();
}

void PianoRoll::createNoteAt (double start, int pitch, double length)
{
    int ti = -1, ci = -1;
    if (getClip (&ti, &ci) == nullptr)
        return;

    auto note = args ({ { "pitch", pitch }, { "start", start }, { "length", length }, { "velocity", 100 } });
    auto r = api.execute ("write_notes", withScene (args ({ { "track", ti }, { "clip", ci }, { "notes", juce::Array<juce::var> { note } } })));

    if (r.ok)
        if (auto* mc = getClip())
            for (auto* n : mc->getSequence().getNotes())
                if (n->getNoteNumber() == pitch && std::abs (n->getStartBeat().inBeats() - start) < 1.0e-6)
                    selection = { n->state };
}

void PianoRoll::mouseDoubleClick (const juce::MouseEvent& e)
{
    auto p = e.getPosition();
    if (getClip() == nullptr || p.x < keyWidth || p.y < toolbarHeight + rulerHeight || noteAt (p) != nullptr)
        return;

    createNoteAt (juce::jmax (0.0, snapDown (xToBeat (p.x))), yToPitch (p.y), gridStep);
    preview (yToPitch (p.y), 100);
    needsRepaint = true;
    repaint();
}

void PianoRoll::setDrawMode (bool on)
{
    drawMode = on;
    drawButton.setToggleState (on, juce::dontSendNotification);
    setMouseCursor (on ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

//==============================================================================
void PianoRoll::commitDrag()
{
    if (drag.mode == Mode::resize)
        editSelected (0.0, 0, drag.dLength);
    else
        editSelected (drag.dBeats, drag.dPitch, 0.0);
}

void PianoRoll::editSelected (double dBeats, int dPitch, double dLength)
{
    int ti = -1, ci = -1;
    auto* mc = getClip (&ti, &ci);
    if (mc == nullptr || selection.isEmpty())
        return;

    juce::Array<juce::var> edits;
    for (auto* n : mc->getSequence().getNotes())
    {
        if (! isSelected (*n))
            continue;
        auto start = juce::jmax (0.0, n->getStartBeat().inBeats() + dBeats);
        auto length = juce::jmax (gridStep * 0.25, n->getLengthBeats().inBeats() + dLength);
        auto pitch = juce::jlimit (0, 127, n->getNoteNumber() + dPitch);
        edits.add (args ({ { "index", indexOf (*mc, *n) }, { "pitch", pitch }, { "start", start }, { "length", length } }));
    }

    if (! edits.isEmpty())
        api.execute ("edit_notes", withScene (args ({ { "track", ti }, { "clip", ci }, { "edits", edits } })));
}

void PianoRoll::deleteSelected()
{
    int ti = -1, ci = -1;
    auto* mc = getClip (&ti, &ci);
    if (mc == nullptr)
        return;

    juce::Array<juce::var> indexes;
    for (auto* n : mc->getSequence().getNotes())
        if (isSelected (*n))
            indexes.add (indexOf (*mc, *n));

    selection.clear();
    if (! indexes.isEmpty())
        api.execute ("delete_notes", withScene (args ({ { "track", ti }, { "clip", ci }, { "indexes", indexes } })));
    needsRepaint = true;
}

void PianoRoll::selectAll()
{
    selection.clear();
    if (auto* mc = getClip())
        for (auto* n : mc->getSequence().getNotes())
            selection.add (n->state);
    repaint();
}

void PianoRoll::duplicateSelected()
{
    int ti = -1, ci = -1;
    auto* mc = getClip (&ti, &ci);
    if (mc == nullptr || selection.isEmpty())
        return;

    double lo = 1.0e9, hi = 0.0;
    for (auto* n : mc->getSequence().getNotes())
        if (isSelected (*n))
        {
            lo = juce::jmin (lo, n->getStartBeat().inBeats());
            hi = juce::jmax (hi, n->getStartBeat().inBeats() + n->getLengthBeats().inBeats());
        }

    auto offset = std::ceil ((hi - lo) / gridStep) * gridStep;
    juce::Array<juce::var> copies;
    for (auto* n : mc->getSequence().getNotes())
        if (isSelected (*n))
            copies.add (args ({ { "pitch", n->getNoteNumber() }, { "start", n->getStartBeat().inBeats() + offset },
                                { "length", n->getLengthBeats().inBeats() }, { "velocity", n->getVelocity() } }));

    if (! api.execute ("write_notes", withScene (args ({ { "track", ti }, { "clip", ci }, { "notes", copies } }))).ok)
        return;

    selection.clear();
    mc = getClip();
    if (mc == nullptr)
        return;
    for (auto* n : mc->getSequence().getNotes())
        for (auto& c : copies)
            if (n->getNoteNumber() == (int) c["pitch"] && std::abs (n->getStartBeat().inBeats() - (double) c["start"]) < 1.0e-6)
                selection.addIfNotAlreadyThere (n->state);
    needsRepaint = true;
}

//==============================================================================
bool PianoRoll::keyPressed (const juce::KeyPress& key)
{
    if (getClip() == nullptr)
        return false;

    auto cmd = key.getModifiers().isCommandDown();
    auto shift = key.getModifiers().isShiftDown();
    auto perBar = (double) session().getBeatsPerBar();

    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)  { deleteSelected(); return true; }
    if (! cmd && (keyLetter (key) == 'b'))  { setDrawMode (! drawMode); return true; }
    if (cmd && keyLetter (key) == 'a')                                    { selectAll(); return true; }
    if (cmd && keyLetter (key) == 'd')                                    { duplicateSelected(); return true; }
    if (key.getModifiers().isAltDown() && (key.getTextCharacter() == '=' || key.getTextCharacter() == '+' || key.getTextCharacter() == '-'))
    {
        zoomRows (key.getTextCharacter() == '-' ? -2 : 2);
        return true;
    }
    if (cmd && (key.getTextCharacter() == '=' || key.getTextCharacter() == '+')) { pixelsPerBeat = juce::jmin (400.0, pixelsPerBeat * 1.25); repaint(); return true; }
    if (cmd && key.getTextCharacter() == '-')                                    { pixelsPerBeat = juce::jmax (12.0, pixelsPerBeat / 1.25); repaint(); return true; }

    if (! selection.isEmpty())
    {
        auto code = key.getKeyCode();
        if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
        {
            // Up/Down = 1 semitone; Shift+Up/Down or Cmd+Shift+Up/Down = 1 octave (12 semitones).
            auto step = (shift || cmd) ? 12 : 1;
            auto d = (code == juce::KeyPress::upKey ? 1 : -1) * step;
            editSelected (0.0, d, 0.0);
            return true;
        }
        if ((code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey) && ! cmd)
        {
            // Left/Right = 1 grid step; Shift+Left/Right = 1 bar.
            auto d = (code == juce::KeyPress::rightKey ? 1.0 : -1.0) * (shift ? perBar : gridStep);
            editSelected (d, 0, 0.0);
            return true;
        }
    }

    return false;
}

void PianoRoll::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown())
    {
        auto anchor = xToBeat (e.x);
        pixelsPerBeat = juce::jlimit (12.0, 400.0, pixelsPerBeat * (w.deltaY > 0 ? 1.12 : 1.0 / 1.12));
        scrollBeats = juce::jmax (0.0, anchor - (e.x - keyWidth) / pixelsPerBeat);
    }
    else if (e.mods.isAltDown())
    {
        zoomRows (w.deltaY > 0 ? 2 : -2);
    }
    else
    {
        auto rows = (double) (getHeight() - toolbarHeight - rulerHeight) / rowHeight;
        scrollPitch = juce::jlimit (juce::jmin (127.0, rows), 127.0, scrollPitch + (e.mods.isShiftDown() ? 0.0 : w.deltaY * 12.0));
        auto horizontal = e.mods.isShiftDown() ? w.deltaY : w.deltaX;
        scrollBeats = juce::jmax (0.0, scrollBeats - horizontal * 400.0 / pixelsPerBeat);
    }
    repaint();
}

} // namespace nova
