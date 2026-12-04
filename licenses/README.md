# Third-party material in Unravel

Unravel itself is free software under GPL-3.0-or-later: see [LICENSE](../LICENSE).

It also carries material made by others, under these licences:

| What | Used for | Licence |
|---|---|---|
| Barlow Condensed (font) | labels and buttons | SIL Open Font License 1.1: [fonts/OFL-BarlowCondensed.txt](fonts/OFL-BarlowCondensed.txt) |
| IBM Plex Mono (font) | numbers and readouts | SIL Open Font License 1.1: [fonts/OFL-IBMPlexMono.txt](fonts/OFL-IBMPlexMono.txt) |
| VT323 (font) | embedded by the shared ZQ SFX UI module | SIL Open Font License 1.1: [fonts/OFL-VT323.txt](fonts/OFL-VT323.txt) |
| Knob images | the knobs | CC0 (public domain), from the g200kg KnobGallery: [knobs/PROVENANCE.md](knobs/PROVENANCE.md) |
| JUCE | the plugin framework | used under its GPL/AGPL option, https://juce.com |

The fonts and knob images come from the shared ZQ SFX UI module, zqsfx_ui
(https://github.com/themightyzq/zqsfx_ui, tag v0.7.3). These files are byte-for-byte copies of
that module's `assets/fonts/OFL-*.txt` and `assets/knobs/PROVENANCE.md`: copy them again whenever
Unravel moves to a module version that changes those assets.
