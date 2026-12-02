# Architecture

```
                         ┌──────────────── message thread ────────────────┐
 UI (Source/PluginEditor, UI/*) ── APVTS params ── ParamCache (atomics)    │
       │                    LayerModel ── ThreadPool: load WAV/TCI, SRC, zones
       │                         │  setLayerContent() (atomic hand-off)    │
       │                         ▼                                          │
 audio thread:  DrumReplacerProcessor::processBlock<float|double>          │
                  → ReplacerEngine::process                                 │
                      HitDetector ─ hits ─ voices (4 layers) ─ mix          │
                      ├─ display / hit SPSC queues ──► timer ─► WaveformView
                      ├─ capture slots ──► alignPhase / learnFocus          │
                      └─ retired content queue ──► collectGarbage (deletes) ┘
```

## Real-time rules

* `ReplacerEngine::process` never allocates, locks or touches files (verified by a test that counts
  `operator new` calls during processing).
* Layer content is built off the audio thread and handed over with an atomic pointer exchange; the
  replaced content goes back through a lock-free queue and is deleted on the message thread.
* Parameters are read through cached `std::atomic<float>*` pointers.
* UI data (waveform, hits, captures for phase analysis) leaves the audio thread through wait-free
  single-producer/single-consumer queues.

## Core library (no JUCE)

`dre_core` (DSP/, DetectionEngine/, SampleEngine/, TCI/, Presets/) is plain C++17 so it can be
tested in isolation, used by the offline renderer and reused in other hosts.

| Component | File |
|---|---|
| Biquads, band focus | DSP/Biquad.h |
| Kaiser-sinc sample-rate conversion | DSP/Resampler.cpp |
| Hit detector | DetectionEngine/HitDetector.cpp |
| Phase alignment, learn focus / velocity | DetectionEngine/Analysis.cpp |
| WAV reader/writer | SampleEngine/WavIO.cpp |
| Samples, onset analysis, velocity zones | SampleEngine/Sample.cpp |
| Real-time engine (voices, mix, gate) | SampleEngine/ReplacerEngine.cpp |
| Offline detect / render | SampleEngine/Offline.cpp |
| Factory kit synthesiser | SampleEngine/DrumSynth.cpp |
| TCI decoding | TCI/TciDecoder.cpp, TCI/TciLoader.cpp |

## Timing model

Input sample *t* is analysed when it arrives. A hit with onset *t* is known at most
`gap + detect time` later (< 10 ms), and is scheduled to sound at output time `t + L`
(L = 10 ms look-ahead = reported latency) plus the layer offset. The original is delayed by L, so
both line up after host latency compensation. MIDI out notes are emitted at the same output time.

## TCI

TCI is Slate Digital's proprietary, compressed instrument container – it is not a WAV file. The
decoder is a C++ port of the MIT-licensed open-source tci2wav reverse-engineering project and is
verified byte-for-byte against the reference JavaScript implementation (`Tests/tci_parity`). Waves
the decoder cannot solve are reported and skipped, never guessed. For stereo (room/overhead) waves
the first ~2 ms of the attack are not yet decodable and are left silent (reported as a warning in the
layer's sample list).
