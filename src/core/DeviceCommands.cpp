// Plugin and device-chain commands: find plugins, load them onto tracks, and read or
// change their parameters. Devices are addressed by index in Session::getDevices order.

#include "CommandHelpers.h"

namespace nova
{
namespace
{
using namespace detail;
using P = Schema::Property;

const P trackArg  { "track", "integer", "Track index, 0 = first track", true };
const P deviceArg { "device", "integer", "Device index on the track's chain, 0 = first (see get_devices)", true };

te::Plugin* deviceFrom (te::AudioTrack& t, const Args& a, juce::String& error)
{
    auto devices = Session::getDevices (t);
    auto index = a.integer ("device", -1);

    if (juce::isPositiveAndBelow (index, devices.size()))
        return devices.getUnchecked (index);

    error = "No device at index " + juce::String (index) + " on track '" + t.getName() + "' (it has " + juce::String (devices.size()) + ")";
    return nullptr;
}

juce::String formatOf (te::Plugin& p)
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&p))
        return ext->isAU() ? "AudioUnit" : ext->isVST3() ? "VST3" : "External";
    return "Built-in";
}

juce::var describeDevice (te::Plugin& p, int index)
{
    auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
    auto o = obj ({ { "index", index },
                    { "name", p.getName() },
                    { "format", formatOf (p) },
                    { "kind", p.isSynth() ? "instrument" : "effect" },
                    { "enabled", p.isEnabled() },
                    { "window_open", p.windowState != nullptr && p.windowState->isWindowShowing() },
                    { "parameter_count", p.getNumAutomatableParameters() } });

    if (ext != nullptr)
    {
        o.getDynamicObject()->setProperty ("vendor", ext->getVendor());
        if (ext->getAudioPluginInstance() == nullptr)
            o.getDynamicObject()->setProperty ("error", "Plugin failed to load: " + ext->getLoadError());
    }

    return o;
}

te::AutomatableParameter* parameterFrom (te::Plugin& p, const juce::var& which)
{
    auto params = p.getAutomatableParameters();

    if (which.isInt() || which.isInt64() || which.isDouble())
    {
        auto i = (int) which;
        return juce::isPositiveAndBelow (i, params.size()) ? params.getUnchecked (i) : nullptr;
    }

    auto wanted = which.toString().trim();
    for (auto* ap : params)
        if (ap->paramID == wanted || ap->getParameterName().equalsIgnoreCase (wanted))
            return ap;

    te::AutomatableParameter* match = nullptr;
    for (auto* ap : params)
        if (ap->getParameterName().containsIgnoreCase (wanted))
        {
            if (match != nullptr)
                return nullptr;   // ambiguous
            match = ap;
        }

    return match;
}

juce::var describeParameter (te::AutomatableParameter& ap, int index)
{
    // AU/VST3 presets can change values without telling us, so read the plugin's live value first.
    if (auto* ep = dynamic_cast<te::ExternalPlugin*> (ap.getPlugin()))
        if (auto* inst = ep->getAudioPluginInstance())
        {
            juce::AudioProcessorParameter* live = nullptr;

            for (auto* jp : inst->getParameters())
                if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (jp))
                    if (withId->paramID == ap.paramID)
                        live = jp;

            if (live == nullptr && inst->getParameters().size() == ep->getAutomatableParameters().size())
                live = inst->getParameters()[index];

            if (live != nullptr)
                ap.setParameter (live->getValue(), juce::dontSendNotification);
        }

    return obj ({ { "index", index },
                  { "id", ap.paramID },
                  { "name", ap.getParameterName() },
                  { "value", (double) ap.getCurrentNormalisedValue() },
                  { "display", ap.getCurrentValueAsStringWithLabel() } });
}

} // namespace

