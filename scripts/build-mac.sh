#!/usr/bin/env bash
# Builds Loopwright.app (Release) and runs the tests. Needs Xcode command line tools and CMake.
set -euo pipefail
cd "$(dirname "$0")/.."
./scripts/bootstrap.sh
cmake -S . -B build -G Xcode
cmake --build build --config Release --target Loopwright LoopwrightTests -- -quiet
./build/LoopwrightTests_artefacts/Release/LoopwrightTests
./scripts/finish-app.sh build/Loopwright_artefacts/Release/Loopwright.app
echo
echo "Built: build/Loopwright_artefacts/Release/Loopwright.app"
echo "Run it: open build/Loopwright_artefacts/Release/Loopwright.app"
