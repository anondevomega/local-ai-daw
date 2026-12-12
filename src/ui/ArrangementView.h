#pragma once

#include "core/CommandApi.h"
#include "Theme.h"

namespace nova
{
/** The arrangement: a ruler, track headers on the left and clip lanes on a beat grid.
    Every edit goes through the CommandApi, so it is undoable and mirrors what an AI can do. */
class ArrangementView : public juce::Component,
                        private Session::Listener,
                        private juce::ValueTree::Listener,
                        private juce::Timer
{
public:
    explicit ArrangementView (CommandApi&);
    ~ArrangementView() override;

    void resized() override;
    void paint (juce::Graphics&) override;
    bool keyPressed (const juce::KeyPress&) override;

    /** The selected track, or -1. The device panel follows this. */
    int getSelectedTrack() const noexcept   { return selectedTrack; }
    std::function<void()> onSelectionChanged;
    void selectTrack (int);
    /** Selects a track and optionally one of its clips, and always tells listeners. */
    void setSelection (int track, te::EditItemID clip);
    te::EditItemID getSelectedClip() const noexcept   { return selectedClip; }

    /** A plugin dragged from the browser was dropped on a track (-1 = below the last track). */
    std::function<void (int track, const juce::String& pluginId)> onPluginDropped;
    /** A sample dragged from the browser was dropped on a track (-1 = below the last track). */
    std::function<void (int track, const juce::String& samplePath, double startBeats)> onSampleDropped;

    bool isAutomationMode() const noexcept   { return automationMode; }
    void setAutomationMode (bool on);

    static constexpr int headerWidth = 190, rulerHeight = 26, overviewHeight = 34, defaultLaneHeight = 72;
    /** Height of a track lane; shrinks when the whole song is fitted on screen. */
    static inline int laneHeight = defaultLaneHeight;
    /** True while the computer keyboard plays notes, so letters are not shortcuts. */
    static inline bool computerKeyboardActive = false;

    /** Fits the whole song across the width and every track into the height. */
    void fitAll();
    bool isCompact() const noexcept   { return laneHeight < 52; }

private:
    class Ruler;
    class Overview;
    class Lanes;

    CommandApi& api;
    juce::Viewport viewport;
    std::unique_ptr<Ruler> ruler;
    std::unique_ptr<Overview> overview;
    bool fitPending = true;

public:
    juce::String viewName = "arrangement";   // MainComponent sets this to "session" while the clip grid is shown
private:
    std::unique_ptr<Lanes> lanes;

    struct AutoTarget
    {
        int device = -1;                 // -1 = track volume/pan, >= 0 = device index
        juce::String param = "volume";   // "volume", "pan", or parameter id/name
        juce::String label = "Volume";
    };

    bool automationMode = false;
    std::map<int, AutoTarget> trackAutoTargets;
    AutoTarget getTrackAutoTarget (int trackIndex) const;

    struct RangeSelection
    {
        int track = -1;
        double startBeats = 0.0, endBeats = 0.0;
        bool active = false, dragging = false;

        double lo() const noexcept  { return juce::jmin (startBeats, endBeats); }
        double hi() const noexcept  { return juce::jmax (startBeats, endBeats); }
        double len() const noexcept { return hi() - lo(); }
    } rangeSel;

    void createMidiClipInRange (int trackIndex, double startBeats, double lengthBeats, bool alsoLoop);

    double pixelsPerBeat = 28.0;
    int selectedTrack = -1;
    te::EditItemID selectedClip;
    juce::Array<te::EditItemID> selectedClips;   // everything highlighted; selectedClip is the one last clicked
    bool needsUpdate = true;
    juce::ValueTree watchedState;

    Session& session()  { return api.getSession(); }
    void songReplaced() override;
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override  { needsUpdate = true; }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override               { needsUpdate = true; }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override        { needsUpdate = true; }
    void timerCallback() override;

    void updateContentSize();
    void setZoom (double newPixelsPerBeat, int anchorX);
    void setLaneHeight (int newHeight, int anchorY);
    void showAddTrackMenu();
    void deleteSelectedClip();
    void selectAllClips();
    void duplicateSelection();
    void splitSelectionAtPlayhead();
    void loopSelection();
    void zoomToFit (bool selectionOnly);
    bool isClipSelected (te::EditItemID id) const   { return selectedClips.contains (id); }

    double xToBeats (int x) const       { return (x - headerWidth) / pixelsPerBeat; }
    int beatsToX (double beats) const   { return headerWidth + juce::roundToInt (beats * pixelsPerBeat); }
    double playheadBeats();
    bool playheadScrubbing = false;
    double playheadScrubBeat = 0.0;
    /** Track index and clip index (in command API order) for a clip id, or {-1, -1}. */
    std::pair<int, int> locateClip (te::EditItemID);
};

} // namespace nova
