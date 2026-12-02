# Detection engine

Source: `DetectionEngine/HitDetector.{h,cpp}`. Everything below runs per sample on the audio
thread with preallocated buffers.

## Signal flow

```
input (L+R / L / R)
  └─ HP 20 Hz ─┬─ broadband envelope ───────────────────────── onset fallback
               ├─ HP 700 Hz attack envelope ─────────────────── onset refinement
               ├─ HP 7 kHz ──────────────────────────────────── cymbal ratio
               └─ focus band (24 dB/oct HP + LP)
                     └─ transient shaping (blend with normalised 1st difference)
                           └─ |x| → fast envelope (instant attack, 5–15 ms release)
sidechain key ── HP 20 Hz ── |x| history ────────────────────── sidechain isolation
```

## Onset decision

A candidate starts when all of these hold:

1. **Threshold** – fast envelope above the effective threshold, which is the maximum of
   * the absolute *Threshold*,
   * the adaptive noise floor + margin (*Adaptive*; the floor is a minimum tracker that rises at
     most 6 dB/s, so busy playing does not lift it into the hits),
   * the decaying post-hit threshold (*Ring Protect*: starts −36…0 dB under the last hit's
     peak and decays with 10–110 ms).
2. **Rise** – the envelope has risen by the *Sensitivity* margin (0.5–9.5 dB) above its own
   maximum over the previous 12 ms (or one period of the focus HP), measured with a gap of a
   quarter period (a kick needs ~6 ms to rise). This is what separates a new hit on top of a
   ringing tail from the tail's own noise crests.
3. **Retrigger** – at least *Retrigger* ms since the last accepted onset.

The detector then measures for *Detect Time* (0.25–6 ms) to find the peak (velocity) and to
classify the hit:

| Rejection | Rule | Control |
|---|---|---|
| Cymbal | >7 kHz peak vs focus-band peak above 18…−12 dB | Cymbal Rej |
| Out of band (isolation) | focus-band peak vs broadband peak below −30…−6 dB | Isolation |
| Sidechain bleed | key mic (looking back 15 ms) louder than this mic by more than 24…−6 dB | Isolation + Sidechain |
| Adaptive level | peak more than 48…12 dB below the running level of recent hits (decays 6 dB/s) | Adaptive |

Rejected hits are shown in red in the hit display with their reason letter.

## Sample-accurate placement

The onset is refined backwards from the peak on the attack envelope (10 % of the way from the
pre-hit level to the peak), falling back to the broadband envelope for hits without attack
content. Replacement samples are analysed with the same 10 % rule, so their transient is placed on
the detected onset. The engine runs with a fixed **10 ms look-ahead** that is reported as plugin
latency; the original is delayed by the same amount, so after host delay compensation the
replacement is aligned with the original and with the rest of the session.

## Velocity

`velocity = ((peakDb − (ceiling − range)) / range) ^ 3^(−curve)` clamped to 0…1.
*Learn Velocity* sets the ceiling to the loudest recent hit + 1 dB and the range to cover the
softest one. Velocity selects the velocity layer (with the per-layer *Vel Layer* curve) and,
through *Vel Resp*, the gain.

## Tuning and results

Defaults per instrument (`Presets/FactoryPresets.cpp`) were tuned with parameter sweeps on the
test recordings (`Tests/TestSignals.h`); the accuracy tests in `Tests/DetectionTests.cpp` run in
CI on every push. Current results are in the README.

## Known limits

* A ghost note directly after a full accent (e.g. the next 16th at 120 BPM) whose level is more than
  ~10 dB *below the accent's still-decaying tail* cannot be separated by energy – it is physically
  buried. Ghost notes elsewhere are detected down to about −30 dB. Use the Offline / Edit page to add
  such notes by hand, or lower *Ring Protect* and raise *Sensitivity* for that passage.
* A snare masked by a crash only ~6 dB quieter than it in the snare mic can be missed at default
  sensitivity (1 of 16 in the test). Raise *Sensitivity* slightly if your snare mic hears a lot of cymbal.
* Toms bleeding into each other look identical to real tom hits; route the neighbouring tom's mic to
  the sidechain for clean results (100 % precision in the test vs 83–89 % without).
* Room / overhead mics contain every drum at similar levels; detection there works (100 % recall,
  84 % precision in the test) but close mics are preferred for triggering.
