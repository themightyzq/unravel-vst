# Changelog

All notable, user-facing changes to Unravel.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres (going forward) to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [1.7.0] - 2026-12-04

Re-release for the ZQ SFX Hub (release audit of 2026-11-18).

### Added
- The House About box: click the ZQ SFX mark for version, the plugin's delay (2048 samples),
  credits, licence and links, in one card over the window.
- Update notice: at most once a day the plugin checks whether a newer Unravel exists and marks
  the logo with "!" if so. It never downloads or installs anything.
- Type a value into any knob or the Transient fader (right-click, or Return on a focused one).
- Previous / next preset buttons either side of the preset menu.
- The window can now grow to 1600 x 1200 (was 750 x 900).
- The A/B slots, and which one is active, are saved with the session.
- The Standalone app asks macOS for microphone access, so live input works.
- Licence texts for the bundled fonts and knob art (`licenses/`), shipped in every download.
- A "Known limitations" section in the README, with measured figures.

### Changed
- Loading a preset (built-in or your own) is one undo step; before, a user preset load also
  cleared the undo history.
- The spectrum and meters rest while hidden or after 2 seconds of silence and show the dim
  ZQ SFX mark; the meters fall at 20 dB per second.
- Shared ZQ SFX interface module moved from v0.5.0 to v0.7.3.
- Focus shows its number near the centre too ("Tonal 5", "Noise 8"; only 0 reads "Neutral"),
  and every knob's readout can be typed back in: "Tonal 40", "-inf", "OFF" and "-6 dB" all work.
- Tooltips appear after 500 ms, as in every ZQ SFX product (was 300 ms).
- A preset load changes only the controls it needs to, so automation in touch or write mode
  records only those.

### Fixed
- After the host stops, relocates or resets the plugin, no old audio comes out (the plugin
  never cleared its buffers on a host reset).
- The macOS download keeps the "executable" mark on all three programs; in v1.6.0 the app could
  not start and some hosts could not load the plugin. The release build now checks the zip.
- The user guide no longer lists Pro Tools among the hosts.

## [1.6.0] - 2026-10-02

- Every knob and the Transient fader now takes keyboard focus with a visible ring. Arrow keys
  step the value, Shift+arrow steps a tenth as far, and a double-click returns the control to
  its default value. Layout and sound are unchanged.

## [1.5.1] - 2026-10-01

- Fixed the spectrum legend (Tonal, Transient, Noise): the names were drawn at about 5.5 px cap
  height and are now about 10 px, with entries laid out from measured text widths so they do not
  overlap at any editor size.
- CI now runs ctest and checks that every macOS VST3, AU and Standalone binary is arm64 + x86_64
  with a minimum macOS of exactly 11.0 on both slices.

## [1.5.0] - 2026-09-29

- Added VST3 plugin compatibility: the VST3 now declares the pre-v1.3.1 class ID (`ZQSF` +
  `Unrv`) as replaceable, so VST3 hosts that support plugin compatibility (for example Cubase
  and Nuendo) load older sessions with the new plugin. Other VST3 hosts and all AU hosts still
  need Unravel re-inserted.
- Added user preset save: Save/Rename/Delete a preset from the Presets menu, alongside the
  eight built-ins; presets are stored as `.unrvpreset` files under
  `~/Library/Audio/Presets/ZQ SFX/Unravel/` (macOS), with equivalent per-user locations on
  Windows and Linux, and the current preset name is shown beside the menu.

## [1.4.0] - 2026-09-23

### Changed (portfolio review, 2026-09-21 to 2026-09-23)

- Adopted the ZQ SFX house UI (`zqsfx_ui` v0.2.1): shared LookAndFeel, palette tokens, logo mark.
- Company identity unified as ZQ SFX (contact connect@zq-sfx.com); shared reference docs synced.
- README rewritten to state what the plugin does, how to install it, and how to use it.
- First release since v1.1.0. Binaries declare a macOS 11.0 floor (v1.1.0 declared 15.0 and would not load on macOS 13/14 Intel machines).
- Everything listed below under the 2026-06-01 to 2026-07-03 passes ships in this release.

### Added (feature + engine completion, 2026-07-03)

