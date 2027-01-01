#!/bin/bash
#
# Build the macOS programs (app, acp, ash) and their installer.
#
# Needs Qt 6 with qmake in the PATH (for example: brew install qt). The result
# is for this Mac's kind of processor, or for Intel and Apple Silicon when the
# Qt itself is for both (the one of the Qt installer is, Homebrew's isn't).
#
# With a Developer ID in APPLETEAMID, sign and notarize the result for others:
#   packaging/macos/release.sh ApolloExplorer-macOS/ApolloExplorer.app
#
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"

command -v qmake >/dev/null || { echo "qmake not found: install Qt 6 and put it in your PATH" >&2; exit 1; }

ARCHS="$(lipo -archs "$(qmake -query QT_INSTALL_LIBS)/QtCore.framework/QtCore")"
echo "1. Build for: $ARCHS"
if [ -f Makefile ]; then make distclean >/dev/null 2>&1 || true; fi
qmake -recursive QMAKE_APPLE_DEVICE_ARCHS="$ARCHS" MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-13.0}" >log.txt 2>&1
make -j"$(sysctl -n hw.ncpu)" >>log.txt 2>&1 || { grep -E 'error:|Error [0-9]+' log.txt; echo "Build failed, see log.txt" >&2; exit 1; }

echo "2. Put acp, ash and Qt inside the app"
packaging/macos/bundle.sh ApolloExplorer-macOS

echo "3. Make the installer"
packaging/macos/build-pkg.sh ApolloExplorer-macOS/ApolloExplorer.app
