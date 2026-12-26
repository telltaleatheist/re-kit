#!/bin/bash
# Builds a launcher's Mac app and its DMG for players (docs/make-a-launcher.md, 13), one for each kind of Mac, macOS 13 and
# later: the build, its art, Chromium's framework with its helper apps and the window's library, the libraries it loads in
# Contents/Frameworks, the icon, Info.plist, every Mach-O and the app signed, then the DMG, signed, notarized and stapled when
# the keychain has what that needs. No game is in it: the launcher downloads each game. Every name comes from the family's
# settings (settings.py).
#
# In the launcher's own folder:
#   extern/re-kit/tools/package/make_app.sh --deps --cef <an unpacked CEF for it> --cpu arm64|intel
#        --deps: against the libraries tools/deps/build_deps.sh mac built (build-deps/mac/prefix), as a release needs; without
#        it, Homebrew's, for this Mac alone
#   ... --image    after a stop past the app (notarized by then): the same command with it makes the rest from that app
#
# RE_SIGNED_CHROMIUM is the folder of the one signed copy of the framework for each Chromium version (tools/window/chromium.py,
# sign); without it, it is signed anew.
# Signing is tools/macos/sign_notarize.sh's (its header), from the environment, so no name or team is ever in a repo:
#   RE_SIGN_IDENTITY    the keychain's "Developer ID Application: ..." identity (its name or SHA-1): every Mach-O,
#                       the app and the DMG signed with it, the hardened runtime and a secure timestamp. Unset: ad hoc.
#   RE_NOTARY_PROFILE   a notarytool keychain profile. With an identity too, the app and then the DMG are notarized
#                       (submit --wait), its ticket stapled, Gatekeeper's verdict checked.
#   RE_ALLOW_UNSIGNED=1 a build that will not be notarized (no identity, no profile, or no such profile in the
#                       keychain): refused without it, so an unnotarized DMG never reaches a release. Its read-me has the
#                       lines after [unsigned].
#   --identity "<IDENTITY>" is RE_SIGN_IDENTITY given on the command line.
# <PREFIX>BUILD_JOBS: how many files are compiled at once (family.json's "env_prefix").
#
# Out: build-mac/dist/<mac_app>.app and build-mac/dist/<Stem><version>-mac-<cpu>.dmg
set -euo pipefail
KIT=$(cd "$(dirname "$0")/../.." && pwd)
. "$KIT/tools/package/err_trap.sh"
SETTINGS="$KIT/tools/package/settings.py"
PARTS="$KIT/tools/package/parts.py"
names=$(python3 -I "$SETTINGS" sh)
eval "$names"
jobs_var="${P_ENV}BUILD_JOBS" pause_var="${P_ENV}IMAGE_PAUSE"
JOBS="${!jobs_var:-}" PAUSE="${!pause_var:-15}"
SIGNER="$KIT/tools/macos/sign_notarize.sh"
DEPS="" CEF="" CPU="" IMAGE=""
while [ $# -gt 0 ]; do
  case "$1" in
    --identity) export RE_SIGN_IDENTITY="${2:?--identity needs a name}"; shift 2 ;;
    --cef) CEF=$(cd "${2:?--cef needs a folder}" && pwd); shift 2 ;;
    --cpu) CPU="${2:?--cpu arm64 or intel}"; shift 2 ;;
    --image) IMAGE=1; shift ;;
    --deps) DEPS="$PWD/build-deps/mac/prefix"; shift ;;
    *) echo "unknown option $1" >&2; exit 2 ;;
  esac
done
if [ -n "$DEPS" ] && [ ! -d "$DEPS/lib" ]; then echo "no $DEPS: run extern/re-kit/tools/deps/build_deps.sh mac first" >&2; exit 1; fi
CHROMIUM="$KIT/tools/window/chromium.py"
SMALL="$KIT/tools/window/small_update.py"
case "$CEF:$CPU" in ?*:arm64) ARCH=arm64 ;; ?*:intel) ARCH=x86_64 ;; *) echo "--cef and --cpu arm64|intel are needed" >&2; exit 2 ;; esac
python3 -I "$CHROMIUM" cef "mac-$CPU" "$CEF"
# Notarized, or said why not, before anything is built.
step "the signing check"
MODE=$("$SIGNER" check)  # refused here unless it will be notarized or RE_ALLOW_UNSIGNED=1
NOTARIZE=0; [ "$MODE" = notarize ] && NOTARIZE=1
if [ -z "$DEPS" ]; then
  echo "note: Homebrew's libraries (this Mac's macOS, arm64 only); THIRD-PARTY.txt describes the --deps build: not for release" >&2
