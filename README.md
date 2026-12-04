# Unravel

![Unravel Plugin Interface](assets/screenshot.png?v=1.4.0)

Unravel is a real-time audio plugin that splits a sound into three streams, tonal (sustained and
harmonic), transient (drum hits, plosives, consonants, attacks), and noise (stochastic, textural
residue), and lets you remix them. All three streams at 0 dB reconstruct the input exactly.
Inspired by the Deconstruct module in iZotope RX, it runs live inside a DAW. VST3, AU, and
Standalone. Built with JUCE.

The current version is v1.7.0 (2026-12-04). It requires macOS 11.0 or later.

## Install

Download the latest release from the
[Releases page](https://github.com/themightyzq/unravel-vst/releases): `Unravel-macOS.zip`,
`Unravel-Windows.zip`, or `Unravel-Linux.zip`. To build the current source yourself, see Build
from source (below).

Drop the plugin into your system plugin folder, then rescan in your DAW:

| Platform | VST3 | AU |
|---|---|---|
| macOS | `~/Library/Audio/Plug-Ins/VST3/` | `~/Library/Audio/Plug-Ins/Components/` |
| Windows | `C:\Program Files\Common Files\VST3\` | n/a |
| Linux | `~/.vst3/` | n/a |

Unravel is unsigned, so on first install macOS may refuse to load it ("damaged" or "cannot be
opened"). Remove the quarantine attribute once:

```bash
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Unravel.vst3
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/Unravel.component
```

Then rescan in your DAW; it runs normally after that.

The build also produces `Unravel.app` (macOS) for auditioning without a DAW. On first launch,
audio input is muted to avoid a feedback loop; open Settings to pick your audio devices and
un-mute. See [docs/USER_GUIDE.md](docs/USER_GUIDE.md#the-standalone-app).

## Use

1. Load Unravel as an insert effect on an audio track.
2. Use the XY pad to balance the two broad streams: X-axis is Tonal gain, Y-axis is Noise gain.
   Scroll to zoom (up to 10x), middle-click and drag to pan, and click the 1x button to reset.
3. Use the vertical Transient fader to the right of the pad to set how much of the impulsive
   content (drum hits, plosives, attacks) passes through.
4. Adjust Separation, Focus, Floor, and Brightness to fine-tune the split. Use the per-stream
   Solo and Mute buttons to audition or remove individual streams.

Eight presets cover common starting points: Default, Gentle Separation, Extract Tonal, Extract
Noise, Dialogue De-noise, Ambience Rescue, Tame Transients, and Transient Punch.

Save your own presets from the Presets menu (Save preset..., Rename preset..., Delete preset...);
they load alongside the built-ins (the < and > buttons beside the menu step through all of them)
and live as `.unrvpreset` files in
`~/Library/Audio/Presets/ZQ SFX/Unravel/` on macOS (Documents\ZQ SFX\Unravel\Presets on Windows,
`~/.config/ZQ SFX/Unravel/Presets` on Linux), reachable from the same menu's "Reveal preset folder".

### Parameters

| Parameter | Description |
|-----------|-------------|
| Tonal Gain | Level of the harmonic/sustained stream (-60 dB to +12 dB) |
| Noise Gain | Level of the sustained-noise/textural stream (-60 dB to +12 dB) |
| Transient Gain | Level of the transient/impulsive stream (-60 dB to +12 dB) |
| Separation | Strength of tonal vs. non-tonal split (0-100%) |
| Focus | Bias the detector toward tonal (-100) or non-tonal (+100) |
| Floor | Spectral floor threshold for extreme isolation |
| Brightness | High-frequency shelf EQ on the output (-12 dB to +12 dB) |
| Mix | Wet/dry blend with the delay-aligned original (0-100%) |
| Solo / Mute (x3) | Audition or remove the Tonal, Noise, or Transient stream |

Right-click a knob (or press Return on it) to type a value; double-click resets it. Cmd-Z undoes
control changes, and a preset load is one undo step. The A/B slots are saved with your session.
Click the ZQ SFX mark for the About box, which shows the plugin's delay and, once a day at most,
whether a newer Unravel exists (it never downloads anything).

XY pad shortcuts: arrow keys nudge position, Home resets to 0 dB (centre), scroll wheel zooms in
and out (up to 10x), middle-click and drag pans when zoomed, and the 1x button resets zoom.

For a full walkthrough of every control, see [docs/USER_GUIDE.md](docs/USER_GUIDE.md).

## Known limitations

Measured on 2026-11-19 (Apple M2 Pro, release build) unless marked otherwise.

- **Delay: 2048 samples**, fixed: 46.4 ms at 44.1 kHz, 42.7 ms at 48 kHz, 21.3 ms at 96 kHz.
  Reported to the host, so delay compensation lines it up; measured exact at block sizes 64, 128,
  256, 333, 512 and 1024. Host bypass and the Bypass button keep the same delay. You hear it if
  you monitor live through the plugin, so it is not a tracking tool.
- **Tail: 2048 samples.** Output continues for one analysis window after the input stops.
- **CPU: about 4.8 % of one core** per stereo instance at 48 kHz, 512-sample blocks, with the
  streams separated.
- **Separation is measured on test signals, not yet confirmed on real recordings.** At 85 %
  separation the offline test harness measures 47.8 dB of noise rejection at the tonal corner and
  143 dB of tonal rejection (57 dB for a low hum) at the noise corner. Real material separates less
  cleanly; dense music can sound "bubbly" in the Tonal and Noise streams (under review).
- **First moments after play starts:** for roughly 150-200 ms the transient detector is still
  settling, so the first hit can land partly in the Noise stream (estimated from the detector's
  design, not measured).
- **Safety limiter, always on:** output above -1 dBFS is soft-limited, with a hard ceiling at
  -0.09 dBFS, and no oversampling, so pushing gains hard on loud material can add some harshness.
- **Controls move once per audio block** (smoothed over 20 ms), not per sample, so very fast
  automation is slightly rounded.
- **Mono and stereo only.** The meters and the spectrum follow the first (left) channel; the
  output meter covers both.
- **Pro Tools is not supported** (it needs AAX, which is not built). The macOS download is not
  notarized: clear the quarantine flag once (see Install).

## Build from source

Requirements: CMake 3.22+, a C++17 compiler (Xcode, Visual Studio 2022, or GCC 9+).

```bash
git clone --recursive https://github.com/themightyzq/unravel-vst.git
cd unravel-vst
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Built plugins land in `build/Unravel_artefacts/Release/VST3/` and
`build/Unravel_artefacts/Release/AU/`. The standalone app is at `build/bin/Standalone/Unravel.app`.

## Compatibility

Formats: VST3 (all platforms), AU (macOS). Platforms: macOS 11.0+ (Universal Binary,
arm64 + x86_64), Windows 10+, Linux. Channel layouts: mono and stereo. Sample rates: 44.1 kHz to
192 kHz. Pro Tools is not supported and will not be: it requires AAX, which is not built.

### Upgrading from v1.3.0

v1.3.1 changed the plugin code from `Unrv` to `UnRv` (Apple requires at least one uppercase
character in an AU subtype). v1.0.0 through v1.3.0 used `Unrv`. The plugin code is part of both
the AU identity and the VST3 class ID, so sessions saved with v1.3.0 or earlier report Unravel
as missing in both AU and VST3 hosts. To restore a session, insert Unravel again on the track,
re-apply its settings, and save the project. VST3 hosts that support plugin compatibility (for
example Cubase and Nuendo) now substitute the new plugin automatically; other VST3 hosts and all
AU hosts still need Unravel re-inserted. Sessions saved with v1.3.1 or later are not
affected. If the plugin does not appear in Logic at all after upgrading, run
`killall -9 AudioComponentRegistrar` and reopen Logic to flush the AU cache.

## Licence

GPL-3.0-or-later. See `LICENSE`. Built with JUCE. Copyright 2024-2026 ZQ SFX.

Unravel also carries the fonts Barlow Condensed, VT323 and IBM Plex Mono (SIL Open Font License)
and knob images from the g200kg KnobGallery (CC0); their licence texts are in
[`licenses/`](licenses/README.md) and in every download.

ZQ SFX, https://www.zq-sfx.com, connect@zq-sfx.com.
