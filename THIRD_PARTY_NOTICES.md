# Third-party notices

## tci2wav — https://github.com/AidanScroggins/tci2wav

The decoder in `TCI/TciDecoder.cpp` is a C++ port of tci2wav's `web/decode.js`,
`web/solve.js`, `web/stereo.js` and `web/export.js`. Those files are vendored unchanged
in `Tests/tci_parity/reference/` as the test oracle.

```
MIT License

Copyright (c) 2026 Aidan Scroggins

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## JUCE — https://juce.com

The desktop app and CLI are built with JUCE 8 (downloaded at build time), used under the
AGPLv3 / JUCE licence terms. See https://juce.com/legal/juce-8-licence/.

## JUCE — https://juce.com

The plugin and standalone application are built with JUCE 8 (downloaded at build time, not
vendored). JUCE is dual licensed under the AGPLv3 and the JUCE licence; distribution of binaries
must comply with one of them. JUCE includes the Steinberg VST3 SDK, which is subject to its own
licence terms.
