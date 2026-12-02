// RIFF/WAVE reader and writer without external dependencies.
// Reads PCM 8/16/24/32-bit, IEEE float 32/64-bit, WAVE_FORMAT_EXTENSIBLE,
// RF64 is not supported. Any channel count (all channels kept), any rate.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dre
{

struct AudioData
{
    std::vector<std::vector<float>> channels;
    double sampleRate = 44100.0;
    int bitsPerSample = 0;
    bool isFloat = false;

    int numChannels() const noexcept { return (int) channels.size(); }
    size_t numFrames() const noexcept { return channels.empty() ? 0 : channels[0].size(); }
};

bool readWav (const uint8_t* data, size_t size, AudioData& out, std::string* error = nullptr);
bool readWavFile (const std::string& path, AudioData& out, std::string* error = nullptr);

// bits: 16, 24 (PCM) or 32 (IEEE float)
std::vector<uint8_t> writeWav (const AudioData& in, int bits);
bool writeWavFile (const std::string& path, const AudioData& in, int bits);

std::vector<uint8_t> readBinaryFile (const std::string& path);

} // namespace dre
