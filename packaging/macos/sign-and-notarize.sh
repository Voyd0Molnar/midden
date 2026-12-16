#!/bin/sh
# Signs MIDDEN.app, packs a disk image and has Apple notarize it.
# Needs an Apple developer account:
#   MIDDEN_SIGN_ID   "Developer ID Application: Name (TEAMID)"
#   MIDDEN_NOTARY    a notarytool keychain profile (xcrun notarytool store-credentials)
#   packaging/macos/sign-and-notarize.sh path/to/MIDDEN.app
set -eu
app=$1
: "${MIDDEN_SIGN_ID:?set MIDDEN_SIGN_ID}" "${MIDDEN_NOTARY:?set MIDDEN_NOTARY}"
here=$(cd "$(dirname "$0")" && pwd)
codesign --force --deep --timestamp --options runtime \
    --entitlements "$here/entitlements.plist" --sign "$MIDDEN_SIGN_ID" "$app"
codesign --verify --strict --verbose=2 "$app"
dmg="$(dirname "$app")/MIDDEN.dmg"
rm -f "$dmg"
hdiutil create -volname MIDDEN -srcfolder "$app" -ov -format UDZO "$dmg"
codesign --timestamp --sign "$MIDDEN_SIGN_ID" "$dmg"
xcrun notarytool submit "$dmg" --keychain-profile "$MIDDEN_NOTARY" --wait
xcrun stapler staple "$dmg"
