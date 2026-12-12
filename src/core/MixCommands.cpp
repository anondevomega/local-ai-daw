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
                                 P { "tracks", "array", "Track indexes to put in the group", false, Schema::array (obj ({ { "type", "integer" } })) },
                                 P { "groups", "array", "Names of existing groups to nest inside the new group", false, Schema::array (obj ({ { "type", "string" } })) } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::Array<te::Track*> members;
                   if (auto* list = a.get ("tracks").getArray())
                        for (auto& v : *list)
                        {
                            auto* t = s.getTrack ((int) v);
                            if (t == nullptr)
                                return CommandResult::failure ("No track at index " + v.toString());
                            members.addIfNotAlreadyThere (t);
                        }
                   if (auto* names = a.get ("groups").getArray())
                        for (auto& v : *names)
                        {
                            auto* g = findGroup (s, v.toString());
                            if (g == nullptr)
                                return CommandResult::failure ("No group named '" + v.toString() + "'");
                            members.addIfNotAlreadyThere (g);
                        }
                   if (members.isEmpty())
                       return CommandResult::failure ("Give at least one track index in tracks, or one group name in groups");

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
                   for (auto* t : g->getAllSubTracks (false))
                   {
                       edit.moveTrack (t, te::TrackInsertPoint (nullptr, preceding));
                       preceding = t;
                   }
                   edit.deleteTrack (g);
                   return CommandResult::success();
               } });

    auto* catalog = &api.getCatalog();

    api.add ({ "get_group_devices", "Lists the effects on a group track, in signal order.",
               Schema::object ({ P { "group", "string", "Group name", true } }), false,
               [] (Session& s, const Args& a)
               {
                   auto* g = findGroup (s, a.string ("group"));
                   if (g == nullptr)
                       return CommandResult::failure ("No group named '" + a.string ("group") + "'");
                   juce::Array<juce::var> out;
                   int i = 0;
                   for (auto* p : g->pluginList)
                       if (dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr && dynamic_cast<te::LevelMeterPlugin*> (p) == nullptr)
                           out.add (obj ({ { "index", i++ }, { "name", p->getName() }, { "enabled", p->isEnabled() } }));
                   return CommandResult::success (out);
               } });

    api.add ({ "load_group_device", "Loads an effect (not an instrument) onto a group track, after its existing effects.",
               Schema::object ({ P { "group", "string", "Group name", true },
                                 P { "plugin", "string", "Plugin id from list_plugins, or its name", true } }), true,
               [catalog] (Session& s, const Args& a)
               {
                   auto* g = findGroup (s, a.string ("group"));
                   if (g == nullptr)
                       return CommandResult::failure ("No group named '" + a.string ("group") + "'");
                   auto entry = catalog->find (a.string ("plugin"));
                   if (! entry.has_value())
                       return CommandResult::failure ("No single plugin matches '" + a.string ("plugin") + "'. Use list_plugins to find its id.");
                   if (entry->instrument)
                       return CommandResult::failure ("'" + entry->name + "' is an instrument; groups only take effects");
                   juce::String loadErr;
                   auto plugin = catalog->create (s.getEdit(), *entry, loadErr);
                   if (plugin == nullptr)
                       return CommandResult::failure (loadErr.isNotEmpty() ? loadErr : "Could not create '" + entry->name + "'");

                   auto& list = g->pluginList;
                   int at = list.size();
                   for (int i = 0; i < list.size(); ++i)
                       if (dynamic_cast<te::VolumeAndPanPlugin*> (list[i]) != nullptr || dynamic_cast<te::LevelMeterPlugin*> (list[i]) != nullptr)
                       {
                           at = i;
                           break;
                       }
                   list.insertPlugin (plugin, at, nullptr);

                   if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin.get()))
                       if (ext->getAudioPluginInstance() == nullptr)
                           return CommandResult::failure ("'" + entry->name + "' failed to load: " + ext->getLoadError());
                   return CommandResult::success (obj ({ { "group", g->getName() }, { "device", plugin->getName() } }));
               } });

    api.add ({ "remove_group_device", "Removes an effect from a group track.",
               Schema::object ({ P { "group", "string", "Group name", true },
                                 P { "device", "string", "Device index (from get_group_devices) or name", true } }), true,
               [] (Session& s, const Args& a)
               {
                   auto* g = findGroup (s, a.string ("group"));
                   if (g == nullptr)
                       return CommandResult::failure ("No group named '" + a.string ("group") + "'");
                   juce::Array<te::Plugin*> devices;
                   for (auto* p : g->pluginList)
                       if (dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr && dynamic_cast<te::LevelMeterPlugin*> (p) == nullptr)
                           devices.add (p);
                   auto want = a.get ("device").toString();
                   te::Plugin* d = nullptr;
                   if (want.isNotEmpty() && want.containsOnly ("0123456789"))
                       d = devices[want.getIntValue()];
                   else
                       for (auto* p : devices)
                           if (p->getName().equalsIgnoreCase (want))
                               d = p;
                   if (d == nullptr)
                       return CommandResult::failure ("No device '" + want + "' on group '" + g->getName() + "'");
                   d->deleteFromParent();
                   return CommandResult::success();
               } });

    api.add ({ "get_master_devices", "Lists the effects on the master track (the final output chain), in signal order, plus the master volume in dB.",
               Schema::object ({}), false,
               [] (Session& s, const Args&)
               {
                   juce::Array<juce::var> out;
                   int i = 0;
                   for (auto* p : s.getEdit().getMasterPluginList())
                       if (dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr && dynamic_cast<te::LevelMeterPlugin*> (p) == nullptr)
                           out.add (obj ({ { "index", i++ }, { "name", p->getName() }, { "enabled", p->isEnabled() } }));
                   auto v = s.getEdit().getMasterVolumePlugin();
                   return CommandResult::success (obj ({ { "devices", out }, { "volume_db", v != nullptr ? (double) v->getVolumeDb() : 0.0 } }));
               } });

    api.add ({ "load_master_device", "Loads an effect (for example a limiter or maximiser) on the master track, after the existing master effects.",
               Schema::object ({ P { "plugin", "string", "Plugin id from list_plugins, or its name", true } }), true,
               [catalog] (Session& s, const Args& a)
               {
                   auto entry = catalog->find (a.string ("plugin"));
                   if (! entry.has_value())
                       return CommandResult::failure ("No single plugin matches '" + a.string ("plugin") + "'. Use list_plugins to find its id.");
                   if (entry->instrument)
                       return CommandResult::failure ("'" + entry->name + "' is an instrument; the master track takes effects");
                   juce::String loadErr;
                   auto plugin = catalog->create (s.getEdit(), *entry, loadErr);
                   if (plugin == nullptr)
                       return CommandResult::failure (loadErr.isNotEmpty() ? loadErr : "Could not create '" + entry->name + "'");

                   auto& list = s.getEdit().getMasterPluginList();
                   int at = list.size();
                   for (int i = 0; i < list.size(); ++i)
                       if (dynamic_cast<te::VolumeAndPanPlugin*> (list[i]) != nullptr || dynamic_cast<te::LevelMeterPlugin*> (list[i]) != nullptr)
                       {
                           at = i;
                           break;
                       }
                   list.insertPlugin (plugin, at, nullptr);

                   if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin.get()))
                       if (ext->getAudioPluginInstance() == nullptr)
                           return CommandResult::failure ("'" + entry->name + "' failed to load: " + ext->getLoadError());
                   return CommandResult::success (obj ({ { "device", plugin->getName() } }));
               } });

    api.add ({ "remove_master_device", "Removes an effect from the master track.",
               Schema::object ({ P { "device", "string", "Device index (from get_master_devices) or name", true } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::Array<te::Plugin*> devices;
                   for (auto* p : s.getEdit().getMasterPluginList())
                       if (dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr && dynamic_cast<te::LevelMeterPlugin*> (p) == nullptr)
                           devices.add (p);
                   auto want = a.get ("device").toString();
                   te::Plugin* d = nullptr;
                   if (want.isNotEmpty() && want.containsOnly ("0123456789"))
                       d = devices[want.getIntValue()];
                   else
                       for (auto* p : devices)
                           if (p->getName().equalsIgnoreCase (want))
                               d = p;
                   if (d == nullptr)
                       return CommandResult::failure ("No master device '" + want + "'. Use get_master_devices.");
                   d->deleteFromParent();
                   return CommandResult::success();
               } });

    api.add ({ "set_master_volume", "Sets the master track volume in dB.",
               Schema::object ({ P { "volume_db", "number", "dB, -100 to +6", true, range (-100, 6) } }), true,
               [] (Session& s, const Args& a)
               {
                   auto v = s.getEdit().getMasterVolumePlugin();
                   if (v == nullptr)
                       return CommandResult::failure ("This song has no master volume");
                   v->setVolumeDb ((float) a.number ("volume_db", 0));
                   return CommandResult::success (obj ({ { "volume_db", (double) v->getVolumeDb() } }));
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
