# Building Nova on your own Mac

Faster than waiting for GitHub (a few minutes instead of 10 to 40).

## Needs
- Apple Silicon Mac, full Xcode (not only the command line tools: the project uses the Xcode generator), CMake, Ninja is optional.
- Free space: about 5 GB if Xcode is already installed (about 300 MB of source, 2 to 3 GB for a Release build, headroom for the compiler). If Xcode is not installed, add about 15 GB for it.

## Steps
```
git clone --depth 1 https://github.com/anondevomega/local-ai-daw.git
cd local-ai-daw
./scripts/build-mac.sh          # bootstraps the pinned submodules, builds, runs the tests, finishes the app
open build/Nova_artefacts/Release/Nova.app
```
To update later: `git pull`, then `./scripts/build-mac.sh` again (incremental, much faster).

The app is ad-hoc signed, so the first launch may need `xattr -cr build/Nova_artefacts/Release/Nova.app`.

## Rules for any assistant building locally
- Quit the running Nova first. Never delete or replace a running app.
- Keep using this repository's `main` as the source of truth: commit and push your changes, so nothing exists only on one machine.
- Every user-facing action goes through a command in `src/core/Commands.cpp`, with a test in `tests/CommandApiTests.cpp`.
- Submodules (JUCE, Tracktion Engine) are pinned; do not update them casually.
- Nova's control server listens on 127.0.0.1:47800 and falls back to 47801-47809 if taken; `nova-mcp` finds it through `~/Library/Application Support/Nova/control-port`.
