#include "CommandApi.h"
#include "CommandHelpers.h"

// The clip grid (session view): scenes are rows, tracks are columns, each cell can hold a looping clip.

namespace nova
{
using namespace detail;

namespace
{
using P = Schema::Property;
const P trackArg { "track", "integer", "Track index, in song order", true };
const P sceneArg { "scene", "integer", "Scene (row) index, 0 = first", true };

te::ClipSlot* slotAt (Session& s, int track, int scene, juce::String& error)
{
    auto* t = s.getTrack (track);
    if (t == nullptr)
    {
        error = "No track at index " + juce::String (track);
        return nullptr;
    }

    auto slots = t->getClipSlotList().getClipSlots();
    if (! juce::isPositiveAndBelow (scene, slots.size()))
    {
        error = "No scene at index " + juce::String (scene) + " (the song has " + juce::String (slots.size()) + ")";
        return nullptr;
    }

    return slots.getUnchecked (scene);
}

juce::String stateOf (te::Clip& c)
{
    if (auto h = c.getLaunchHandle())
    {
        if (auto q = h->getQueuedStatus())
            return *q == te::LaunchHandle::QueueState::playQueued ? "queued" : "stopping";
        return h->getPlayingStatus() == te::LaunchHandle::PlayState::playing ? "playing" : "stopped";
    }
    return "stopped";
}
} // namespace

void registerSessionCommands (CommandApi& api)
{
    api.add ({ "get_scenes", "Shows the clip grid: every scene (row) and, per track, the clip in that slot with its state (empty, stopped, queued, playing).",
               Schema::object ({}), false,
               [] (Session& s, const Args&)
               {
                   auto& sceneList = s.getEdit().getSceneList();
                   juce::Array<juce::var> scenes;
                   auto tracks = s.getTracks();

                   for (auto* scene : sceneList.getScenes())
                   {
                       juce::Array<juce::var> slots;
                       for (int t = 0; t < tracks.size(); ++t)
                       {
                           auto list = tracks.getUnchecked (t)->getClipSlotList().getClipSlots();
                           auto* slot = juce::isPositiveAndBelow (scene->getIndex(), list.size()) ? list.getUnchecked (scene->getIndex()) : nullptr;
                           auto* clip = slot != nullptr ? slot->getClip() : nullptr;
                           slots.add (clip == nullptr ? obj ({ { "track", t }, { "empty", true } })
                                                      : obj ({ { "track", t }, { "empty", false }, { "name", clip->getName() },
                                                               { "length_beats", clip->getLoopLengthBeats().inBeats() > 0 ? clip->getLoopLengthBeats().inBeats()
                                                                                                                         : clip->getEditBeatRange().getLength().inBeats() },
                                                               { "state", stateOf (*clip) } }));
                       }
                       scenes.add (obj ({ { "scene", scene->getIndex() }, { "name", scene->name.get() }, { "slots", slots } }));
                   }

                   return CommandResult::success (obj ({ { "scenes", scenes } }));
               } });

    api.add ({ "create_scene", "Adds a scene (a row of the clip grid) at the end.",
               Schema::object ({ P { "name", "string", "Scene name (optional)" } }), true,
               [] (Session& s, const Args& a)
               {
                   auto& list = s.getEdit().getSceneList();
                   auto* scene = list.insertScene (list.getNumScenes());
                   if (scene == nullptr)
                       return CommandResult::failure ("Could not add a scene");
                   if (a.has ("name"))
                       scene->name = a.string ("name");
                   return CommandResult::success (obj ({ { "scene", scene->getIndex() } }));
               } });

    api.add ({ "delete_scene", "Deletes a scene and the clips in its row.",
               Schema::object ({ sceneArg }), true,
               [] (Session& s, const Args& a)
               {
                   auto scenes = s.getEdit().getSceneList().getScenes();
                   auto i = a.integer ("scene", -1);
                   if (! juce::isPositiveAndBelow (i, scenes.size()))
                       return CommandResult::failure ("No scene at index " + juce::String (i));
                   s.getEdit().getSceneList().deleteScene (*scenes.getUnchecked (i));
                   return CommandResult::success();
               } });

    api.add ({ "create_slot_clip", "Creates an empty looping MIDI clip in a clip-grid slot (scenes are created as needed). Fill it with write_notes using the scene argument.",
               Schema::object ({ trackArg, sceneArg,
                                 P { "length_beats", "number", "Loop length in beats (4 = one bar of 4/4)", true, range (0.25, 1e4) },
                                 P { "name", "string", "Clip name (optional)" } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   if (Session::getKind (*t) != TrackKind::midi)
                       return CommandResult::failure ("Clip-grid clips are MIDI clips for now; track '" + t->getName() + "' is an audio track");
                   auto scene = a.integer ("scene", -1);
                   if (scene < 0 || scene > 256)
                       return CommandResult::failure ("scene must be between 0 and 256");
                   s.getEdit().getSceneList().ensureNumberOfScenes (scene + 1);
                   auto* slot = slotAt (s, a.integer ("track", -1), scene, error);
                   FAIL_IF_NULL (slot)
                   if (slot->getClip() != nullptr)
                       return CommandResult::failure ("That slot already has a clip. Delete it first with delete_slot_clip.");
                   auto len = a.number ("length_beats", 4);
                   auto clip = te::insertMIDIClip (*slot, a.string ("name", t->getName()),
                                                   { te::TimePosition(), te::TimePosition::fromSeconds (s.beatsToSeconds (len)) });
                   if (clip == nullptr)
                       return CommandResult::failure ("Could not create the clip");
                   clip->setLoopRangeBeats ({ te::BeatPosition(), te::BeatDuration::fromBeats (len) });
                   return CommandResult::success (obj ({ { "track", a.integer ("track", 0) }, { "scene", scene }, { "length_beats", len } }));
               } });

    api.add ({ "delete_slot_clip", "Removes the clip from a clip-grid slot.",
               Schema::object ({ trackArg, sceneArg }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* slot = slotAt (s, a.integer ("track", -1), a.integer ("scene", -1), error);
                   FAIL_IF_NULL (slot)
                   if (auto* c = slot->getClip())
                       c->removeFromParent();
                   return CommandResult::success();
               } });

    api.add ({ "launch_clip", "Starts the clip in a slot (the song starts playing if it is stopped). It plays on the next beat boundary and loops until stopped.",
               Schema::object ({ trackArg, sceneArg }), false,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* slot = slotAt (s, a.integer ("track", -1), a.integer ("scene", -1), error);
                   FAIL_IF_NULL (slot)
                   auto* clip = slot->getClip();
                   if (clip == nullptr)
                       return CommandResult::failure ("That slot is empty");
                   auto handle = clip->getLaunchHandle();
                   if (handle == nullptr)
                       return CommandResult::failure ("That clip cannot be launched");
                   if (! s.getTransport().isPlaying())
                       s.getTransport().play (false);
                   handle->play ({});
                   return CommandResult::success (obj ({ { "state", stateOf (*clip) } }));
               } });

    api.add ({ "stop_clip", "Stops the clip in a slot.",
               Schema::object ({ trackArg, sceneArg }), false,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* slot = slotAt (s, a.integer ("track", -1), a.integer ("scene", -1), error);
                   FAIL_IF_NULL (slot)
                   if (auto* clip = slot->getClip())
                       if (auto handle = clip->getLaunchHandle())
                           handle->stop ({});
                   return CommandResult::success();
               } });

    api.add ({ "launch_scene", "Launches every clip in a scene (row) together.",
               Schema::object ({ sceneArg }), false,
               [] (Session& s, const Args& a)
               {
                   auto scene = a.integer ("scene", -1);
                   int launched = 0;
                   if (! s.getTransport().isPlaying())
                       s.getTransport().play (false);
                   for (auto* t : s.getTracks())
                   {
                       auto slots = t->getClipSlotList().getClipSlots();
                       if (juce::isPositiveAndBelow (scene, slots.size()))
                           if (auto* c = slots.getUnchecked (scene)->getClip())
                               if (auto h = c->getLaunchHandle())
                               {
                                   h->play ({});
                                   ++launched;
                               }
                   }
                   return CommandResult::success (obj ({ { "launched", launched } }));
               } });

    api.add ({ "stop_all_clips", "Stops every clip in the clip grid.",
               Schema::object ({}), false,
               [] (Session& s, const Args&)
               {
                   for (auto* t : s.getTracks())
                       for (auto* slot : t->getClipSlotList().getClipSlots())
                           if (auto* c = slot->getClip())
                               if (auto h = c->getLaunchHandle())
                                   h->stop ({});
                   return CommandResult::success();
               } });
}

} // namespace nova
