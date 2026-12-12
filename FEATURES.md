# Nova feature list

Baseline: `main` at `f0538fd` (2026-12-12). Both versions of Nova start from this list. When you
add, change or remove something, edit this file and tag the line, for example
`[added]`, `[changed]`, `[removed]`, `[fixed]`, so the two versions can be compared line by line.

Status: ✅ works · 🟡 partial or buggy · ⛔ disabled · 📝 planned

## Transport and song
- ✅ Play, stop (twice returns to start), record, loop on/off and range, metronome, position display
- ✅ Tempo and time signature; double-click to type, drag to change BPM
- ✅ Space toggles play/stop no matter which button or drop-down was clicked last
- ✅ New, open, save, save as (`.novasong`); refuse new/open while an export renders
- 🟡 Opening a song from Finder / `open -a`: sometimes opens Untitled instead
- ✅ Undo and redo for every song change (one step per command)
- ✅ `--demo` starts with an example song built via the Command API

## Tracks and mixing
- ✅ MIDI and audio tracks: create, delete, rename, mute, solo
- ✅ Volume and pan, draggable in track headers
- ✅ Return tracks and sends; sidechain routing
- ✅ Groups (nested), group device chains, ungroup
- ✅ Master track: device chain and volume
- 📝 Dedicated mixer view, automation lanes

## Arrangement view
- ✅ Ruler, beat grid, playhead; click in a lane sets the play position
- ✅ Zoom (Cmd+=/Cmd+-, Cmd+scroll, pinch), Z zoom to fit selection, Shift+Z fit whole song
- ✅ Fit all tracks on screen, overview strip, Alt+pinch/scroll for track heights
- ✅ MIDI clips with note previews: create (double-click a MIDI lane), move (Alt for 1/16 steps),
  delete, duplicate (Cmd+D), split at playhead (Cmd+E), select all (Cmd+A), loop selection (Cmd+L)
- ✅ Arrangement full screen (Cmd+Shift+A, Esc to leave), window full screen (Ctrl+Cmd+F)
- 📝 Audio clips and warping

## Session view (clip grid)
- ⛔ UI switched off for now; needs a full rework (Tab shortcut disabled)
- ✅ Commands still work: scenes, slot clips, launch/stop clip, launch scene, stop all

## Piano roll
- ✅ Opens for the selected MIDI clip; draw, move, resize, delete, arrow-key nudge
- ✅ Draw mode toggle (B), Cmd+A select all, Cmd+D duplicate, grid 1/4 to 1/32, zoom
- ✅ Click keys to audition; notes sound through the live track path
- ✅ Piano roll / devices full screen (Cmd+Shift+F)

## Plugins and devices
- ✅ VST3 and Audio Unit scanning, each plugin tested in a separate `nova-scan` process
- ✅ Browser grouped by type and brand, searchable, sections start folded; double-click or drag to load
- ✅ Favorite plugins (star in the browser, Favorites section on top)
- ✅ Per-track device chain: load, remove, reorder, enable/bypass, parameters, presets,
  save/load device presets, open plugin editor windows
- ✅ Built-in synth, sampler and effects (Tracktion's)
- 🟡 Plugin state saved on save; Spitfire plugins still save empty `jucePluginState`
- 🟡 Some plugins hang on load (seen with Arturia Piano V2)

## MIDI and audio I/O
- ✅ Audio and MIDI device settings; audio device opened under a startup watchdog
- ✅ Restarts itself if the main thread freezes for two minutes; `get_app_notice` says why
- ✅ MIDI keyboard: MIDI menu, hot-plug, plays/records into the armed or selected track
- ✅ Computer MIDI keyboard (M toggles, Z/X octave)
- 🟡 AIFC (compressed AIFF) files fail to decode

## Export
- ✅ Export to WAV in the background (plugins and master chain), end point, solo and track lists,
  progress and peak/RMS via `get_export_status`, `cancel_export`; a running export is cancelled on quit
- 🟡 Can crash (SIGSEGV in `getLoopRange`) while the transport is detached during export
- 📝 Stems

## Looks
- ✅ Original dark UI with translucent, glassy panels and soft buttons; macOS system font
- ✅ Backdrop scenes (Aurora, Synthwave, Midnight) or your own image; dimming and see-through sliders;
  six accent colours; saved between runs

## AI control
- ✅ Command API with 78 commands and JSON Schemas (list below); UI uses the same commands
- ✅ Control server on 127.0.0.1:47800 while the app runs (falls back to 47801-47809, writes a port file)
- ✅ `nova-mcp` stdio MCP server in the app bundle for Claude Desktop / Cowork; finds the app by port file or handshake
- ✅ `get_view` reports what the window shows to an agent
- 📝 In-app agent panel for local models (Ollama, LM Studio)

### Commands (78)
Song and transport: get_song_state, new_song, save_song, open_song, set_tempo, set_time_signature,
play, stop, record, set_position, set_loop, set_metronome, undo, redo, get_view,
export_audio, get_export_status, cancel_export, get_app_notice

Tracks and clips: create_track, delete_track, rename_track, set_track_volume, set_track_pan,
set_track_mute, set_track_solo, create_midi_clip, write_notes, get_notes, edit_notes,
delete_notes, move_clip, duplicate_clip, split_clip, delete_clip

Clip grid: get_scenes, create_scene, delete_scene, create_slot_clip, delete_slot_clip,
launch_clip, stop_clip, launch_scene, stop_all_clips

Mixing: create_return, set_send, get_sends, create_group, set_group, ungroup,
get_group_devices, load_group_device, remove_group_device, get_master_devices,
load_master_device, remove_master_device, set_master_volume, set_sidechain

Plugins, devices, MIDI: scan_plugins, get_scan_status, cancel_scan, list_plugins, load_plugin,
get_devices, remove_device, move_device, set_device_enabled, get_parameters, set_parameter,
list_presets, set_preset, set_favorite_plugin, save_device_preset, load_device_preset, open_device_window,
list_midi_inputs, set_midi_input, play_note
