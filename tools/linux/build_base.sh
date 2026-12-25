#!/bin/bash
# The system the Linux packages are built on: Ubuntu 22.04, in a folder. A program needs at least the glibc and the C++
# library it was built with, so what is built here starts on Ubuntu 22.04, Debian 12 and everything newer (docs/linux-base.md).
# No root and no Docker: user namespaces only (WSL has them).
#
#   build_base.sh BASE make [DEBS]                makes the base in the folder BASE; the packages it downloads are kept
#                                                 in DEBS and taken from there the next time (checked each time)
#   build_base.sh BASE [--show DIR]... run CMD... runs CMD inside, in this folder, with this folder and each DIR visible
#                                                 at their own paths
#   build_base.sh BASE check DIR                  every program and library in DIR: none asks for a newer glibc or C++
#                                                 library than the base's own, else it ends with 1
set -euo pipefail

# Ubuntu's own base archive, by its published checksum (SHA256SUMS there is signed by Ubuntu's CD image key), and the
# packages as they were on one day: apt checks their signatures with the keys in the base.
NAME=ubuntu-base-22.04.5-base-amd64.tar.gz
URL=https://cdimage.ubuntu.com/ubuntu-base/releases/22.04/release/$NAME
SUM=242cd8898b33ea806ef5f13b1076ed7c76f9f989d18384452f7166692438ff1a
DAY=20261215T000000Z
SNAPSHOT=https://snapshot.ubuntu.com/ubuntu/$DAY

TOOLS="ca-certificates curl g++-12 binutils cmake ninja-build pkg-config python3 file git make patch xz-utils zip unzip nasm
  glslang-tools"
# What SDL looks for: a part whose headers are missing is left out without an error, so these are the parts our packages
# have (docs/linux-base.md: how the parts are compared).
SDL="libasound2-dev libpulse-dev libpipewire-0.3-dev libjack-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev
  libxfixes-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev
  libdrm-dev libgbm-dev libgl1-mesa-dev libgles2-mesa-dev libegl1-mesa-dev libdbus-1-dev libudev-dev"
# Ubuntu 24.04's headers for two of them, name | place in the archive | sha256: SDL leaves out what the headers don't know,
# and 22.04's Wayland doesn't know a screen's scale from the desktop, a wheel's small steps or a window that is hidden.
# SDL loads both libraries itself, from the player's system, and does without what an older one lacks.
HEADERS=(
  "wayland|pool/main/w/wayland/libwayland-dev_1.22.0-2.1build1_amd64.deb|7e03d8f017d364c7e08d3e294f53ec993e9ffd71e4975cbad11ad07f55047ebe"
  "libdecor|pool/main/libd/libdecor-0/libdecor-0-dev_0.2.2-1build2_amd64.deb|2ca2e75fb606fa224538ebb45e49707736a139680a2778bf4912e9efbdf11cef"
)
# A newer CMake beside Ubuntu's 3.22, in /opt/cmake, only for a build that names it (docs/linux-base.md): its maker's own
# archive, by its published checksum (cmake-3.31.6-SHA-256.txt there).
CMAKE=cmake-3.31.6-linux-x86_64.tar.gz
CMAKE_URL=https://github.com/Kitware/CMake/releases/download/v3.31.6/$CMAKE
CMAKE_SUM=5a1133ff103c71eb5120e2cc3de922733e7d8a26a98ae716397e8676adb367bf
# What Chromium's library loads: the package carries copies of these (tools/window/libraries.py).
CHROMIUM="libnss3 libnspr4 libglib2.0-0 libatk1.0-0 libatk-bridge2.0-0 libatspi2.0-0 libcups2 libxcomposite1 libxdamage1
  libgbm1 libexpat1 libcairo2 libpango-1.0-0 libudev1 libasound2"

usage() { sed -n '2,13p' "$0" >&2; exit 2; }
BASE="${1:-}"; [ -n "$BASE" ] || usage; shift
SHOW=("$PWD")
while [ "${1:-}" = --show ]; do SHOW+=("$(cd "$2" && pwd)"); shift 2; done
DO="${1:-}"; [ -n "$DO" ] || usage; shift

