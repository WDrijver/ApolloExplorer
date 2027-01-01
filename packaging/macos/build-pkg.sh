#!/bin/bash
#
# Build the macOS installer: ApolloExplorer.app goes to /Applications, and acp
# and ash, which are inside the app, get links in /usr/local/bin.
#
# Usage: packaging/macos/build-pkg.sh <ApolloExplorer.app> [output.pkg]
#
# The app comes from bundle.sh. The installer is signed when
# APPLE_INSTALLER_IDENTITY names a "Developer ID Installer" certificate.
#
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APP="${1:?usage: build-pkg.sh <ApolloExplorer.app> [output.pkg]}"
PLIST="$APP/Contents/Info.plist"
VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$PLIST")"
MIN_OS="$(/usr/libexec/PlistBuddy -c 'Print :LSMinimumSystemVersion' "$PLIST")"
ARCHS="$(lipo -archs "$APP/Contents/MacOS/ApolloExplorer" | tr ' ' ',')"
PKG="${2:-$HERE/dist/ApolloExplorer-$VERSION.pkg}"
IDENTIFIER="com.ronybeck.apolloexplorer"

for tool in acp ash; do
    test -x "$APP/Contents/MacOS/$tool" || { echo "ERROR: no $tool in $APP" >&2; exit 1; }
done

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

mkdir -p "$WORK/root/Applications" "$WORK/root/usr/local/bin" "$WORK/resources"
ditto "$APP" "$WORK/root/Applications/ApolloExplorer.app"
for tool in acp ash; do
    ln -s "/Applications/ApolloExplorer.app/Contents/MacOS/$tool" "$WORK/root/usr/local/bin/$tool"
done

# Not relocatable: otherwise the Installer updates any other copy of the app it
# finds (in Downloads, say) and leaves /Applications empty. Not version checked:
# going back to an older version works too.
pkgbuild --analyze --root "$WORK/root" "$WORK/components.plist"
# (plutil, because the pkgbuild of macOS 27 leaves out BundleIsRelocatable)
plutil -replace 0.BundleIsRelocatable -bool false "$WORK/components.plist"
plutil -replace 0.BundleIsVersionChecked -bool false "$WORK/components.plist"

pkgbuild --root "$WORK/root" --component-plist "$WORK/components.plist" \
    --identifier "$IDENTIFIER" --version "$VERSION" --install-location / \
    "$WORK/ApolloExplorer.pkg"

cat > "$WORK/resources/conclusion.html" <<HTML
<!DOCTYPE html>
<html><head><meta charset="utf-8"><style>
body { font: 13px -apple-system, sans-serif; } code { font: 12px ui-monospace, Menlo, monospace; }
@media (prefers-color-scheme: dark) { body { color: #fff; } }
</style></head><body>
<p><b>ApolloExplorer $VERSION is installed.</b></p>
<p>The app is in your Applications folder.</p>
<p>For the Terminal there are two commands: <code>acp</code> copies files to and
from your Amiga, <code>ash</code> opens a shell on it. Type <code>acp --help</code>
or <code>ash --help</code> to see how they work.</p>
<p>The ApolloExplorer server must run on the Amiga.</p>
</body></html>
HTML

cat > "$WORK/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>ApolloExplorer $VERSION</title>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="never" require-scripts="false" hostArchitectures="$ARCHS"/>
    <domains enable_localSystem="true"/>
    <allowed-os-versions><os-version min="$MIN_OS"/></allowed-os-versions>
    <choices-outline><line choice="default"/></choices-outline>
    <choice id="default" title="ApolloExplorer"><pkg-ref id="$IDENTIFIER"/></choice>
    <pkg-ref id="$IDENTIFIER" version="$VERSION">ApolloExplorer.pkg</pkg-ref>
</installer-gui-script>
XML

mkdir -p "$(dirname "$PKG")"
sign=()
if [ -n "${APPLE_INSTALLER_IDENTITY:-}" ]; then
    sign=(--sign "$APPLE_INSTALLER_IDENTITY" --timestamp)
fi
productbuild --distribution "$WORK/distribution.xml" --resources "$WORK/resources" \
    --package-path "$WORK" ${sign[@]+"${sign[@]}"} "$PKG"
echo "Done: $PKG"
