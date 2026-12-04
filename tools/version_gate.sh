#!/bin/bash
# Version gate (fast tier): the version in CMakeLists.txt (what hosts and the About box show)
# must also be a "## [x.y.z]" heading in CHANGELOG.md and be mentioned in README.md, so a release
# that bumps one and forgets the others fails before it is committed (ZQ, 2026-11-19).
# Usage: tools/version_gate.sh [project-root]   (default: this script's project). Exit 0 = agree.
set -u
root="${1:-$(cd "$(dirname "$0")/.." && pwd)}"
fail=0
bad() { echo "version gate: $1"; fail=1; }

v=$(sed -n 's/^project(Unravel VERSION \([0-9][0-9.]*\)).*/\1/p' "$root/CMakeLists.txt")
[ -n "$v" ] || { echo "version gate: no project(Unravel VERSION x.y.z) in CMakeLists.txt"; exit 1; }

grep -qF "## [$v]" "$root/CHANGELOG.md" 2>/dev/null || bad "CHANGELOG.md has no \"## [$v]\" heading"
# Whole version only: 1.7.0 must not be satisfied by 1.7.01, 11.7.0 or 1.7.0.1.
ve=$(printf '%s' "$v" | sed 's/\./\\./g')
grep -qE "(^|[^0-9.])v?$ve([^0-9.]|\.([^0-9]|$)|$)" "$root/README.md" 2>/dev/null || bad "README.md never mentions $v"

if [ "$fail" -ne 0 ]; then exit 1; fi
echo "version gate: $v agrees in CMakeLists.txt, CHANGELOG.md and README.md"