# yes|no (the network), then the command, as the namespace's own root. The user's name stays the real one: the packages'
# checks look for it in what they ship (check_paths.py).
inside() {
  local net="$1"; shift
  local flags=-rmpf; [ "$net" = yes ] || flags=-rmpfn
  local list; list=$(printf '%s\n' "${SHOW[@]}")
  # The values go in as arguments, never into the text of the script.
  # shellcheck disable=SC2016
  unshare "$flags" --mount-proc sh -c '
    set -e
    R=$1 AT=$2 LIST=$3 NAME=$4; shift 4
    mount --rbind /dev "$R/dev"; mount -t proc proc "$R/proc"; mount -t tmpfs tmpfs "$R/tmp"; mkdir -p "$R/home/$NAME"
    printf "%s\n" "$LIST" | while IFS= read -r d; do
      [ -z "$d" ] || { mkdir -p "$R$d"; mount --rbind "$d" "$R$d"; }
    done
    exec chroot "$R" /usr/bin/env -i HOME="/home/$NAME" USER="$NAME" LOGNAME="$NAME" \
      PATH=/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin LC_ALL=C.UTF-8 LANG=C.UTF-8 \
      DEBIAN_FRONTEND=noninteractive TAR_OPTIONS=--no-same-owner \
      PKG_CONFIG_PATH=/opt/headers ${JOBS:+"JOBS=$JOBS" "CMAKE_BUILD_PARALLEL_LEVEL=$JOBS"} \
      sh -c "cd \"\$1\" && shift && exec \"\$@\"" in "$AT" "$@"
  ' base "$BASE" "$AT" "$list" "$(id -un)" "$@"
}

newest() {  # FILE PREFIX: the newest version of it that FILE asks for
  { readelf -V "$1" 2>/dev/null | sed -n '/^Version needs/,$p' | grep -oE "\b$2_[0-9]+(\.[0-9]+)+" || true; } | sort -uV | tail -1
}

fetch() {  # URL FILE SHA256
  curl -sSfL --retry 3 -o "$2" "$1"
  local got; got=$(sha256sum "$2" | cut -d' ' -f1)
  [ "$got" = "$3" ] || { rm -f "$2"; echo "$1: sha256 $got, pinned $3: refused" >&2; exit 1; }
}

AT="$PWD"
case "$DO" in
make)
  [ ! -e "$BASE" ] || { echo "build_base.sh: $BASE is there already" >&2; exit 1; }
  DEBS=; if [ -n "${1:-}" ]; then mkdir -p "$1"; DEBS=$(cd "$1" && pwd); fi
  mkdir "$BASE.part"; BASE=$(cd "$BASE.part" && pwd); SHOW=(); AT=/
  fetch "$URL" "$BASE/$NAME" "$SUM"
  tar -xzf "$BASE/$NAME" -C "$BASE" --no-same-owner --exclude='dev/*'; rm -f "$BASE/$NAME"
  rm -f "$BASE/etc/resolv.conf"; cp -L /etc/resolv.conf "$BASE/etc/resolv.conf"
  # The archive's day is served over https only, and the base has no certificates yet: this system's, for apt alone.
  cp -L /etc/ssl/certs/ca-certificates.crt "$BASE/etc/apt/first-certificates.crt"
  for p in jammy jammy-updates jammy-security; do echo "deb $SNAPSHOT $p main universe"; done > "$BASE/etc/apt/sources.list"
  # One user only in here: apt can't change to its own, and dpkg's owners are pretended (fakeroot).
  cat > "$BASE/etc/apt/apt.conf.d/90base" <<'C'
