#!/bin/bash
#
# Make the complete ApolloExplorer.app from a finished build (qmake, make):
# acp and ash go inside it, next to the app's own program, and all three use
# the Qt inside the app. So nobody has to install Qt.
#
# Usage: packaging/macos/bundle.sh <output folder>
#
# The result is signed ad hoc, for this Mac only; release.sh signs it for
# everybody else.
#
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="${1:?usage: bundle.sh <output folder>}"
APP="$OUT/ApolloExplorer.app"
BIN="$APP/Contents/MacOS"

mkdir -p "$OUT"
rm -rf "$APP"
ditto "$REPO_ROOT/ApolloExplorerPC/ApolloExplorer.app" "$APP"
cp "$REPO_ROOT/acp/acp" "$REPO_ROOT/ash/ash" "$BIN/"

macdeployqt "$APP" "-executable=$BIN/acp" "-executable=$BIN/ash"

# Nothing may point to a Qt outside the app
for f in "$BIN"/*; do
    if otool -L "$f" | tail -n +2 | grep -vE '^[[:space:]]+(@executable_path|@rpath|@loader_path|/usr/lib|/System)/|:$'; then
        echo "ERROR: $f uses a library outside the app" >&2
        exit 1
    fi
done

codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict "$APP"
echo "Done: $APP ($(lipo -archs "$BIN/ApolloExplorer"))"
