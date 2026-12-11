#!/usr/bin/env bash
# Builds Nova.app (Release) and runs the tests. Needs Xcode command line tools and CMake.
set -euo pipefail
cd "$(dirname "$0")/.."
./scripts/bootstrap.sh
cmake -S . -B build -G Xcode
cmake --build build --config Release --target Nova NovaTests -- -quiet
./build/NovaTests_artefacts/Release/NovaTests
./scripts/finish-app.sh build/Nova_artefacts/Release/Nova.app
echo
echo "Built: build/Nova_artefacts/Release/Nova.app"
echo "Run it: open build/Nova_artefacts/Release/Nova.app"
