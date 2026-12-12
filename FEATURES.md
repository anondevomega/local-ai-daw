# Nova feature list

Baseline: `main` at `7f2085b` (2026-12-12). Both versions of Nova start from this list. When you
add, change or remove something, edit this file and tag the line, for example
`[added]`, `[changed]`, `[removed]`, `[fixed]`, so the two versions can be compared line by line.

Merge note (2026-12-12): this tree is the Gemini version of Nova with Claude's fixes ported on top: export cancel and shutdown join (`cancel_export`), `get_app_notice`, control-port fallback 47800-47809 with port file and `nova-mcp` handshake, audio-device timeout logic (only a watchdog timeout counts), 120 s freeze watchdog, control-port retry, and the AIFC format registration fix. Identity is Nova / com.nova.daw / port 47800 with the orange dot-sphere icon.

Status: ✅ works · 🟡 partial or buggy · ⛔ disabled · 📝 planned

## Transport and song
- ✅ Play, stop (twice returns to start), record, loop on/off and range, metronome, position display
- ✅ Tempo and time signature; double-click to type, drag to change BPM
- ✅ Space toggles play/stop no matter which button or drop-down was clicked last
- ✅ New, open, save, save as (`.novasong`); automatically reopens the most recent project on launch; refuse new/open while an export renders `[changed]`
- ✅ Opening a song from Finder / `open -a`: queues early macOS file-open events until startup finishes and resolves relative/URL paths `[fixed]`
- ✅ Undo and redo for every song change (one step per command)
- ✅ `--demo` starts with an example song built via the Command API

## Tracks and mixing
- ✅ MIDI and audio tracks: create, delete, rename, mute, solo
- ✅ Volume and pan, draggable in track headers
- ✅ Return tracks and sends; sidechain routing
- ✅ Groups (nested), group device chains, ungroup
- ✅ Master track: device chain and volume
- ✅ Automation lanes & envelope editing: toggle with `A` or ruler button, select track Volume/Pan or any device parameter, click/drag/right-click breakpoints (`get_automation`, `set_automation_points`, `clear_automation`) `[added]`
- 📝 Dedicated mixer view

## Arrangement view
- ✅ Ruler, beat grid, playhead; click in a lane sets play position; drag on the ruler to highlight & set loop region `[changed]`
- ✅ Zoom (Cmd+=/Cmd+-, Cmd+scroll, pinch), Z zoom to fit selection, Shift+Z fit whole song
- ✅ Fit all tracks on screen, interactive overview strip (grab to pan left/right, drag down/up to zoom in/out, drag edges to resize, double-click to fit whole song), Alt+pinch/scroll for track heights `[changed]`
- ✅ MIDI clips with note previews: click-and-drag to highlight a range then press `L` to turn it into a looped MIDI clip (or `Cmd+L` to set loop); drag left/right clip edges to resize (`resize_clip`); double-click a MIDI lane; `+ MIDI` / `+ Audio` header buttons & right-click anywhere to insert tracks; move (Alt for 1/16 steps), delete, duplicate (Cmd+D), split at playhead (Cmd+E), select all (Cmd+A), loop selection (Cmd+L) `[changed]`
- ✅ Arrangement full screen (Cmd+Shift+A, Esc to leave), window full screen (Ctrl+Cmd+F)
- ✅ Audio clips, waveform previews, fade shading, warping (SoundTouch), pitch shift & gain (`import_audio_clip`, `set_audio_clip`), drag-and-drop from the browser's Samples tab (`list_samples`) `[added]`

## Session view (clip grid)
- ⛔ UI switched off for now; needs a full rework (Tab shortcut disabled)
- ✅ Commands still work: scenes, slot clips, launch/stop clip, launch scene, stop all

## Piano roll
- ✅ Opens for the selected MIDI clip; draw, move, resize, delete, arrow-key nudge
- ✅ Draw mode toggle (B), Cmd+A select all, Cmd+D duplicate, grid 1/4 to 1/32, zoom
- ✅ Click keys to audition; notes sound through the live track path; piano keys, pitch rows, and active playback notes highlight in blue as you play `[changed]`
- ✅ Piano roll / devices full screen shortcut (`Cmd+Shift+F`; removed redundant full-screen button from panel header) `[changed]`

