# Presets

* `FactoryPresets.cpp` – factory presets (Studio Kick, Tight Metal Kick, Rock Snare, Metal Snare,
  Vintage Snare, Modern Rock Toms / Floor Tom, Heavy Metal Toms / Floor Tom, Percussion Block) and the
  tuned per-instrument detection defaults. Factory kits are rendered by `SampleEngine/DrumSynth.cpp`
  at the host sample rate (5 velocity layers × 3 round robins by default).
* User presets are saved as `.drpreset` (XML: all parameters + each layer's sample files) in
  `Documents/Drum Replacer/Presets` and can be imported / exported from the Presets menu.
* Single layers can be saved as instruments (`.drinst`) from the layer's `…` menu.
