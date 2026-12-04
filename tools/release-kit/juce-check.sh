# ZQ SFX Release kit: the fast-check build steps shared by every JUCE Product.
# Not run on its own: a Product's tools/check.sh sources it and calls the three functions through
# its own `step` function:
#   . tools/release-kit/juce-check.sh
#   step "configure build-check (first run only)" zqk_configure
#   step "build the CTest programs"               zqk_build_tests
#   step "ctest"                                  zqk_ctest
# Master copy: tools/release-kit/ in the JUCE workspace; Products carry identical copies.
# Settings: ZQK_ROOT (default: the folder above this kit's tools/), ZQK_CONF (default
# tools/release.conf), ZQK_BUILD_DIR (default build-check), ZQK_DRY_RUN=1 prints the cmake command
# instead of running it. Extra CTest arguments come from the conf's ctest_args line.
# Bash 3.2 and GNU/BSD tools both.

ZQK_ROOT="${ZQK_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)}"
ZQK_CONF="${ZQK_CONF:-$ZQK_ROOT/tools/release.conf}"
ZQK_BUILD_DIR="${ZQK_BUILD_DIR:-build-check}"
ZQK_CFG=RelWithDebInfo
case "${BASH_SOURCE[0]}" in */*) ZQK_KIT="$(cd "${BASH_SOURCE[0]%/*}" && pwd)" ;; *) ZQK_KIT="$(pwd)" ;; esac

# Runs a command, or only prints it (arguments holding spaces in double quotes) in a dry run.
zqk_run() {
  if [ "${ZQK_DRY_RUN:-0}" = 1 ]; then
    local a out=""
    for a in "$@"; do
      case "$a" in *" "*) out="$out \"$a\"" ;; *) out="$out $a" ;; esac
    done
    echo "${out# }"
  else
    "$@"
  fi
}

# One conf value, read by the kit's own parser (zq-release conf-get), so this file and the zip
# commands cannot disagree about the conf. A conf error (or a missing conf) prints its message and
# returns non-zero, which fails the step that called us.
zqk_conf_value() {
  "$ZQK_KIT/zq-release" conf-get --conf "$ZQK_CONF" "$1"
}

# RelWithDebInfo carrying Release's flags (-O3 -DNDEBUG, no -g): Release optimisation without JUCE's
# link-time optimisation, which only the Release config switches on and which made every relink of a
# test program slow. The full tier still builds real Release. Ninja when installed: with many test
# programs, Make spends tens of seconds only checking them.
# The folder CMake builds from: where the conf's cmake line points (plugin/ for Broken), else the
# mirror root itself. Nested Products keep their build-check inside that folder.
zqk_src() {
  local cm; cm="$(zqk_conf_value cmake)" || return 1
  case "$cm" in */*) printf '%s\n' "$ZQK_ROOT/${cm%/*}" ;; *) printf '%s\n' "$ZQK_ROOT" ;; esac
}

zqk_configure() {
  local src; src="$(zqk_src)" || return 1
  [ -f "$src/$ZQK_BUILD_DIR/CMakeCache.txt" ] && return 0
  local opt="-O3 -DNDEBUG" gen=()
  command -v ninja >/dev/null 2>&1 && gen=(-G Ninja)
  zqk_run cmake -S "$src" -B "$src/$ZQK_BUILD_DIR" ${gen[@]+"${gen[@]}"} \
    -DCMAKE_BUILD_TYPE=$ZQK_CFG -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_C_FLAGS_RELWITHDEBINFO="$opt" -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="$opt" \
    -DCMAKE_OBJC_FLAGS_RELWITHDEBINFO="$opt" -DCMAKE_OBJCXX_FLAGS_RELWITHDEBINFO="$opt"
}

# The CMake target behind each CTest entry, read from its command line. Test names are not target
# names: Catch2 lists one entry per test case (or <target>_NOT_BUILT before the first build), and a
# JUCE console app lives at <target>_artefacts/<config>/<product name>. Commands outside the build
# folder (cmake -P, python) need no build and are skipped.
zqk_test_targets() {
  local src bdir line rest exe cand word t
  src="$(zqk_src)" || return 1
  bdir="$(cd "$src/$ZQK_BUILD_DIR" && pwd)" || return 1
  # A built program is listed as "Test command: <path> <args>", an unbuilt one as
  # "Could not find executable <path>". The path may hold spaces (a project folder can), so the
  # arguments are cut off by finding which leading words name a real file, not by splitting.
  ctest --test-dir "$bdir" -N -V | while IFS= read -r line; do
    case "$line" in
      *"Test command: "*)
        rest="${line#*Test command: }"; exe=""; cand=""
        case "$rest" in
          # The target is named by the folder, so the arguments after it do not matter.
          "$bdir"/*_artefacts/*|*_NOT_BUILT*) exe="$rest" ;;
          *)
            set -f
            for word in $rest; do
              cand="${cand:+$cand }$word"
              if [ -f "$cand" ]; then exe="$cand"; break; fi
            done
            set +f
            [ -n "$exe" ] || exe="${rest%% *}" ;;
        esac ;;
      *"Could not find executable "*) exe="${line#*Could not find executable }" ;;
      *) continue ;;
    esac
    case "$exe" in
      *_NOT_BUILT*) basename "${exe%%_NOT_BUILT*}" ;;
      "$bdir"/*_artefacts/*) t="${exe#"$bdir"/}"; basename "${t%%_artefacts/*}" ;;
      "$bdir"/*) basename "$exe" ;;
    esac
  done | sort -u
}

zqk_build_tests() {
  local src targets; src="$(zqk_src)" || return 1
  targets="$(zqk_test_targets)" || return 1
  [ -n "$targets" ] || { echo "CTest lists no tests in $ZQK_BUILD_DIR"; return 1; }
  echo "targets:" $targets
  # shellcheck disable=SC2086
  cmake --build "$src/$ZQK_BUILD_DIR" --config "$ZQK_CFG" --parallel "${ZQK_JOBS:-10}" --target $targets
}

# ctest_args is plain words: quotes inside it are not understood, and glob characters are passed
# through literally (globbing is off while it is expanded, in a subshell so the caller keeps its own).
zqk_ctest() {
  local src extra; src="$(zqk_src)" || return 1
  extra="$(zqk_conf_value ctest_args)" || return 1
  (
    set -f
    # shellcheck disable=SC2086
    ctest --test-dir "$src/$ZQK_BUILD_DIR" -C "$ZQK_CFG" --output-on-failure --no-tests=error $extra
  )
}
