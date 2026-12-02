// TCI (Slate Trigger 2 instrument) decoder core.
//
// C++ port of the MIT-licensed tci2wav decoder by Aidan Scroggins
// (https://github.com/AidanScroggins/tci2wav, see THIRD_PARTY_NOTICES.md).
// The port is behaviour-for-behaviour identical to the reference web/ JS code
// and is checked byte-for-byte against it in tests/.
//
// This library has no dependencies besides the C++17 standard library. The
// only external capability it needs - zlib inflate for the V2 footer - is
// injected as a callback so the GUI can use JUCE's zlib and tests can use the
// system zlib.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace tci
{

using Bytes = std::vector<uint8_t>;

// Inflate a zlib-wrapped (raw == false) or raw deflate (raw == true) stream.
// Must return false on error. Trailing bytes after the stream end are allowed.
using InflateFn = std::function<bool (const uint8_t* data, size_t size, bool raw, Bytes& out)>;

struct Wave
{
    uint32_t comp = 0;          // used bit length of this wave's bitstream
    uint32_t frames = 0;        // voice play length in frames
    std::string stereo = "?";   // footer wd{i}stereo ("1..." = stereo)
    uint32_t samples = 0;       // footer joint sample count (informational)
    Bytes blob;                 // V2: this wave's bitstream bytes
    bool hasV1 = false;         // V1 / Editor: already-decoded samples
    std::vector<int32_t> v1;
};

enum class Format { Unknown, V2, V1, Editor };

const char* formatName (Format f);

struct ParseResult
{
    Format format = Format::Unknown;
    std::vector<Wave> waves;
};

// Detects V2 -> V1 -> Editor in that order, like the reference app.
ParseResult parse (const Bytes& file, const InflateFn& inflate);

std::optional<std::vector<Wave>> parseV2 (const Bytes& file, const InflateFn& inflate);
std::optional<std::vector<Wave>> parseV1 (const Bytes& file);
std::optional<std::vector<Wave>> parseEditor (const Bytes& file);

// ---- Output -----------------------------------------------------------------

struct ExportedFile
{
    std::string name;       // e.g. ACKick_NRG_V01_RR1.wav (empty when skipped)
    std::string wave;       // wave00, wave01, ...
    int index = 0;          // wave index inside the .tci
    int channels = 1;
    std::string grade;      // A exact, B close, C verify by ear, X skipped
    long long peak = 0;
    std::string note;
    Bytes wav;              // complete 24-bit / 44.1 kHz RIFF file
    bool skipped = false;
};

struct ExportResult
{
    std::vector<ExportedFile> files;   // written WAVs, velocity order
    std::vector<ExportedFile> skipped; // waves that could not be decoded
    std::string mapText;               // MAP.txt contents
};

enum class Naming
{
    VelocityRoundRobin, // FAMILY_MIC_V##_RR#.wav (reference behaviour)
    WaveIndex           // FAMILY_MIC_wave##.wav, original order
};

ExportResult exportWaves (const std::vector<Wave>& waves, const std::string& family,
                          const std::string& mic, Naming naming = Naming::VelocityRoundRobin);

Bytes makeWav (const std::vector<int32_t>& left, const std::vector<int32_t>* right);

// ---- Naming -----------------------------------------------------------------

struct NameInfo
{
    std::string file, base, dir, family, mic;
};

std::string cleanName (const std::string& s, const std::string& fallback);

// relPath uses '/' separators. "Kicks/ACKick/ACKick NRG.tci" ->
// family "ACKick", mic "NRG", dir "Kicks/ACKick".
NameInfo describe (const std::string& relPath);

// ---- Lower-level pieces (exposed for tests) ---------------------------------

struct Spec
{
    enum Kind { None, Raw, Blk, Blocks, Tail8 } kind = None;
    int n = 0;                       // Raw: head sample count
    long long S = 0, k = 0, C = 0, T = 0; // Blk / Blocks(T) / Tail8(T)
    std::vector<std::pair<int, int>> blocks; // Blocks: (k, count)
};

struct Solve
{
    Spec spec;
    std::string grade;
    std::string note;
};

Solve solveWave (const Bytes& w, uint32_t frames);
std::vector<int32_t> decodeWave (const Bytes& w, const Spec& spec);
std::vector<int32_t> applyVoiceRule (const std::vector<int32_t>& v, uint32_t frames);

struct StereoResult
{
    std::vector<int32_t> L, R;
    long long headSamples = 0, headFrames = 0, tailStart = 0, tailSamples = 0;
};

std::optional<StereoResult> decodeStereo (const Bytes& w, long long comp, long long frames);

} // namespace tci
