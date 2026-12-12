#!/usr/bin/env bash
# Builds Nova.app (Release) and runs the tests.
# Works with full Xcode (Xcode generator) or with only the Command Line Tools (Unix Makefiles).
# Optional environment: CMAKE=/path/to/cmake  BUILD_DIR=/path/to/build (e.g. on an external drive)  JOBS=8
set -euo pipefail
cd "$(dirname "$0")/.."
./scripts/bootstrap.sh

CMAKE="${CMAKE:-cmake}"
BUILD_DIR="${BUILD_DIR:-build}"
JOBS="${JOBS:-$(sysctl -n hw.ncpu)}"

if xcodebuild -version >/dev/null 2>&1; then
    "$CMAKE" -S . -B "$BUILD_DIR" -G Xcode
    "$CMAKE" --build "$BUILD_DIR" --config Release --target Nova NovaMcp NovaScan NovaTests -- -quiet
else
    echo "No full Xcode found: building with the Command Line Tools and Unix Makefiles."
    "$CMAKE" -S . -B "$BUILD_DIR" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release
    "$CMAKE" --build "$BUILD_DIR" --target Nova NovaMcp NovaScan NovaTests -j "$JOBS"
fi

"$BUILD_DIR/NovaTests_artefacts/Release/NovaTests"
# The helper's file name depends on the generator (Xcode: PRODUCT_NAME, Makefiles: OUTPUT_NAME), so look for either.
helper() { for n in "$2" "$3"; do [ -f "$BUILD_DIR/$1_artefacts/Release/$n" ] && { echo "$BUILD_DIR/$1_artefacts/Release/$n"; return; }; done; echo "$BUILD_DIR/$1_artefacts/Release/$2"; }
./scripts/finish-app.sh "$BUILD_DIR/Nova_artefacts/Release/Nova.app" "$(helper NovaMcp nova-mcp NovaMcp)" "$(helper NovaScan nova-scan NovaScan)"
echo
echo "Built: $BUILD_DIR/Nova_artefacts/Release/Nova.app"
echo "Run it: open $BUILD_DIR/Nova_artefacts/Release/Nova.app"
