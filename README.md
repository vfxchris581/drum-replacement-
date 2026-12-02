# Drum Replacer

A drum replacement **VST3 plugin and standalone application** for macOS (Apple Silicon + Intel)
and Windows 10/11. It detects the hits on a recorded kick, snare or tom track and triggers
multi-layered, velocity-switched, round-robin samples exactly on the original transients:
replace the drum completely or blend it in.

![build](https://github.com/vfxchris581/drum-replacement-/actions/workflows/build.yml/badge.svg)

## Features

**Detection**
- Transient detection on a per-instrument focus band with transient shaping (emphasis)
- Envelope-rise onset test, absolute threshold, adaptive noise-floor threshold
- Retrigger window and decaying "ring protect" threshold (snare buzz, tom ring)
- Onset refinement on a separate attack envelope: **mean timing error 0.01–0.07 ms** in the tests
- Velocity from the band peak with adjustable ceiling, range and curve; Learn Velocity
- Fixed 10 ms look-ahead, reported to the host, so triggers land *on* the transient (not late)
- MIDI out (one note per hit, latency compensated) and MIDI in (trigger from notes)

**Bleed suppression / isolation**
- Cymbal / hi-hat rejection (HF-to-body ratio)
- Out-of-band isolation (energy outside the drum's band)
- Sidechain isolation: route e.g. the snare mic to the kick instance's sidechain
- Adaptive level rule (rejects hits far below the recent playing level)
- Learn Focus: analyses recent hits and sets the focus band automatically (adaptive filtering)
- Original gate: opens the original only around detected hits

**Sample engine**
- 4 layers per instance (e.g. top / bottom / room / attack), each with any number of samples
- Automatic velocity layers and round robins (by level, even split, or all round robin),
  random round robin without immediate repeats
- Per layer: volume, pan, pitch, attack, release, sample start, sample end, polarity,
  timing offset, velocity response, velocity-layer curve, mute, solo
- Automatic phase alignment (cross-correlation against the original, averaged over recent hits)
- WAV 8/16/24/32-bit int, 32/64-bit float, mono/stereo, any sample rate (Kaiser-sinc conversion)
- **TCI** (Slate Trigger instruments) via a decoder ported from the open-source
  [tci2wav](https://github.com/AidanScroggins/tci2wav) and checked byte-for-byte against it
- 64-bit (double) processing, no allocation / locks / file I/O on the audio thread

**Mixing**: original level, replacement level, blend, output, stereo width, pan.

**Workflow**
- Sample browser with your own library folders, preview, multi-select, drag & drop into layers
- Save / load single layers as instruments (`.drinst`)
- Factory presets (Studio Kick, Tight Metal Kick, Rock Snare, Metal Snare, Vintage Snare,
  Modern Rock Toms, Heavy Metal Toms, …) and user presets with import / export (`.drpreset`)
- Live hit display: waveform, threshold, triggers with velocity, rejected hits with reason,
  replacement position; zoom, freeze and scroll back
- **Offline / Edit** page: open a recording, detect, correct hits by hand (add, delete, move,
  change velocity, accept/reject), audition, export the replaced audio (WAV) or the hits (MIDI)

The factory kits are synthesised by the built-in drum synth (real multi-velocity, multi-round-robin
sample sets), so no third-party samples are shipped. Load your own WAV/TCI libraries for production.

## Download

Every push builds installers (GitHub → **Actions** → latest *Build* run → *Artifacts*).
Tagged versions (`v1.0.0`, …) are published under **Releases**.

| Platform | File |
|---|---|
| macOS 11+ (Apple Silicon + Intel) | `Drum-Replacer-<ver>-mac.dmg` → run *Install Drum Replacer.pkg* |
| Windows 10/11 x64 | `Drum-Replacer-<ver>-windows-setup.exe` (or the portable zip) |

The plugin installs to `/Library/Audio/Plug-Ins/VST3` (mac) or `C:\Program Files\Common Files\VST3` (Windows).
The builds are not code-signed/notarised: on macOS right-click → Open (or see *HOW TO INSTALL.txt* in the DMG);
on Windows choose *More info → Run anyway*.

## Quick start

1. Insert **Drum Replacer** on the drum track (kick, snare or tom close mic).
2. Pick the **instrument type** (top bar) – this loads tuned detection defaults – or a factory preset.
3. Load samples: drag WAV/TCI files from the browser (or your desktop) onto a layer, or use *Load…* / *Kit*.
4. Watch the hit display: lower **Threshold** / raise **Sensitivity** until all hits (including ghost
   notes) show orange markers; raise **Isolation** / **Cymbal Rej** if bleed triggers (red markers show
   what was rejected and why). Press **Learn Velocity** after a few bars.
5. Optional: route the neighbouring drum mic to the **sidechain** input and enable *Sidechain*.
6. Press **Align Phase** on each layer when blending with the original.
7. Set **Blend** in the Mixer tab: 1 = replacement only, centre = both, 0 = original.

Pro Tools hosts VST3 only through VST3-capable wrappers; the plugin itself is a standard VST3 and
is validated with [pluginval](https://github.com/Tracktion/pluginval) on every build.

See [Documentation/USER_GUIDE.md](Documentation/USER_GUIDE.md) for every control and
[Documentation/DETECTION.md](Documentation/DETECTION.md) for how detection works and its measured accuracy.

## Measured detection accuracy (automated tests)

Synthetic multi-mic recordings with exact ground truth (`Tests/Recordings/`, regenerated in CI), default
instrument settings unless noted:

| Scenario | Precision | Recall | Mean timing error |
|---|---|---|---|
| Snare groove incl. ghost notes to −30 dB, hi-hat bleed | 1.000 | 1.000 | 0.015 ms |
| Kick 16ths @ 190 BPM + 47 ms bursts | 1.000 | 1.000 | 0.069 ms |
| Rack-tom fill, floor-tom bleed, with floor mic as sidechain | 1.000 | 1.000 | 0.051 ms |
| (same, no sidechain) | 0.83–0.89 | 1.000 | 0.051 ms |
| Snare with crashes (−6 dB) and open hats | 1.000 | 0.938 | 0.76 ms |
| Kick with −10 dB snare bleed + snare mic sidechain | 1.000 | 1.000 | 0.060 ms |
| Room mic, snare (room-mic settings) | 0.842 | 1.000 | 0.13 ms |
| Snare groove at 48 / 96 / 192 kHz | 1.000 | 1.000 | ≤ 0.018 ms |

End to end through the real-time engine, a detected snare triggers the replacement within 0 samples
of the true transient. Known limits are documented in DETECTION.md.

## Building from source

Requirements: CMake 3.22+, a C++17 compiler (Xcode 14+ on macOS, Visual Studio 2022 on Windows,
GCC 11+/Clang 14+ on Linux). JUCE 8 is downloaded automatically (or pass `-DJUCE_SOURCE_DIR=...`).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release        # macOS: add -G Xcode ; Windows: -A x64
cmake --build build --config Release
```

Artefacts: `build/DrumReplacer_artefacts/Release/VST3/Drum Replacer.vst3` and `.../Standalone/`.
On macOS the build is universal (arm64 + x86_64).

Linux (for development and tests) needs `libasound2-dev libx11-dev libxrandr-dev libxinerama-dev
libxcursor-dev libxext-dev libfreetype6-dev libfontconfig1-dev`.

### Tests

```sh
./build/dre_tests                                     # detection accuracy, engine, samples, WAV, synth
./build/PluginTests_artefacts/Release/PluginTests     # real processor: presets, state, processing, MIDI
node Tests/tci_parity/make_fixtures.cjs fx && ./build/tci_parity_test fx && ./build/tci_load_test fx
./build/make_test_recordings out                      # writes the test recordings + truth files
```

Core-only build without JUCE: `cmake -S . -B build -DDRE_CORE_ONLY=ON`.

## Repository layout

```
DSP/              filters, resampler, lock-free queue
DetectionEngine/  hit detector, phase alignment, learn focus / velocity
SampleEngine/     WAV I/O, samples & zones, real-time engine, offline render, drum synth
TCI/              TCI decoder (tci2wav port) and loader
Presets/          factory presets and per-instrument detection defaults
Source/           JUCE plugin: processor, parameters, layer model, presets, editor
UI/               look and feel, hit display, layer panel, browser, offline editor
Tests/            unit + accuracy tests, test recordings, plugin tests, TCI parity
BuildScripts/     DMG / pkg and Windows installer scripts
Documentation/    user guide, detection notes, architecture
```

## License

MIT for this project's code (see LICENSE). TCI decoding is derived from tci2wav (MIT) – see
THIRD_PARTY_NOTICES.md. JUCE is used under its own license (AGPLv3 or a JUCE commercial/personal
licence); make sure your use of the binaries complies with it. Only load TCI libraries you own.
