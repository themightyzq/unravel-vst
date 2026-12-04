#!/bin/bash
# FAST tier — every commit. Runs the version gate, builds the test programs CTest knows about (into
# build-check/, arm64, Release optimisation without link-time optimisation, never installed) and
# runs CTest, through the shared Release kit (tools/release-kit/).
# Before a `dv commit` that changes this folder, the JUCE repo's .dvhooks/pre-commit runs it (through
# the JUCE root's tools/check.sh --hook); zq-commit-gate runs it before Claude's dv and git commits.
# Template: ~/Projects/_policy/check-sh-template.sh. Full tier: ../CLAUDE.md, "Verification tiers".
set -u
cd "$(dirname "$0")/.." || exit 2
# Diversion runs the hook once per chunk of a large commit, in parallel, and two builds into
# one build-check/ tree corrupt each other. Take turns; a lock left by a killed run is cleared
# after 10 minutes. (build-check.lock/ sits beside build-check/ and is ignored with it.)
lock=build-check.lock
until mkdir "$lock" 2>/dev/null; do
  [ -n "$(find "$lock" -maxdepth 0 -mmin +10 2>/dev/null)" ] && rmdir "$lock" 2>/dev/null
  sleep 1
done
trap 'rmdir "$lock" 2>/dev/null' EXIT
fail=0
step() {
  local name="$1"; shift
  local log; log="$(mktemp -t fastcheck)"; local t0=$SECONDS
  if "$@" >"$log" 2>&1; then
    printf '  ok    %-44s %3ss\n' "$name" "$((SECONDS - t0))"
  else
    local rc=$?
    printf '  FAIL  %-44s %3ss (exit %s)\n' "$name" "$((SECONDS - t0))" "$rc"
    tail -20 "$log" | sed 's/^/        /'
    fail=1
  fi
  rm -f "$log"
}
echo "fast check: $(basename "$PWD")"
# ---- project steps ----
# The build block is the Release kit's (tools/release-kit/juce-check.sh, a synced copy of the JUCE
# workspace master: never edit it here): RelWithDebInfo carrying Release's -O3 (no link-time
# optimisation, which made every relink slow), Ninja when installed, arm64, in build-check/. The
# program list comes from CTest itself, so a new test needs no edit here. The full tier still
# builds real Release.
. tools/release-kit/juce-check.sh
step "version agrees (CMake, CHANGELOG, README)" tools/version_gate.sh
step "configure build-check (first run only)" zqk_configure
step "build the CTest programs" zqk_build_tests
step "ctest" zqk_ctest
# ----------------------------------------------------------
if [ "$fail" -ne 0 ]; then echo "FAST CHECK FAILED"; exit 1; fi
echo "FAST CHECK PASSED"
