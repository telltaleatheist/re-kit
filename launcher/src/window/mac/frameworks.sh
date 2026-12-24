#!/bin/bash
# What an app with the window has in Contents/Frameworks: Chromium's framework, its helper apps and the window's library.
#   frameworks.sh TO FRAMEWORK LIBRARY HELPER
set -euo pipefail
to=$1 framework=$2 library=$3 helper=$4 here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$to"
fw="$to/$(basename "$framework")"
if [ ! -d "$fw" ]; then  # its files don't change but with its version
  ditto "$framework" "$fw.part"
  find "$fw.part/Resources" -name '*.lproj' -type d ! -name en.lproj -prune -exec rm -rf {} +
  # The software 3D library: with no graphics card the pages are drawn by the processor without it.
  rm -f "$fw.part/Libraries/libvk_swiftshader.dylib" "$fw.part/Libraries/vk_swiftshader_icd.json" "$fw.part/Libraries/libvulkan.dylib"
  mv "$fw.part" "$fw"
fi
cp -f "$library" "$to/"
# Chromium looks for " (GPU)" and " (Renderer)" by name; everything else is the plain one.
for kind in "" " (GPU)" " (Renderer)"; do
  name="Launcher Window Helper$kind" h="$to/Launcher Window Helper$kind.app/Contents"
  mkdir -p "$h/MacOS"
  sed -e "s/@NAME@/$name/g" -e "s/@KIND@/$(printf '%s' "$kind" | tr -d ' ()' | tr 'A-Z' 'a-z' | sed 's/^./.&/')/g" "$here/Helper.plist.in" > "$h/Info.plist"
  cp -f "$helper" "$h/MacOS/$name"
done
