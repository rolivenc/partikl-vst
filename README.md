# PARTIKL  (JUCE 8 · VST3)

**Spectral Harmonic Tuner** by Soundkiller. v1.0.0 (first release) - PARTIKL branding, Poppins type, refined knobs, grouped
layout with a collapsible Advanced panel, and a **Zero Latency** mode (default) next to the **Hi-Quality** mode.

PARTIKL measures the true frequency of every partial in the signal and pulls it onto the nearest tone of the
chord or scale you choose. Feed it noise and you get a resonant, sustained chord; feed it a mix and its partials
are re-harmonised. Spread, a chord-locked grain shimmer and a linked echo then widen and colour the result.

## Layout
| Area | Controls |
|---|---|
| **Header** | PARTIKL logo (click = About), preset bar (prev / list / next), **quality switch**, menu (UI size, About, preset folder) |
| **TUNE** | Range - **Depth** - Focus |
| **Centre** | Spectrum dots (drag the two grips for Low / High cut), Key (circle keyboard), Chord / Scale |
| **COLOR** | Spread - **Envelope** - Tone |
| **TEXTURE** | Ring, Shimmer, Echo level |
| **OUTPUT** | Mix, Output |
| **ADVANCED** (collapsible) | Window size; shimmer Size / Density / Grain Pitch; echo Sync, Time or Rate, Feedback, Filter, Width, Feed |

Primary knobs (Depth, Envelope, Spread, Ring, Shimmer, Echo) are drawn in full colour; secondary and advanced knobs
are quieter. A knob that has nothing to do right now (e.g. Size while Shimmer is 0 %) is dimmed.
Knob states: **hover** = brighter rim, **selected / dragging** = ring + stronger arc glow (stays ~2 s after you let go),
**automated by the DAW** = white-hot arc, dotted ring and a marker dot while the host is moving the parameter.

## Quality modes (default: Zero Latency)
| | Zero Latency | Hi-Quality |
|---|---|---|
| Latency reported to the host | **0 samples** | one window (512-4096 samples) |
| Dry signal | live, never delayed | in the same STFT frame, phase-aligned |
| Tuned layer | arrives one window after the dry (a resonant pre-delay) | exactly aligned with the dry |
| Depth | equal-power cross-fade: the tuned layer is added while the in-band dry signal is ducked in the time domain (LR4 low/high split at the cut handles, so everything outside the band is untouched) | equal-power blend per bin inside the frame |
| 0 % depth | bit-identical to the input | bit-identical (delayed by the window) |
| Focus | scales the dry duck (a tonal-only layer should not remove all the noise) | per-bin |

Use Zero Latency for tracking, live use and layered colour; switch to Hi-Quality for the most exact, fully
phase-aligned result (bass work, mix-down). The window size works in both: smaller = tighter, bigger = finer pitch
resolution (the Advanced panel explains the lag in milliseconds). Quality and window are not stored in presets.

## Controls
| Control | What it does |
|---|---|
| **Key / Chord / Scale** | 33 entries: triads, sevenths, extended chords, scales. |
| **Depth** | Level of the tuned layer. 0 % = untouched. |
| **Range** | Only partials within this many cents of a chord tone are tuned (Full = every partial). |
| **Focus** | 0 % tunes every bin; 100 % tunes only strong tonal peaks so texture and transients stay. |
| **Spread** | 3 slowly drifting, detuned voices per chord tone (up to ±100 ct). |
| **Envelope** | 0 %: lines follow the captured partials. 100 %: lines follow the input's smoothed spectral contour. |
| **Tone** | Tilt of the tuned layer around 1 kHz (−6 … +6 dB/oct). |
| **Ring** | Resonant sustain of the chord lines (up to ~2.5 s). |
| **Shimmer** (+ Size, Density, Grain Pitch) | Chord-locked grains: short bursts of chord-tone sinusoids spawned from the live lines. Left and right use different random streams for width. |
| **Echo** (+ Time/Rate, Sync, Feedback, Filter, Width, Feed) | Stereo echo fed by the shimmer grains (and optionally the main signal). 0 % = off, costs nothing. |
| **Mix / Output** | Dry-wet and output gain. |

## How it works
Hann STFT, 75 % overlap → phase-vocoder true-frequency estimate per bin → each bin is assigned to the nearest
chord tone (inside Range / a tonal peak) → energy landing on a tone is merged into one "line" → line level =
blend of captured partial energy and the smooth input contour (Envelope, energy-preserving) → each line is
re-synthesised as up to 3 drifting phase-continuous sinusoids with the exact Hann main-lobe kernel, optional
resonant sustain and tilt. In Hi-Quality the result is blended with the untouched bins inside the same frame
(so the band bypass is linear-phase); in Zero Latency the frame holds only the tuned layer and the dry path is
handled in the time domain.

## Build
Needs CMake ≥ 3.22 and a C++17 compiler. JUCE 8.0.15 is downloaded automatically (or pass `-DJUCE_DIR=/path/to/JUCE`).
```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target PARTIKL_VST3
```
Output: `build/PARTIKL_artefacts/Release/VST3/PARTIKL.vst3`
Copy it to `C:\Program Files\Common Files\VST3` (Windows), `~/Library/Audio/Plug-Ins/VST3` (macOS) or `~/.vst3` (Linux).
macOS: Xcode (`cmake -B build -G Xcode`) or Unix Makefiles both work; it builds a universal arm64 + x86_64 binary.
A standalone app is built too (`--target PARTIKL_Standalone`).

`.github/workflows/build.yml` builds the VST3 for Windows, macOS and Linux and runs the DSP tests.

## Tests
`cmake --build build --target PartiklTests`, then run the produced `PartiklTests` executable: bit-exact bypass,
all 33 chords/scales, octave-band level, depth, spread, range, focus, envelope, ring, band bypass, grains, delay,
fuzzing, plus the zero-latency path (0-sample bit-exact bypass, chord capture, out-of-band untouched, dry-tone removal)
at all four window sizes.

## Assets
`Assets/` holds the PARTIKL logo files and the Poppins fonts (Regular, Medium, Bold, Light); they are embedded
into the plugin as binary data. Poppins © Indian Type Foundry, SIL Open Font License 1.1.

## Notes
* Presets are small XML files in `<app data>/Soundkiller/PARTIKL/Presets/` (knobs only; key, chord, window and quality are never stored).
* JUCE is GPLv3/commercial; the VST3 SDK bundled with JUCE is GPLv3/MIT. A closed-source release needs a JUCE licence.
* Adding chords: append an entry to `chordTable` in `Source/HarmonicTuning.h` (a bitmask of semitones, e.g. `bits(0,4,7)`).
