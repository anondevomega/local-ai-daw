#include "core/CommandApi.h"
#include "core/ControlServer.h"

namespace nova::tests
{
extern tracktion::Engine* engine;

static juce::var json (const char* text)  { return juce::JSON::parse (juce::String (text)); }

class CommandApiTests : public juce::UnitTest
{
public:
    CommandApiTests() : juce::UnitTest ("Command API", "Nova") {}

    void runTest() override
    {
        Session session (*engine);
        CommandApi api (session);

        beginTest ("Tool list is well formed");
        {
            auto tools = api.listTools();
            expect (tools.size() >= 20);
            for (auto& t : *tools.getArray())
            {
                expect (t["name"].toString().isNotEmpty());
                expect (t["description"].toString().isNotEmpty());
                expectEquals (t["inputSchema"]["type"].toString(), juce::String ("object"));
            }
        }

        beginTest ("Unknown commands and missing args fail cleanly");
        {
            expect (! api.execute ("no_such_command").ok);
            auto r = api.execute ("set_tempo", json ("{}"));
            expect (! r.ok);
            expect (r.error.contains ("bpm"));
        }

        beginTest ("Tempo and time signature");
        {
            expect (api.execute ("set_tempo", json (R"({"bpm": 128})")).ok);
            expect (! api.execute ("set_tempo", json (R"({"bpm": 5})")).ok);
            expect (api.execute ("set_time_signature", json (R"({"numerator": 3, "denominator": 4})")).ok);
            auto state = api.execute ("get_song_state").data;
            expectWithinAbsoluteError ((double) state["tempo_bpm"], 128.0, 0.001);
            expectEquals (state["time_signature"].toString(), juce::String ("3/4"));
        }

        beginTest ("Tracks, clips and notes");
        {
            api.execute ("new_song");
            auto t = api.execute ("create_track", json (R"({"kind": "midi", "name": "Bass"})"));
            expect (t.ok);
            expectEquals ((int) t.data["index"], 0);
            expect (api.execute ("create_track", json (R"({"kind": "audio"})")).ok);

            // MIDI clips only go on MIDI tracks
            expect (! api.execute ("create_midi_clip", json (R"({"track": 1, "start_beats": 0, "length_beats": 4})")).ok);

            auto c = api.execute ("create_midi_clip", json (R"({"track": 0, "start_beats": 4, "length_beats": 8})"));
            expect (c.ok, c.error);
            expectWithinAbsoluteError ((double) c.data["start_beats"], 4.0, 0.0001);
            expectWithinAbsoluteError ((double) c.data["length_beats"], 8.0, 0.0001);

            auto w = api.execute ("write_notes", json (R"({"track": 0, "clip": 0, "notes": [
                {"pitch": 36, "start": 0, "length": 1, "velocity": 110},
                {"pitch": 36, "start": 2, "length": 1},
                {"pitch": 43, "start": 3, "length": 0.5}]})"));
            expect (w.ok, w.error);
            expectEquals ((int) w.data["note_count"], 3);

            auto notes = api.execute ("get_notes", json (R"({"track": 0, "clip": 0})"));
            expect (notes.ok);
            expectEquals (notes.data.size(), 3);

            expect (! api.execute ("write_notes", json (R"({"track": 0, "clip": 0, "notes": [{"pitch": 200, "start": 0, "length": 1}]})")).ok);

            auto state = api.execute ("get_song_state").data;
            expectEquals (state["tracks"].size(), 2);
            expectEquals (state["tracks"][0]["kind"].toString(), juce::String ("midi"));
            expectEquals ((int) state["tracks"][0]["clips"][0]["note_count"], 3);
        }

        beginTest ("Mixer settings");
        {
            expect (api.execute ("set_track_volume", json (R"({"track": 0, "db": -6})")).ok);
            expect (api.execute ("set_track_pan", json (R"({"track": 0, "pan": -0.5})")).ok);
            expect (api.execute ("set_track_mute", json (R"({"track": 1, "mute": true})")).ok);
            auto state = api.execute ("get_song_state").data;
            expectWithinAbsoluteError ((double) state["tracks"][0]["volume_db"], -6.0, 0.01);
            expectWithinAbsoluteError ((double) state["tracks"][0]["pan"], -0.5, 0.01);
            expect ((bool) state["tracks"][1]["mute"]);
            expect (! api.execute ("rename_track", json (R"({"track": 9, "name": "x"})")).ok);
        }

        beginTest ("Undo reverses an AI change in one step");
        {
            auto before = api.execute ("get_song_state").data["tracks"].size();
            expect (api.execute ("create_track", json (R"({"kind": "midi"})")).ok);
            expectEquals (api.execute ("get_song_state").data["tracks"].size(), before + 1);
            expect (api.execute ("undo").ok);
            expectEquals (api.execute ("get_song_state").data["tracks"].size(), before);
        }

        beginTest ("Save and reopen keeps tracks and notes");
        {
            auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("nova_test.novasong");
            file.deleteFile();
            auto saved = api.execute ("save_song", juce::JSON::parse ("{\"path\": " + juce::JSON::toString (file.getFullPathName()) + "}"));
            expect (saved.ok, saved.error);
            expect (file.existsAsFile());

            api.execute ("new_song");
            expectEquals (api.execute ("get_song_state").data["tracks"].size(), 0);

            auto opened = api.execute ("open_song", juce::JSON::parse ("{\"path\": " + juce::JSON::toString (file.getFullPathName()) + "}"));
            expect (opened.ok, opened.error);
            auto state = opened.data;
            expectEquals (state["tracks"].size(), 2);
            expectEquals (state["tracks"][0]["name"].toString(), juce::String ("Bass"));
            expectEquals (state["tracks"][0]["kind"].toString(), juce::String ("midi"));
            expectEquals ((int) state["tracks"][0]["clips"][0]["note_count"], 3);
            file.deleteFile();
        }

