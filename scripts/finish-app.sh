#!/usr/bin/env bash
# Adds the macOS privacy descriptions to a built Loopwright.app and signs it ad hoc.
# Without these strings macOS can't explain why the app wants removable drives or user folders.
# Usage: scripts/finish-app.sh path/to/Loopwright.app
set -euo pipefail
APP="${1:?usage: finish-app.sh path/to/Loopwright.app}"
PLIST="$APP/Contents/Info.plist"

add() {
  /usr/libexec/PlistBuddy -c "Delete :$1" "$PLIST" 2>/dev/null || true
  /usr/libexec/PlistBuddy -c "Add :$1 string $2" "$PLIST"
}

add NSRemovableVolumesUsageDescription "Loopwright scans plugin folders you choose, including ones on removable drives."
add NSNetworkVolumesUsageDescription   "Loopwright scans plugin folders you choose, including ones on network drives."
add NSDesktopFolderUsageDescription    "Loopwright opens songs, samples and plugins you choose from your Desktop."
add NSDocumentsFolderUsageDescription  "Loopwright saves and opens your songs in your Documents folder."
add NSDownloadsFolderUsageDescription  "Loopwright opens songs, samples and plugins you choose from your Downloads folder."

# Changing the plist invalidates the signature, so sign again (ad hoc: runs on this Mac, not notarized).
codesign --force --deep --sign - "$APP"
/usr/libexec/PlistBuddy -c "Print :NSRemovableVolumesUsageDescription" "$PLIST" >/dev/null
echo "Finished $APP"
