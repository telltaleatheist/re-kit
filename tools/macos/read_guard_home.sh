#!/bin/sh
# Makes the stand-in home search_on_the_mac_reads_downloads_and_no_other_protected_folder reads under
# REKIT_READ_GUARD (BT-103): a known download in Downloads, the Desktop, Documents and iCloud Drive, a game folder in a
# Whisky bottle under Library/Containers and one in a CrossOver bottle. Made outside the sandbox, which kills any look
# into the guarded ones.
#   tools/macos/read_guard_home.sh <new folder>
[ $# -eq 1 ] && [ ! -e "$1" ] || { echo "usage: $0 <new folder>" >&2; exit 2; }
for d in Downloads Desktop Documents "Library/Mobile Documents"; do
  mkdir -p "$1/$d" && dd if=/dev/zero of="$1/$d/Mechcom_gold.nrg" bs=1000 count=1 2>/dev/null || exit 1
done
mkdir -p "$1/Library/Containers/com.isaacmarovitz.Whisky/Bottles/b1/drive_c/Mechcom" \
  "$1/Library/Application Support/CrossOver/Bottles/b2/drive_c/Mechcom"