APT::Sandbox::User "root";
APT::Install-Recommends "false";
Acquire::https::CaInfo "/etc/apt/first-certificates.crt";
Acquire::Retries "3";
Dpkg::Use-Pty "0";
C
  if [ -n "$DEBS" ]; then find "$DEBS" -maxdepth 1 -name '*.deb' -exec cp -t "$BASE/var/cache/apt/archives" {} +; fi
  inside yes apt-get -qq update
  inside yes apt-get -qq -y install fakeroot
  # shellcheck disable=SC2086
  inside yes env FAKEROOTDONTTRYCHOWN=1 fakeroot apt-get -qq -y install $TOOLS $SDL $CHROMIUM
  mkdir -p "$BASE/opt/headers"
  for h in "${HEADERS[@]}"; do
    IFS='|' read -r name place sum <<< "$h"
    fetch "$SNAPSHOT/$place" "$BASE/opt/headers/$name.deb" "$sum"
    dpkg-deb -x "$BASE/opt/headers/$name.deb" "$BASE/opt/headers/$name"; rm -f "$BASE/opt/headers/$name.deb"
    for pc in "$BASE/opt/headers/$name"/usr/lib/x86_64-linux-gnu/pkgconfig/*.pc; do  # its headers, the base's library
      sed "s|^includedir=.*|includedir=/opt/headers/$name/usr/include|" "$pc" > "$BASE/opt/headers/$(basename "$pc")"
    done
  done
  fetch "$CMAKE_URL" "$BASE/opt/$CMAKE" "$CMAKE_SUM"
  mkdir "$BASE/opt/cmake"; tar -xzf "$BASE/opt/$CMAKE" -C "$BASE/opt/cmake" --no-same-owner --strip-components=1
  rm -f "$BASE/opt/$CMAKE"
  for p in cc=gcc c++=g++ gcc=gcc g++=g++; do ln -s "/usr/bin/${p#*=}-12" "$BASE/usr/local/bin/${p%=*}"; done
  audit=$(inside no dpkg --audit); [ -z "$audit" ] || { echo "$audit" >&2; exit 1; }
  if [ -n "$DEBS" ]; then find "$BASE/var/cache/apt/archives" -maxdepth 1 -name '*.deb' -exec cp -t "$DEBS" {} +; fi
  inside no apt-get clean
  inside no dpkg-query -W > "$BASE/packages.txt"
  mv "$BASE" "${BASE%.part}"
  echo "base: ${BASE%.part} ($(wc -l < "${BASE%.part}/packages.txt") packages of $DAY)"
  ;;
run)
  BASE=$(cd "$BASE" && pwd); [ $# -gt 0 ] || usage
  inside yes "$@"
  ;;
check)
  BASE=$(cd "$BASE" && pwd); DIR="${1:?check which folder?}"
  L="$BASE/usr/lib/x86_64-linux-gnu"
  has() { strings -a "$1" | grep -xE "$2_[0-9]+(\.[0-9]+)+" | sort -uV | tail -1; }
  GLIBC=$(has "$L/libc.so.6" GLIBC); GLIBCXX=$(has "$L/libstdc++.so.6" GLIBCXX); CXXABI=$(has "$L/libstdc++.so.6" CXXABI)
  n=0; bad=0; top_c=GLIBC_0; top_x=GLIBCXX_0
  while IFS= read -r -d '' f; do
    [ "$(head -c4 "$f" | od -An -tx1 | tr -d ' ')" = 7f454c46 ] || continue
    n=$((n + 1))
    for p in GLIBC GLIBCXX CXXABI; do
      v=$(newest "$f" $p); [ -n "$v" ] || continue
      if [ "$(printf '%s\n%s\n' "$v" "${!p}" | sort -V | tail -1)" != "${!p}" ]; then
        echo "${f#"$DIR"/} needs $v, newer than ${!p}" >&2; bad=1
      fi
      case $p in
        GLIBC) top_c=$(printf '%s\n%s\n' "$v" "$top_c" | sort -V | tail -1) ;;
        GLIBCXX) top_x=$(printf '%s\n%s\n' "$v" "$top_x" | sort -V | tail -1) ;;
      esac
    done
  done < <(find "$DIR" -type f -print0)
  [ "$n" -gt 0 ] && [ "$top_c" != GLIBC_0 ] || { echo "check: nothing in $DIR that asks for a glibc" >&2; exit 1; }
  echo "$n programs and libraries: they ask for at most $top_c and $top_x (the base: $GLIBC, $GLIBCXX)"
  exit $bad
  ;;
*) usage ;;
esac
