# Architecture

The full plan with diagrams lives in the project doc "DAW architecture plan and roadmap".
This is the short version kept next to the code.

- **Engine:** Tracktion Engine on JUCE. A song is a Tracktion `Edit`; all tracks are
  `AudioTrack`s, and our user-facing kind (MIDI or audio) is stored on the track state as
  `loopwrightKind`.
- **Command API** (`src/core`): every action is a named command with a JSON Schema for its
  arguments. The UI calls these, and so will AI agents, so both can do the same things and
  every change is one undo step. `CommandApi::listTools()` returns MCP-style tool
  definitions; `executeJson()` takes `{"name", "arguments"}`.
- **Indexes:** tracks are addressed by index in song order, clips by index on their track
  ordered by start time (`Session::getClipsInOrder`). Note times are beats from clip start.
- **Threads:** commands run on the message thread.

## Roadmap

1. Foundation: transport, tempo, metronome, tracks, arrangement, save and load (done)
2. Instruments and clips: plugin scan, VST3 and AU loading, device chain, piano roll, MIDI input, basic session grid
3. AI control (MVP): MCP server + `daw-mcp` helper for Claude, local agent panel for Ollama or LM Studio, render to WAV
4. Session view and mixing: scenes, launch quantize, mixer, sends, automation, sandboxed plugins
5. Audio and polish: audio clips and warping, sampler, sample browser, templates, stems
