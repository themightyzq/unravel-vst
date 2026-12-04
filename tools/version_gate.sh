#!/bin/bash
# Version gate (fast tier): the version in CMakeLists.txt (what hosts and the About box show) must
# be the newest "## [x.y.z]" heading in CHANGELOG.md and be mentioned in README.md, so a release
# that bumps one and forgets the others fails before it is committed (ZQ, 2026-11-19).
# A thin wrapper: the check is the Release kit's (tools/release-kit/, settings in tools/release.conf).
# Usage: tools/version_gate.sh [project-root]   (default: this script's project). Exit 0 = agree.
root="${1:-$(cd "$(dirname "$0")/.." && pwd)}"
exec bash "$root/tools/release-kit/zq-release" version-gate --conf "$root/tools/release.conf"
