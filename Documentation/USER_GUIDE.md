# User guide

## Top bar

| Control | |
|---|---|
| Presets | Factory and user presets, import / export `.drpreset`, delete, open the preset folder |
| Save | Save the complete state (parameters + layer samples) as a user preset |
| Instrument | Kick / Snare / Rack Tom / Floor Tom / Percussion – loads tuned detection defaults and the GM MIDI note |
| L+R / Left / Right | Which input channel(s) drive detection |
| Detect | Detection on/off (off = trigger only from MIDI) |
| Sidechain | Use the sidechain input for bleed isolation; "key: connected" shows when the host routes audio to it |
| IN / OUT | Peak meters |

User presets live in `Documents/Drum Replacer/Presets`. A preset stores the sample *file paths*;
moving your library breaks them (the layer shows "file not found").

## Sample browser

`+` adds a folder as a library, `-` removes it from the list (files are untouched). Click a file to
preview it (Auto preview), double-click to load it into the target layer, or select several
(Shift/Cmd-click) and press **Load to** / drag them onto a layer. Dropping a folder on a layer loads
all WAV/TCI files in it.

## Layers tab

Each of the 4 layers is an independent replacement voice played on every hit (e.g. top, bottom,
room, sub). Drop files on the panel or use **Load…** (multi-select), **Kit** (built-in synthesised
kits), **Clear**. The `…` menu saves/loads a single layer as an instrument (`.drinst`).

Velocity mapping of the loaded files:
* *Velocity by level* – files are sorted by peak level; files within 1 dB of each other become
  round robins of one velocity layer.
* *Even velocity split* – each file is its own velocity layer, evenly spaced.
* *All round robin* – one layer, every file is a round-robin variation.

A TCI file contributes all its velocity layers and round robins.

| Knob | |
|---|---|
| Volume, Pan | Layer level and position (stereo samples: balance) |
| Pitch | ±24 semitones (high-quality interpolation) |
| Attack | Fade-in at the sample start (soften the attack) |
| Release | Fade-out before the sample end |
| Start | Sample start relative to the sample's transient (negative includes pre-attack) |
| End | Sample length in ms (0 = whole sample) |
| Offset | Timing / phase offset of the layer (−5…+20 ms) |
| Vel Resp | How much hit velocity changes the gain (0 = always full level) |
| Vel Layer | Skews which velocity layer is chosen (negative = softer samples) |
| Ø / M / S | Polarity invert, mute, solo |
| Align Phase | Cross-correlates the layer against the last hits of the original and sets Offset and Ø |

## Detection tab

See DETECTION.md for the algorithm. Typical workflow: start from the instrument defaults, play the
track, then
* missed soft hits → lower **Threshold**, raise **Sensitivity**
* double triggers on one hit → raise **Retrigger** or **Ring Protect**
* triggers from other drums → raise **Isolation**, use the sidechain, or press **Learn Focus**
* triggers from cymbals → raise **Cymbal Rej**
* triggers slightly early/late against your taste → **Timing** (±2 ms)
* **Detect Time**: how long the peak (velocity) is measured after the onset – longer for kicks
* **Transient**: emphasises the attack in the detection signal (more = better for fast patterns,
  less = less sensitive to cymbal hiss)
* **Vel Ceiling / Range / Curve** or **Learn Velocity** to map dynamics.

MIDI: one note per hit is sent (note = *MIDI Out Note*, velocity = hit velocity), aligned with the
latency-compensated audio – record it to get an editable MIDI track. With *MIDI In* on, incoming notes
(*MIDI In Note*, 0 = any) trigger the layers too. *Stop on transport stop* fades ringing samples.

## Mixer tab

**Blend**: 0 = original only, centre = original and replacement both at full level, 1 = replacement
only. **Original** / **Replacement** levels, **Output**, replacement **Width** (0 = mono, 2 = extra
wide) and **Pan**. **Gate original between hits** opens the original only around detected hits (Hold,
Release, Floor) – removes bleed when blending.

## Offline / Edit tab (manual hit correction)

1. **Open Audio…** (or drop a WAV/AIFF/FLAC) – e.g. a bounce of the drum track.
2. **Detect Hits** with the current Detection settings.
3. Correct: click to select, drag to move, Shift+drag up/down for velocity, double-click to add
   (snaps to the nearest transient), Delete or right-click to delete or reject/accept. Mouse wheel zooms.
4. **Play Result** auditions the replacement through the output; **Export Audio…** writes a 24-bit WAV
   (same length and timing as the input); **Export MIDI…** writes the hits as a MIDI file (120 BPM grid,
   so import at 120 BPM or use the time in seconds).

## Latency

The plugin reports 10 ms latency (look-ahead). All modern DAWs compensate automatically; with
compensation off, the replacement and original will be 10 ms late.
