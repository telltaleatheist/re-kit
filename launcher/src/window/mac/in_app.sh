#!/bin/bash
# The window put into an app: frameworks.sh's folder into Contents/Frameworks, and Chromium's helper apps.
#   in_app.sh FILES APP PROGRAM
# PROGRAM: the app's own executable. Chromium finds its helpers by that name: "PROGRAM Helper", for a page's process
# "PROGRAM Helper (Renderer)" and for a graphics process that may draw 3D by the processor "PROGRAM Helper (GPU)". So only
# the page's may be allowed to make code as it is signed.
set -euo pipefail
files=$1 to="$2/Contents/Frameworks" program=$3 here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$to"
rm -rf "$to"/*" Helper"*.app
ditto "$files" "$to"
rm -f "$to/window-helper"
for kind in "" " (GPU)" " (Renderer)"; do
  name="$program Helper$kind" h="$to/$program Helper$kind.app/Contents"
  mkdir -p "$h/MacOS"
  sed -e "s/@NAME@/$name/g" -e "s/@KIND@/$(printf '%s' "$kind" | tr -d ' ()' | tr 'A-Z' 'a-z' | sed 's/^./.&/')/g" "$here/Helper.plist.in" > "$h/Info.plist"
  cp -f "$files/window-helper" "$h/MacOS/$name"
done
