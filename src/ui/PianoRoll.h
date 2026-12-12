#pragma once

#include "core/CommandApi.h"
#include "Theme.h"

namespace nova
{
/** Note editor for one MIDI clip.
    - Click empty space to draw a note (drag to set its length); click a note to select it,
      drag to move, drag its right edge to resize; shift-click adds to the selection.
    - Delete removes, arrow keys nudge (shift = octave / bar), Cmd+A selects all, Cmd+D duplicates.
    - Click the piano keys to hear a pitch. Cmd+scroll zooms time, scroll moves around.
    Every change goes through the command API, so it's undoable and the same as what an AI does. */
class PianoRoll : public juce::Component,
                  private juce::ValueTree::Listener,
                  private juce::Timer
{
public:
    explicit PianoRoll (CommandApi&);
    ~PianoRoll() override;

    void setClip (te::EditItemID);
    te::EditItemID getClip() const noexcept     { return clipId; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    static constexpr int keyWidth = 58, toolbarHeight = 30, rulerHeight = 18;

private:
    CommandApi& api;
    te::EditItemID clipId;
    juce::ComboBox gridBox;
    juce::Label hint;
    juce::TextButton drawButton { "Draw (B)" };
    bool drawMode = false;
    juce::Rectangle<int> marquee;
    juce::Point<int> marqueeStart;
    void setDrawMode (bool);
    void createNoteAt (double beat, int pitch, double length);

    double pixelsPerBeat = 80.0;
    double scrollBeats = 0.0;
    int rowHeight = 13;                  // vertical zoom: 8..40 pixels per semitone
    double scrollPitch = 84.0;           // pitch shown at the top edge
    double gridStep = 0.25;              // beats
    juce::Array<juce::ValueTree> selection;
    bool needsRepaint = true;
    juce::ValueTree watched;

    enum class Mode { none, move, resize, create, keys, marquee };
    struct Drag
    {
        Mode mode = Mode::none;
        double grabBeat = 0.0;
        int grabPitch = 0;
        te::MidiNote* grabbed = nullptr;
        double dBeats = 0.0, dLength = 0.0;
        int dPitch = 0;
        // Pending new note while creating
        int newPitch = 0;
        double newStart = 0.0, newLength = 0.0;
        bool moved = false;
        int keyPitch = -1;
    } drag;

    Session& session()   { return api.getSession(); }
    te::MidiClip* getClip (int* trackIndex = nullptr, int* clipIndex = nullptr);
    te::AudioTrack* getTrack();

    juce::Rectangle<int> gridArea() const   { return getLocalBounds().withTrimmedTop (toolbarHeight + rulerHeight).withTrimmedLeft (keyWidth); }
    int beatToX (double beats) const        { return keyWidth + juce::roundToInt ((beats - scrollBeats) * pixelsPerBeat); }
    double xToBeat (int x) const            { return scrollBeats + (x - keyWidth) / pixelsPerBeat; }
    int pitchToY (int pitch) const          { return toolbarHeight + rulerHeight + juce::roundToInt ((scrollPitch - pitch) * rowHeight) - rowHeight; }
    int yToPitch (int y) const              { return juce::jlimit (0, 127, (int) std::floor (scrollPitch - (double) (y - toolbarHeight - rulerHeight) / rowHeight)); }
    double snap (double beats) const        { return std::round (beats / gridStep) * gridStep; }
    double snapDown (double beats) const    { return std::floor (beats / gridStep + 1.0e-9) * gridStep; }

    juce::Rectangle<int> noteRect (const te::MidiNote&, bool withDrag) const;
    te::MidiNote* noteAt (juce::Point<int>);
    bool isSelected (const te::MidiNote&) const;
    int indexOf (te::MidiClip&, const te::MidiNote&);

    void timerCallback() override;
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override  { needsRepaint = true; }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override               { needsRepaint = true; }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override        { needsRepaint = true; }

    void commitDrag();
    void editSelected (double dBeats, int dPitch, double dLength);
    void deleteSelected();
    void duplicateSelected();
    void selectAll();
    void preview (int pitch, int velocity, bool hold = false);
    void revealNotes();
    void clampScroll();
    juce::var withScene (juce::var);
    int heldPreviewPitch = -1;
    uint64_t lastLiveMaskLo = 0, lastLiveMaskHi = 0;
    void zoomRows (int delta);
};

} // namespace nova
