# Loopwright (working name)

A local macOS DAW with an Ableton-style workflow, built to host your VST3 and Audio Unit
plugins and to be driven end to end by an AI agent: Claude Desktop, Claude Cowork, or a
local model through Ollama or LM Studio.

![Arrangement view, phase 1](docs/phase1-arrangement.png)

## Status

Phase 1 of 5 (Foundation). See the [architecture plan and roadmap](docs/ARCHITECTURE.md).

Works now:
- Transport: play, stop (twice to return to start), record, loop, metronome, position display
- Tempo and time signature (double-click the values to type)
- MIDI and audio tracks with mute, solo, volume readout, rename, delete
- Arrangement timeline: ruler, beat grid, playhead, zoom, MIDI clips with note previews
- Create clips (double-click a MIDI lane), drag to move (Alt for 1/16 steps), delete
- Undo and redo for everything, save and open songs (`.lwsong`)
- Audio and MIDI device settings
- A **command API** of 26 tools (`get_song_state`, `create_track`, `create_midi_clip`,
  `write_notes`, `set_tempo`, ...). The UI and, from phase 3, AI agents go through it.

Next: plugin scanning and the device chain (phase 2), then the MCP server and local agent
panel (phase 3).

## Build on a Mac

Needs macOS 12+, Xcode (or its command line tools) and CMake 3.22+ (`brew install cmake`).

```bash
git clone https://github.com/anondevomega/local-ai-daw.git
cd local-ai-daw
./scripts/build-mac.sh
open build/Loopwright_artefacts/Release/Loopwright.app
```

Open it with `--demo` to start with a small example song built entirely through the
command API:

```bash
build/Loopwright_artefacts/Release/Loopwright.app/Contents/MacOS/Loopwright --demo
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
