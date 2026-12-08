#!/usr/bin/env bash
# Fetches the pinned JUCE and Tracktion Engine sources.
# Not recursive on purpose: Tracktion's own nested JUCE submodule uses an SSH URL
# and isn't needed, because we build against libs/JUCE.
set -euo pipefail
cd "$(dirname "$0")/.."
git submodule update --init --depth 1 libs/JUCE libs/tracktion_engine
