// Audio clip, warping and sample browser commands.

#include "CommandHelpers.h"

namespace nova
{
namespace
{
using namespace detail;
using P = Schema::Property;

const P trackArg { "track", "integer", "Track index, 0 = first track (see get_song_state)", true };
const P clipArg  { "clip", "integer", "Clip index on the track, ordered by start time", true };

bool isSupportedAudioExtension (const juce::File& f)
{
    static const juce::StringArray exts { ".wav", ".aif", ".aiff", ".aifc", ".flac", ".ogg", ".mp3", ".m4a", ".caf" };
    return exts.contains (f.getFileExtension().toLowerCase());
}

juce::var describeAudioClip (Session& s, te::WaveAudioClip& wc, int index)
{
    auto beats = wc.getEditBeatRange();
    auto startSec = wc.getPosition().getStart().inSeconds();
    auto fadeInBeats = s.secondsToBeats (startSec + wc.getFadeIn().inSeconds()) - s.secondsToBeats (startSec);
    auto fadeOutBeats = s.secondsToBeats (startSec + wc.getFadeOut().inSeconds()) - s.secondsToBeats (startSec);

    return obj ({ { "index", index },
                  { "name", wc.getName() },
                  { "start_beats", beats.getStart().inBeats() },
                  { "length_beats", beats.getLength().inBeats() },
                  { "type", "audio" },
                  { "file", wc.getSourceFileReference().getFile().getFullPathName() },
                  { "gain_db", (double) wc.getGainDB() },
                  { "pitch_semitones", (double) wc.getPitchChange() },
                  { "speed_ratio", wc.getSpeedRatio() },
                  { "warp", wc.getAutoTempo() || wc.getTimeStretchMode() != te::TimeStretcher::disabled },
                  { "fade_in_beats", juce::jmax (0.0, fadeInBeats) },
                  { "fade_out_beats", juce::jmax (0.0, fadeOutBeats) },
                  { "looping", wc.isLooping() } });
}

void collectSamples (const juce::File& dir, const juce::File& root, const juce::String& query,
                     int depth, int maxDepth, juce::Array<juce::File>& out)
{
    if (depth > maxDepth || ! dir.isDirectory() || out.size() >= 4000)
        return;

    for (auto& entry : juce::RangedDirectoryIterator (dir, false, "*", juce::File::findFilesAndDirectories))
    {
        auto f = entry.getFile();
        if (f.isHidden())
            continue;
        if (f.isDirectory())
        {
            collectSamples (f, root, query, depth + 1, maxDepth, out);
        }
        else if (isSupportedAudioExtension (f))
        {
            if (query.isEmpty() || f.getFileName().containsIgnoreCase (query)
                || f.getParentDirectory().getFileName().containsIgnoreCase (query))
                out.add (f);
        }
        if (out.size() >= 4000)
            break;
    }
    juce::ignoreUnused (root);
}
} // namespace

void registerAudioCommands (CommandApi& api)
{
    api.add ({ "import_audio_clip",
               "Imports an audio file (WAV, AIFF, AIFC, FLAC, OGG, MP3, M4A) onto an audio track at a beat position, with optional warping, pitch shift and gain.",
               Schema::object ({ trackArg,
                                 P { "path", "string", "Absolute path to an audio file", true },
                                 P { "start_beats", "number", "Start position in beats from song start", true, range (0, 1e6) },
                                 P { "length_beats", "number", "Clip length in beats (optional; defaults to file length)", false, range (0.125, 1e6) },
                                 P { "name", "string", "Clip name (optional; defaults to file name)" },
                                 P { "warp", "boolean", "Enable tempo-synced time-stretching (default false)" },
                                 P { "pitch_semitones", "number", "Pitch shift in semitones, -48 to 48 (default 0)", false, range (-48, 48) },
                                 P { "gain_db", "number", "Clip gain in dB, -60 to 24 (default 0)", false, range (-60, 24) } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   if (Session::getKind (*t) != TrackKind::audio)
                       return CommandResult::failure ("Track '" + t->getName() + "' is a MIDI track; audio clips go on audio tracks");

                   juce::File file (a.string ("path"));
                   if (! file.existsAsFile())
                       return CommandResult::failure ("No audio file at " + file.getFullPathName());

                   te::AudioFile af (s.getEngine(), file);
                   auto info = af.getInfo();
                   if (info.sampleRate <= 0.0 || info.lengthInSamples <= 0)
                       return CommandResult::failure ("Could not decode audio file " + file.getFileName());

                   auto startBeats = juce::jmax (0.0, a.number ("start_beats", 0.0));
                   auto startSec = s.beatsToSeconds (startBeats);
                   double endSec = startSec + info.getLengthInSeconds();
                   if (a.has ("length_beats"))
                   {
                       auto lenBeats = a.number ("length_beats", 0.0);
                       if (lenBeats <= 0.0)
                           return CommandResult::failure ("length_beats must be more than 0");
                       endSec = s.beatsToSeconds (startBeats + lenBeats);
                   }

                   auto name = a.string ("name", file.getFileNameWithoutExtension());
                   auto clip = te::insertWaveClip (*t, name, file,
                                                   { { te::TimePosition::fromSeconds (startSec),
                                                       te::TimePosition::fromSeconds (endSec) },
                                                     te::TimeDuration() },
                                                   te::DeleteExistingClips::no);
                   if (clip == nullptr)
                       return CommandResult::failure ("Could not insert audio clip from " + file.getFileName());

                   bool wantWarp = a.boolean ("warp", false);
                   float pitch = (float) juce::jlimit (-48.0, 48.0, a.number ("pitch_semitones", 0.0));
                   if (wantWarp || std::abs (pitch) > 1.0e-3f)
                   {
                       clip->setTimeStretchMode (te::TimeStretcher::soundtouchBetter);
                       clip->setAutoTempo (wantWarp);
                   }
                   if (a.has ("pitch_semitones"))
                       clip->setPitchChange (pitch);
                   if (a.has ("gain_db"))
                       clip->setGainDB ((float) juce::jlimit (-60.0, 24.0, a.number ("gain_db", 0.0)));

                   auto clips = Session::getClipsInOrder (*t);
                   auto index = (int) std::distance (clips.begin(), std::find (clips.begin(), clips.end(), clip.get()));
                   return CommandResult::success (describeAudioClip (s, *clip, index));
               } });

    api.add ({ "set_audio_clip",
               "Adjusts an audio clip's gain, pitch shift, speed ratio, warp/auto-tempo, fades, length or looping.",
               Schema::object ({ trackArg, clipArg,
                                 P { "gain_db", "number", "Clip gain in dB (-60 to 24)", false, range (-60, 24) },
                                 P { "pitch_semitones", "number", "Pitch shift in semitones (-48 to 48)", false, range (-48, 48) },
                                 P { "speed_ratio", "number", "Playback speed ratio (0.25 to 4.0, 1.0 = normal)", false, range (0.25, 4.0) },
                                 P { "warp", "boolean", "Enable/disable tempo-synced time-stretching" },
                                 P { "fade_in_beats", "number", "Fade-in length in beats (0 to 64)", false, range (0, 64) },
                                 P { "fade_out_beats", "number", "Fade-out length in beats (0 to 64)", false, range (0, 64) },
                                 P { "length_beats", "number", "New clip length in beats", false, range (0.125, 1e6) },
                                 P { "loop", "boolean", "Loop the audio clip" } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto clips = Session::getClipsInOrder (*t);
                   auto idx = a.integer ("clip", -1);
                   if (! juce::isPositiveAndBelow (idx, (int) clips.size()))
                       return CommandResult::failure ("No clip at index " + juce::String (idx) + " on track '" + t->getName() + "'");
                   auto* wc = dynamic_cast<te::WaveAudioClip*> (clips[(size_t) idx]);
                   if (wc == nullptr)
                       return CommandResult::failure ("Clip " + juce::String (idx) + " on track '" + t->getName() + "' is not an audio clip");

                   if (a.has ("gain_db"))
                       wc->setGainDB ((float) juce::jlimit (-60.0, 24.0, a.number ("gain_db", 0.0)));

                   if (a.has ("warp"))
                   {
                       bool w = a.boolean ("warp", false);
                       wc->setAutoTempo (w);
                       wc->setTimeStretchMode (w ? te::TimeStretcher::soundtouchBetter : te::TimeStretcher::disabled);
                   }

                   if (a.has ("pitch_semitones"))
                   {
                       float p = (float) juce::jlimit (-48.0, 48.0, a.number ("pitch_semitones", 0.0));
                       if (std::abs (p) > 1.0e-3f && wc->getTimeStretchMode() == te::TimeStretcher::disabled)
                           wc->setTimeStretchMode (te::TimeStretcher::soundtouchBetter);
                       wc->setPitchChange (p);
                   }

                   if (a.has ("speed_ratio"))
                   {
                       double sr = juce::jlimit (0.25, 4.0, a.number ("speed_ratio", 1.0));
                       if (std::abs (sr - 1.0) > 1.0e-4)
                       {
                           wc->setAutoTempo (false);
                           if (wc->getTimeStretchMode() == te::TimeStretcher::disabled)
                               wc->setTimeStretchMode (te::TimeStretcher::soundtouchBetter);
                       }
                       wc->setSpeedRatio (sr);
                   }

                   auto startSec = wc->getPosition().getStart().inSeconds();
                   auto startBeats = s.secondsToBeats (startSec);

                   if (a.has ("length_beats"))
                   {
                       auto lenBeats = juce::jmax (0.125, a.number ("length_beats", 4.0));
                       auto endSec = s.beatsToSeconds (startBeats + lenBeats);
                       wc->setLength (te::TimeDuration::fromSeconds (juce::jmax (0.01, endSec - startSec)), true);
                   }

                   if (a.has ("fade_in_beats"))
                   {
                       auto fb = juce::jlimit (0.0, 64.0, a.number ("fade_in_beats", 0.0));
                       auto dur = s.beatsToSeconds (startBeats + fb) - startSec;
                       wc->setFadeIn (te::TimeDuration::fromSeconds (juce::jmax (0.0, dur)));
                   }

                   if (a.has ("fade_out_beats"))
                   {
                       auto fb = juce::jlimit (0.0, 64.0, a.number ("fade_out_beats", 0.0));
                       auto dur = s.beatsToSeconds (startBeats + fb) - startSec;
                       wc->setFadeOut (te::TimeDuration::fromSeconds (juce::jmax (0.0, dur)));
                   }

                   if (a.has ("loop"))
                   {
                       if (a.boolean ("loop", false))
                           wc->setLoopRange ({ te::TimePosition(), wc->getPosition().getLength() });
                       else
                           wc->disableLooping();
                   }

                   return CommandResult::success (describeAudioClip (s, *wc, idx));
               } });

    api.add ({ "list_samples",
               "Lists audio sample files (WAV, AIFF, AIFC, FLAC, OGG, MP3, M4A) in a folder so they can be browsed and imported with import_audio_clip.",
               Schema::object ({ P { "folder", "string", "Absolute folder path (optional; defaults to ~/Documents/Nova Samples or ~/Music)" },
                                 P { "query", "string", "Filter by filename or subfolder (optional)" },
                                 P { "limit", "integer", "Max results, default 200", false, range (1, 2000) } }), false,
               [] (Session&, const Args& a)
               {
                   juce::File root;
                   if (a.string ("folder").isNotEmpty())
                       root = juce::File (a.string ("folder"));
                   else
                   {
                       auto novaSamples = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Nova Samples");
                       root = novaSamples.isDirectory() ? novaSamples
                                                        : juce::File::getSpecialLocation (juce::File::userMusicDirectory);
                   }

                   if (! root.isDirectory())
                       return CommandResult::failure ("Sample folder does not exist: " + root.getFullPathName());

                   auto query = a.string ("query").trim();
                   auto limit = juce::jlimit (1, 2000, a.integer ("limit", 200));

                   juce::Array<juce::File> files;
                   collectSamples (root, root, query, 0, 4, files);
                   std::sort (files.begin(), files.end(), [] (const juce::File& x, const juce::File& y)
                   {
                       return x.getFileName().compareIgnoreCase (y.getFileName()) < 0;
                   });

                   juce::Array<juce::var> out;
                   for (int i = 0; i < files.size() && out.size() < limit; ++i)
                   {
                       auto& f = files.getReference (i);
                       out.add (obj ({ { "name", f.getFileNameWithoutExtension() },
                                       { "file_name", f.getFileName() },
                                       { "path", f.getFullPathName() },
                                       { "folder", f.getParentDirectory().getFileName() },
                                       { "extension", f.getFileExtension().toLowerCase() },
                                       { "size_bytes", (juce::int64) f.getSize() } }));
                   }

                   return CommandResult::success (obj ({ { "folder", root.getFullPathName() },
                                                         { "samples", out },
                                                         { "total", files.size() } }));
               } });
}

} // namespace nova
