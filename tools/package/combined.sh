#!/bin/bash
# A launcher's package for this platform (docs/make-a-launcher.md, 13): from a vX.Y.Z tag, built in a clean worktree of its own,
# into build-pkg/dist/<platform>/, named after family.json's first self_stems:
#   <Stem><v>-mac-arm64.dmg, -mac-intel.dmg / -linux.AppImage    the launcher; it downloads each game from the game's own release
#   the same with .update                                        without Chromium's own files, for a launcher that has them
# and their SHA256SUMS (tools/list/sums.py; again over every platform's files once collected).
#
# In the launcher's own folder, with an unpacked CEF (launcher/src/window/CMakeLists.txt says which):
#   extern/re-kit/tools/package/combined.sh mac <ref> --deps --cef <CEF for arm64> <CEF for Intel>
#   RE_LINUX_BASE=<base> extern/re-kit/tools/package/combined.sh linux <ref> PREFIX TOOLS CEF
#        (make-appimage.sh's, run in the kit's Ubuntu 22.04, docs/linux-base.md; in WSL)
# After a stop on the Mac: the same command with --go-on. It keeps the worktree, a package that is done and an app that is.
#
# The ref: the tag for a release (v1.6.1); any commit for a check (origin/main). The worktree is build-pkg/main
# (ours, replaced each run); the deps (build-deps/, PREFIX) are linked or passed.
set -euo pipefail
KIT=$(cd "$(dirname "$0")/../.." && pwd)
. "$KIT/tools/package/err_trap.sh"
names=$(python3 -I "$KIT/tools/package/settings.py" sh)
eval "$names"
ROOT="$PWD"
PLATFORM="${1:?mac or linux}"
REF="${2:?the ref (a vX.Y.Z tag)}"
shift 2
case "$PLATFORM" in mac|linux) ;; *) echo "mac or linux, not $PLATFORM" >&2; exit 2 ;; esac
CEFS=()
EXTRA=()
GO_ON=""
while [ $# -gt 0 ]; do
  if [ "$PLATFORM" = mac ] && [ "$1" = --cef ]; then
    CEFS=("$(cd "${2:?--cef <arm64> <Intel>}" && pwd)" "$(cd "${3:?--cef <arm64> <Intel>}" && pwd)"); shift 3
  elif [ "$PLATFORM" = mac ] && [ "$1" = --go-on ]; then GO_ON=1; shift
  else EXTRA+=("$1"); shift; fi
done
if [ "$PLATFORM" = linux ]; then  # absolute, for the worktree
  [ ${#EXTRA[@]} = 3 ] || { echo "linux needs PREFIX, TOOLS and CEF (make-appimage.sh's)" >&2; exit 2; }
  [ -d "${RE_LINUX_BASE:-}" ] || { echo "RE_LINUX_BASE: the folder of the kit's build_base.sh (its docs/linux-base.md)" >&2; exit 2; }
  EXTRA=("$(cd "${EXTRA[0]}" && pwd)" "$(cd "${EXTRA[1]}" && pwd)" "$(cd "${EXTRA[2]}" && pwd)")
elif [ ${#CEFS[@]} = 0 ]; then echo "mac needs --cef <CEF for arm64> <CEF for Intel>" >&2; exit 2; fi
W="$ROOT/build-pkg"
OUT="$W/dist/$PLATFORM"
mkdir -p "$W"

step "a clean worktree at $REF"
# A clean worktree at the ref in build-pkg/main: an earlier one of ours removed first (only this path).
dir="$W/main"
if [ -n "$GO_ON" ]; then
  [ "$(git -C "$dir" rev-parse HEAD)" = "$(git rev-parse "$REF^{commit}")" ] || { echo "--go-on: $dir isn't at $REF" >&2; exit 1; }
else
if [ -e "$dir" ]; then
  git worktree remove --force "$dir" 2>/dev/null || { echo "$dir is not a worktree of ours: remove it yourself" >&2; exit 1; }
fi
git worktree prune
git worktree add --detach "$dir" "$REF" >/dev/null
# extern/re-kit; a checkout whose .git/config points it at a local clone (the kit's developers) is allowed
# that clone (git refuses the file transport for submodules by default).
git -C "$dir" -c protocol.file.allow=always submodule update --init --quiet
# The deps the package scripts read from the checkout (build_deps.sh's), linked in.
if [ -d "$ROOT/build-deps" ]; then ln -s "$ROOT/build-deps" "$dir/build-deps"; fi
fi
echo "main: $(git -C "$dir" describe --tags --always --dirty) ($(git -C "$dir" rev-parse --short HEAD))"
THERE="$dir/extern/re-kit/tools"  # the kit that commit goes with
[ -f "$THERE/package/combined.sh" ] || { echo "$REF is from before its kit had the package scripts: build it with its own" >&2; exit 1; }
step "the built-in list"
# The built-in games list is the live one, its pictures shipped: refused otherwise.
python3 -I "$THERE/list/check_catalog.py" "$dir"
[ -n "$GO_ON" ] || rm -rf "$OUT"
mkdir -p "$OUT"

# In the kit's Ubuntu 22.04 (its docs/linux-base.md): built here, it would ask for this system's glibc.
appimage() {
  local base="$THERE/linux/build_base.sh" show=(--show "$ROOT" --show "$(dirname "${EXTRA[0]}")") f
  for f in "${EXTRA[@]:1}"; do show+=(--show "$f"); done
  (cd "$dir" && "$base" "$RE_LINUX_BASE" "${show[@]}" run extern/re-kit/tools/package/make-appimage.sh "${EXTRA[@]}")
  "$base" "$RE_LINUX_BASE" check "$dir/build-linux-pkg/AppDir"
}
step "the $PLATFORM package"
if [ "$PLATFORM" = mac ]; then
  for a in 0:arm64 1:intel; do  # one after the other: each its own build
    cpu="${a#*:}" from=()
    if [ -n "$GO_ON" ]; then
      if [ -e "$OUT/done-$cpu" ]; then echo "mac-$cpu: done already"; continue; fi
      case "$(cat "$dir/build-mac/app-ready" 2>/dev/null || true)" in "mac-$cpu "*) from=(--image) ;; esac
    fi
    (cd "$dir" && extern/re-kit/tools/package/make_app.sh ${EXTRA[@]+"${EXTRA[@]}"} --cef "${CEFS[${a%%:*}]}" --cpu "$cpu" ${from[@]+"${from[@]}"})
    cp "$dir/build-mac/dist/$P_STEM"*-mac-"$cpu".{dmg,update} "$OUT/"
    python3 -I "$KIT/tools/package/next_offer.py" measured "mac-$cpu" "$dir/build-mac/dist" "$W/next-mac-$cpu.json" "$dir/build-mac/small-mac-$cpu.json" "$OUT"
    touch "$OUT/done-$cpu"
  done
  rm -f "$OUT"/done-*
else
  appimage
  cp "$dir/build-linux-pkg/dist/$P_STEM"*-linux.{AppImage,update} "$OUT/"
  python3 -I "$KIT/tools/package/next_offer.py" measured linux "$dir/build-linux-pkg/AppDir" "$W/next-linux.json" "$dir/build-linux-pkg/small-linux.json" "$OUT"
fi
step "the sums"
python3 -I "$KIT/tools/list/sums.py" "$OUT"
ls -l "$OUT"
