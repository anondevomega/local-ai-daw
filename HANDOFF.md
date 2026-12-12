# Handoff: Nova DAW (for another AI agent)

You are picking up a **copy** of Nova, a desktop DAW written in C++. You own this copy and can
change anything in it. A separate version keeps evolving elsewhere; later the owner (Will) will
compare the two and merge the best parts. To make that comparison easy, keep `FEATURES.md`
up to date and write clear commit messages.

Snapshot taken 2026-12-12 from `main` at commit `7f2085b`.

## 1. Goal

A local **macOS (Apple Silicon) DAW** that feels immediately familiar to **Ableton Live** users,
hosts the owner's own **VST3 and Audio Unit** plugins, and can be **driven end to end by an AI**:
Claude Desktop / Cowork over MCP, or a local model (Ollama, LM Studio).

Rules that are not negotiable:
- Borrow Ableton's *workflow and shortcuts*, never its name, artwork, icons or exact look.
  The UI must be original.
- Every user-facing action goes through the **Command API** (see 4). The UI and AI agents call
  the same commands, so they can never drift apart, and every change is one undo step.
- Add a test in `tests/CommandApiTests.cpp` for each new command.

## 2. Stack

| Piece | Version | Where |
| --- | --- | --- |
| C++ | C++20 | |
| JUCE | 9.0.5 | `libs/JUCE` (git submodule, pinned) |
| Tracktion Engine | 3.5 | `libs/tracktion_engine` (git submodule, pinned) |
| Build | CMake 3.22+, Ninja (Linux) or Xcode (macOS) | `CMakeLists.txt` |

**Submodules are pinned and must be fetched non-recursively.** Tracktion Engine has its own
nested JUCE submodule on an SSH URL that we do not use (we build against `libs/JUCE`).
Use `scripts/bootstrap.sh`, never `git clone --recurse-submodules`.

