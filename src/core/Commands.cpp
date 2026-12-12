// The built-in command set. Each command is a tool an AI agent can call, and the
// UI calls the same ones, so behaviour never drifts between the two.

#include "CommandHelpers.h"

namespace nova
{
namespace
{
using P = Schema::Property;

using namespace detail;

const P trackArg { "track", "integer", "Track index, 0 = first track (see get_song_state)", true };
const P clipArg  { "clip", "integer", "Clip index on the track, ordered by start time. For a clip-grid clip pass scene instead and any clip number", true };

std::vector<te::Clip*> sortedClips (te::AudioTrack& t)  { return Session::getClipsInOrder (t); }

te::Clip* clipFrom (te::AudioTrack& t, const Args& a, juce::String& error)
{
    // With a "scene" argument the clip is the one in that clip-grid slot instead of an arrangement clip.
    if (a.has ("scene"))
    {
        auto slots = t.getClipSlotList().getClipSlots();
        auto scene = a.integer ("scene", -1);
        if (juce::isPositiveAndBelow (scene, slots.size()))
            if (auto* c = slots.getUnchecked (scene)->getClip())
                return c;
        error = "No clip in scene " + juce::String (scene) + " on track '" + t.getName() + "'";
        return nullptr;
    }

    auto clips = sortedClips (t);
    auto index = a.integer ("clip", -1);

    if (juce::isPositiveAndBelow (index, (int) clips.size()))
        return clips[(size_t) index];

    error = "No clip at index " + juce::String (index) + " on track '" + t.getName() + "'";
    return nullptr;
}

juce::var describeClip (Session& s, te::Clip& c, int index)
{
    auto beats = c.getEditBeatRange();
    auto clip = obj ({ { "index", index },
                       { "name", c.getName() },
                       { "start_beats", beats.getStart().inBeats() },
                       { "length_beats", beats.getLength().inBeats() },
                       { "type", dynamic_cast<te::MidiClip*> (&c) != nullptr ? "midi" : "audio" } });

    if (auto* mc = dynamic_cast<te::MidiClip*> (&c))
        clip.getDynamicObject()->setProperty ("note_count", mc->getSequence().getNumNotes());
    else if (auto* wc = dynamic_cast<te::WaveAudioClip*> (&c))
    {
        auto* o = clip.getDynamicObject();
        o->setProperty ("file", wc->getSourceFileReference().getFile().getFullPathName());
        o->setProperty ("gain_db", (double) wc->getGainDB());
        o->setProperty ("pitch_semitones", (double) wc->getPitchChange());
        o->setProperty ("speed_ratio", wc->getSpeedRatio());
        o->setProperty ("warp", wc->getAutoTempo() || wc->getTimeStretchMode() != te::TimeStretcher::disabled);
    }

    juce::ignoreUnused (s);
    return clip;
}

juce::var describeTrack (Session& s, te::AudioTrack& t, int index)
{
    juce::Array<juce::var> clips;
    int ci = 0;

    for (auto* c : sortedClips (t))
        clips.add (describeClip (s, *c, ci++));

    auto* vol = t.getVolumePlugin();

    return obj ({ { "index", index },
                  { "name", t.getName() },
                  { "kind", Session::kindToString (Session::getKind (t)) },
                  { "volume_db", vol != nullptr ? (double) vol->getVolumeDb() : 0.0 },
                  { "pan", vol != nullptr ? (double) vol->getPan() : 0.0 },
                  { "mute", t.isMuted (false) },
                  { "solo", t.isSolo (false) },
                  { "role", t.state.getProperty ("novaRole", "track").toString() },
                  { "group", t.getParentFolderTrack() != nullptr ? t.getParentFolderTrack()->getName() : juce::String() },
                  { "sends", describeSends (s, t) },
                  { "clips", clips } });
}

juce::var songState (Session& s)
{
    auto& edit = s.getEdit();
    auto* ts = edit.tempoSequence.getTimeSig (0);

    juce::Array<juce::var> tracks;
    int i = 0;
    for (auto* t : s.getTracks())
        tracks.add (describeTrack (s, *t, i++));

    auto loop = s.getLoopRange();

    return obj ({ { "file", s.getSongFile().getFullPathName() },
                  { "tempo_bpm", edit.tempoSequence.getTempo (0)->getBpm() },
                  { "time_signature", ts != nullptr ? ts->getStringTimeSig() : juce::String ("4/4") },
                  { "position_beats", s.secondsToBeats (s.getTransportPosition().inSeconds()) },
                  { "playing", s.isPlaying() },
                  { "recording", s.isRecording() },
                  { "metronome", edit.clickTrackEnabled.get() },
                  { "loop", obj ({ { "enabled", s.isLooping() },
                                   { "start_beats", s.secondsToBeats (loop.getStart().inSeconds()) },
                                   { "end_beats", s.secondsToBeats (loop.getEnd().inSeconds()) } }) },
                  { "tracks", tracks } });
}

} // namespace

void registerCoreCommands (CommandApi& api)
{
    //==============================================================================
    // Song
    api.add ({ "get_song_state",
               "Returns the whole song: tempo, time signature, transport, loop, and every track with its clips. Call this first to see what exists.",
               Schema::object ({}), false,
               [] (Session& s, const Args&) { return CommandResult::success (songState (s)); } });

    api.add ({ "new_song", "Closes the current song and starts an empty one.",
               Schema::object ({}), false,
               [] (Session& s, const Args&)
               {
                   if (s.renderInProgress.load())
                       return CommandResult::failure ("An export is still rendering; wait for get_export_status to finish before replacing the song");
                   s.newSong();
                   return CommandResult::success (songState (s)); } });

    api.add ({ "save_song", "Saves the song. Pass a path to save as a new file (.novasong).",
               Schema::object ({ P { "path", "string", "Absolute file path; omit to save in place" } }), false,
               [] (Session& s, const Args& a)
               {
                   auto path = a.string ("path");
                   auto file = path.isNotEmpty() ? juce::File (path) : juce::File();
                   auto r = s.saveSong (file);
                   return r.wasOk() ? CommandResult::success (obj ({ { "file", s.getSongFile().getFullPathName() } }))
                                    : CommandResult::failure (r.getErrorMessage());
               } });

    api.add ({ "open_song", "Opens a saved song file, replacing the current song.",
               Schema::object ({ P { "path", "string", "Absolute path of a .novasong file", true } }), false,
               [] (Session& s, const Args& a)
               {
                   if (s.renderInProgress.load())
                       return CommandResult::failure ("An export is still rendering; wait for get_export_status to finish before opening another song");
                   auto r = s.openSong (juce::File (a.string ("path")));
                   return r.wasOk() ? CommandResult::success (songState (s)) : CommandResult::failure (r.getErrorMessage());
               } });

    api.add ({ "set_tempo", "Sets the song tempo in beats per minute.",
               Schema::object ({ P { "bpm", "number", "Tempo, 20 to 999", true, range (20, 999) } }), true,
               [] (Session& s, const Args& a)
               {
                   auto bpm = a.number ("bpm", 0);
                   if (bpm < 20 || bpm > 999)
                       return CommandResult::failure ("bpm must be between 20 and 999");
                   s.getEdit().tempoSequence.getTempo (0)->setBpm (bpm);
                   return CommandResult::success (obj ({ { "tempo_bpm", bpm } }));
               } });

    api.add ({ "set_time_signature", "Sets the time signature, e.g. 4/4, 3/4, 6/8.",
               Schema::object ({ P { "numerator", "integer", "Beats per bar, 1 to 32", true, range (1, 32) },
                                 P { "denominator", "integer", "Note value: 2, 4, 8 or 16", true } }), true,
               [] (Session& s, const Args& a)
               {
                   auto num = a.integer ("numerator", 0), den = a.integer ("denominator", 0);
                   if (num < 1 || num > 32 || ! (den == 2 || den == 4 || den == 8 || den == 16))
                       return CommandResult::failure ("Use a numerator 1 to 32 and a denominator of 2, 4, 8 or 16");
                   auto sig = juce::String (num) + "/" + juce::String (den);
                   s.getEdit().tempoSequence.getTimeSig (0)->setStringTimeSig (sig);
                   return CommandResult::success (obj ({ { "time_signature", sig } }));
               } });

    //==============================================================================
    // Transport
    api.add ({ "play", "Starts playback from the current position.", Schema::object ({}), false,
               [] (Session& s, const Args&)
               {
                   if (s.renderInProgress.load())
                       return CommandResult::failure ("An export is still rendering; wait for get_export_status to finish");
                   s.getTransport().play (false);
                   return CommandResult::success();
               } });

    api.add ({ "stop", "Stops playback or recording.", Schema::object ({}), false,
               [] (Session& s, const Args&)
               {
                   if (s.renderInProgress.load())
                       return CommandResult::failure ("An export is still rendering; wait for get_export_status to finish");
                   s.getTransport().stop (false, false);
                   return CommandResult::success();
               } });

    api.add ({ "record", "Starts recording on armed tracks.", Schema::object ({}), false,
               [] (Session& s, const Args&)
               {
                   if (s.renderInProgress.load())
                       return CommandResult::failure ("An export is still rendering; wait for get_export_status to finish");
                   s.getTransport().record (false);
                   return CommandResult::success();
               } });

    api.add ({ "set_position", "Moves the playhead to a beat (0 = song start).",
               Schema::object ({ P { "beats", "number", "Position in beats", true, range (0, 1e6) } }), false,
               [] (Session& s, const Args& a)
               {
                   if (s.renderInProgress.load())
                       return CommandResult::failure ("An export is still rendering; wait for get_export_status to finish");
                   s.getTransport().setPosition (te::TimePosition::fromSeconds (s.beatsToSeconds (juce::jmax (0.0, a.number ("beats", 0)))));
                   return CommandResult::success();
               } });

    api.add ({ "set_loop", "Sets the loop region and turns looping on or off.",
               Schema::object ({ P { "start_beats", "number", "Loop start in beats", true, range (0, 1e6) },
                                 P { "length_beats", "number", "Loop length in beats", true, range (0.25, 1e6) },
                                 P { "enabled", "boolean", "Loop on (default true)" } }), false,
               [] (Session& s, const Args& a)
               {
                   if (s.renderInProgress.load())
                       return CommandResult::failure ("An export is still rendering; wait for get_export_status to finish");
                   auto start = juce::jmax (0.0, a.number ("start_beats", 0));
                   auto len = a.number ("length_beats", 0);
                   if (len <= 0)
                       return CommandResult::failure ("length_beats must be more than 0");
                   auto& tc = s.getTransport();
                   tc.setLoopRange ({ te::TimePosition::fromSeconds (s.beatsToSeconds (start)),
                                      te::TimePosition::fromSeconds (s.beatsToSeconds (start + len)) });
                   tc.looping = a.boolean ("enabled", true);
                   return CommandResult::success();
               } });

    api.add ({ "set_metronome", "Turns the metronome click on or off.",
               Schema::object ({ P { "enabled", "boolean", "Click on or off", true } }), false,
               [] (Session& s, const Args& a)
               {
                   s.getEdit().clickTrackEnabled = a.boolean ("enabled", false);
                   return CommandResult::success();
               } });

    //==============================================================================
    // Tracks
    api.add ({ "create_track", "Adds a track at the end. MIDI tracks hold instruments and MIDI clips; audio tracks hold recordings and samples.",
               Schema::object ({ P { "kind", "string", "midi or audio", true, obj ({ { "enum", juce::Array<juce::var> { "midi", "audio" } } }) },
                                 P { "name", "string", "Track name (optional)" } }), true,
               [] (Session& s, const Args& a)
               {
                   auto kindName = a.string ("kind");
                   if (kindName != "midi" && kindName != "audio")
                       return CommandResult::failure ("kind must be 'midi' or 'audio'");
                   auto* t = s.insertTrack (kindName == "midi" ? TrackKind::midi : TrackKind::audio, a.string ("name"));
                   if (t == nullptr)
                       return CommandResult::failure ("Could not create the track");
                   return CommandResult::success (describeTrack (s, *t, s.getTracks().indexOf (t)));
               } });

    api.add ({ "delete_track", "Removes a track and everything on it.",
               Schema::object ({ trackArg }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   s.getEdit().deleteTrack (t);
                   return CommandResult::success();
               } });

    api.add ({ "rename_track", "Renames a track.",
               Schema::object ({ trackArg, P { "name", "string", "New name", true } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   t->setName (a.string ("name"));
                   return CommandResult::success();
               } });

    api.add ({ "set_track_volume", "Sets a track's volume in dB (0 = unity, -inf..+6).",
               Schema::object ({ trackArg, P { "db", "number", "Volume in dB, -100 to 6 (volume_db also works)", false, range (-100, 6) },
                                 P { "volume_db", "number", "Same as db", false, range (-100, 6) } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   if (! a.has ("db") && ! a.has ("volume_db"))
                       return CommandResult::failure ("Give the volume as db (in dB)");
                   if (auto* v = t->getVolumePlugin())
                       v->setVolumeDb ((float) juce::jlimit (-100.0, 6.0, a.has ("db") ? a.number ("db", 0) : a.number ("volume_db", 0)));
                   return CommandResult::success();
               } });

    api.add ({ "set_track_pan", "Sets a track's pan from -1 (left) to 1 (right).",
               Schema::object ({ trackArg, P { "pan", "number", "-1 to 1", true, range (-1, 1) } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   if (auto* v = t->getVolumePlugin())
                       v->setPan ((float) juce::jlimit (-1.0, 1.0, a.number ("pan", 0)));
                   return CommandResult::success();
               } });

    api.add ({ "set_track_mute", "Mutes or unmutes a track.",
               Schema::object ({ trackArg, P { "mute", "boolean", "true to mute", true } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   t->setMute (a.boolean ("mute", false));
                   return CommandResult::success();
               } });

    api.add ({ "set_track_solo", "Solos or unsolos a track.",
               Schema::object ({ trackArg, P { "solo", "boolean", "true to solo", true } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   t->setSolo (a.boolean ("solo", false));
                   return CommandResult::success();
               } });

    //==============================================================================
    // Clips and notes
    api.add ({ "create_midi_clip", "Creates an empty MIDI clip on a MIDI track in the arrangement.",
               Schema::object ({ trackArg,
                                 P { "start_beats", "number", "Clip start in beats from the song start", true, range (0, 1e6) },
                                 P { "length_beats", "number", "Clip length in beats (4 = one bar of 4/4)", true, range (0.25, 1e6) },
                                 P { "name", "string", "Clip name (optional)" } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   if (Session::getKind (*t) != TrackKind::midi)
                       return CommandResult::failure ("Track '" + t->getName() + "' is an audio track; MIDI clips go on MIDI tracks");
                   auto start = juce::jmax (0.0, a.number ("start_beats", 0));
                   auto len = a.number ("length_beats", 0);
                   if (len <= 0)
                       return CommandResult::failure ("length_beats must be more than 0");
                   auto name = a.string ("name", t->getName());
                   auto clip = t->insertMIDIClip (name, { te::TimePosition::fromSeconds (s.beatsToSeconds (start)),
                                                          te::TimePosition::fromSeconds (s.beatsToSeconds (start + len)) }, nullptr);
                   if (clip == nullptr)
                       return CommandResult::failure ("Could not create the clip");
                   auto clips = sortedClips (*t);
                   auto index = (int) std::distance (clips.begin(), std::find (clips.begin(), clips.end(), clip.get()));
                   return CommandResult::success (describeClip (s, *clip, index));
               } });

    api.add ({ "write_notes", "Writes notes into a MIDI clip. Note times are in beats from the clip's start.",
               Schema::object ({ trackArg, clipArg,
                                 P { "notes", "array", "Notes to add",
                                     true, Schema::array (Schema::object ({ P { "pitch", "integer", "MIDI note 0-127 (60 = middle C)", true, range (0, 127) },
                                                                            P { "start", "number", "Start in beats from clip start", true, range (0, 1e6) },
                                                                            P { "length", "number", "Length in beats", true, range (0.001, 1e6) },
                                                                            P { "velocity", "integer", "1-127, default 100", false, range (1, 127) } })) },
                                 P { "replace", "boolean", "Clear the clip's existing notes first (default false)" } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* c = clipFrom (*t, a, error);
                   FAIL_IF_NULL (c)
                   auto* mc = dynamic_cast<te::MidiClip*> (c);
                   if (mc == nullptr)
                       return CommandResult::failure ("That clip is not a MIDI clip");
                   auto* notes = a.get ("notes").getArray();
                   if (notes == nullptr)
                       return CommandResult::failure ("notes must be an array");

                   auto* um = &s.getUndoManager();
                   auto& seq = mc->getSequence();
                   if (a.boolean ("replace", false))
                       seq.clear (um);

                   int added = 0;
                   for (auto& n : *notes)
                   {
                       Args na (n);
                       auto pitch = na.integer ("pitch", -1);
                       auto start = na.number ("start", -1), len = na.number ("length", 0);
                       if (! juce::isPositiveAndBelow (pitch, 128) || start < 0 || len <= 0)
                           return CommandResult::failure ("Note " + juce::String (added) + " needs pitch 0-127, start >= 0 and length > 0");
                       seq.addNote (pitch, te::BeatPosition::fromBeats (start), te::BeatDuration::fromBeats (len),
                                    juce::jlimit (1, 127, na.integer ("velocity", 100)), 0, um);
                       ++added;
                   }
                   return CommandResult::success (obj ({ { "added", added }, { "note_count", seq.getNumNotes() } }));
               } });

    api.add ({ "get_notes", "Lists the notes in a MIDI clip (times in beats from the clip start).",
               Schema::object ({ trackArg, clipArg }), false,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* c = clipFrom (*t, a, error);
                   FAIL_IF_NULL (c)
                   auto* mc = dynamic_cast<te::MidiClip*> (c);
                   if (mc == nullptr)
                       return CommandResult::failure ("That clip is not a MIDI clip");
                   juce::Array<juce::var> out;
                   for (auto* n : mc->getSequence().getNotes())
                       out.add (obj ({ { "index", out.size() },
                                       { "pitch", n->getNoteNumber() },
                                       { "start", n->getStartBeat().inBeats() },
                                       { "length", n->getLengthBeats().inBeats() },
                                       { "velocity", n->getVelocity() } }));
                   return CommandResult::success (out);
               } });

    api.add ({ "move_clip", "Moves a clip to a new start beat, optionally onto another track of the same kind.",
               Schema::object ({ trackArg, clipArg,
                                 P { "start_beats", "number", "New start in beats", true, range (0, 1e6) },
                                 P { "to_track", "integer", "Destination track index (optional)" } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* c = clipFrom (*t, a, error);
                   FAIL_IF_NULL (c)
                   auto* dest = t;
                   if (a.has ("to_track"))
                   {
                       dest = s.getTrack (a.integer ("to_track", -1));
                       if (dest == nullptr)
                           return CommandResult::failure ("No destination track at that index");
                       if (Session::getKind (*dest) != Session::getKind (*t))
                           return CommandResult::failure ("Clips can only move between tracks of the same kind");
                   }
                   c->setStart (te::TimePosition::fromSeconds (s.beatsToSeconds (juce::jmax (0.0, a.number ("start_beats", 0)))), false, true);
                   if (dest != t)
                       c->moveTo (*dest);
                   return CommandResult::success();
               } });

    api.add ({ "resize_clip", "Changes a clip's length (and optionally its start beat when trimming the left edge).",
               Schema::object ({ trackArg, clipArg,
                                 P { "length_beats", "number", "New length in beats (> 0)", true, range (0.125, 1e6) },
                                 P { "start_beats", "number", "Optional new start in beats when dragging the left edge", false, range (0, 1e6) } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* c = clipFrom (*t, a, error);
                   FAIL_IF_NULL (c)
                   auto lenBeats = a.number ("length_beats", 0.0);
                   if (lenBeats <= 0.0)
                       return CommandResult::failure ("length_beats must be more than 0");

                   auto startBeats = a.has ("start_beats") ? juce::jmax (0.0, a.number ("start_beats", 0.0))
                                                           : c->getEditBeatRange().getStart().inBeats();
                   auto newStart = te::TimePosition::fromSeconds (s.beatsToSeconds (startBeats));
                   auto newEnd   = te::TimePosition::fromSeconds (s.beatsToSeconds (startBeats + lenBeats));

                   if (a.has ("start_beats"))
                       c->setStart (newStart, true, false);
                   c->setEnd (newEnd, true);

                   auto clips = sortedClips (*t);
                   auto idx = (int) std::distance (clips.begin(), std::find (clips.begin(), clips.end(), c));
                   return CommandResult::success (describeClip (s, *c, idx));
               } });

    api.add ({ "duplicate_clip", "Copies a clip and places the copy right after it (like Cmd+D). Use count for several copies in a row.",
               Schema::object ({ trackArg, clipArg, P { "count", "integer", "Number of copies, default 1", false, range (1, 64) } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* c = clipFrom (*t, a, error);
                   FAIL_IF_NULL (c)
                   auto count = juce::jlimit (1, 64, a.integer ("count", 1));
                   auto source = c;
                   te::Clip::Ptr last;
                   for (int i = 0; i < count; ++i)
                   {
                       auto copy = te::duplicateClip (*source);
                       if (copy == nullptr)
                           return CommandResult::failure ("Could not duplicate the clip");
                       copy->setStart (source->getPosition().getEnd(), false, true);
                       last = copy;
                       source = copy.get();
                   }
                   auto clips = Session::getClipsInOrder (*t);
                   int index = -1;
                   for (size_t i = 0; i < clips.size(); ++i)
                       if (clips[i] == last.get())
                           index = (int) i;
                   return CommandResult::success (obj ({ { "clip", index }, { "start_beats", s.secondsToBeats (last->getPosition().getStart().inSeconds()) } }));
               } });

    api.add ({ "split_clip", "Cuts a clip in two at a song position (like Cmd+E at the playhead). The position must be inside the clip.",
               Schema::object ({ trackArg, clipArg, P { "at_beats", "number", "Song position in beats where to cut", true, range (0, 1e6) } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* c = clipFrom (*t, a, error);
                   FAIL_IF_NULL (c)
                   auto at = te::TimePosition::fromSeconds (s.beatsToSeconds (a.number ("at_beats", 0)));
                   auto range = c->getPosition().time;
                   if (at <= range.getStart() + te::TimeDuration::fromSeconds (0.001) || at >= range.getEnd() - te::TimeDuration::fromSeconds (0.001))
                       return CommandResult::failure ("at_beats must be inside the clip");
                   auto* second = t->splitClip (*c, at);
                   if (second == nullptr)
                       return CommandResult::failure ("Could not split the clip");
                   return CommandResult::success (obj ({ { "tracks_clips", (int) Session::getClipsInOrder (*t).size() } }));
               } });

    api.add ({ "edit_notes", "Changes existing notes in a MIDI clip: pitch, start, length and/or velocity. Use get_notes for the indexes. All edits happen as one undo step.",
               Schema::object ({ trackArg, clipArg,
                                 P { "edits", "array", "Edits to apply", true,
                                     Schema::array (Schema::object ({ P { "index", "integer", "Note index from get_notes", true },
                                                                      P { "pitch", "integer", "New MIDI note 0-127", false, range (0, 127) },
                                                                      P { "start", "number", "New start in beats from clip start", false, range (0, 1e6) },
                                                                      P { "length", "number", "New length in beats", false, range (0.001, 1e6) },
                                                                      P { "velocity", "integer", "New velocity 1-127", false, range (1, 127) } })) } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* c = clipFrom (*t, a, error);
                   FAIL_IF_NULL (c)
                   auto* mc = dynamic_cast<te::MidiClip*> (c);
                   if (mc == nullptr)
                       return CommandResult::failure ("That clip is not a MIDI clip");
                   auto* edits = a.get ("edits").getArray();
                   if (edits == nullptr)
                       return CommandResult::failure ("edits must be an array");

                   auto& seq = mc->getSequence();
                   juce::Array<te::MidiNote*> notes (seq.getNotes());   // snapshot: edits re-sort the live list

                   struct Change { te::MidiNote* note; int pitch, velocity; double start, length; };
                   std::vector<Change> changes;

                   for (auto& e : *edits)
                   {
                       Args ea (e);
                       auto index = ea.integer ("index", -1);
                       if (! juce::isPositiveAndBelow (index, notes.size()))
                           return CommandResult::failure ("No note at index " + juce::String (index) + " (the clip has " + juce::String (notes.size()) + ")");
                       auto* n = notes.getUnchecked (index);
                       Change ch { n, ea.integer ("pitch", n->getNoteNumber()), ea.integer ("velocity", n->getVelocity()),
                                   ea.number ("start", n->getStartBeat().inBeats()), ea.number ("length", n->getLengthBeats().inBeats()) };
                       if (! juce::isPositiveAndBelow (ch.pitch, 128) || ch.start < 0 || ch.length <= 0)
                           return CommandResult::failure ("Note " + juce::String (index) + ": pitch must be 0-127, start >= 0, length > 0");
                       changes.push_back (ch);
                   }

                   auto* um = &s.getUndoManager();
                   for (auto& ch : changes)
                   {
                       ch.note->setNoteNumber (ch.pitch, um);
                       ch.note->setVelocity (juce::jlimit (1, 127, ch.velocity), um);
                       ch.note->setStartAndLength (te::BeatPosition::fromBeats (ch.start), te::BeatDuration::fromBeats (ch.length), um);
                   }
                   return CommandResult::success (obj ({ { "edited", (int) changes.size() } }));
               } });

    api.add ({ "delete_notes", "Deletes notes from a MIDI clip by index (see get_notes).",
               Schema::object ({ trackArg, clipArg,
                                 P { "indexes", "array", "Note indexes to delete", true, Schema::array (obj ({ { "type", "integer" } })) } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* c = clipFrom (*t, a, error);
                   FAIL_IF_NULL (c)
                   auto* mc = dynamic_cast<te::MidiClip*> (c);
                   if (mc == nullptr)
                       return CommandResult::failure ("That clip is not a MIDI clip");
                   auto* idx = a.get ("indexes").getArray();
                   if (idx == nullptr)
                       return CommandResult::failure ("indexes must be an array");

                   auto& seq = mc->getSequence();
                   juce::Array<te::MidiNote*> notes (seq.getNotes()), doomed;
                   for (auto& v : *idx)
                   {
                       auto i = (int) v;
                       if (! juce::isPositiveAndBelow (i, notes.size()))
                           return CommandResult::failure ("No note at index " + juce::String (i));
                       doomed.addIfNotAlreadyThere (notes.getUnchecked (i));
                   }
                   for (auto* n : doomed)
                       seq.removeNote (*n, &s.getUndoManager());
                   return CommandResult::success (obj ({ { "deleted", doomed.size() }, { "note_count", seq.getNumNotes() } }));
               } });

    api.add ({ "delete_clip", "Removes a clip from a track.",
               Schema::object ({ trackArg, clipArg }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* c = clipFrom (*t, a, error);
                   FAIL_IF_NULL (c)
                   c->removeFromParent();
                   return CommandResult::success();
               } });

    //==============================================================================
    // Undo
    api.add ({ "undo", "Undoes the last change (yours or the AI's).", Schema::object ({}), false,
               [] (Session& s, const Args&)
               {
                   return s.getUndoManager().undo() ? CommandResult::success() : CommandResult::failure ("Nothing to undo");
               } });

    api.add ({ "redo", "Redoes the last undone change.", Schema::object ({}), false,
               [] (Session& s, const Args&)
               {
                   return s.getUndoManager().redo() ? CommandResult::success() : CommandResult::failure ("Nothing to redo");
               } });
}

} // namespace nova
