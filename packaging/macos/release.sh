#!/bin/bash
#
# Sign and notarize a finished ApolloExplorer.app, and make the two downloads
# for a release: the installer (.pkg) and the disk image (.dmg).
#
# Usage: packaging/macos/release.sh <ApolloExplorer.app or its .zip> [output folder]
#
# The app comes from bundle.sh, or from GitHub: the artifact "macos-app" of the
# "PC clients" run of the release tag. Building here isn't needed.
#
# Needs in the keychain, all of the team in APPLETEAMID:
#   - a "Developer ID Application" certificate (the app, the disk image);
#   - a "Developer ID Installer" certificate (the .pkg; without it only the
#     disk image is made);
#   - the notarytool profile NOTARY_PROFILE (default AC_PASSWORD).
#
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SOURCE="${1:?usage: release.sh <ApolloExplorer.app or .zip> [output folder]}"
OUT="${2:-$HERE/dist}"
TEAM="${APPLETEAMID:?set APPLETEAMID to your Apple Developer team ID}"
PROFILE="${NOTARY_PROFILE:-AC_PASSWORD}"

# The SHA-1 of the certificate of this kind that is valid longest: while a new
# one overlaps the old one both have the same name, and codesign refuses that.
identity() {
    local valid hash="" pem="" end
    valid="$(security find-identity -v)"
    security find-certificate -a -c "$1" -Z -p | while IFS= read -r line; do
        case "$line" in
            "SHA-1 hash: "*) hash="${line#SHA-1 hash: }"; pem="" ;;
            -----END*)
                case "$valid" in *"$hash \"$1: "*"($TEAM)\""*) ;; *) continue ;; esac
                end="$(printf '%s%s\n' "$pem" "$line" | openssl x509 -noout -enddate)"
                echo "$(LC_ALL=C date -j -f '%b %e %T %Y %Z' "${end#notAfter=}" +%s) $hash" ;;
            SHA-*) ;;
            *) pem="$pem$line"$'\n' ;;
        esac
    done | sort -rn | sed -n '1s/.* //p'
}
APP_IDENTITY="$(identity 'Developer ID Application')"
export APPLE_INSTALLER_IDENTITY="${APPLE_INSTALLER_IDENTITY:-$(identity 'Developer ID Installer')}"
test -n "$APP_IDENTITY" || { echo "ERROR: no Developer ID Application certificate" >&2; exit 1; }

# notarytool ends with 0 when Apple refuses the file, so look at the status
notarize() {
    xcrun notarytool submit "$1" --keychain-profile "$PROFILE" --wait | tee "$WORK/notary.txt"
    grep -q 'status: Accepted' "$WORK/notary.txt" || { echo "ERROR: Apple refused $1" >&2; exit 1; }
}

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$OUT" "$WORK/image"

case "$SOURCE" in
    *.zip) ditto -x -k "$SOURCE" "$WORK/image" ;;
    *)     ditto "$SOURCE" "$WORK/image/ApolloExplorer.app" ;;
esac
APP="$WORK/image/ApolloExplorer.app"
VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$APP/Contents/Info.plist")"

echo "==> 1. Sign the app, from the inside out"
sign() { codesign --force --options runtime --timestamp --sign "$APP_IDENTITY" "$@"; }
find "$APP/Contents" -type f -name '*.dylib' -print0 | while IFS= read -r -d '' f; do sign "$f"; done
for f in "$APP"/Contents/Frameworks/*.framework; do sign "$f"; done
sign "$APP/Contents/MacOS/acp" "$APP/Contents/MacOS/ash"
sign "$APP"
codesign --verify --deep --strict "$APP"

echo "==> 2. Notarize the app"
ditto -c -k --keepParent "$APP" "$WORK/app.zip"
notarize "$WORK/app.zip"
xcrun stapler staple "$APP"

echo "==> 3. The disk image"
DMG="$OUT/ApolloExplorer-$VERSION.dmg"
if command -v create-dmg >/dev/null; then
    rm -f "$DMG"
    create-dmg --volname "ApolloExplorer $VERSION" \
        --volicon "$HERE/../../ApolloExplorerPC/icons/ApolloExplorer.icns" \
        --background "$HERE/../../images/ApolloExplorer-macOS.png" \
        --window-size 800 476 --icon-size 128 \
        --icon ApolloExplorer.app 200 220 --hide-extension ApolloExplorer.app \
        --app-drop-link 600 220 "$DMG" "$WORK/image"
else
    ln -s /Applications "$WORK/image/Applications"
    hdiutil create -volname "ApolloExplorer $VERSION" -srcfolder "$WORK/image" \
        -fs HFS+ -format UDZO -ov "$DMG"
fi
codesign --force --timestamp --sign "$APP_IDENTITY" "$DMG"
notarize "$DMG"
xcrun stapler staple "$DMG"
spctl --assess --type open --context context:primary-signature --verbose "$DMG"

echo "==> 4. The installer"
if [ -z "$APPLE_INSTALLER_IDENTITY" ]; then
    echo "No Developer ID Installer certificate: no installer made." >&2
    exit 2
fi
PKG="$OUT/ApolloExplorer-$VERSION.pkg"
"$HERE/build-pkg.sh" "$APP" "$PKG"
notarize "$PKG"
xcrun stapler staple "$PKG"
spctl --assess --type install --verbose "$PKG"

echo "==> Ready"
shasum -a 256 "$DMG" "$PKG"
