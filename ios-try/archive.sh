#!/bin/bash
# Archives the app with the plugin inside it for real iPads and iPhones, unsigned, and looks it over as Apple would
# (check_app.py). No account and no secrets: `ios-try` runs it on every push, `ios-release` before it signs and uploads.
#
#   ios-try/archive.sh <build number> <Riemann Synth.xcarchive>
#
# The archive is then marked, without a certificate (ad hoc), with what the app may do (App.entitlements): the export
# for the App Store reads that from the app's own signature, and an app without one would lose its notifications there.
set -euo pipefail
BUILD=$1 ARCHIVE=$2
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(dirname "$HERE")

# production: what leaves here for TestFlight and the App Store gets its device tokens from Apple's production service
cmake -S "$ROOT" -B build-device -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_XCODE_GENERATE_SCHEME=ON \
  -DRIEMANN_IOS_BUILD="$BUILD" -DRIEMANN_PUSH_ENV=production -DRIEMANN_BUILD="ios $BUILD ($(git -C "$ROOT" rev-parse --short HEAD))" \
  -DCMAKE_XCODE_ATTRIBUTE_GCC_GENERATE_DEBUGGING_SYMBOLS=YES -DCMAKE_XCODE_ATTRIBUTE_DEBUG_INFORMATION_FORMAT=dwarf-with-dsym
start=$(date +%s)
rc=0
xcodebuild archive -project build-device/RiemannSynth.xcodeproj -scheme RiemannSynth_Standalone -configuration Release \
  -sdk iphoneos -destination 'generic/platform=iOS' -archivePath "$ARCHIVE" CODE_SIGNING_ALLOWED=NO >build-device.log 2>&1 || rc=$?
grep -E "error:|\*\* ARCHIVE" build-device.log | head -40 || true
echo "device archive: exit $rc after $(($(date +%s) - start)) s"
[ $rc -eq 0 ] || exit $rc

APP="$ARCHIVE/Products/Applications/Riemann Synth.app"
(cd "$ARCHIVE/Products" && find . -maxdepth 3 | sort)
# without this entry it is no app's archive, and Xcode exports nothing from it for the App Store
/usr/libexec/PlistBuddy -c "Print :ApplicationProperties" "$ARCHIVE/Info.plist"
codesign --force --sign - "$APP/PlugIns/Riemann Synth.appex"
codesign --force --sign - --entitlements "$ROOT/plugin/ios/App.entitlements" "$APP"
python3 -I "$HERE/check_app.py" "$APP" "$BUILD"
