#!/usr/bin/env bash
# Usage: Scripts/check_release_zip.sh [--expect N] <zip>...
#   --expect N  each zip must hold exactly N programs (3 for Unravel's macOS zip: VST3, AU, app),
#               so a zip missing a format also fails.
#
# Why: Unravel v1.6.0's macOS zip lost the Unix "executable" flag on its three programs
# (Contents/MacOS/Unravel in the .vst3, .component and .app), so the app could not start
# (audit item X4). A zip made from a CI artifact does this; ditto keeps the flag. This reads
# each zip's own listing and fails if any program inside lacks the owner-execute bit, so a
# bad zip is caught before it is published.
set -euo pipefail

expect=""
if [ "${1:-}" = "--expect" ]; then
  expect="${2:-}"
  case "$expect" in ''|*[!0-9]*) echo "usage: $0 [--expect N] <zip>..." >&2; exit 2 ;; esac
  shift 2
fi
if [ "$#" -lt 1 ]; then
  echo "usage: $0 [--expect N] <zip>..." >&2
  exit 2
fi

bad=0
for zip in "$@"; do
  if [ ! -f "$zip" ]; then echo "FAIL $zip: no such file"; bad=1; continue; fi
  programs=0
  broken=0
  # zipinfo -l: mode is the first column, the path the last.
  while IFS= read -r line; do
    mode="${line%% *}"
    path="${line##* }"
    case "$path" in
      __MACOSX/*|*/._*|._*) ;; # macOS metadata side-files, not programs
      */Contents/MacOS/*)
        case "$mode" in
          -*)
            programs=$((programs + 1))
            if [ "${mode:3:1}" != "x" ]; then
              echo "FAIL $zip: $path is not executable ($mode)"
              broken=1
            fi ;;
        esac ;;
    esac
  done < <(zipinfo -l "$zip" 2>/dev/null)
  if [ "$programs" -eq 0 ]; then
    echo "FAIL $zip: no program (Contents/MacOS/...) inside"
    broken=1
  elif [ -n "$expect" ] && [ "$programs" -ne "$expect" ]; then
    echo "FAIL $zip: $programs program(s) inside, expected $expect"
    broken=1
  fi
  if [ "$broken" -eq 0 ]; then
    echo "ok   $zip: $programs program(s) executable"
  else
    bad=1
  fi
done
exit "$bad"
