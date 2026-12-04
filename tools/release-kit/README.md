# ZQ SFX Release kit

One small kit that every Product uses to check its version, make its macOS release zips, check
those zips, and build its tests in the fast check. The kit holds the code; each Product holds
only a settings file, `tools/release.conf`, which the kit reads as plain data (it is never run).

This folder is the **master**, in the JUCE workspace. Each Product that has switched carries a
byte-identical copy at `<project dir>/tools/release-kit/`. Never edit a copy: change the master,
copy it out, and `tools/release-kit-check.sh` (part of the workspace fast check) fails when any
copy differs. Why: `docs/adr/0002-release-kit-shared-as-identical-copies.md`. Full spec:
`docs/superpowers/specs/2026-12-01-release-kit.md`.

## The three commands

```
tools/release-kit/zq-release version-gate [--conf <release.conf>]
tools/release-kit/zq-release make-zips    [--conf <release.conf>] <source-dir> <out-dir>
tools/release-kit/zq-release verify-zip   [--conf <release.conf>] [--source-dir <dir>] <zip>...
tools/release-kit/zq-release conf-get    [--conf <release.conf>] <key>
```

- `version-gate`: the version in CMake must be the HIGHEST release version among the CHANGELOG headings (every
  `## [x.y.z]` or `## <date> - vx.y.z:`, compared number by number so 0.10.0 beats 0.9.0, in any order; `## [Unreleased]` is skipped) and appear in the README (whole
  version only: `0.5.0` is not met by `0.5.0.1`, `0.5.01` or `10.5.0`).
- `make-zips`: builds every zip the conf lists from the built bundles in `<source-dir>`, with
  `ditto` so the executable flags survive, then checks each zip and deletes any that fails. It
  refuses an out-dir that already holds one of its zips.
- `verify-zip`: every bundle is inside, every program under `Contents/MacOS/` is executable, at
  least one program exists, and every licence file is there. A zip whose name the conf does not
  list fails.
  Each `.vst3`, `.component` or `.app` destination must be a folder holding a program of its own; with
  `--source-dir` (make-zips passes its own) a folder source must arrive as a folder and a file as a file;
  a licence folder must arrive as a non-empty folder, and a licence source missing on disk fails.
- `conf-get`: prints one conf value (empty when unset; `zip` prints one name per line) through the same
  parser as every other command, so a conf error is exit 2 here too. `juce-check.sh` and
  `release-kit-check.sh` read the conf only this way.
- `--conf` defaults to `release.conf` beside the kit folder. Relative paths in the conf are
  relative to the project dir (the folder holding `tools/`).
- Exit 0 = all clear, 1 = a check failed (one plain line each), 2 = wrong usage or a conf that
  cannot be trusted. Needs macOS `/bin/bash` 3.2 and `ditto` (zip commands only).

## juce-check.sh

Sourced by the Product's `tools/check.sh`, which calls the three functions through its own `step`:

```
. tools/release-kit/juce-check.sh
step "configure build-check (first run only)" zqk_configure
step "build the CTest programs"               zqk_build_tests
step "ctest"                                  zqk_ctest
```

It builds `RelWithDebInfo` with Release's `-O3 -DNDEBUG` (no link-time optimisation), Ninja when
installed, arm64, in `build-check/`. Extra CTest arguments come from the conf's `ctest_args`.
`ctest_args` is plain words: quotes inside it are not supported, and `*` or `?` reach CTest literally.
A conf error (or a missing conf) fails the step.

## release.conf

One setting per line, `key = value`. A line starting with `#`, or text after a space and `#`, is a
comment. Fields inside a value are separated by ` -> `. `{version}` in a zip name, wrap folder or
put line becomes the version read from CMake. An unknown key, a line that is not `key = value`, a
path that climbs out of its folder, or a repeated single key is an error (exit 2).

| Key | Meaning | Default |
|---|---|---|
| `cmake` | file holding `project(<name> ... VERSION x.y.z ...)` (may span lines) | none, needed for `version-gate` |
| `project` | the project name in that call | none, needed for `version-gate` |
| `changelog` | `bracket` = `## [x.y.z]`; `dated` = `## <date> - vx.y.z:` | `bracket` |
| `changelog_file` | the changelog | `CHANGELOG.md` |
| `changelog_optional` | `yes` = skip when the file is absent | `no` |
| `readme` | the README (may be `../README.md`) | `README.md` |
| `readme_v_prefix` | `yes` = `v1.7.0` also counts | `no` |
| `ctest_args` | extra arguments for CTest | none |
| `licence` | `<path from root> [-> <path in zip>]`, in every zip; a folder is copied whole and every file in it must be inside. At least one is required for the zip commands | none |
| `zip` | starts a zip block | none |
| `put` | inside a zip block: `<source, relative to make-zips's source-dir> -> <path in zip>` | none |
| `wrap` | inside a zip block: put the whole zip content in this one folder | none |

```
# Version gate
cmake          = CMakeLists.txt
project        = SK4n
changelog      = bracket
readme         = README.md

# Fast check
ctest_args     = --parallel 10

# Zips: licences go into every zip
licence = LICENSE
licence = licenses -> licenses
zip = SK4n-macOS-VST3.zip
put = VST3/SK4n.vst3 -> SK4n.vst3
zip = SK4n-{version}-macOS-AU-Standalone.zip
wrap = SK4n-{version}
put = AU/SK4n.component -> AU/SK4n.component
put = Standalone/SK4n.app -> Standalone/SK4n.app
```

## Switching a Product

1. Copy this folder to `<mirror root>/tools/release-kit/` (`cp -R`, keep the executable flags). The
   mirror root is the folder the Product's git mirror and CI check out: the project folder itself,
   or the outer folder for Broken, Chord Foundry, Audio Splitter and HyperPrism (their `cmake` line
   then names the inner folder, e.g. `plugin/CMakeLists.txt`).
2. Write `<mirror root>/tools/release.conf` from the example above.
3. Turn the Product's old scripts into thin wrappers that call `zq-release`, and its `tools/check.sh`
   into one that sources `juce-check.sh`.
4. Add a line to `tools/release-kit-copies.txt` in the workspace:
   `<mirror root>/tools/release-kit | <products.txt id>[,<id>...]`. The ids name the rows of
   `ZQSFX_AudioTools/installer/products.txt` whose zip names the conf must make.
5. Run `tools/release-kit-check.sh` (it also refuses a copy that is or holds a symlink, a listed path whose folder case differs from the disk, and a copy that lost or gained an executable flag; `.DS_Store` is ignored) and the Product's fast check.

The kit's own tests are in `tools/release-kit-tests/` (master only, never copied):
`tools/release-kit-tests/run.sh`.
