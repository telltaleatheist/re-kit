#!/bin/bash
# What in_app.sh puts into an app: Chromium's framework, the window's library and the program of Chromium's other processes.
#   frameworks.sh TO FRAMEWORK LIBRARY HELPER
set -euo pipefail
to=$1 framework=$2 library=$3 helper=$4
mkdir -p "$to"
rm -rf "$to"/*.app  # helper apps an older build put here
fw="$to/$(basename "$framework")"
if [ ! -d "$fw" ]; then  # its files don't change but with its version
  ditto "$framework" "$fw.part"
  find "$fw.part/Resources" -name '*.lproj' -type d ! -name en.lproj -prune -exec rm -rf {} +
  # The software 3D library: with no graphics card the pages are drawn by the processor without it.
  rm -f "$fw.part/Libraries/libvk_swiftshader.dylib" "$fw.part/Libraries/vk_swiftshader_icd.json" "$fw.part/Libraries/libvulkan.dylib"
  mv "$fw.part" "$fw"
fi
cp -f "$library" "$to/"
cp -f "$helper" "$to/window-helper"
