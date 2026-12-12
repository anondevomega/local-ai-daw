#!/usr/bin/env bash
# Adds the macOS privacy descriptions to a built Nova.app and signs it ad hoc.
# Without these strings macOS can't explain why the app wants removable drives or user folders.
# Usage: scripts/finish-app.sh path/to/Nova.app [path/to/nova-mcp [path/to/nova-scan]]
# The helpers are placed in Nova.app/Contents/Resources (nova-mcp for Claude Desktop, nova-scan for plugin scanning).
set -euo pipefail
APP="${1:?usage: finish-app.sh path/to/Nova.app}"
PLIST="$APP/Contents/Info.plist"

add() {
  /usr/libexec/PlistBuddy -c "Delete :$1" "$PLIST" 2>/dev/null || true
  /usr/libexec/PlistBuddy -c "Add :$1 string $2" "$PLIST"
}

add NSRemovableVolumesUsageDescription "Nova scans plugin folders you choose, including ones on removable drives."
add NSNetworkVolumesUsageDescription   "Nova scans plugin folders you choose, including ones on network drives."
add NSDesktopFolderUsageDescription    "Nova opens songs, samples and plugins you choose from your Desktop."
add NSDocumentsFolderUsageDescription  "Nova saves and opens your songs in your Documents folder."
add NSDownloadsFolderUsageDescription  "Nova opens songs, samples and plugins you choose from your Downloads folder."

# Both helpers are required: without nova-scan no plugin can be scanned, without nova-mcp Claude Desktop can't connect.
for pair in "nova-mcp:${2:-}" "nova-scan:${3:-}"; do
  name="${pair%%:*}"; src="${pair#*:}"
  if [ -z "$src" ] || [ ! -f "$src" ]; then
    echo "ERROR: helper $name not found (looked at: '${src}'). The app was not finished." >&2
    exit 1
  fi
  cp "$src" "$APP/Contents/Resources/$name"
  chmod +x "$APP/Contents/Resources/$name"
done

# Changing the plist invalidates the signature, so sign again (ad hoc: runs on this Mac, not notarized).
codesign --force --deep --sign - "$APP"
/usr/libexec/PlistBuddy -c "Print :NSRemovableVolumesUsageDescription" "$PLIST" >/dev/null
echo "Finished $APP"