Pinned commits:
- `libs/JUCE` → `7ff644f65d7daa1428c34b9738ebb5c449dc9172` (https://github.com/juce-framework/JUCE)
- `libs/tracktion_engine` → `a0d03c5d7f2c6c24c7c25f6e8ead39e7cccf2d99` (https://github.com/Tracktion/tracktion_engine)

If you received this as a plain folder (no `.git`), `scripts/bootstrap.sh` cannot work. Either
use the full snapshot that already contains `libs/`, or fetch the pinned sources by hand:
```bash
git clone https://github.com/juce-framework/JUCE.git libs/JUCE
git -C libs/JUCE checkout 7ff644f65d7daa1428c34b9738ebb5c449dc9172
git clone https://github.com/Tracktion/tracktion_engine.git libs/tracktion_engine
git -C libs/tracktion_engine checkout a0d03c5d7f2c6c24c7c25f6e8ead39e7cccf2d99   # no submodule init
```

If you update one, JUCE must stay the version Tracktion Engine expects.

Licences: JUCE is AGPLv3/commercial, Tracktion Engine GPLv3/commercial. Fine for personal use.

## 3. Build and test

### Linux (headless tests, no app)
```bash
sudo apt-get install -y ninja-build libasound2-dev libfreetype-dev libfontconfig1-dev \
  libx11-dev libxext-dev libxinerama-dev libxrandr-dev libxcursor-dev libxi-dev \
  libxcomposite-dev libgl1-mesa-dev
./scripts/bootstrap.sh
cmake -S . -B build-linux -G Ninja -DNOVA_BUILD_APP=OFF
cmake --build build-linux
./build-linux/NovaTests_artefacts/Debug/NovaTests
```
An ALSA/MIDI assertion printed in containers without sound hardware is harmless.

### macOS arm64 (the real app)
Needs macOS 12+, Xcode or its command line tools, CMake (`brew install cmake`).
```bash
./scripts/build-mac.sh            # bootstrap, Xcode build, tests, finish-app.sh
open build/Nova_artefacts/Release/Nova.app
```
`scripts/finish-app.sh` copies the `nova-mcp` and `nova-scan` helpers into the bundle, adds the
privacy strings (microphone etc.) and ad-hoc signs it so Apple Silicon will run it.
`Nova --demo` starts with an example song built entirely through the Command API.

### CI (`.github/workflows/build.yml`)
- `tests-linux` on every push and PR: builds and runs `NovaTests`.
- `app-macos` on pushes to `main` (not PRs): Xcode arm64 build, tests, packages
  `Nova-macos-arm64.zip`, and on `main` re-publishes it to the `latest-build` GitHub release.
  The owner installs from that release, because his Mac has no build tools set up.

## 4. Architecture

```
src/core    Session (song + engine) and the Command API. No UI. Used by tests, UI and AI bridges.
src/ui      Theme, main window, transport bar, arrangement view, piano roll, browser, device panel,
            appearance, (disabled) session view.
tools       nova-mcp (MCP stdio bridge) and nova-scan (out-of-process plugin scanner).
tests       Headless Command API tests.
scripts     bootstrap.sh, build-mac.sh, finish-app.sh.
docs        ARCHITECTURE.md (short version of the plan) and screenshots.
```

- **Engine.** A song is a Tracktion `Edit`, saved as `.novasong`. All tracks are Tracktion
  `AudioTrack`s; the user-facing kind (MIDI or audio) is stored on the track state as `novaKind`.
- **Command API** (`src/core/CommandApi.*`, commands in `Commands.cpp`, `SessionCommands.cpp`,
  `MixCommands.cpp`, `DeviceCommands.cpp`). Each command has a name, description, a JSON Schema
  for its arguments, and a flag for whether it changes the song (then it becomes one undo step).
  `CommandApi::listTools()` returns MCP-style tool definitions; `executeJson()` takes
  `{"name", "arguments"}`. There are **75 commands** today; see `FEATURES.md`.
- **Addressing.** Tracks by index in song order. Clips by index on their track ordered by start
  time (`Session::getClipsInOrder`), or by `scene` for clip-grid slots. Note times are beats
  from clip start.
- **Threads.** Commands run on the message thread. Export renders in the background with the
  edit detached from the audio device.
- **AI control.**
  - `ControlServer` (`src/core/ControlServer.*`): while the app runs it listens on
    **127.0.0.1:47800**, one JSON request per line, and runs each through the Command API.
  - `nova-mcp` (`tools/NovaMcp.cpp`): an MCP server over stdio that holds no state and forwards
    every tool call to port 47800. Shipped at `Nova.app/Contents/Resources/nova-mcp`. Claude
    Desktop config:
    `{ "mcpServers": { "nova": { "command": "/Applications/Nova.app/Contents/Resources/nova-mcp" } } }`
  - A local-model agent panel (Ollama / LM Studio inside the app) is **planned, not built**.
- **Plugins.** `PluginScanService` runs `nova-scan` once per plugin in a child process, so a
  crashing plugin cannot take the app down. `PluginCatalog` + `PluginClassifier` group the
  browser by type and brand.
- **Startup.** The audio device is opened under a watchdog (`src/Main.cpp`) so an unresponsive
  device cannot freeze launch.

## 5. Open bugs (known, not fixed at snapshot time)

1. **Spitfire plugins save empty state.** Spitfire (e.g. LABS / BBC SO) `jucePluginState` is
   saved empty in the `.novasong`, so the patch is lost on reopen. State flushing exists
   (`Session.cpp` `flushPluginStateToValueTree`, `PluginWindow.cpp`, `DeviceCommands.cpp`),
   but Spitfire's state still comes back empty. Likely needs the state captured on the message
   thread after the plugin has finished loading its patch, or via `getStateInformation` directly.
2. **Export crash (SIGSEGV) in `getLoopRange`** when the transport is detached during
   `export_audio`. The UI (`TransportBar.cpp`, `ArrangementView.cpp`) and `Commands.cpp` call
   `TransportControl::getLoopRange()` on timers while the edit is taken off the device. Guard
   those reads while an export runs, or cache the loop range.
3. **Plugin load hang.** Some plugins (seen with **Arturia Piano V2**) hang the app when loaded
   onto a track. Loading happens in-process on the message thread; it needs a timeout or
   async/out-of-process instantiation.
4. **`open -a Nova song.novasong` opens an Untitled song** instead of the file in some cases
   (file-open Apple event vs command-line argument handling at startup).
5. **AIFC audio files fail to decode** (compressed AIFF variant), so those samples will not load.

## 6. Owner's UI preferences

- Modern and visually striking; **translucent / glassy panels** over a backdrop. Backdrop scenes
  (Aurora, Synthwave, Midnight) or the owner's own image, adjustable dimming and see-through.
- macOS system font, soft rounded buttons, calm headers. Accent colour choice.
- **Ableton shortcuts and muscle memory**: Space play/stop (whatever was clicked last), Cmd+A,
  Cmd+D, Cmd+T / Cmd+Shift+T, Cmd+Z / Cmd+Shift+Z, M for computer MIDI keyboard, Cmd+Shift+A /
  Cmd+Shift+F full-screen panes, Ctrl+Cmd+F window full screen, zoom-to-fit overview.
- **Session view (vertical clip grid) is switched off for now**; it needs a full rework
  (`src/ui/MainComponent.cpp`, Tab shortcut commented out). The clip-grid *commands* still work.
- Browser sections start folded. Icon: orange 3D sphere made of dots.
- App name is **Nova** (formerly Loopwright). Bundle id `com.nova.daw`.

## 7. Suggested next steps (pick any)

Fix the open bugs above; rebuild the Session view; mixer view; automation lanes; audio clips and
warping; sample browser; the in-app local-model agent panel (Ollama / LM Studio talking to the
Command API); render stems. Keep the Command API the single entry point.

## 8. Working agreement for this copy

- Keep `main` building and `NovaTests` passing; CI must stay green.
- Update `FEATURES.md` whenever you add, change or remove a feature, marking what you changed.
- Do not rename the app, the bundle id, port 47800 or existing command names/arguments without a
  strong reason: it makes merging the two versions much harder. Add new commands instead.
