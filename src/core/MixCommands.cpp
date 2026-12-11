#include "CommandApi.h"
#include "CommandHelpers.h"

// Group tracks, return tracks with sends, and sidechain routing.

namespace nova
{
using namespace detail;

namespace
{
using P = Schema::Property;
const P trackArg { "track", "integer", "Track index, in song order", true };

te::AuxReturnPlugin* returnPluginOf (te::AudioTrack& t)
{
    for (auto* p : t.pluginList)
        if (auto* r = dynamic_cast<te::AuxReturnPlugin*> (p))
            return r;
    return nullptr;
}

te::AuxSendPlugin* sendTo (te::AudioTrack& t, int bus)
{
    for (auto* p : t.pluginList)
        if (auto* s = dynamic_cast<te::AuxSendPlugin*> (p))
            if (s->busNumber == bus)
                return s;
    return nullptr;
}

te::FolderTrack* findGroup (Session& s, const juce::String& name)
{
    te::FolderTrack* found = nullptr;
    for (auto* t : te::getTracksOfType<te::FolderTrack> (s.getEdit(), true))
        if (t->getName().equalsIgnoreCase (name) && found == nullptr)
            found = t;
    return found;
}
} // namespace

juce::var describeSends (Session& s, te::AudioTrack& t)
{
    juce::Array<juce::var> out;
    auto tracks = s.getTracks();

    for (auto* p : t.pluginList)
        if (auto* send = dynamic_cast<te::AuxSendPlugin*> (p))
            for (int i = 0; i < tracks.size(); ++i)
                if (auto* r = returnPluginOf (*tracks.getUnchecked (i)); r != nullptr && r->busNumber == send->busNumber)
                    out.add (obj ({ { "return", i }, { "name", tracks.getUnchecked (i)->getName() }, { "level_db", (double) send->getGainDb() } }));

    return out;
}

void registerMixCommands (CommandApi& api)
{
    api.add ({ "create_return", "Adds a return track (like Ableton's Return A/B). Use set_send on other tracks to feed it, and load reverbs/delays onto it.",
               Schema::object ({ P { "name", "string", "Name, e.g. Reverb (optional)" } }), true,
               [] (Session& s, const Args& a)
               {
                   auto* t = s.insertTrack (TrackKind::audio, a.string ("name", "Return"));
                   if (t == nullptr)
                       return CommandResult::failure ("Could not create the return track");

                   int bus = 0;
                   for (bool used = true; used; ++bus)
                   {
                       used = false;
                       for (auto* other : s.getTracks())
                            if (auto* r = returnPluginOf (*other); r != nullptr && r->busNumber == bus)
                                used = true;
                       if (! used) break;
                   }

                   auto plugin = s.getEdit().getPluginCache().createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {});
                   if (plugin == nullptr)
                       return CommandResult::failure ("Could not create the return");
                   t->pluginList.insertPlugin (plugin, Session::getInsertIndex (*t, false), nullptr);
                   if (auto* r = dynamic_cast<te::AuxReturnPlugin*> (plugin.get()))
                       r->busNumber = (int) bus;
                   t->state.setProperty ("novaRole", "return", nullptr);
                   return CommandResult::success (obj ({ { "track", s.getTracks().indexOf (t) }, { "bus", bus } }));
               } });

    api.add ({ "set_send", "Sets how much of a track goes to a return track. level_db from -60 to +6; -60 or less turns the send off.",
               Schema::object ({ trackArg,
                                 P { "return", "integer", "Index of the return track (from create_return)", true },
                                 P { "level_db", "number", "Send level in dB", true, range (-100, 6) } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* ret = s.getTrack (a.integer ("return", -1));
                   auto* rp = ret != nullptr ? returnPluginOf (*ret) : nullptr;
                   if (rp == nullptr)
                       return CommandResult::failure ("'return' must be the index of a return track (see create_return)");
                   if (ret == t)
                       return CommandResult::failure ("A return cannot send to itself");

                   auto* send = sendTo (*t, rp->busNumber);
                   if (send == nullptr)
                   {
                       auto plugin = s.getEdit().getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {});
                       if (plugin == nullptr)
                           return CommandResult::failure ("Could not create the send");
                       t->pluginList.insertPlugin (plugin, Session::getInsertIndex (*t, false), nullptr);
                       send = dynamic_cast<te::AuxSendPlugin*> (plugin.get());
                       send->busNumber = (int) rp->busNumber;
                   }

                   auto db = (float) a.number ("level_db", -100);
                   send->setGainDb (db);
                   return CommandResult::success (obj ({ { "track", a.integer ("track", 0) }, { "return", a.integer ("return", 0) }, { "level_db", (double) send->getGainDb() } }));
               } });

