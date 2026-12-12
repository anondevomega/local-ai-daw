# Handoff: Nova DAW (for another AI agent)

You are picking up a **copy** of Nova, a desktop DAW written in C++. You own this copy and can
change anything in it. A separate version keeps evolving elsewhere; later the owner (Will) will
compare the two and merge the best parts. To make that comparison easy, keep `FEATURES.md`
up to date and write clear commit messages.

Snapshot taken 2026-12-12 from `main` at commit `f0538fd`.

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

### macOS arm64 (the real app, built locally on the owner's Mac)
Follow **`docs/local-build.md`** for requirements (full Xcode, CMake), disk space (about 5 GB free
with Xcode installed, plus about 15 GB if Xcode still has to be installed) and the build steps.
In short: `./scripts/build-mac.sh`, then `open build/Nova_artefacts/Release/Nova.app`.

Two differences for **this** copy, because it runs on the same Mac as the other Nova:
- Clone **your own repo** (`nova-gemini`, or the folder you were given) into its **own folder**, for
  example `~/Documents/nova-gemini`. Never build inside, push to, or delete anything in the other
  version's folder or the `anondevomega/local-ai-daw` repo. Where `docs/local-build.md` says to
  push to `local-ai-daw`'s `main`, read that as your own repo.
- Do the side-by-side identity change in section 4a before your first local build, so your app
  never replaces or talks over the other one.
- Quit your running Nova before rebuilding; never touch the other Nova while it runs.

`scripts/finish-app.sh` copies the `nova-mcp` and `nova-scan` helpers into the bundle, adds the
privacy strings and ad-hoc signs it so Apple Silicon will run it. First launch may need
`xattr -cr <app>`. `Nova --demo` starts with an example song built through the Command API.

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
  `{"name", "arguments"}`. There are **78 commands** today; see `FEATURES.md`.
- **Addressing.** Tracks by index in song order. Clips by index on their track ordered by start
  time (`Session::getClipsInOrder`), or by `scene` for clip-grid slots. Note times are beats
  from clip start.
- **Threads.** Commands run on the message thread. Export renders in the background with the
  edit detached from the audio device.
- **AI control.**
  - `ControlServer` (`src/core/ControlServer.*`): while the app runs it listens on
    **127.0.0.1:47800** (falls back to 47801-47809 if taken), one JSON request per line, and runs
    each through the Command API. It writes the chosen port to
    `~/Library/Application Support/Nova/control-port` and answers a `{"method":"hello"}`
    handshake with `{"app":"Nova"}`.
  - `nova-mcp` (`tools/NovaMcp.cpp`): an MCP server over stdio that holds no state; it finds the
    app through the port file or by probing the range with the handshake, then forwards every
    tool call. Shipped at `Nova.app/Contents/Resources/nova-mcp`. Claude
    Desktop config:
    `{ "mcpServers": { "nova": { "command": "/Applications/Nova.app/Contents/Resources/nova-mcp" } } }`
  - A local-model agent panel (Ollama / LM Studio inside the app) is **planned, not built**.
- **Plugins.** `PluginScanService` runs `nova-scan` once per plugin in a child process, so a
  crashing plugin cannot take the app down. `PluginCatalog` + `PluginClassifier` group the
  browser by type and brand.
- **Robustness.** The audio device is opened under a watchdog (`src/Main.cpp`); if the main
  thread freezes for two minutes Nova restarts itself and `get_app_notice` reports why.

### 4a. Running side by side with the other Nova (do this first)

The owner runs both versions on one Mac. Out of the box they would clash: same app name and
bundle id (`com.nova.daw`), same settings folder, same port range and same port file, and the
other version's `nova-mcp` would happily connect to yours because the handshake only checks
`"app":"Nova"`. Give your copy its own identity:

| What | Where | Change to |
| --- | --- | --- |
| Control port | `ControlServer::defaultPort` in `src/core/ControlServer.h`, `port` in `tools/NovaMcp.cpp` | **47810** (fallback 47811-47819; stay outside 47800-47809) |
| Handshake name | `"app"` in `src/core/ControlServer.cpp` and the check in `tools/NovaMcp.cpp` | `Nova Gemini` |
| Port file / settings folder | `ControlServer::portFile()` and any `Nova` application-data folder | `Nova Gemini` |
| App name and bundle id | `PRODUCT_NAME`, `BUNDLE_ID` in `CMakeLists.txt`, `getApplicationName()` in `src/Main.cpp` | `NovaGemini`, `com.nova.daw.gemini` (then update the `Nova.app` / `Nova_artefacts` paths in `scripts/build-mac.sh` and `.github/workflows/build.yml`) |

Register it in Claude Desktop under a different server name, e.g. `"nova-gemini"`, pointing at
your bundle's `nova-mcp`. Keep the Linux tests passing after the change. These few lines are the
only intended identity difference between the two versions.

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
- Apart from the side-by-side identity change in 4a, do not rename things or change existing
  command names/arguments: it makes merging the two versions much harder. Add new commands instead.
- Push only to your own repo. Never push to `anondevomega/local-ai-daw`.
