#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace nova
{
namespace te = tracktion;

/** The kind of a track as the user sees it. Tracktion uses one AudioTrack type for
    both; we keep the user-facing kind as a property on the track's state. */
enum class TrackKind { audio, midi };

/** Owns the Tracktion Engine and the open song (an Edit), and offers the small set of
    lookups the command API and the UI share. All calls run on the message thread. */
class Session
{
public:
    explicit Session (te::Engine&);
    ~Session();

    te::Engine& getEngine() noexcept         { return engine; }
    te::Edit& getEdit() noexcept             { return *edit; }
    te::TransportControl& getTransport()     { return edit->getTransport(); }
    juce::UndoManager& getUndoManager()      { return edit->getUndoManager(); }

    /** Replaces the song with an empty one. The file is where it will be saved. */
    void newSong (const juce::File& file = {});
    juce::Result openSong (const juce::File&);
    juce::Result saveSong (const juce::File& asFile = {});
    juce::File getSongFile() const;

    //==============================================================================
    juce::Array<te::AudioTrack*> getTracks() const;
    te::AudioTrack* getTrack (int index) const;
    te::AudioTrack* insertTrack (TrackKind, const juce::String& name);
    static TrackKind getKind (const te::Track&);

    /** A track's clips ordered by start time. Clip indexes in the command API use this order. */
    static std::vector<te::Clip*> getClipsInOrder (te::ClipTrack&);
    static juce::String kindToString (TrackKind k)  { return k == TrackKind::midi ? "midi" : "audio"; }

    struct ClipLocation { int track = -1, clip = -1; te::Clip* ptr = nullptr; int scene = -1; /* >= 0: a clip-grid clip in that scene */ };
    /** Finds a clip anywhere in the song by id; track and clip are the command API indexes. */
    ClipLocation findClip (te::EditItemID) const;

    /** A track's instruments and effects, in signal order, without the built-in
        volume and meter stages every track has. "Device" indexes in the API use this list. */
    static juce::Array<te::Plugin*> getDevices (te::AudioTrack&);
    /** Where a new device goes: instruments at the start, effects before the volume stage. */
    static int getInsertIndex (te::AudioTrack&, bool instrument);

    /** Routes all MIDI inputs to this track with monitoring, so a keyboard plays its
        instrument. Pass nullptr to disconnect. Like auto-arm in other DAWs. */
    void setLiveMidiTrack (te::AudioTrack*);
    te::AudioTrack* getLiveMidiTrack() const    { return liveTrack; }

    /** True while an export is rendering: the song must not be replaced or closed then. */
    std::atomic<bool> renderInProgress { false };

    /** Things the user should know about the last start (a device that hung, a frozen run); get_app_notice reports it. */
    juce::String startupNotice;

    /** Snapshots transport state before detaching the edit for offline render, and restores normal queries after. */
    void beginRender();
    void endRender();

    /** Render-safe transport queries: return cached values while renderInProgress is true so timers/UI/commands
        never touch a detached TransportControl. */
    te::TimeRange getLoopRange() const;
    bool isLooping() const;
    te::TimePosition getTransportPosition() const;
    bool isPlaying() const;
    bool isRecording() const;

    /** Plays a note on the live track from the computer keyboard (velocity 0 = note off). */
    void sendKeyboardNote (int note, int velocity);
    /** Live MIDI note-on state (from physical MIDI controllers or computer keyboard), lock-free. */
    bool isLiveMidiNoteActive (int note) const noexcept;
    std::pair<uint64_t, uint64_t> getLiveMidiNoteMask() const noexcept;
    /** Re-reads the list of MIDI ports when something was plugged in or removed. Cheap; call from a timer. */
    void refreshMidiPorts();
    /** Names, enabled state and whether each is a real port or Nova's computer keyboard. */
    juce::var describeMidiInputs() const;
    bool setMidiInputEnabled (const juce::String& name, bool enabled);

    /** Seconds per beat helpers, using the song's tempo map. */
    double beatsToSeconds (double beats) const;
    double secondsToBeats (double seconds) const;
    int getBeatsPerBar() const;

    /** Listeners hear about the song being replaced (new/open), so views can rebind. */
    struct Listener
    {
        virtual ~Listener() = default;
        virtual void songReplaced() = 0;
    };
    void addListener (Listener* l)      { listeners.add (l); }
    void removeListener (Listener* l)   { listeners.remove (l); }

    /** What the UI is currently showing (visible range, zoom, active view); the UI publishes it, get_view reports it. */
    void setViewInfo (juce::var v)      { viewInfo = std::move (v); }
    juce::var getViewInfo() const       { return viewInfo; }

    /** Flushes a plugin's state to its ValueTree, retrying directly on the message thread without suspending
        processing if an AU/VST3 (such as Spitfire LABS / BBC SO) returns an empty jucePluginState, and never
        overwriting a previously captured valid state with an empty one. */
    static void flushPluginState (te::Plugin&);
    static bool hasEmptyJucePluginState (const juce::MemoryBlock&);

    /** Parses a command line or macOS Finder open-file string and returns the first existing .novasong/.lwsong file. */
    static juce::File extractSongFileFromCommandLine (const juce::String& commandLine);

private:
    te::AudioTrack* liveTrack = nullptr;
    juce::StringArray userDisabledMidi;
    int knownMidiPorts = -1;
    juce::var viewInfo;
    mutable te::TimeRange cachedLoopRange;
    mutable bool cachedLooping = false;
    mutable te::TimePosition cachedPosition;
    std::atomic<uint64_t> liveNotesLo { 0 }, liveNotesHi { 0 };
    void setLiveNoteBit (int note, bool on) noexcept;
    void attachMidiMonitors();
    void detachMidiMonitors();
    struct LiveMidiMonitor;
    std::unique_ptr<LiveMidiMonitor> midiMonitor;
    te::Engine& engine;
    std::unique_ptr<te::Edit> edit;
    juce::ListenerList<Listener> listeners;

    void setEdit (std::unique_ptr<te::Edit>);
    static juce::File defaultSongFile();
};

} // namespace nova