fi
B=build-mac-pkg
OUT=build-mac/dist
APP="$OUT/$P_MAC_APP.app"

KNOWN="$PWD/build-mac/chromium-files.txt"
READY=build-mac/app-ready WHAT="mac-$CPU $MODE $(git rev-parse HEAD)"  # written once the app needs nothing more
if [ -n "$IMAGE" ]; then
  [ "$(cat "$READY" 2>/dev/null)" = "$WHAT" ] && [ -d "$APP" ] || { echo "--image: no finished app of this build here: run it without" >&2; exit 1; }
else  # as far as the app is notarized
# The build, from scratch.
rm -rf $B "$READY"
CONF=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DLAUNCHER_PACKAGE=ON -DREKIT_WINDOW=ON -DREKIT_WINDOW_TEST=OFF "-DCEF_ROOT=$CEF" "-DPROJECT_ARCH=$ARCH"
      "-DCMAKE_OSX_ARCHITECTURES=$ARCH" -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0)
if [ -n "$DEPS" ]; then CONF+=(-DCMAKE_PREFIX_PATH="$DEPS"); fi
step "the launcher's build"
cmake -S . -B $B "${CONF[@]}" >/dev/null
names=$(python3 -I "$SETTINGS" sh $B)
eval "$names"
# Ninja says what failed on stdout: kept in a log, its end printed when the build fails.
if ! cmake --build $B ${JOBS:+-j "$JOBS"} --target "$P_TARGET" rekit_window_files > $B/build.log 2>&1; then
  tail -n 40 $B/build.log >&2
  echo "make_app.sh: the launcher's build failed ($B/build.log)" >&2
  exit 1
fi

step "the app"
RES="$APP/Contents/Resources"
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Frameworks" "$RES"
cp "$B/$P_PROGRAM" "$APP/Contents/MacOS/$P_PROGRAM"
python3 -I "$PARTS" art "$RES"  # where SDL's base path is

step "Chromium"
"$KIT/launcher/src/window/mac/in_app.sh" "$P_WINDOW" "$APP" "$P_PROGRAM"
mkdir -p "$RES/licenses/chromium"
cp "$CEF/LICENSE.txt" "$CEF/CREDITS.html" "$RES/licenses/chromium/"

step "the libraries"
python3 -I "$KIT/tools/package/mac_libraries.py" "$APP" "$P_PROGRAM" "$DEPS"

step "the icon, Info.plist and the read-me"
ICONSET="build-mac/$P_FILES.iconset"
rm -rf "$ICONSET"
python3 -I "$PARTS" iconset "$ICONSET"
iconutil -c icns "$ICONSET" -o "$RES/$P_FILES.icns"
python3 -I "$PARTS" plist $B "$(otool -l "$APP/Contents/MacOS/$P_PROGRAM" | awk '/LC_BUILD_VERSION/{b=1} b&&/minos/{print $2; exit}')" "$APP"
# The read-me and the notices: its first-open paragraph the notarized build's or the other's.
python3 -I "$PARTS" readme mac build-mac/README.txt "$([ "$NOTARIZE" = 1 ] && echo notarized || echo unsigned)"
cp build-mac/README.txt "$RES/README.txt"
if [ -f LICENSE ]; then cp LICENSE "$RES/LICENSE.txt"; fi
python3 -I "$PARTS" licenses "$RES/licenses"
python3 -I "$PARTS" notices mac $B "$RES/THIRD-PARTY.txt"
# libarchive, zlib, liblzma and FreeType: linked in with --deps (build_deps.sh
# keeps their licenses in the prefix); Homebrew's are dylibs, their licenses
# copied with them above. Only those: the prefix also has SDL3_ttf's (the Linux
# launcher's alone) and SDL3's, which is beside its dylib already.
if [ -n "$DEPS" ]; then
  for l in libarchive-3.7.9 freetype-2.14.3 xz-5.8.1 zlib-1.3.1; do
    [ -d "$DEPS/share/licenses/$l" ] || { echo "no $l licenses in $DEPS/share/licenses: run extern/re-kit/tools/deps/build_deps.sh mac again" >&2; exit 1; }
    cp -R "$DEPS/share/licenses/$l" "$RES/licenses/"
  done
fi

# SDL's library for this kind of Mac alone, as the rest is.
for f in "$APP"/Contents/Frameworks/libSDL3*.dylib; do lipo "$f" -thin "$ARCH" -output "$f"; done