- **Low male dialogue now isolates like everything else.** Dense harmonic combs (f0 ≲ 200 Hz — exactly the male dialogue register) used to defeat the separation: with partials closer than ~8 bins, every partial's median window is filled with its neighbours' skirts, so the whole comb classified as noise and voice retained at only −11 dB in the extracted noise. The low-frequency partial tracker now extends each confirmed sub-300 Hz fundamental to its verified harmonics (up to 2 kHz, four per-frame gates, magnitude-conditional skirts). Voice retention: **−11 dB → −54 dB**; hum handling and every existing gate byte-identical; new permanent harness gate (10-partial 147 Hz voice + hiss bed: voice ≤ −35 dB AND the bed stays).
- **MIX (wet/dry) knob.** Blends the processed sound with the latency-aligned original (the same delay line the bypass path uses), applied after everything including the brightness shelf — phase-coherent parallel processing with no comb filtering. Presets reset it to 100 %.
- **Meters.** A compact rail between the pad and the TRANS fader: per-stream level bars in the stream colours, an output bar with RMS + peak-hold, and a limiter LED that lights when the built-in safety limiter engages. Computed inside the existing mask loop (no extra DSP pass) and relayed to the UI via relaxed atomics.
- **A/B compare + undo.** A slot toggle next to Bypass (stores current settings, switches to the other slot; first press copies so nothing changes audibly), and Cmd-Z / Shift-Cmd-Z undo/redo for control edits while the editor has focus (undo transactions demarcated ~1/s so host automation can't grow the history without bound).

### Fixed (feature cycle, 2026-07-03)

- **Leaving bypass is now click-free** for the same reason leaving unity is: the STFT pipeline stays fed during bypass and the output switches between two sample-aligned signals (the old bypass early-return left the rings stale — the last member of the C6 defect family).
- **Preset loads and programmatic pad moves now emit automation gestures** (QA-L3), so hosts in automation-write/touch mode record them.
- XY pad handle enlarged with a soft fill so it reads as the grabbable object (D2-7); remaining raw label colours tokenized to the Theme (D2-9).
- CPU measured at **~3 % of realtime per channel** at 48 kHz (target < 30 %).

### Fixed (review fix cycle, 2026-07-03)

Closes the actionable findings of three internal review passes (QA, UX, and a second design pass).

- **A single NaN/Inf input sample can no longer kill the output permanently** (QA-C1/C2). Input is scrubbed at both processor entries (non-finite → 0, one branch per sample), and defense-in-depth: the mask-estimator's transient-envelope recurrence is now self-healing (`clamp01` NaN-safe, non-finite state resets) — a DSP-layer Inf that previously poisoned the output *forever* now bounds to ~75 ms.
- **The Bypass parameter now bypasses the brightness EQ too** (QA-H1: it measured +11.3 dB at 8 kHz while "bypassed"; the parameter route and the host bypass route now agree).
- **No more fade-in from silence after prepare** (QA-H2): gain smoothers seed at unity on construct/prepare/reset and snap to the real parameter values in prepareToPlay — an impulse in the very first block of an offline bounce now survives at full amplitude.
- **Separation quality is no longer sample-rate dependent** (QA-M1). Two root causes: `initializeComponents()` silently dropped the spectral floor on every prepare (one-line fix), and per-frame time constants (mask smoothing, transient envelope, median depth, low-freq tracker confirm counts) halved their time windows at high rates — all now normalized to seconds. Hum rejection at the noise corner: 88.2 kHz −39.7 dB (failed the gate) → **−68.7 dB**; every rate 44.1k–192k now −54…−75 dB. New permanent harness gate sweeps 44.1/88.2/96/192 kHz.
- **Oversized host blocks process correctly in chunks** (QA-M2, was silent corruption), **zero-sample blocks are legal** (VST3 flushes), and **processBlock after releaseResources outputs silence** instead of leaking dry input (QA-M3).
- **The XY pad no longer silently rides the transient stream** (internal UX review finding 1). The pad-corner coupling got a knee (`1 − (1−m)^16`): working moves leave transients alone (−20 dB de-noise now costs consonants −1.8 dB effective instead of −20), exact corners still silence bleed. A small **"eff" readout under the TRANS fader** surfaces the effective gain whenever it differs from the setting — the fader never lies.
- **Presets deliver their names** (internal UX review finding 2, re-measured on the dialogue scene): Transient Punch actually punches (consonants +3.7 dB), Ambience Rescue keeps the bed (−0.2 dB), Dialogue De-noise keeps consonants; **Gentle Separation now audibly does something** (mild −6 dB de-noise — it was bit-identical to the input).
- **Steady noise no longer routes into the Transient stream** (internal UX review finding 7 / backlog A29-H9). Root cause: steady broadband beds have persistently high per-bin spectral flux, so the transient envelope treated hiss as endless onsets. A frame-level onset gate (mean rising flux vs. its own slow baseline) now opens the flux→transient path only on real onsets. Measured on the dialogue scene: pad de-noise at −20 dB now removes **−19.2 dB** of hiss (was −6.0 — the removed noise used to leak back through the open transient stream); the TRANS fader no longer doubles as a hiss fader (+12 dB during a de-noise leaves hiss at −19.2, was +5.3); Tame Transients leaves the steady bed untouched (−0.0, was −5.7); Dialogue De-noise reaches −18.0 dB (was −8.4); and **Extract Noise now returns the bed at full level** (+0.0, was −6.7 — closes internal UX review finding 6). Two harness noise-floor rows moved by ~3 dB (sine corner −146.4 → −143.2, 192k hum −75.2 → −71.9) — control-experiment-verified as energy the old bug had been hiding in the corner-muted transient stream; both remain 32–93 dB inside their targets.
- **Mojibake fixed** ("Waiting for audioâ€¦", the XY-pad zoom hint's "â€¢", and two tooltip em-dashes) — all UI literals ASCII-safe.

### Changed (design pass 2 fixes, 2026-07-03)

- Bipolar knobs (FOCUS, BRIGHT) draw **center-anchored arcs**: neutral reads as empty, not half-lit (D2-1).
- **Keyboard focus is visible and Tab works in the standalone** (D2-2): the window itself was taking focus, so traversal had no starting point; the editor now seeds the first control when the window is key (never steals from a real control; DAW behavior unchanged — click into the editor and Tab from there). Live-verified: ring on BYPASS at launch, Tab moves it.
- **Spectrum ribbon is post-gain** (D2-6): a muted/attenuated stream thins or vanishes in the ribbon instead of pulsing at full detection strength.
- Solo-on color is now the accent teal (tokenized `Theme::soloOn`) — a lit SOLO no longer masquerades as the transient stream's yellow (D2-3); mute-on red tokenized alongside.
- **LOG/LIN toggle moved onto the spectrum it controls** (D2-5); redundant "PRESET" caption removed (D2-8); preset combo width capped and **the spectrum grows with the window** instead of staying an 80 px sliver (D2-4).

### Fixed (finish-line pass, 2026-07-02)

- **PDC is now sample-exact at every host buffer size.** Found by the QA stress pass: the STFT produced output only in hop-sized bursts after a full analysis window, so the *realised* latency was `2048 − blockSize` — correct only at buffer 512+; at 128 the audio landed 384 samples (8 ms) late against the host's delay compensation, and non-hop-divisor buffers (odd sizes, REAPER's variable blocks) glitched with mid-stream zero-fill dropouts. Fix: the output ring is primed with one full window of zeros and the reported latency is now **2048 samples (~43 ms at 48 kHz, up from the previous nominal 1536/~32 ms)** — the information-theoretic minimum for glitch-free operation at arbitrary block sizes. Verified by a new harness gate sweeping buffers 64/128/256/333/512/1024: measured latency 2048 at all of them, zero dropouts.

- **Exit-from-unity click eliminated (C6) — the last open STFT critical.** The unity-gain fast path no longer starves the STFT: the full analysis/synthesis pipeline runs every non-bypassed block, and when all three stream gains are settled at unity the output is taken from a bit-perfect, latency-matched delay line instead. Leaving unity now switches between two sample-aligned, near-identical signals (measured seam step 1.01× the sine's own slope; previously a dropout/click). The delay line is written every block and read at a fixed offset behind the write pointer, making its delay structurally exact — this also fixes a click when *entering* bypass/unity from stale delay-line history.
- **Spectrum display is live at default settings.** Because the STFT stays fed at unity, the analyzer and mask ribbon now show activity the moment audio plays — no more "is it even working?" blank display on a fresh insert (R9/N1/U-C5 display symptom).
- **Brightness automation no longer zippers.** While ramping, the 20 ms smoother advances per sample and the precomputed shelf coefficients swap at the exact sample where the ~0.1 dB table step changes (steady state keeps the single-set fast path).
- **Spectrum dB labels sit exactly on their grid lines** (they used a different y-mapping than the grid), and the mask ribbon is now energy-weighted per bin — it only shows a tonal/transient/noise split where there is actually signal to split.

### Changed (finish-line pass, 2026-07-02)

- **Gain knobs use a mixing-fader taper** (skew 1.71): −12 dB at half travel, unity at ~74%. The old linear taper wasted the bottom third of the knob on −60…−40 dB. The XY pad's dB mapping is unchanged. *Note: normalized automation curves for the three gain parameters recorded in earlier sessions will map to slightly different dB values.*
- **Preset menu grown and organized** (General / Isolate / By material): adds Dialogue De-noise, Ambience Rescue, Tame Transients, and Transient Punch as material-specific starting points.
- **Spectrum snapshot publishes per STFT hop instead of per audio block** (removes 2–8× redundant lock-free publishes at small block sizes; visualization latency unchanged).

### Internal (finish-line pass, 2026-07-02)

- Harness grew two new gates: `REPORTED LATENCY vs MEASURED` (impulse through the full STFT path must peak exactly at `getLatencySamples()` at every block size 64…1024 — plus a per-block-size dropout scan) and `UNITY->ACTIVE TRANSITION` (continuity + no-dropout across the unity seam). The latter caught a delay-line drift bug during development of the C6 fix before it ever shipped; the former is what pinned down the block-size PDC bug above.

### Changed (onboarding/reclamation pass, 2026-06-28)

- **`sign_and_notarize.sh` now signs, notarizes, and staples all three macOS formats** (VST3 + AU `.component` + Standalone `.app`) and installs the AU, instead of VST3 only. The README directs users to all three, so the AU and Standalone previously shipped unsigned and tripped Gatekeeper on first launch.
- **Spectrum display pauses its 30 FPS repaint timer when off-screen.** The timer now starts lazily and is gated on `isEnabled && isShowing()` (`SpectrumDisplay::updateTimerState`), so no UI CPU is spent before the editor is first shown or after it's closed. (A host merely minimising/occluding its window without a hierarchy change is not caught — partial.)

### Internal (onboarding/reclamation pass, 2026-06-28)

- **CI now runs the offline DSP isolation harness as a gate** (macOS job): builds `Harness/` and fails the build if any per-corner isolation target is missed (≥50 dB noise / ≥40 dB tonal). Regenerated `Harness/last_run.txt` (was stale at −29 dB tone bleed; current code passes all four checks, sine −146 dB).
- Re-verified the four STFT "critical" findings against current code: C1 (ring-wrap), C4 (first-frame underflow), and C5 (synthesis scale) are fixed/not-real (STFT reconstructs to +0.00 dB across multiple ring wraps); only C6 (unity-path exit-from-unity click) remains, now isolated and low-severity. Confirmed `HarmonicMaskDetector`/`MaskReconciler` are a parked, harness-only path — the live plugin uses `computeMasks` with the integrated `LowFreqPartialTracker`.

### Fixed (post-`dsp-debugger` audit)

- **`MaskEstimator::computeMasks` post-processing order corrected: floor now runs before blur.** A `dsp-debugger` agent trace of a representative pitched-modulated drone bin under the spectralFloor-coupling change found that the previous order `[smoothing → blur → floor]` had a stable fixed point at `tonalMask ≈ 0.077` for narrow-band tones at `spectralFloor = 1.0`. The blur (center weight 0.5, neighbours near 0 because they're noise) cut a peak's mask from 0.994 to ~0.5, the floor's cubic-ease at `mask < ceilingLevel = 0.5` then pushed it *toward 0*, and prev-frame feedback through asymmetric smoothing settled the collapse. Net audible: at the "fully noise" pad corner, a drone bin was being *amplified by +10.4 dB* (drone going to the noise stream, then receiving the +12 dB noise gain), worse than no coupling at all (+7.6 dB).
- **`applyFrequencyBlur` strength now scales with `(1 − spectralFloorThreshold)`.** At full isolation (threshold = 1.0) blur is fully bypassed, preserving the binarising decisions just made by `applySpectralFloor`. At default (threshold = 0) the blur is unchanged; intermediate values cross-fade smoothly. Together with the order swap above, a narrow-band drone bin's mask is predicted to attenuate by approximately −33 dB at the fully-noise corner instead of being amplified.

The spectralFloor → XY-pad coupling itself (added below) is unchanged; the corrections are entirely in how `MaskEstimator` processes the mask after the corner-coupled floor value arrives.

---

Follow-up to the v1.3.1 audit-fix pass, addressing user feedback that "fully noise" on a pitched modulated source (drone-style content) wasn't silencing tonality. The root cause is structural: soft-mask × per-stream-gain mathematically tops out at about −14 dB attenuation on bins dominated by the other stream, so the pad corners couldn't reach isolation regardless of how the masks were classified. Adds an architectural coupling that translates pad asymmetry into spectral-floor lift (mask binarisation at the corners) and reverts two unvalidated DSP changes from the v1.3.1 series.

### Fixed

- **XY pad corners now reach stronger isolation via spectralFloor coupling.** The processor now computes a non-linear `cornerFactor` from pad asymmetry and lifts `spectralFloor = max(userSpectralFloor, cornerFactor)`. Specifically: `cornerFactor = ((1 − min(tg, ng) / max(tg, ng))^4)`, gated off when any stream is soloed. The `^4` shaping means moderate pad nudges (down to about −12 dB on one axis) produce <2 % lift — the user's manual FLOOR setting still wins. Only as the pad approaches an actual corner does cornerFactor climb sharply, pushing `MaskEstimator::applySpectralFloor` to harden its per-bin decisions. The mask cubic at threshold = 1.0 is *not* a pure binarisation (bins very near 0.5 stay near 0.5; bins above 0.5 ease cubically toward 1, bins below 0.5 ease cubically toward 0), so the audible effect at corners is "more decisive isolation than the soft-mask × gain residue alone would allow" rather than absolute silence. For pitched modulated material where the algorithm's tonal mask peaks around 0.8 (rather than 0.99), this strengthens the user's intent at the corners without producing the digital-edge artifacts a true hard mask would.

### Reverted

- **Mask post-3-stream sharpening** (`m_i' = m_i² / Σ m_j²` at `MaskEstimator::computeMasks`). Overcorrected mid-Wiener bins (a wienerGain ≈ 0.5 bin was being pushed to ~99.5% noise share, then amplified at "fully noise" gain — bleed). No empirical validation that it helped on real material.
- **`spectralFlux` detrending against `horizontalGuide`.** Conceptually defensible but didn't address the user's symptom in listening tests; reverted to the original frame-to-frame measure pending a real measurement-driven re-do.

### Cleanup

- Deleted dead `MaskEstimator::applyTemporalSmoothing()` and the unused `emaAlpha` constant.
- Deleted dead `HPSSProcessor::setDebugPassthrough` / `isDebugPassthroughEnabled` / `debugPassthroughEnabled_` machinery and the two reachable `if (debugPassthroughEnabled_)` branches in `processBlock`.
- Deleted the stale "empirical fftSize/4 testing" comment block in `STFTProcessor::calculateWindowScaling`. The actual scaling (`synthesisScale = 2/3` for Hann² at 75% overlap, fftCompensation = 1.0 because JUCE's inverse FFT applies 1/N internally) is correct as written; the contradictory commentary just misled every reviewer who came after.
- Fixed the lying docstring for `maskExponent` curve (says "0.5 → 1.3"; actual value is 1.98).
- Trimmed several AI-generated comment blocks in `PluginProcessor.cpp` and `MaskEstimator.cpp` that restated the code or memorialised removed members.
- Silenced the `snapBins` `-Wunused-variable` warning in Release builds with `[[maybe_unused]]`.

### Documentation

- README "Compatibility" section now documents the AU identity change in v1.3.1 (`Unrv → UnRv`), with the `killall AudioComponentRegistrar` recipe for Logic users who don't see the plugin after upgrade.
- Updated the Transient slider tooltip to mention that at XY pad corners the stream is implicitly silenced regardless of the slider value.

### Deferred (audit items not done this round)

- Reducing per-stream max gain from +12 dB → +6 dB. Documented in the audit as a way to make corner A/B honest, but the underlying claim (limiter compression masks the algorithm) is hypothesis-not-measurement. Would also clamp existing sessions saved with higher gains. Will revisit once we have empirical limiter activity data.
- Cutting git tags for v1.2.0 / v1.3.0 / v1.3.1. Release workflow has never fired since v1.1.0; needs a coordinated tag-and-release pass with proper release notes.

## [1.3.1] - 2026-05-29

Audit-fix pass against the post-v1.3.0 tree (from an internal audit review and roadmap, 2026-05-29 entries). Distribution and host-integration correctness; STFT-knot DSP fixes (A29-C1/C4/C5/C6) intentionally deferred to a follow-up PR gated on the `stft-validator` agent.

Version is bumped for the AU identity change below — Logic's AU cache hashes `(manufacturer, subtype, version)`, so the new subtype must come with a new version to refresh the cache cleanly.

### Fixed

- **Host bypass now preserves the plugin's PDC latency.** Overrode `processBlockBypassed` to route input through the in-plugin bypass delay line (`HPSSProcessor::processBypass`). Without this, JUCE's default would output zero-latency audio while the host's PDC graph still expects ~32 ms of delay, smearing parallel routes. (A29-C3)
- **Preset switch and session restore no longer swoosh up to the new value.** New public `requestParameterStateSnap()` flags an audio-thread snap of gain smoothers, the brightness smoother, and the brightness IIR's history. The audio thread picks the flag up on the next `processBlock` (well under the 20 ms ramp it suppresses) and applies the snap from the audio thread, so it stays RT-safe and cannot race processBlock's reads. Called from `setStateInformation` after `replaceState` and from the editor's preset loader after writing all parameters. (A29-C7)

### Changed

- **Separation default is now 85 % (was 75 %).** Dragging the XY pad alone to a corner now produces an obvious tonal/noise isolation effect on first use, instead of needing the user to also load an Extract preset to escape the gentle default. The "Default" quick preset bumps to match. Existing sessions are unaffected (saved parameter values override the default on load). The Extract presets still escalate further to 90 % so they retain their character. (User feedback, 2026-05-29.)
- **XY pad now implicitly silences the Transient stream at the corners.** The pad only writes `tonalGain` / `noisyGain`; the Transient stream was independent (slider on the right). For material with high spectral flux — cymbals, sibilants, lightsaber-style noisy modulation — the mask estimator routes most of the energy to the Transient stream, so the pad's "fully tonal" / "fully noise" corners left that dominant content playing at unity and the corner didn't sound isolated. The processor now scales `transientGain *= min(tonalGain, noisyGain)` after dB→linear, before passing to HPSS. Effect at the corners (one of tonal/noisy at -60 dB): transient silenced. Effect at unity-balanced (both at 0 dB): transient untouched. Effect at symmetric attenuation: transient tracks the same level. Solo overrides this implicit logic — explicit "I want only this stream" intent wins. (User feedback, 2026-05-29.)
- **macOS minimum is now 11.0** (was claimed 10.13). Set `CMAKE_OSX_DEPLOYMENT_TARGET=11.0` explicitly, before `project()`, so the binary's `LC_BUILD_VERSION` matches reality. 11.0 is the hard floor for Universal Binaries on current Xcode — arm64's minimum is macOS 11 (Big Sur), and a fat binary's effective minos is the max of all slice minimums. Lower targets would silently be overridden by the linker. (A29-C8)
- **VST3 subcategories** changed from `"Fx" "Spectral"` to `"Fx" "Restoration" "EQ"` (Steinberg-recognised constants). Cubase / Nuendo / Studio One can now route the plugin into the Restoration category instead of dropping it under generic "Fx". (A29-H10)
- **AU subtype code** changed from `Unrv` to `UnRv`. Apple's AU spec requires at least one uppercase character in the 4-char subtype; the old code was tolerated by `auval` but could collide in case-folding host AU caches on re-install. **This is an AU identity change** — sessions saved with v1.3.0's `Unrv` will not find the plugin under the new code; users will need to resave their tracks. (A29-H11)
- **`COPY_PLUGIN_AFTER_BUILD`** is now gated to non-CI builds. Suppresses the post-build copy-to-system-plugin-folder step on CI runners, where the destination (e.g. `C:\Program Files\Common Files\VST3\` on Windows) requires elevation.

### CI / build

- **macOS CI now ad-hoc signs** VST3, AU and Standalone bundles (`codesign --force --sign - --timestamp=none`) with `--verify` confirmations. `--deep` is intentionally omitted — Apple deprecated it; the three bundles have no nested helpers so signing the top of each is enough. Ad-hoc signing reduces "damaged" false-positives on macOS 14+ and is required for arm64 JIT paths some JUCE modules can hit. Users still need to clear quarantine on first install (`xattr -dr com.apple.quarantine <bundle>`). Notarization remains intentionally out of CI (per CLAUDE.md §E.3). (A29-H12)
- **Universal Binary verification** added to macOS CI. `lipo -archs ... | grep -qE "(x86_64.*arm64|arm64.*x86_64)"` runs against both bundles before codesign; the macOS job fails if either is single-arch. Closes the silent-regression risk where a future change to `CMAKE_OSX_ARCHITECTURES` would ship arm64-only artefacts to Soundminer. (A29-H13)
- **CI packaging uses `ditto`** instead of `cp -r` for the macOS artefacts, so xattrs (including the just-applied ad-hoc signature) survive the GitHub Actions zip step.

## [1.3.0] - 2026-05-28

This release is the conceptual completion of the plugin's brief: replicating the spectral decomposition workflow that lets sound designers extract specific layers from a sound.

### Added

- **Third audio stream: Transient.** The plugin is now a true 3-stream decomposition (Tonal + Transient + Noise), inspired by the same conceptual structure as the Deconstruct module in iZotope RX. Drum hits, plosives, consonant onsets, and other short broadband events now route to their own stream — independently gainable, soloable, and muteable — instead of being mixed into the Noise output. Workflows this enables that were impossible before:
  - **Isolate just the drum transients** from a music track (solo Transient).
  - **Remove drum hits while keeping cymbal wash / reverb tails** (pull Transient down, keep Noise).
  - **Extract consonants or plosives** from a vocal for editing or layering.
  - **De-percussing a music bed** for underscore use (pull Transient to -∞).
- **Transient vertical fader** on the right side of the XY pad — dedicated `-60..+12 dB` gain for the new stream. The pad keeps Tonal × Noise (the two "broad" streams worth sweeping continuously); the slider gives the more on-off Transient stream its own surgical control.
- **Solo / Mute pair for the Transient stream** in the footer (TONAL / NOISE / TRANS).
- **Three-color stacked ribbon** in the spectrum display — Tonal (blue) at the bottom, Transient (yellow) middle, Noise (orange) on top — each region's height equal to its actual mask value, so the visual is faithful to the masks (mass-conserving: tonal + transient + noise = 1 per bin).

### Changed

- **Solo / Mute matrix is now standard DAW-style** (additive solo): any active solo silences non-soloed streams; mute always overrides. Previously the 2-stream version had a "both solos cancel" special case.
- **Built-in presets updated for the third stream.** "Extract Tonal" and "Extract Noise" now also mute Transient (you don't want drum hits leaking through when you're trying to isolate a sustained component). "Default" and "Gentle" leave the Transient stream open at 0 dB so the full sound passes through.
- **Spectrum legend** shows three colored chips (Tonal / Transient / Noise) instead of two.
- **Themed vertical fader.** The Transient fader is now drawn through the plugin's own LookAndFeel (thin track + small dot thumb) to match the rotary aesthetic, instead of the stock JUCE rounded-rect linear slider it picked up by default.

### Internal / safety

- The new mask is **mass-conserving** by construction: `tonal + transient + noise = 1` per bin per frame, so summing all three streams at unity gain reconstructs the input bit-exactly. The unity-gain passthrough optimization now checks all three smoothers.
- Per-bin transient detection uses a fast-attack / slow-release envelope follower (~6 ms attack, ~80 ms release) over spectral flux. Real-time safe: no allocations or locks on the audio thread; `stft-validator` PASS on all 5 reconstruction-integrity checks.
- Snapshot vectors are now construct-only (pre-sized in the constructor, only zeroed in `prepareToPlay`) — closes a latent realloc race against the UI reader if bin counts ever changed at runtime.
- `publishSpectrumSnapshot` now receives the bypass flag from `processBlock` instead of re-loading it, so the visualization can't disagree with what was actually processed.

## [1.2.0] - 2026-05-28

v1.2.0 was never tagged on GitHub: there is no commit to anchor a tag to (in git history the CMake project version goes from 1.0.0 straight to 1.3.0).

### Added

- **Audio Unit (AU) support on macOS.** The plugin now ships as an AU `.component` alongside VST3, so Logic Pro (and other AU-only hosts) can load it.
- **Mono support.** The plugin now loads on mono tracks (mono → mono), not just stereo — enabling the headline dialogue / restoration use case.
- **Spectrum "Waiting for audio…" empty state.** When the input is silent or the plugin is bypassed, the spectrum display now shows a hint instead of an empty grid, so it reads as alive and waiting.
- **Themed UI.** A new shared visual design — custom arc-style rotary knobs, themed combo box and buttons, and a single unified palette driven by a design-token header — replaces the previous mix of bespoke pad + stock-framework controls.
- **Editor size persists** across close/reopen and host save/load. Resize the window once and it stays.
- **Host-bypass integration.** The host's generic bypass now maps to the plugin's `Bypass` parameter (via `getBypassParameter`), so host shortcuts and automation route correctly.

### Changed

- **Install path is now CI artifacts.** Pre-built binaries are produced by the repo's GitHub Actions; the README points users to the latest green run on the Actions tab. macOS users perform a one-time `xattr -dr com.apple.quarantine ...` to remove the Gatekeeper quarantine flag (the artifacts are not currently notarized). Tagged Releases remain available for cut versions.
- **Latency is now a single fixed value of ~32 ms at 48 kHz** (host-compensated via PDC). The runtime quality switch was removed; the plugin always uses the previous "high quality" configuration.
- **Brightness automation is smooth and click-free.** The control now ramps via a real 20 ms smoother and a precomputed coefficient table, and the on/off threshold that produced a click at engage is gone.
- **Spectrum display is consistent and calibrated.** One true-log frequency mapping (driven by the actual sample rate) is shared by the spectrum, grid lines, and labels — they line up now. The dB axis is normalised to an approximate full-scale reference instead of treating raw bin magnitudes as dBFS. The tonal/noise overlay reflects the real mask values instead of being decorative.
- **Presets now set the full state.** Loading a preset also applies Brightness and clears Solo / Mute / Bypass, so it plays exactly as the preset defines — no stale state from before the load.
- **Preset menu is now an honest action menu.** Shows a "Presets" placeholder and resets after loading, instead of falsely showing "Default" on open and never updating.
- **Tail length reported to hosts** is now the full STFT analysis window (~43 ms), so offline renders don't truncate trailing frames.
- **XY-pad thumb** settles to its target in under 100 ms (was ~150 ms) — the indicator no longer visibly trails the actual parameter value after automation or preset changes.

### Removed

- The **"HQ" quality toggle** (latency is now fixed; the low-latency mode is gone).
- The **"DBG" / STFT-debug button** that previously shipped in the header and the automation list — a developer-only control that no longer leaks into the product.
- The **"Full Mix" preset** (was byte-identical to "Default").
- Misleading meter level values (computed every block but never displayed; the math was wrong anyway).
- Internal dead code: the `VerticalSlider` component, the dead `CustomLookAndFeel` linear/toggle paths, the unreachable HPSS separate-output path, the unused spectrum scale-toggle method.

### Fixed

- **Bypass button label** no longer clipped to "BY…" — "BYPASS" renders in full.
- **Brightness automation no longer allocates on the audio thread.** Coefficients are precomputed once and selected per block without heap traffic.
- **Spectrum visualization can no longer race or crash** on a quality / configuration change. The display reads through a lock-free snapshot rather than the live DSP buffers.
- **Spectrum no longer freezes on a stale frame when bypassed** — it goes to the empty-state hint instead.
- **XY pad no longer burns CPU at idle.** It repaints only when something visually changed (was repainting 60×/sec unconditionally).
- **XY-pad tooltip** no longer instructs you to double-click to reset — that handler was disabled long ago; the tip now points to the 1x button / Home key.
- **`README.md`** latency description matches the new fixed-latency reality.

### Internal (real-time safety, not user-visible)

- All four Critical real-time-safety items resolved: no heap allocations, locks, or exceptions remain on the audio path. The previous runtime quality switch, brightness `makeHighShelf` factory, `MagPhaseFrame` throws, and cross-thread span sharing for the spectrum are all replaced with RT-safe paths (precomputed configuration / coefficient table, non-throwing guards + clamped loops, seqlock snapshot).
- Verified by build (VST3 + Standalone, Universal arm64+x86_64), `code-reviewer`, and the `stft-validator` reconstruction methodology after each batch.

---

*This is the first published changelog. Earlier work (releases `v1.0.0` … `v1.1.0`) is not enumerated here; future releases will pick up from this Unreleased section.*
