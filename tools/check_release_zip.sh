#!/bin/bash
# Usage: tools/check_release_zip.sh [--expect N] <zip>...
#   --expect N  each zip must hold exactly N programs (3 for Unravel's macOS zip: VST3, AU, app).
#
# Why: Unravel v1.6.0's macOS zip lost the Unix "executable" flag on its three programs, so the
# app could not start (audit item X4). The Release kit's verify-zip (tools/release-kit/, settings
# in tools/release.conf) checks that every bundle and licence is inside and every program is
# executable. --expect, Unravel's own extra, also fails a zip with an unexpected program count.
# Needs macOS (the kit unpacks with ditto). Exit 0 = every zip is fine, 1 = a check failed, 2 = usage.
set -u
here="$(cd "$(dirname "$0")" && pwd)"
expect=""
if [ "${1:-}" = "--expect" ]; then
  expect="${2:-}"
  case "$expect" in ''|*[!0-9]*) echo "usage: $0 [--expect N] <zip>..." >&2; exit 2 ;; esac
  shift 2
fi
[ "$#" -ge 1 ] || { echo "usage: $0 [--expect N] <zip>..." >&2; exit 2; }

bash "$here/release-kit/zq-release" verify-zip --conf "$here/release.conf" "$@"
rc=$?
[ "$rc" -ne 2 ] || exit 2
if [ -n "$expect" ]; then
  for zip in "$@"; do
    [ -f "$zip" ] || continue   # verify-zip already reported it
    # One name per line; a program is a file directly under a bundle's Contents/MacOS/.
    n=$(zipinfo -1 "$zip" 2>/dev/null | grep -v -E '(^|/)(__MACOSX/|\._)' | grep -c -E '/Contents/MacOS/[^/]+$')
    if [ "$n" -ne "$expect" ]; then
      echo "check_release_zip: $zip holds $n program(s), expected $expect"; rc=1
    fi
  done
fi
exit "$rc"