step "signing the app"
# Every Mach-O inside first (the libraries), then the app. With an identity: the hardened runtime and a secure timestamp.
# app.entitlements grants nothing: no JIT, nothing loaded at run time, no sandbox. The pages' own helper alone may make
# code while it runs (Chromium's JavaScript).
FRAMEWORK="Contents/Frameworks/Chromium Embedded Framework.framework"
python3 -I "$CHROMIUM" packed "mac-$CPU" "$APP/$FRAMEWORK" "$CEF" "$KNOWN"
python3 -I "$CHROMIUM" sign "mac-$CPU" "$APP/$FRAMEWORK" "$KNOWN" ${RE_SIGNED_CHROMIUM:+--kept "$RE_SIGNED_CHROMIUM"}
python3 -I "$SMALL" list "mac-$CPU" "$KNOWN" "$FRAMEWORK" "$RES/chromium-files.txt"  # sealed with the app
"$SIGNER" app "$APP" --entitlements "$KIT/tools/package/app.entitlements" --signed "$FRAMEWORK" \
  --entitlements-for "Contents/Frameworks/$P_PROGRAM Helper (Renderer).app" "$KIT/tools/package/pages.entitlements"
# The launcher alone, as the app's executable: no game program in it.
[ -x "$APP/Contents/MacOS/$P_PROGRAM" ] || { echo "no $P_PROGRAM in the app" >&2; exit 1; }
python3 -I "$PARTS" nothing-else mac "$APP"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$APP/Contents/Info.plist")" = "$P_PROGRAM" ] || { echo "the app does not start the launcher" >&2; exit 1; }
# A copy started hidden: the hardened runtime stops what an unsigned build does.
step "the signed app started"
python3 -I "$KIT/tools/window/start_mac.py" "$APP" assets/launcher/pages "${P_PAGES:-own}"
# Notarizing: the app's own ticket stapled before it goes into the DMG, or the app a player drags out asks Apple online
# at its first open. Nothing may start the app before this: a launched bundle cannot be stapled (stapler error 73).
if [ "$NOTARIZE" = 1 ]; then step "notarizing the app"; "$SIGNER" notarize "$APP"; fi
echo "$WHAT" > "$READY"
fi
names=$(python3 -I "$SETTINGS" sh $B)
eval "$names"
trap 'rc=$?; [ $rc = 0 ] || echo "make_app.sh: the app itself is finished. To go on from it: the same command with --image (combined.sh: with --go-on)" >&2' EXIT

step "the DMG"
# The app and a link to Applications, compressed, signed.
DMG="$OUT/$P_STEM-mac-$CPU.dmg"
STAGE="build-mac/dmg"
rm -rf "$STAGE" "$DMG"
mkdir -p "$STAGE"
cp -R "$APP" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
cp build-mac/README.txt "$STAGE/Read me.txt"
# No local path or user name in anything shipped.
python3 -I "$KIT/tools/package/check_paths.py" "$STAGE" --known "$KNOWN"
# LZMA: every macOS that runs it reads it, and it is 40 MB smaller.
# On a busy Mac it may stop with "Resource busy", minutes after it worked: five tries for that, none for anything else.
for try in 1 2 3 4 5; do
  if hdiutil create -volname "$P_MAC_APP" -srcfolder "$STAGE" -ov -fs APFS -format ULMO "$DMG" > build-mac/image.log 2>&1; then break; fi
  cat build-mac/image.log >&2
  if [ $try = 5 ] || ! grep -q "Resource busy" build-mac/image.log; then echo "make_app.sh: no image (try $try)" >&2; exit 1; fi
  sleep $((try * PAUSE))
done

# The DMG signed; when notarizing, its ticket stapled to it, Gatekeeper's verdict checked, and
# a rejection stops the build with Apple's log.
step "signing the DMG"
"$SIGNER" dmg "$DMG"
# The app as a player gets it, inside the DMG: its own ticket there.
if [ "$NOTARIZE" = 1 ]; then
  MNT=$(mktemp -d)
  hdiutil attach -nobrowse -readonly -mountpoint "$MNT" "$DMG" >/dev/null
  ok=0; xcrun stapler validate "$MNT/$(basename "$APP")" >/dev/null && ok=1
  hdiutil detach "$MNT" >/dev/null || hdiutil detach -force "$MNT" >/dev/null
  rmdir "$MNT" 2>/dev/null || true
  [ "$ok" = 1 ] || { echo "the app inside the DMG carries no stapled ticket" >&2; exit 1; }
  echo "the app inside the DMG: its ticket stapled"
fi
step "the small package"  # from the finished app, its ticket in it
python3 -I "$SMALL" make "mac-$CPU" "$APP" "${DMG%.dmg}.update" "build-mac/small-mac-$CPU.json"
python3 -I "$SMALL" check "mac-$CPU" "${DMG%.dmg}.update" "$DMG" "build-mac/small-mac-$CPU.json"
echo "App: $APP"
echo "DMG: $DMG"