## Plugins and devices
- ✅ VST3 and Audio Unit scanning, each plugin tested in a separate `nova-scan` process
- ✅ Browser grouped by type and brand, searchable, sections start folded; includes **Favorites** section for plugins, audio effects, and brands (star toggle + `Favorites` header button, persisted via `set_favorite_plugin` / `set_favorite_brand` / `list_favorites`) and **Samples** tab with folder picker; double-click or drag plugins or samples to load `[changed]`
- ✅ Per-track device chain: load, remove, reorder, enable/bypass, parameters, presets,
  save/load device presets, open/close plugin editor windows (`Open editor` / `Close editor` toggle) `[changed]`
- ✅ Built-in synth, sampler and effects (Tracktion's)
- ✅ Plugin state saved on save; retries direct message-thread capture without suspending processing and preserves valid state if an AU (e.g. Spitfire) returns an empty `jucePluginState` `[fixed]`
- ✅ External plugin loads run an out-of-process `nova-scan --probe` pre-flight check with timeout so hanging plugins (e.g. Arturia Piano V2) abort cleanly instead of freezing Nova `[fixed]`

## MIDI and audio I/O
- ✅ Audio and MIDI device settings; audio device opened under a startup watchdog (fixed sticky `nova.audioHangs` lock that could keep audio off across launches) `[fixed]`
- ✅ MIDI keyboard: MIDI menu, hot-plug, plays/records into the armed or selected track
- ✅ Computer MIDI keyboard (M toggles, Z/X octave)
- ✅ AIFC (compressed AIFF) files decode via CoreAudio `kAifc` + cross-platform fallback (`ima4`, `ulaw`, `alaw`, `fl64`, `in24`, `in32`) `[fixed]`

## Export
- ✅ Export to WAV in the background (plugins and master chain), end point, solo and track lists,
  progress and peak/RMS via `get_export_status`
- ✅ Guarded transport and loop-range reads while detached during export (cached transport snapshot prevents `getLoopRange` SIGSEGV) `[fixed]`
- 📝 Stems

## Looks
- ✅ Original dark UI with translucent, glassy panels and soft buttons; macOS system font
- ✅ Backdrop scenes (Aurora, Synthwave, Midnight) or your own image; dimming and see-through sliders;
  six accent colours; saved between runs

## AI control
- ✅ Command API with 86 commands and JSON Schemas (list below); UI uses the same commands `[changed]`
- ✅ Control server on 127.0.0.1:47800 while the app runs
- ✅ `nova-mcp` stdio MCP server in the app bundle for Claude Desktop / Cowork
- ✅ `get_view` reports what the window shows to an agent
- 📝 In-app agent panel for local models (Ollama, LM Studio)

### Commands (86)
Song and transport: get_song_state, new_song, save_song, open_song, set_tempo, set_time_signature,
play, stop, record, set_position, set_loop, set_metronome, undo, redo, get_view,
export_audio, get_export_status

Tracks and clips: create_track, delete_track, rename_track, set_track_volume, set_track_pan,
set_track_mute, set_track_solo, create_midi_clip, write_notes, get_notes, edit_notes,
delete_notes, move_clip, resize_clip, duplicate_clip, split_clip, delete_clip,
import_audio_clip, set_audio_clip, list_samples `[added]`

Automation: get_automation, set_automation_points, clear_automation `[added]`

Clip grid: get_scenes, create_scene, delete_scene, create_slot_clip, delete_slot_clip,
launch_clip, stop_clip, launch_scene, stop_all_clips

Mixing: create_return, set_send, get_sends, create_group, set_group, ungroup,
get_group_devices, load_group_device, remove_group_device, get_master_devices,
load_master_device, remove_master_device, set_master_volume, set_sidechain

Plugins, devices, MIDI: scan_plugins, get_scan_status, cancel_scan, list_plugins, load_plugin,
get_devices, remove_device, move_device, set_device_enabled, get_parameters, set_parameter,
list_presets, set_preset, save_device_preset, load_device_preset, open_device_window, close_device_window,
list_midi_inputs, set_midi_input, play_note, set_favorite_plugin, set_favorite_brand, list_favorites `[added]`