void registerDeviceCommands (CommandApi& api)
{
    auto* catalog = &api.getCatalog();

    api.add ({ "scan_plugins", "Starts scanning installed plugins in the background (returns at once; poll get_scan_status). Each plugin is tested in a helper process and skipped if it crashes or hangs.",
               Schema::object ({ P { "format", "string", "VST3 or AudioUnit", true },
                                 P { "seconds_per_plugin", "integer", "Give up on a plugin after this long, default 60", false, range (10, 1800) },
                                 P { "retry_skipped", "boolean", "Forget plugins skipped earlier and try them again" } }), false,
               [&api] (Session& s, const Args& a)
               {
                   if (a.boolean ("retry_skipped", false))
                       s.getEngine().getPluginManager().knownPluginList.clearBlacklistedFiles();
                   auto r = api.getScanService().start (a.string ("format"), a.integer ("seconds_per_plugin", 60));
                   return r.wasOk() ? CommandResult::success (api.getScanService().getStatus()) : CommandResult::failure (r.getErrorMessage());
               } });

    api.add ({ "get_scan_status", "Progress of the background plugin scan: current plugin, new plugins found, skipped ones and a log of recent files.",
               Schema::object ({}), false,
               [&api] (Session&, const Args&) { return CommandResult::success (api.getScanService().getStatus()); } });

    api.add ({ "cancel_scan", "Stops the background plugin scan after the plugin it is testing.",
               Schema::object ({}), false,
               [&api] (Session&, const Args&) { api.getScanService().cancel(); return CommandResult::success(); } });

    api.add ({ "list_midi_inputs", "Lists MIDI input ports (keyboards, controllers) with whether each is on. The selected MIDI track plays from every enabled port.",
               Schema::object ({}), false,
               [] (Session& s, const Args&) { s.refreshMidiPorts(); return CommandResult::success (s.describeMidiInputs()); } });

    api.add ({ "set_midi_input", "Turns a MIDI input port on or off by name (see list_midi_inputs).",
               Schema::object ({ P { "name", "string", "Port name", true }, P { "enabled", "boolean", "true = on", true } }), false,
               [] (Session& s, const Args& a)
               {
                   if (! s.setMidiInputEnabled (a.string ("name"), a.boolean ("enabled", true)))
                       return CommandResult::failure ("No MIDI input named '" + a.string ("name") + "'. Use list_midi_inputs.");
                   return CommandResult::success (s.describeMidiInputs());
               } });

    api.add ({ "play_note", "Plays a note on the selected live MIDI track through its instrument, as if from a keyboard. velocity 0 releases it.",
               Schema::object ({ P { "note", "integer", "MIDI note 0-127 (60 = middle C)", true, range (0, 127) },
                                 P { "velocity", "integer", "1-127 to press, 0 to release", false, range (0, 127) } }), false,
               [] (Session& s, const Args& a)
               {
                   if (s.getLiveMidiTrack() == nullptr)
                       return CommandResult::failure ("No live MIDI track: select a MIDI track first");
                   s.sendKeyboardNote (a.integer ("note", 60), a.integer ("velocity", 100));
                   return CommandResult::success();
               } });

    api.add ({ "list_plugins",
               "Lists instruments and effects you can load: built-ins plus every scanned VST3 and Audio Unit. Filter by text, kind or favorites.",
               Schema::object ({ P { "query", "string", "Text to match in name, vendor or category (optional)" },
                                 P { "kind", "string", "instrument, effect or any (default any)",
                                     false, obj ({ { "enum", juce::Array<juce::var> { "instrument", "effect", "any" } } }) },
                                 P { "type", "string", "Type: Synth, Keys, Strings, Drums, Sampler, EQ, Compressor, Limiter, Sidechain, Reverb, Delay, Saturation, Filter, Modulation, Pitch, Utility, Other (optional)" },
                                 P { "brand", "string", "Brand/vendor, e.g. Arturia, u-he, FabFilter (optional)" },
                                 P { "favorites_only", "boolean", "Only return favorited plugins and audio effects (default false)" },
                                 P { "limit", "integer", "Max results, default 100", false, range (1, 1000) } }), false,
               [catalog] (Session&, const Args& a)
               {
                   auto query = a.string ("query").trim();
                   auto kind = a.string ("kind", "any");
                   auto favOnly = a.boolean ("favorites_only", false);
                   auto limit = a.integer ("limit", 100);
                   juce::Array<juce::var> out;
                   int total = 0;

                   for (auto& e : catalog->getEntries())
                   {
                       if (favOnly && ! e.favorite) continue;
                       if (kind == "instrument" && ! e.instrument) continue;
                       if (kind == "effect" && e.instrument) continue;
                       if (a.string ("type").isNotEmpty() && ! e.type.equalsIgnoreCase (a.string ("type"))) continue;
                       if (a.string ("brand").isNotEmpty() && ! e.brand.containsIgnoreCase (a.string ("brand"))) continue;
                       if (query.isNotEmpty() && ! (e.name.containsIgnoreCase (query) || e.vendor.containsIgnoreCase (query)
                                                    || e.category.containsIgnoreCase (query) || e.type.containsIgnoreCase (query) || e.brand.containsIgnoreCase (query)))
                           continue;
                       ++total;
                       if (out.size() < limit)
                           out.add (e.toVar());
                   }

                   return CommandResult::success (obj ({ { "plugins", out }, { "total", total } }));
               } });

    api.add ({ "set_favorite_plugin",
               "Marks or unmarks a plugin or audio effect as a favorite (persisted in Nova's browser Favorites section).",
               Schema::object ({ P { "plugin", "string", "Plugin id from list_plugins, or its name", true },
                                 P { "favorite", "boolean", "true to favorite, false to remove from favorites", true } }), false,
               [catalog] (Session&, const Args& a)
               {
                   auto entry = catalog->find (a.string ("plugin"));
                   if (! entry.has_value())
                       return CommandResult::failure ("No single plugin matches '" + a.string ("plugin") + "'. Use list_plugins to find its id.");
                   bool fav = a.boolean ("favorite", true);
                   catalog->setFavorite (entry->id, fav);
                   return CommandResult::success (obj ({ { "id", entry->id },
                                                         { "name", entry->name },
                                                         { "kind", entry->instrument ? "instrument" : "effect" },
                                                         { "favorite", fav } }));
               } });

    api.add ({ "set_favorite_brand",
               "Marks or unmarks a plugin brand/vendor as a favorite (persisted in Nova's browser Favorites section).",
               Schema::object ({ P { "brand", "string", "Brand/vendor name, e.g. Arturia, FabFilter, Xfer Records", true },
                                 P { "favorite", "boolean", "true to favorite, false to remove from favorites", true } }), false,
               [catalog] (Session&, const Args& a)
               {
                   auto brand = a.string ("brand").trim();
                   if (brand.isEmpty())
                       return CommandResult::failure ("brand must not be empty");
                   bool fav = a.boolean ("favorite", true);
                   catalog->setFavoriteBrand (brand, fav);
                   return CommandResult::success (obj ({ { "brand", brand }, { "favorite", fav } }));
               } });

    api.add ({ "list_favorites",
               "Lists all favorited plugins, audio effects, and brands, optionally filtered by kind (instrument, effect, any).",
               Schema::object ({ P { "kind", "string", "instrument, effect or any (default any)",
                                     false, obj ({ { "enum", juce::Array<juce::var> { "instrument", "effect", "any" } } }) } }), false,
               [catalog] (Session&, const Args& a)
               {
                   auto kind = a.string ("kind", "any");
                   juce::Array<juce::var> out, brands;
                   for (auto& e : catalog->getEntries())
                   {
                       if (! e.favorite) continue;
                       if (kind == "instrument" && ! e.instrument) continue;
                       if (kind == "effect" && e.instrument) continue;
                       out.add (e.toVar());
                   }
                   for (auto& b : catalog->getFavoriteBrands())
                       brands.add (b);
                   return CommandResult::success (obj ({ { "plugins", out }, { "brands", brands }, { "total", out.size() } }));
               } });

    api.add ({ "load_plugin",
               "Loads an instrument or effect onto a track. Instruments go first in the chain (replacing the current one, unless replace is false) and need a MIDI track; effects go after existing effects.",
               Schema::object ({ trackArg,
                                 P { "plugin", "string", "Plugin id from list_plugins, or its name", true },
                                 P { "replace", "boolean", "For instruments: replace the existing instrument (default true)" } }), true,
               [catalog] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)

                   auto entry = catalog->find (a.string ("plugin"));
                   if (! entry.has_value())
                       return CommandResult::failure ("No single plugin matches '" + a.string ("plugin") + "'. Use list_plugins to find its id.");

                   if (entry->instrument && Session::getKind (*t) != TrackKind::midi)
                       return CommandResult::failure ("'" + entry->name + "' is an instrument; load it on a MIDI track");

                   juce::String loadErr;
                   auto plugin = catalog->create (s.getEdit(), *entry, loadErr);
                   if (plugin == nullptr)
                       return CommandResult::failure (loadErr.isNotEmpty() ? loadErr : "Could not create '" + entry->name + "'");

                   if (entry->instrument && a.boolean ("replace", true))
                       for (auto* d : Session::getDevices (*t))
                           if (d->isSynth())
                               d->deleteFromParent();

                   t->pluginList.insertPlugin (plugin, Session::getInsertIndex (*t, entry->instrument), nullptr);

                   if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin.get()))
                       if (ext->getAudioPluginInstance() == nullptr)
                           return CommandResult::failure ("'" + entry->name + "' failed to load: " + ext->getLoadError());

                   // Ensure the audio graph rebuilds immediately so instruments/effects start processing right away.
                   s.getEdit().getTransport().ensureContextAllocated();
                   s.getEdit().restartPlayback();

                   auto devices = Session::getDevices (*t);
                   return CommandResult::success (describeDevice (*plugin, devices.indexOf (plugin.get())));
               } });

    api.add ({ "get_devices", "Lists the instruments and effects on a track, in signal order.",
               Schema::object ({ trackArg }), false,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   juce::Array<juce::var> out;
                   int i = 0;
                   for (auto* d : Session::getDevices (*t))
                       out.add (describeDevice (*d, i++));
                   return CommandResult::success (out);
               } });

    api.add ({ "remove_device", "Removes an instrument or effect from a track.",
               Schema::object ({ trackArg, deviceArg }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* d = deviceFrom (*t, a, error);
                   FAIL_IF_NULL (d)
                   d->deleteFromParent();
                   return CommandResult::success();
               } });

    api.add ({ "move_device", "Moves a device to a new position in the track's chain.",
               Schema::object ({ trackArg, deviceArg, P { "to", "integer", "New device index", true } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* d = deviceFrom (*t, a, error);
                   FAIL_IF_NULL (d)
                   auto devices = Session::getDevices (*t);
                   auto to = juce::jlimit (0, devices.size() - 1, a.integer ("to", 0));
                   te::Plugin::Ptr keep (d);
                   auto targetIndex = t->pluginList.indexOf (devices.getUnchecked (to));
                   d->removeFromParent();
                   t->pluginList.insertPlugin (keep, targetIndex, nullptr);
                   return CommandResult::success();
               } });

    api.add ({ "set_device_enabled", "Turns a device on or off (bypass).",
               Schema::object ({ trackArg, deviceArg, P { "enabled", "boolean", "true = on", true } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* d = deviceFrom (*t, a, error);
                   FAIL_IF_NULL (d)
                   d->setEnabled (a.boolean ("enabled", true));
                   return CommandResult::success();
               } });

    api.add ({ "get_parameters", "Lists a device's parameters with normalised values (0 to 1) and readable values.",
               Schema::object ({ trackArg, deviceArg,
                                 P { "query", "string", "Only parameters whose name contains this (optional)" },
                                 P { "limit", "integer", "Max results, default 200", false, range (1, 5000) } }), false,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* d = deviceFrom (*t, a, error);
                   FAIL_IF_NULL (d)
                   auto query = a.string ("query").trim();
                   auto limit = a.integer ("limit", 200);
                   juce::Array<juce::var> out;
                   int i = 0;
                   for (auto* ap : d->getAutomatableParameters())
                   {
                       if ((query.isEmpty() || ap->getParameterName().containsIgnoreCase (query)) && out.size() < limit)
                           out.add (describeParameter (*ap, i));
                       ++i;
                   }
                   return CommandResult::success (obj ({ { "parameters", out }, { "total", i } }));
               } });

    api.add ({ "set_parameter", "Sets a device parameter. Value is normalised from 0 to 1; get_parameters shows the readable result.",
               Schema::object ({ trackArg, deviceArg,
                                 P { "parameter", "string", "Parameter index, id or name", true },
                                 P { "value", "number", "0 to 1", true, range (0, 1) } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* d = deviceFrom (*t, a, error);
                   FAIL_IF_NULL (d)
                   auto* ap = parameterFrom (*d, a.get ("parameter"));
                   if (ap == nullptr)
                       return CommandResult::failure ("No single parameter matches '" + a.get ("parameter").toString() + "'. Use get_parameters.");
                   ap->setNormalisedParameter ((float) juce::jlimit (0.0, 1.0, a.number ("value", 0)), juce::sendNotification);
                   return CommandResult::success (describeParameter (*ap, d->getAutomatableParameters().indexOf (ap)));
               } });

    api.add ({ "list_presets", "Lists the presets (programs) a plugin exposes itself. Many VST3s expose only one; for those use save_device_preset/load_device_preset or open_device_window.",
               Schema::object ({ trackArg, deviceArg }), false,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* d = deviceFrom (*t, a, error);
                   FAIL_IF_NULL (d)
                   auto* ep = dynamic_cast<te::ExternalPlugin*> (d);
                   if (ep == nullptr)
                       return CommandResult::failure ("Built-in devices have no preset list. Use get_parameters/set_parameter.");
                   juce::Array<juce::var> out;
                   for (int i = 0; i < ep->getNumPrograms(); ++i)
                       out.add (obj ({ { "index", i }, { "name", ep->getProgramName (i) } }));
                   return CommandResult::success (obj ({ { "current", ep->getCurrentProgram() }, { "presets", out } }));
               } });

    api.add ({ "set_preset", "Selects one of the plugin's own presets by index or name (see list_presets).",
               Schema::object ({ trackArg, deviceArg, P { "preset", "string", "Preset index or (part of) its name", true } }), false,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* d = deviceFrom (*t, a, error);
                   FAIL_IF_NULL (d)
                   auto* ep = dynamic_cast<te::ExternalPlugin*> (d);
                   if (ep == nullptr)
                       return CommandResult::failure ("Built-in devices have no preset list.");
                   auto want = a.get ("preset").toString().trim();
                   int found = -1, n = ep->getNumPrograms();
                   if (want.containsOnly ("0123456789") && want.isNotEmpty())
                       found = want.getIntValue() < n ? want.getIntValue() : -1;
                   for (int i = 0; found < 0 && i < n; ++i)
                       if (ep->getProgramName (i).equalsIgnoreCase (want)) found = i;
                   for (int i = 0; found < 0 && i < n; ++i)
                       if (ep->getProgramName (i).containsIgnoreCase (want)) found = i;
                   if (found < 0)
                       return CommandResult::failure ("No preset matches '" + want + "'. Use list_presets.");
                   ep->setCurrentProgram (found, true);
                   return CommandResult::success (obj ({ { "index", found }, { "name", ep->getProgramName (found) } }));
               } });

    api.add ({ "save_device_preset", "Saves a device's complete sound (every setting, for any plugin) to a .novapreset file so it can be recalled later.",
               Schema::object ({ trackArg, deviceArg, P { "path", "string", "Absolute file path ending in .novapreset", true } }), false,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* d = deviceFrom (*t, a, error);
                   FAIL_IF_NULL (d)
                   Session::flushPluginState (*d);
                   auto xml = d->state.createXml();
                   juce::File f (a.string ("path"));
                   f.getParentDirectory().createDirectory();
                   if (xml == nullptr || ! xml->writeTo (f))
                       return CommandResult::failure ("Could not write " + f.getFullPathName());
                   return CommandResult::success (obj ({ { "path", f.getFullPathName() }, { "device", d->getName() } }));
               } });

    api.add ({ "load_device_preset", "Loads a .novapreset file into a device of the same plugin, replacing its sound.",
               Schema::object ({ trackArg, deviceArg, P { "path", "string", "Absolute path of a .novapreset file", true } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* d = deviceFrom (*t, a, error);
                   FAIL_IF_NULL (d)
                   juce::File f (a.string ("path"));
                   auto xml = juce::parseXML (f);
                   if (xml == nullptr)
                       return CommandResult::failure ("Could not read " + f.getFullPathName());
                   auto saved = juce::ValueTree::fromXml (*xml);
                   if (saved.getProperty (te::IDs::type).toString() != d->state.getProperty (te::IDs::type).toString()
                        || saved.getProperty (te::IDs::name).toString() != d->state.getProperty (te::IDs::name).toString())
                       return CommandResult::failure ("That preset was saved from a different plugin (" + saved.getProperty (te::IDs::name).toString() + ").");
                   for (auto& key : { te::IDs::state, te::IDs::programNum })
                       if (saved.hasProperty (key))
                           d->state.setProperty (key, saved[key], &d->edit.getUndoManager());
                   d->restorePluginStateFromValueTree (saved);
                   return CommandResult::success (obj ({ { "device", d->getName() } }));
               } });

    api.add ({ "open_device_window", "Opens a device's own editor window on screen.",
               Schema::object ({ trackArg, deviceArg }), false,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* d = deviceFrom (*t, a, error);
                   FAIL_IF_NULL (d)
                   d->showWindowExplicitly();
                   return CommandResult::success();
               } });

    api.add ({ "close_device_window", "Closes a device's editor window if it is open.",
               Schema::object ({ trackArg, deviceArg }), false,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* d = deviceFrom (*t, a, error);
                   FAIL_IF_NULL (d)
                   if (d->windowState != nullptr)
                       d->windowState->closeWindowExplicitly();
                   return CommandResult::success();
               } });
}

} // namespace nova