        beginTest ("Plugins: list, load, parameters, chain order");
        {
            api.execute ("new_song");
            api.execute ("create_track", json (R"({"kind": "midi", "name": "Synth"})"));
            api.execute ("create_track", json (R"({"kind": "audio", "name": "Audio"})"));

            auto eqs = api.execute ("list_plugins", json (R"({"type": "EQ"})"));
            expect (eqs.ok && (int) eqs.data["total"] >= 1, "built-in EQ is typed EQ");
            expect ((int) api.execute ("list_plugins", json (R"({"brand": "Nova built-in"})")).data["total"] >= 10, "built-ins have a brand");

            auto list = api.execute ("list_plugins", json (R"({"kind": "instrument"})"));
            expect (list.ok);
            expect ((int) list.data["total"] >= 2);

            // Instruments need a MIDI track
            expect (! api.execute ("load_plugin", json (R"({"track": 1, "plugin": "Four Osc Synth"})")).ok);
            expect (! api.execute ("load_plugin", json (R"({"track": 0, "plugin": "no such plugin"})")).ok);

            auto synth = api.execute ("load_plugin", json (R"({"track": 0, "plugin": "four osc"})"));
            expect (synth.ok, synth.error);
            expectEquals (synth.data["kind"].toString(), juce::String ("instrument"));

            auto reverb = api.execute ("load_plugin", json (R"({"track": 0, "plugin": "builtin:reverb"})"));
            expect (reverb.ok, reverb.error);
            expect (api.execute ("load_plugin", json (R"({"track": 0, "plugin": "Delay"})")).ok);

            auto devices = api.execute ("get_devices", json (R"({"track": 0})")).data;
            expectEquals (devices.size(), 3);
            expectEquals (devices[0]["kind"].toString(), juce::String ("instrument"));
            expectEquals (devices[1]["name"].toString(), reverb.data["name"].toString());

            // Loading another instrument replaces the first
            expect (api.execute ("load_plugin", json (R"({"track": 0, "plugin": "Sampler"})")).ok);
            devices = api.execute ("get_devices", json (R"({"track": 0})")).data;
            expectEquals (devices.size(), 3);

            auto params = api.execute ("get_parameters", json (R"({"track": 0, "device": 1})"));
            expect (params.ok, params.error);
            expect ((int) params.data["total"] > 0);
            auto firstParam = params.data["parameters"][0]["name"].toString();

            auto set = api.execute ("set_parameter", juce::JSON::parse (R"({"track": 0, "device": 1, "value": 0.25, "parameter": )"
                                                                         + juce::JSON::toString (firstParam) + "}"));
            expect (set.ok, set.error);
            expectWithinAbsoluteError ((double) set.data["value"], 0.25, 0.01);

            // Presets: built-ins have no program list, but a sound can be saved and recalled
            expect (! api.execute ("list_presets", json (R"({"track": 0, "device": 1})")).ok);
            auto presetFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("nova-test.novapreset");
            auto presetArgs = juce::JSON::parse ("{\"track\": 0, \"device\": 1, \"path\": " + juce::JSON::toString (presetFile.getFullPathName()) + "}");
            expect (api.execute ("save_device_preset", presetArgs).ok);
            expect (api.execute ("set_parameter", juce::JSON::parse (R"({"track": 0, "device": 1, "value": 0.9, "parameter": )"
                                                                      + juce::JSON::toString (firstParam) + "}")).ok);
            auto loaded = api.execute ("load_device_preset", presetArgs);
            expect (loaded.ok, loaded.error);
            auto after = api.execute ("get_parameters", json (R"({"track": 0, "device": 1})")).data["parameters"][0];
            expectWithinAbsoluteError ((double) after["value"], 0.25, 0.02);
            expect (! api.execute ("load_device_preset", juce::JSON::parse ("{\"track\": 0, \"device\": 0, \"path\": "
                                                                              + juce::JSON::toString (presetFile.getFullPathName()) + "}")).ok);   // different plugin
            presetFile.deleteFile();

            expect (api.execute ("move_device", json (R"({"track": 0, "device": 2, "to": 1})")).ok);
            devices = api.execute ("get_devices", json (R"({"track": 0})")).data;
            expect (devices[1]["name"].toString() != reverb.data["name"].toString());

            expect (api.execute ("set_device_enabled", json (R"({"track": 0, "device": 1, "enabled": false})")).ok);
            expect (! (bool) api.execute ("get_devices", json (R"({"track": 0})")).data[1]["enabled"]);

            expect (api.execute ("remove_device", json (R"({"track": 0, "device": 2})")).ok);
            expectEquals (api.execute ("get_devices", json (R"({"track": 0})")).data.size(), 2);
            expect (api.execute ("undo").ok);
            expectEquals (api.execute ("get_devices", json (R"({"track": 0})")).data.size(), 3);
        }

        beginTest ("Edit and delete notes");
        {
            api.execute ("new_song");
            api.execute ("create_track", json (R"({"kind": "midi"})"));
            api.execute ("create_midi_clip", json (R"({"track": 0, "start_beats": 0, "length_beats": 4})"));
            api.execute ("write_notes", json (R"({"track": 0, "clip": 0, "notes": [
                {"pitch": 60, "start": 0, "length": 1}, {"pitch": 64, "start": 1, "length": 1}, {"pitch": 67, "start": 2, "length": 1}]})"));

            auto notes = api.execute ("get_notes", json (R"({"track": 0, "clip": 0})")).data;
            expectEquals ((int) notes[1]["index"], 1);

            // Move the second note up an octave and make it longer; shift the third later (re-sorts the list)
            auto e = api.execute ("edit_notes", json (R"({"track": 0, "clip": 0, "edits": [
                {"index": 1, "pitch": 76, "length": 2}, {"index": 0, "start": 3}]})"));
            expect (e.ok, e.error);
            expectEquals ((int) e.data["edited"], 2);

