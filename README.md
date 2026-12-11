# Nova

A local macOS DAW with an Ableton-style workflow, built to host your VST3 and Audio Unit
plugins and to be driven end to end by an AI agent: Claude Desktop, Claude Cowork, or a
local model through Ollama or LM Studio.

![Piano roll](docs/phase2-pianoroll.png)
![Synthwave backdrop](docs/phase2-synthwave.png)
![Aurora backdrop](docs/phase2-aurora.png)

## Status

Phase 2 of 5 in progress (plugins and looks done, piano roll next). See the [architecture plan and roadmap](docs/ARCHITECTURE.md).

Works now:
- Transport: play, stop (twice to return to start), record, loop, metronome, position display
- Tempo and time signature (double-click the values to type)
- MIDI and audio tracks with mute, solo, volume readout, rename, delete
- Arrangement timeline: ruler, beat grid, playhead, zoom, MIDI clips with note previews
- Create clips (double-click a MIDI lane), drag to move (Alt for 1/16 steps), delete
- Undo and redo for everything, save and open songs (`.novasong`)
- Audio and MIDI device settings
- **Plugins:** scan your VST3 and Audio Units (each is tested in a separate process, so a bad
  plugin can't crash the app), search them in the browser, double-click or drag to load onto a
  track, open their own editor windows. Built-in synth, sampler and effects included.
- **Piano roll:** click a MIDI clip to open its notes. Click to draw, drag to move, drag the right
  edge to resize, Delete to remove, arrows to nudge, Cmd+D duplicate, Cmd+A select all, click the
  keys to hear a pitch. Grid 1/4 to 1/32. Everything is undoable.
- **Device chain** panel per track; your MIDI keyboard plays the selected MIDI track.
- **Appearance** (Options menu): backdrop scenes (Aurora, Synthwave, Midnight) or **your own
  image**, adjustable dimming and panel see-through, six accent colours. Saved between runs.
- A **command API** of 38 tools (`get_song_state`, `create_track`, `create_midi_clip`,
  `write_notes`, `set_tempo`, ...). The UI and, from phase 3, AI agents go through it.

Next: plugin scanning and the device chain (phase 2), then the MCP server and local agent
panel (phase 3).

## Build on a Mac

Needs macOS 12+, Xcode (or its command line tools) and CMake 3.22+ (`brew install cmake`).

```bash
git clone https://github.com/anondevomega/local-ai-daw.git
cd local-ai-daw
./scripts/build-mac.sh
open build/Nova_artefacts/Release/Nova.app
```

Open it with `--demo` to start with a small example song built entirely through the
command API:

```bash
build/Nova_artefacts/Release/Nova.app/Contents/MacOS/Nova --demo
```

Don't clone with `--recurse-submodules`: Tracktion Engine has a nested JUCE submodule on
an SSH URL that we don't use. `scripts/bootstrap.sh` fetches what's needed.

## Shortcuts

| Keys | Action |
| --- | --- |
| Space | Play / stop |
| Cmd+Shift+T / Cmd+T | New MIDI / audio track |
| Cmd+Z / Cmd+Shift+Z | Undo / redo |
| Cmd+S / Cmd+Shift+S | Save / save as |
| Cmd+O, Cmd+N | Open, new song |
| Cmd+= / Cmd+- or Cmd+scroll | Zoom |
| Delete | Delete selected clip or track |

## Layout

```
src/core     Session (song + engine) and the command API. No UI; used by tests and AI bridges.
src/ui       Theme, main window, transport bar, arrangement view.
tests        Headless tests for the command API.
libs         Pinned submodules: JUCE 9.0.5 and Tracktion Engine 3.5.
```

## Licences

JUCE is AGPLv3 or commercial and Tracktion Engine is GPLv3 or commercial. That is fine
for personal use; distributing a closed-source build would need commercial licences.

## Control Nova from Claude Desktop / Cowork (MCP)

While Nova is open it listens on `127.0.0.1:47800`. The `nova-mcp` helper inside the app bundle
(`Nova.app/Contents/Resources/nova-mcp`) speaks MCP over stdio and forwards every tool call to the running app,
so Claude drives the same commands as the UI (all undoable). Add this to
`~/Library/Application Support/Claude/claude_desktop_config.json` and restart Claude Desktop:

```json
{ "mcpServers": { "nova": { "command": "/Applications/Nova.app/Contents/Resources/nova-mcp" } } }
```