    api.add ({ "get_sends", "Lists a track's sends to return tracks.",
               Schema::object ({ trackArg }), false,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   return CommandResult::success (obj ({ { "sends", describeSends (s, *t) } }));
               } });

    api.add ({ "create_group", "Groups tracks into a group track with its own volume, mute and solo (like Ableton's Cmd+G). The group sums its tracks' audio.",
               Schema::object ({ P { "name", "string", "Group name", true },
                                 P { "tracks", "array", "Track indexes to put in the group", true, Schema::array (obj ({ { "type", "integer" } })) } }), true,
               [] (Session& s, const Args& a)
               {
                   auto* list = a.get ("tracks").getArray();
                   if (list == nullptr || list->isEmpty())
                       return CommandResult::failure ("tracks must list at least one track index");

                   juce::Array<te::AudioTrack*> members;
                   for (auto& v : *list)
                   {
                       auto* t = s.getTrack ((int) v);
                       if (t == nullptr)
                           return CommandResult::failure ("No track at index " + v.toString());
                       members.addIfNotAlreadyThere (t);
                   }

                   auto& edit = s.getEdit();
                   auto folder = edit.insertNewFolderTrack (te::TrackInsertPoint (*members.getFirst(), true), nullptr, true);
                   if (folder == nullptr)
                       return CommandResult::failure ("Could not create the group");
                   folder->setName (a.string ("name", "Group"));

                   te::Track* preceding = nullptr;
                   for (auto* t : members)
                   {
                       edit.moveTrack (t, te::TrackInsertPoint (folder.get(), preceding));
                       preceding = t;
                   }

                   return CommandResult::success (obj ({ { "group", folder->getName() }, { "tracks", (int) members.size() } }));
               } });

    api.add ({ "set_group", "Changes a group track: volume in dB, mute, solo.",
               Schema::object ({ P { "group", "string", "Group name", true },
                                 P { "volume_db", "number", "Group volume in dB", false, range (-100, 6) },
                                 P { "mute", "boolean", "Mute the group" },
                                 P { "solo", "boolean", "Solo the group" } }), true,
               [] (Session& s, const Args& a)
               {
                   auto* g = findGroup (s, a.string ("group"));
                   if (g == nullptr)
                       return CommandResult::failure ("No group named '" + a.string ("group") + "'");
                   if (a.has ("volume_db"))
                       if (auto* v = g->getVolumePlugin())
                           v->setVolumeDb ((float) a.number ("volume_db", 0));
                   if (a.has ("mute"))
                       g->setMute (a.boolean ("mute", false));
                   if (a.has ("solo"))
                       g->setSolo (a.boolean ("solo", false));
                   auto* v = g->getVolumePlugin();
                   return CommandResult::success (obj ({ { "group", g->getName() }, { "volume_db", v != nullptr ? (double) v->getVolumeDb() : 0.0 },
                                                         { "mute", g->isMuted (false) }, { "solo", g->isSolo (false) } }));
               } });

    api.add ({ "ungroup", "Dissolves a group track; its tracks go back to the top level.",
               Schema::object ({ P { "group", "string", "Group name", true } }), true,
               [] (Session& s, const Args& a)
               {
                   auto* g = findGroup (s, a.string ("group"));
                   if (g == nullptr)
                       return CommandResult::failure ("No group named '" + a.string ("group") + "'");
                   auto& edit = s.getEdit();
                   te::Track* preceding = g;
                   for (auto* t : te::getAudioTracks (edit))
                       if (t->getParentFolderTrack() == g)
                       {
                           edit.moveTrack (t, te::TrackInsertPoint (nullptr, preceding));
                           preceding = t;
                       }
                   edit.deleteTrack (g);
                   return CommandResult::success();
               } });

    api.add ({ "set_sidechain", "Routes another track's audio into a device's sidechain input (for Trackspacer, Kickstart, compressors). Use source_track -1 to clear it.",
               Schema::object ({ trackArg,
                                 P { "device", "string", "Device index or name on this track", true },
                                 P { "source_track", "integer", "Track whose audio drives the sidechain, or -1 for none", true } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto devices = Session::getDevices (*t);
                   te::Plugin* d = nullptr;
                   auto want = a.get ("device").toString();
                   if (want.containsOnly ("0123456789") && want.isNotEmpty())
                       d = juce::isPositiveAndBelow (want.getIntValue(), devices.size()) ? devices[want.getIntValue()] : nullptr;
                   for (int i = 0; d == nullptr && i < devices.size(); ++i)
                       if (devices[i]->getName().containsIgnoreCase (want)) d = devices[i];
                   if (d == nullptr)
                       return CommandResult::failure ("No device '" + want + "' on that track (see get_devices)");
                   if (! d->canSidechain())
                       return CommandResult::failure (d->getName() + " has no sidechain input");

                   auto sourceIndex = a.integer ("source_track", -1);
                   if (sourceIndex < 0)
                   {
                       d->setSidechainSourceID ({});
                       return CommandResult::success (obj ({ { "device", d->getName() }, { "source", juce::var() } }));
                   }

                   auto* src = s.getTrack (sourceIndex);
                   if (src == nullptr || src == t)
                       return CommandResult::failure ("source_track must be a different, existing track");
                   d->setSidechainSourceID (src->itemID);
                   return CommandResult::success (obj ({ { "device", d->getName() }, { "source", src->getName() } }));
               } });
}

} // namespace nova