            notes = api.execute ("get_notes", json (R"({"track": 0, "clip": 0})")).data;
            expectEquals (notes.size(), 3);
            bool foundMoved = false, foundLong = false;
            for (auto& n : *notes.getArray())
            {
                if ((int) n["pitch"] == 60 && std::abs ((double) n["start"] - 3.0) < 0.001) foundMoved = true;
                if ((int) n["pitch"] == 76 && std::abs ((double) n["length"] - 2.0) < 0.001) foundLong = true;
            }
            expect (foundMoved && foundLong);

            expect (! api.execute ("edit_notes", json (R"({"track": 0, "clip": 0, "edits": [{"index": 9, "pitch": 1}]})")).ok);
            expect (! api.execute ("edit_notes", json (R"({"track": 0, "clip": 0, "edits": [{"index": 0, "pitch": 300}]})")).ok);

            // One undo step reverts both edits
            expect (api.execute ("undo").ok);
            notes = api.execute ("get_notes", json (R"({"track": 0, "clip": 0})")).data;
            expectEquals ((int) notes[0]["pitch"], 60);
            expectWithinAbsoluteError ((double) notes[0]["start"], 0.0, 0.001);

            auto d = api.execute ("delete_notes", json (R"({"track": 0, "clip": 0, "indexes": [0, 2]})"));
            expect (d.ok, d.error);
            expectEquals ((int) d.data["note_count"], 1);
            expect (! api.execute ("delete_notes", json (R"({"track": 0, "clip": 0, "indexes": [5]})")).ok);
        }

        beginTest ("Duplicate and split clips");
        {
            api.execute ("new_song");
            api.execute ("create_track", json (R"({"kind": "midi"})"));
            expect (api.execute ("create_midi_clip", json (R"({"track": 0, "start_beats": 0, "length_beats": 4})")).ok);
            auto dup = api.execute ("duplicate_clip", json (R"({"track": 0, "clip": 0, "count": 2})"));
            expect (dup.ok, dup.error);
            expectEquals ((int) dup.data["clip"], 2);
            expectWithinAbsoluteError ((double) dup.data["start_beats"], 8.0, 0.01);
            expect (! api.execute ("split_clip", json (R"({"track": 0, "clip": 0, "at_beats": 9})")).ok);   // outside the clip
            auto split = api.execute ("split_clip", json (R"({"track": 0, "clip": 0, "at_beats": 1})"));
            expect (split.ok, split.error);
            expectEquals ((int) split.data["tracks_clips"], 4);
            api.execute ("undo");
            expectEquals (api.execute ("get_song_state").data["tracks"][0]["clips"].size(), 3);
        }

        beginTest ("Groups, returns, sends and sidechain");
        {
            api.execute ("new_song");
            for (auto* name : { "Kick", "Bass", "Pad" })
                expect (api.execute ("create_track", juce::JSON::parse (juce::String (R"({"kind": "midi", "name": ")") + name + "\"}")).ok);

            auto ret = api.execute ("create_return", json (R"({"name": "Reverb"})"));
            expect (ret.ok, ret.error);
            auto retIndex = (int) ret.data["track"];
            expectEquals (api.execute ("get_song_state").data["tracks"][retIndex]["role"].toString(), juce::String ("return"));

            auto send = api.execute ("set_send", juce::JSON::parse ("{\"track\": 2, \"return\": " + juce::String (retIndex) + ", \"level_db\": -6}"));
            expect (send.ok, send.error);
            expectWithinAbsoluteError ((double) send.data["level_db"], -6.0, 0.1);
            auto sends = api.execute ("get_sends", json (R"({"track": 2})")).data["sends"];
            expectEquals (sends.size(), 1);
            expect (! api.execute ("set_send", juce::JSON::parse ("{\"track\": " + juce::String (retIndex) + ", \"return\": " + juce::String (retIndex) + ", \"level_db\": 0}")).ok);
            expect (! api.execute ("set_send", json (R"({"track": 0, "return": 1, "level_db": 0})")).ok);   // track 1 is not a return

            auto group = api.execute ("create_group", json (R"({"name": "Drums", "tracks": [0, 1]})"));
            expect (group.ok, group.error);
            expect (api.execute ("set_group", json (R"({"group": "Drums", "volume_db": -3, "mute": true})")).ok);
            auto state = api.execute ("get_song_state").data["tracks"];
            expectEquals (state[0]["group"].toString(), juce::String ("Drums"));
            expect (! api.execute ("set_group", json (R"({"group": "Nope"})")).ok);
            expect (api.execute ("get_master_devices").ok);
            expect (api.execute ("load_master_device", json (R"({"plugin": "Compressor"})")).ok);
            expectEquals (api.execute ("get_master_devices").data["devices"].size(), 1, "one master device");
            expect (! api.execute ("load_master_device", json (R"({"plugin": "Four Osc Synth"})")).ok, "no instruments on master");
            expect (api.execute ("set_master_volume", json (R"({"volume_db": -1.5})")).ok);
            expect (api.execute ("remove_master_device", json (R"({"device": 0})")).ok);
            expectEquals (api.execute ("get_master_devices").data["devices"].size(), 0, "master empty again");

            // Nesting and group effects
            auto outer = api.execute ("create_group", json (R"({"name": "Bus", "groups": ["Drums"], "tracks": []})"));
            expect (outer.ok, outer.error);
            auto gd = api.execute ("load_group_device", json (R"({"group": "Bus", "plugin": "Compressor"})"));
            expect (gd.ok, gd.error);
            expectEquals (api.execute ("get_group_devices", json (R"({"group": "Bus"})")).data.size(), 1, "one group device");
            expect (! api.execute ("load_group_device", json (R"({"group": "Bus", "plugin": "Four Osc Synth"})")).ok, "instrument refused");
            expect (api.execute ("remove_group_device", json (R"({"group": "Bus", "device": 0})")).ok, "remove");
            expectEquals (api.execute ("get_group_devices", json (R"({"group": "Bus"})")).data.size(), 0, "no group devices");
            expect (api.execute ("ungroup", json (R"({"group": "Bus"})")).ok);
            expect (api.execute ("ungroup", json (R"({"group": "Drums"})")).ok);
            expectEquals (api.execute ("get_song_state").data["tracks"][0]["group"].toString(), juce::String());

            expect (api.execute ("load_plugin", json (R"({"track": 1, "plugin": "Compressor"})")).ok);
            auto sc = api.execute ("set_sidechain", json (R"({"track": 1, "device": "Compressor", "source_track": 0})"));
            expect (sc.ok || sc.error.contains ("no sidechain"), sc.error);   // built-in compressor may or may not accept one
            expect (! api.execute ("set_sidechain", json (R"({"track": 1, "device": "Nope", "source_track": 0})")).ok);
        }

        beginTest ("Export audio and view info");
        {
            api.execute ("new_song");
            expect (api.execute ("get_view").ok);
            expect (! api.execute ("export_audio").ok, "empty song refuses to export");
            api.execute ("create_track", json (R"({"kind": "midi", "name": "Keys"})"));
            expect (api.execute ("load_plugin", json (R"({"track": 0, "plugin": "Four Osc Synth"})")).ok);
            expect (api.execute ("create_midi_clip", json (R"({"track": 0, "start_beats": 0, "length_beats": 4})")).ok);
            expect (api.execute ("write_notes", json (R"({"track": 0, "clip": 0, "notes": [{"pitch": 60, "start": 0, "length": 2, "velocity": 100}]})")).ok);
            auto out = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("nova-test-export.wav");
            auto args = juce::JSON::parse ("{\"path\": \"" + out.getFullPathName().replace ("\\", "/") + "\", \"tail_seconds\": 0.5, \"wait\": true}");
            auto r = api.execute ("export_audio", args);
            expect (r.ok, r.error);
            if (r.ok)
            {
                expect (out.existsAsFile());
                expect ((double) r.data["seconds"] > 1.0, "rendered some audio length");
                expect ((double) r.data["peak_db"] > -90.0, "the synth made sound");
            }
            // Async flavour: returns at once, get_export_status reports the result; end_beats limits the range.
            auto started = api.execute ("export_audio", juce::JSON::parse ("{\"path\": \"" + out.getFullPathName().replace ("\\", "/") + "\", \"end_beats\": 2, \"tail_seconds\": 0}"));
            expect (started.ok, started.error);
            juce::var status;
            for (int i = 0; i < 400; ++i)
            {
                auto st = api.execute ("get_export_status");
                status = st.data;
                if (! st.ok || ! (bool) st.data["running"]) break;
                juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            }
            expect (! (bool) status["running"], "export finished");
            expect ((double) status["seconds"] > 0.5 && (double) status["seconds"] < 1.5, "end_beats = 2 beats at 120 bpm is about 1 s");
            // Cancelling a render leaves nothing running and the song usable.
            expect (api.execute ("export_audio", juce::JSON::parse ("{\"path\": \"" + out.getFullPathName().replace ("\\", "/") + "\", \"tail_seconds\": 0}")).ok);
            api.execute ("cancel_export");
            expect (! (bool) api.execute ("get_export_status").data["running"], "no export running after cancel");
            expect (! api.execute ("cancel_export").ok, "nothing left to cancel");
            expect (api.execute ("get_song_state").ok);
            out.deleteFile();
        }

        beginTest ("App notice");
        {
            api.getSession().startupNotice = "test notice";
            expectEquals (api.execute ("get_app_notice").data["notice"].toString(), juce::String ("test notice"));
            api.getSession().startupNotice = {};
        }

        beginTest ("Track volume aliases");
        {
            api.execute ("new_song");
            api.execute ("create_track", json (R"({"kind": "midi"})"));
            expect (api.execute ("set_track_volume", json (R"({"track": 0, "volume_db": -6})")).ok);
            expectWithinAbsoluteError ((double) api.execute ("get_song_state").data["tracks"][0]["volume_db"], -6.0, 0.01);
            expect (api.execute ("set_track_volume", json (R"({"track": 0, "db": -3})")).ok);
            expect (! api.execute ("set_track_volume", json (R"({"track": 0})")).ok);
        }

        beginTest ("MIDI inputs");
        {
            api.execute ("new_song");
            expect (api.execute ("list_midi_inputs").ok);
            expect (! api.execute ("set_midi_input", json (R"({"name": "No such keyboard", "enabled": true})")).ok);
            expect (! api.execute ("play_note", json (R"({"note": 60})")).ok, "no live track yet");
            api.execute ("create_track", json (R"({"kind": "midi"})"));
            api.getSession().setLiveMidiTrack (api.getSession().getTrack (0));
            expect (api.execute ("play_note", json (R"({"note": 60, "velocity": 90})")).ok);
            expect (api.execute ("play_note", json (R"({"note": 60, "velocity": 0})")).ok);
            api.getSession().setLiveMidiTrack (nullptr);
        }

        beginTest ("Clip grid (session view)");
        {
            api.execute ("new_song");
            api.execute ("create_track", json (R"({"kind": "midi", "name": "Lead"})"));
            api.execute ("create_track", json (R"({"kind": "audio", "name": "Vox"})"));
            auto cs = api.execute ("create_scene", json (R"({"name": "Intro"})"));
            expect (cs.ok, cs.error);
            auto made = api.execute ("create_slot_clip", json (R"({"track": 0, "scene": 2, "length_beats": 8, "name": "Riff"})"));
            expect (made.ok, made.error);
            expect (! api.execute ("create_slot_clip", json (R"({"track": 0, "scene": 2, "length_beats": 8})")).ok);   // occupied
            expect (! api.execute ("create_slot_clip", json (R"({"track": 1, "scene": 0, "length_beats": 4})")).ok);   // audio track

            auto notes = api.execute ("write_notes", json (R"({"track": 0, "scene": 2, "clip": 0, "notes": [{"pitch": 60, "start": 0, "length": 1}, {"pitch": 64, "start": 1, "length": 1}]})"));
            expect (notes.ok, notes.error);
            expectEquals (api.execute ("get_notes", json (R"({"track": 0, "scene": 2, "clip": 0})")).data.size(), 2);

            auto grid = api.execute ("get_scenes").data["scenes"];
            expectEquals (grid.size(), 3);
            expectEquals (grid[0]["name"].toString(), juce::String ("Intro"));
            expect (! (bool) grid[2]["slots"][0]["empty"]);
            expect ((bool) grid[0]["slots"][0]["empty"]);
            expectEquals (grid[2]["slots"][0]["name"].toString(), juce::String ("Riff"));

            expect (api.execute ("launch_clip", json (R"({"track": 0, "scene": 2})")).ok);
            expect (! api.execute ("launch_clip", json (R"({"track": 0, "scene": 0})")).ok);   // empty slot
            expect (api.execute ("launch_scene", json (R"({"scene": 2})")).ok);
            expect (api.execute ("stop_all_clips").ok);
            expect (api.execute ("delete_slot_clip", json (R"({"track": 0, "scene": 2})")).ok);
            expect ((bool) api.execute ("get_scenes").data["scenes"][2]["slots"][0]["empty"]);
            expect (api.execute ("delete_scene", json (R"({"scene": 0})")).ok);
        }

        beginTest ("Plugin scan commands");
        {
            expect (! api.execute ("scan_plugins", json (R"({"format": "NoSuchFormat"})")).ok);
            auto status = api.execute ("get_scan_status");
            expect (status.ok);
            expect (! (bool) status.data["running"]);
        }

        beginTest ("JSON bridge entry point");
        {
            auto out = juce::JSON::parse (api.executeJson (R"({"name": "set_tempo", "arguments": {"bpm": 92}})"));
            expect ((bool) out["ok"]);
            auto bad = juce::JSON::parse (api.executeJson ("not json"));
            expect (! (bool) bad["ok"]);
        }

        beginTest ("Control server (used by nova-mcp)");
        {
            ControlServer server (api, 47899);
            expect (server.isListening());

            juce::String listReply, callReply, errReply;
            std::atomic<bool> finished { false };

            std::thread client ([&]
            {
                auto ask = [] (const juce::String& request)
                {
                    juce::StreamingSocket s;
                    juce::String out;
                    if (s.connect ("127.0.0.1", 47899, 3000))
                    {
                        auto line = request + "\n";
                        s.write (line.toRawUTF8(), (int) line.getNumBytesAsUTF8());
                        juce::MemoryBlock b;
                        char c = 0;
                        while (s.waitUntilReady (true, 5000) == 1 && s.read (&c, 1, false) == 1 && c != '\n')
                            b.append (&c, 1);
                        out = b.toString();
                    }
                    return out;
                };

                listReply = ask (R"({"method":"tools/list"})");
                callReply = ask (R"({"method":"tools/call","name":"set_tempo","arguments":{"bpm":101}})");
                errReply  = ask (R"({"method":"tools/call","name":"nope","arguments":{}})");
                finished = true;
            });

            for (int i = 0; i < 300 && ! finished; ++i)
                juce::MessageManager::getInstance()->runDispatchLoopUntil (50);

            client.join();

            auto list = juce::JSON::parse (listReply);
            expect (list["tools"].size() >= 30);
            auto call = juce::JSON::parse (callReply);
            expect ((bool) call["ok"]);
            expectWithinAbsoluteError ((double) api.execute ("get_song_state").data["tempo_bpm"], 101.0, 0.01);
            expect (! (bool) juce::JSON::parse (errReply)["ok"]);
        }

        beginTest ("Export guards transport and loop queries while rendering");
        {
            api.execute ("new_song");
            api.execute ("create_track", json (R"({"kind": "midi", "name": "Synth"})"));
            expect (api.execute ("load_plugin", json (R"({"track": 0, "plugin": "Four Osc Synth"})")).ok);
            expect (api.execute ("create_midi_clip", json (R"({"track": 0, "start_beats": 0, "length_beats": 8})")).ok);
            expect (api.execute ("write_notes", json (R"({"track": 0, "clip": 0, "notes": [{"pitch": 60, "start": 0, "length": 4}]})")).ok);
            expect (api.execute ("set_loop", json (R"({"start_beats": 2, "length_beats": 4, "enabled": true})")).ok);

            auto out = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("nova-test-loop-guard.wav");
            auto started = api.execute ("export_audio", juce::JSON::parse ("{\"path\": \"" + out.getFullPathName().replace ("\\", "/") + "\", \"end_beats\": 4, \"tail_seconds\": 0}"));
            expect (started.ok, started.error);

            // While rendering, get_song_state and getLoopRange must safely return cached values, and transport mutations fail cleanly.
            auto stDuring = api.execute ("get_song_state");
            expect (stDuring.ok, stDuring.error);
            expectWithinAbsoluteError ((double) stDuring.data["loop"]["start_beats"], 2.0, 0.05);
            expectWithinAbsoluteError ((double) stDuring.data["loop"]["end_beats"], 6.0, 0.05);
            expect ((bool) stDuring.data["loop"]["enabled"]);
            if (session.renderInProgress.load())
            {
                expect (! api.execute ("play").ok, "play refused while rendering");
                expect (! api.execute ("set_loop", json (R"({"start_beats": 0, "length_beats": 4})")).ok, "set_loop refused while rendering");
            }

            for (int i = 0; i < 400; ++i)
            {
                auto st = api.execute ("get_export_status");
                if (! st.ok || ! (bool) st.data["running"]) break;
                juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            }
            expect (! session.renderInProgress.load(), "render flag cleared after finish");
            expect (api.execute ("set_loop", json (R"({"start_beats": 0, "length_beats": 4, "enabled": false})")).ok);
            out.deleteFile();
        }

        beginTest ("External plugin pre-flight probe aborts hangs and crashes");
        {
           #if ! JUCE_WINDOWS
            auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("nova-probe-test");
            dir.createDirectory();
            auto makeScript = [&] (const char* name, const char* body)
            {
                auto f = dir.getChildFile (name);
                f.replaceWithText (body, false, false, "\n");
                f.setExecutePermission (true);
                return f;
            };

            auto hangScript = makeScript ("hang.sh", "#!/bin/sh\nsleep 5\nexit 0\n");
            auto failScript = makeScript ("fail.sh", "#!/bin/sh\necho 'simulated init error' >&2\nexit 1\n");
            auto okScript   = makeScript ("ok.sh",   "#!/bin/sh\nexit 0\n");

            juce::PluginDescription desc;
            desc.name = "Test Hang Synth";
            desc.pluginFormatName = "AudioUnit";
            desc.fileOrIdentifier = "AudioUnit:Synths/aumu,Test,Nova";

            auto prevEnv = juce::SystemStats::getEnvironmentVariable ("NOVA_SCAN_HELPER", {});
            auto& catalog = api.getCatalog();

            setenv ("NOVA_SCAN_HELPER", hangScript.getFullPathName().toRawUTF8(), 1);
            catalog.clearProbeCache();
            auto hangRes = catalog.probeExternalPlugin (desc, 1);
            expect (hangRes.failed(), "hanging plugin must be aborted");
            expect (hangRes.getErrorMessage().containsIgnoreCase ("timed out"), hangRes.getErrorMessage());

            setenv ("NOVA_SCAN_HELPER", failScript.getFullPathName().toRawUTF8(), 1);
            catalog.clearProbeCache();
            auto failRes = catalog.probeExternalPlugin (desc, 2);
            expect (failRes.failed(), "failing plugin must be rejected");

            setenv ("NOVA_SCAN_HELPER", okScript.getFullPathName().toRawUTF8(), 1);
            catalog.clearProbeCache();
            auto okRes = catalog.probeExternalPlugin (desc, 2);
            expect (okRes.wasOk(), okRes.getErrorMessage());

            if (prevEnv.isNotEmpty()) setenv ("NOVA_SCAN_HELPER", prevEnv.toRawUTF8(), 1);
            else unsetenv ("NOVA_SCAN_HELPER");
            dir.deleteRecursively();
           #endif
        }

        beginTest ("Spitfire empty jucePluginState detection");
        {
            juce::MemoryBlock empty;
            expect (Session::hasEmptyJucePluginState (empty));

            const char* emptyPlist = "<?xml version=\"1.0\"?><plist><dict><key>jucePluginState</key><data></data></dict></plist>";
            juce::MemoryBlock emptyMb (emptyPlist, std::strlen (emptyPlist));
            expect (Session::hasEmptyJucePluginState (emptyMb));

            const char* selfClosing = "<?xml version=\"1.0\"?><plist><dict><key>jucePluginState</key><data/></dict></plist>";
            juce::MemoryBlock selfMb (selfClosing, std::strlen (selfClosing));
            expect (Session::hasEmptyJucePluginState (selfMb));

            const char* validPlist = "<?xml version=\"1.0\"?><plist><dict><key>jucePluginState</key><data>AQIDBA==</data></dict></plist>";
            juce::MemoryBlock validMb (validPlist, std::strlen (validPlist));
            expect (! Session::hasEmptyJucePluginState (validMb));
        }

        beginTest ("Command-line and Finder open-song path parsing");
        {
            auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("nova open test");
            dir.createDirectory();
            auto song = dir.getChildFile ("My Test Song.novasong");
            song.replaceWithText ("<EDIT/>");

            expectEquals (Session::extractSongFileFromCommandLine (song.getFullPathName()).getFullPathName(), song.getFullPathName());
            expectEquals (Session::extractSongFileFromCommandLine ("-psn_0_12345 \"" + song.getFullPathName() + "\"").getFullPathName(), song.getFullPathName());
            auto fileUrl = "file://" + song.getFullPathName().replace (" ", "%20");
            expectEquals (Session::extractSongFileFromCommandLine (fileUrl).getFullPathName(), song.getFullPathName());
            expect (! Session::extractSongFileFromCommandLine ("--demo").existsAsFile());

            dir.deleteRecursively();
        }

        beginTest ("AIFC compressed audio decoding");
        {
            // Synthesize a valid FORM/AIFC ulaw mono 44100 Hz file (256 samples) and verify Tracktion decodes it.
            auto aifc = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("nova-test-ulaw.aifc");
            {
                juce::MemoryOutputStream out;
                auto writeBE32 = [&] (juce::uint32 v) { out.writeIntBigEndian ((int) v); };
                auto writeBE16 = [&] (juce::uint16 v) { out.writeShortBigEndian ((short) v); };
                auto write4CC  = [&] (const char s[4]) { out.write (s, 4); };

                const juce::uint32 numSamples = 256;
                const juce::uint32 commSize = 24;   // 18 + 4 (ulaw) + 2 (pascal string "\x00\x00")
                const juce::uint32 ssndSize = 8 + numSamples;
                const juce::uint32 formSize = 4 + (8 + commSize) + (8 + ssndSize);

                write4CC ("FORM"); writeBE32 (formSize); write4CC ("AIFC");
                write4CC ("COMM"); writeBE32 (commSize);
                writeBE16 (1);                      // channels
                writeBE32 (numSamples);             // sample frames
                writeBE16 (16);                     // sample size
                // 44100.0 as 80-bit IEEE 754 extended: 0x40 0x0E 0xAC 0x44 0x00 0x00 0x00 0x00 0x00 0x00
                const unsigned char sr44100[10] = { 0x40, 0x0E, 0xAC, 0x44, 0, 0, 0, 0, 0, 0 };
                out.write (sr44100, 10);
                write4CC ("ulaw");
                writeBE16 (0);                      // empty pascal compression name (padded)

                write4CC ("SSND"); writeBE32 (ssndSize);
                writeBE32 (0); writeBE32 (0);       // offset, blockSize
                for (juce::uint32 i = 0; i < numSamples; ++i)
                    out.writeByte ((char) (i % 2 == 0 ? 0x20 : 0xa0)); // non-zero alternating ulaw samples

                aifc.replaceWithData (out.getData(), out.getDataSize());
            }

            te::AudioFile af (*engine, aifc);
            auto info = af.getInfo();
            expect (info.sampleRate > 44000.0 && info.sampleRate < 44200.0, "AIFC sample rate decoded");
            expectEquals (info.numChannels, 1);
            expect (info.lengthInSamples == 256, "AIFC length decoded");

            juce::AudioFormat* fmt = nullptr;
            std::unique_ptr<juce::AudioFormatReader> reader (te::AudioFileUtils::createReaderFindingFormat (*engine, aifc, fmt));
            expect (reader != nullptr, "AIFC reader created");
            if (reader != nullptr)
            {
                juce::AudioBuffer<float> buf (1, 256);
                reader->read (&buf, 0, 256, 0, true, false);
                expect (buf.getMagnitude (0, 256) > 0.05f, "AIFC decoded non-zero audio");
            }

            aifc.deleteFile();
        }

        beginTest ("Audio clips, warping and sample browser commands");
        {
            api.execute ("new_song");
            api.execute ("create_track", json (R"({"kind": "midi", "name": "Keys"})"));
            api.execute ("create_track", json (R"({"kind": "audio", "name": "Loops"})"));

            // Create a temporary WAV sample to import and list.
            auto sampleDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("nova-samples-test");
            sampleDir.createDirectory();
            auto wavFile = sampleDir.getChildFile ("KickLoop.wav");
            {
                juce::WavAudioFormat wav;
                if (std::unique_ptr<juce::OutputStream> out = wavFile.createOutputStream())
                {
                    auto opts = juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16);
                    if (auto writer = wav.createWriterFor (out, opts))
                    {
                        juce::AudioBuffer<float> buf (1, 44100);
                        for (int i = 0; i < 44100; ++i)
                            buf.setSample (0, i, 0.5f * std::sin (2.0f * juce::MathConstants<float>::pi * 220.0f * (float) i / 44100.0f));
                        writer->writeFromAudioSampleBuffer (buf, 0, 44100);
                    }
                }
            }

            // list_samples finds our WAV file and supports query filtering.
            auto listed = api.execute ("list_samples", juce::JSON::parse ("{\"folder\": \"" + sampleDir.getFullPathName().replace ("\\", "/") + "\", \"query\": \"Kick\"}"));
            expect (listed.ok, listed.error);
            expectEquals ((int) listed.data["total"], 1);
            expectEquals (listed.data["samples"][0]["name"].toString(), juce::String ("KickLoop"));

            // Refuses audio clip on a MIDI track.
            auto badTrack = api.execute ("import_audio_clip", juce::JSON::parse ("{\"track\": 0, \"path\": \"" + wavFile.getFullPathName().replace ("\\", "/") + "\", \"start_beats\": 0}"));
            expect (! badTrack.ok, "audio clip refused on MIDI track");

            // Imports onto audio track with warp + pitch + gain.
            auto imp = api.execute ("import_audio_clip", juce::JSON::parse (
                "{\"track\": 1, \"path\": \"" + wavFile.getFullPathName().replace ("\\", "/") + "\", \"start_beats\": 4, \"length_beats\": 4, \"warp\": true, \"pitch_semitones\": 3, \"gain_db\": -3}"));
            expect (imp.ok, imp.error);
            expectEquals (imp.data["type"].toString(), juce::String ("audio"));
            expect ((bool) imp.data["warp"]);
            expectWithinAbsoluteError ((double) imp.data["pitch_semitones"], 3.0, 0.01);
            expectWithinAbsoluteError ((double) imp.data["gain_db"], -3.0, 0.1);

            // set_audio_clip updates gain, pitch, speed_ratio, fades, loop.
            auto mod = api.execute ("set_audio_clip", json (R"({"track": 1, "clip": 0, "gain_db": -6, "pitch_semitones": -2, "speed_ratio": 1.25, "fade_in_beats": 0.5, "fade_out_beats": 0.5, "loop": true})"));
            expect (mod.ok, mod.error);
            expectWithinAbsoluteError ((double) mod.data["gain_db"], -6.0, 0.1);
            expectWithinAbsoluteError ((double) mod.data["pitch_semitones"], -2.0, 0.01);
            expectWithinAbsoluteError ((double) mod.data["speed_ratio"], 1.25, 0.01);
            expectWithinAbsoluteError ((double) mod.data["fade_in_beats"], 0.5, 0.05);
            expect ((bool) mod.data["looping"]);

            // Undo reverses set_audio_clip cleanly.
            expect (api.execute ("undo").ok);
            auto st = api.execute ("get_song_state");
            expectWithinAbsoluteError ((double) st.data["tracks"][1]["clips"][0]["pitch_semitones"], 3.0, 0.01);

            sampleDir.deleteRecursively();
        }

        beginTest ("Automation lanes: read, write, clear and undo");
        {
            api.execute ("new_song");
            api.execute ("create_track", json (R"({"kind": "midi", "name": "Lead"})"));
            expect (api.execute ("load_plugin", json (R"({"track": 0, "plugin": "Filter"})")).ok);

            // Track volume automation
            auto empty = api.execute ("get_automation", json (R"({"track": 0, "parameter": "volume"})"));
            expect (empty.ok, empty.error);
            expectEquals ((int) empty.data["point_count"], 0);

            auto setVol = api.execute ("set_automation_points", json (R"({
                "track": 0, "parameter": "volume",
                "points": [{"beat": 0, "value": 0.2}, {"beat": 4, "value": 0.8}, {"beat": 8, "value": 0.5}]
            })"));
            expect (setVol.ok, setVol.error);
            expectEquals ((int) setVol.data["point_count"], 3);
            expectWithinAbsoluteError ((double) setVol.data["points"][1]["beat"], 4.0, 0.02);
            expectWithinAbsoluteError ((double) setVol.data["points"][1]["value"], 0.8, 0.02);

            // Range clear removes the middle point at beat 4
            auto clrRange = api.execute ("clear_automation", json (R"({"track": 0, "parameter": "volume", "start_beats": 3, "end_beats": 5})"));
            expect (clrRange.ok, clrRange.error);
            expectEquals ((int) clrRange.data["point_count"], 2);

            // Undo brings the middle point back
            expect (api.execute ("undo").ok);
            expectEquals ((int) api.execute ("get_automation", json (R"({"track": 0, "parameter": "volume"})")).data["point_count"], 3);

            // Clear all
            expect (api.execute ("clear_automation", json (R"({"track": 0, "parameter": "volume"})")).ok);
            expectEquals ((int) api.execute ("get_automation", json (R"({"track": 0, "parameter": "volume"})")).data["point_count"], 0);

            // Device parameter automation (Filter frequency, index 0)
            auto setDev = api.execute ("set_automation_points", json (R"({
                "track": 0, "device": 0, "parameter": "0",
                "points": [{"beat": 0, "value": 0.1}, {"beat": 8, "value": 0.9}]
            })"));
            expect (setDev.ok, setDev.error);
            expectEquals ((int) setDev.data["point_count"], 2);
            expectWithinAbsoluteError ((double) setDev.data["points"][0]["value"], 0.1, 0.02);
            expectWithinAbsoluteError ((double) setDev.data["points"][1]["value"], 0.9, 0.02);
        }

        beginTest ("Favorite plugins and audio effects");
        {
            // Clear any pre-existing favorites for deterministic assertions.
            for (auto& id : api.getCatalog().getFavoriteIds())
                api.getCatalog().setFavorite (id, false);

            expectEquals ((int) api.execute ("list_favorites").data["total"], 0);
            expect (! api.execute ("set_favorite_plugin", json (R"({"plugin": "NoSuchPluginXYZ", "favorite": true})")).ok);

            // Favorite one instrument and one audio effect.
            auto favSynth = api.execute ("set_favorite_plugin", json (R"({"plugin": "Four Osc Synth", "favorite": true})"));
            expect (favSynth.ok, favSynth.error);
            expect ((bool) favSynth.data["favorite"]);

            auto favFx = api.execute ("set_favorite_plugin", json (R"({"plugin": "Reverb", "favorite": true})"));
            expect (favFx.ok, favFx.error);
            expect ((bool) favFx.data["favorite"]);

            expectEquals ((int) api.execute ("list_favorites").data["total"], 2);
            expectEquals ((int) api.execute ("list_favorites", json (R"({"kind": "instrument"})")).data["total"], 1);
            expectEquals ((int) api.execute ("list_favorites", json (R"({"kind": "effect"})")).data["total"], 1);
            expectEquals ((int) api.execute ("list_plugins", json (R"({"favorites_only": true})")).data["total"], 2);

            // Unfavorite Reverb and verify.
            expect (api.execute ("set_favorite_plugin", json (R"({"plugin": "Reverb", "favorite": false})")).ok);
            expectEquals ((int) api.execute ("list_favorites").data["total"], 1);

            // Clean up
            api.execute ("set_favorite_plugin", json (R"({"plugin": "Four Osc Synth", "favorite": false})"));
            expectEquals ((int) api.execute ("list_favorites").data["total"], 0);

            // Favorite brands
            for (auto& b : api.getCatalog().getFavoriteBrands())
                api.getCatalog().setFavoriteBrand (b, false);
            expect (api.execute ("set_favorite_brand", json (R"({"brand": "Arturia", "favorite": true})")).ok);
            expect (api.execute ("set_favorite_brand", json (R"({"brand": "FabFilter", "favorite": true})")).ok);
            expectEquals (api.execute ("list_favorites").data["brands"].size(), 2);
            expect (api.execute ("set_favorite_brand", json (R"({"brand": "Arturia", "favorite": false})")).ok);
            expectEquals (api.execute ("list_favorites").data["brands"].size(), 1);
            api.execute ("set_favorite_brand", json (R"({"brand": "FabFilter", "favorite": false})"));
        }

        beginTest ("Resize clip (right and left edges) and undo");
        {
            api.execute ("new_song");
            api.execute ("create_track", json (R"({"kind": "midi", "name": "Synth"})"));
            expect (api.execute ("create_midi_clip", json (R"({"track": 0, "start_beats": 4, "length_beats": 4})")).ok);

            // Stretch right edge from 4 beats to 8 beats
            auto r1 = api.execute ("resize_clip", json (R"({"track": 0, "clip": 0, "length_beats": 8})"));
            expect (r1.ok, r1.error);
            expectWithinAbsoluteError ((double) r1.data["start_beats"], 4.0, 0.01);
            expectWithinAbsoluteError ((double) r1.data["length_beats"], 8.0, 0.01);

            // Stretch left edge back to beat 2 (length becomes 10)
            auto r2 = api.execute ("resize_clip", json (R"({"track": 0, "clip": 0, "start_beats": 2, "length_beats": 10})"));
            expect (r2.ok, r2.error);
            expectWithinAbsoluteError ((double) r2.data["start_beats"], 2.0, 0.01);
            expectWithinAbsoluteError ((double) r2.data["length_beats"], 10.0, 0.01);

            // Undo reverses the left-edge stretch in one step
            expect (api.execute ("undo").ok);
            auto st = api.execute ("get_song_state");
            expectWithinAbsoluteError ((double) st.data["tracks"][0]["clips"][0]["start_beats"], 4.0, 0.01);
            expectWithinAbsoluteError ((double) st.data["tracks"][0]["clips"][0]["length_beats"], 8.0, 0.01);
        }

        beginTest ("Close device window command");
        {
            api.execute ("new_song");
            api.execute ("create_track", json (R"({"kind": "midi", "name": "Synth"})"));
            expect (api.execute ("load_plugin", json (R"({"track": 0, "plugin": "Four Osc Synth"})")).ok);
            expect (api.execute ("close_device_window", json (R"({"track": 0, "device": 0})")).ok);
            expect (! api.execute ("close_device_window", json (R"({"track": 0, "device": 9})")).ok);
            expect (! (bool) api.execute ("get_devices", json (R"({"track": 0})")).data[0]["window_open"]);
        }
    }
};

static CommandApiTests commandApiTests;

} // namespace nova::tests
