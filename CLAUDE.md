# Notes for Claude

- Build headless tests on Linux: `cmake -S . -B build-linux -G Ninja -DLOOPWRIGHT_BUILD_APP=OFF && cmake --build build-linux && ./build-linux/LoopwrightTests_artefacts/Debug/LoopwrightTests`
  (needs libasound2-dev, X11 dev headers incl. libxi-dev, libgl1-mesa-dev). The ALSA/MIDI assertion in containers is harmless.
- Every user-facing action goes through a command in `src/core/Commands.cpp`; add a test in `tests/CommandApiTests.cpp` for each new command.
- Submodules are pinned; update them deliberately (JUCE must match what Tracktion Engine expects).
- The app UI is original. Borrow Ableton's workflow, never its name, artwork or exact look.
