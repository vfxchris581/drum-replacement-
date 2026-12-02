// Loads Slate Trigger .tci instruments into SampleBuffers.
//
// TCI is a proprietary, compressed container - it is NOT a WAV file. Decoding
// uses TciDecoder (C++ port of the MIT-licensed open-source tci2wav decoder,
// https://github.com/AidanScroggins/tci2wav, verified byte-for-byte against the
// reference implementation in Tests/tci_parity). Waves the decoder cannot solve
// are reported, never guessed.
#pragma once

#include "../SampleEngine/Sample.h"
#include "TciDecoder.h"

#include <string>
#include <vector>

namespace dre
{

struct TciLoadResult
{
    bool recognised = false;
    std::string format;               // "V2", "V1", "Editor"
    std::vector<SamplePtr> samples;   // velocity order (softest first)
    std::vector<std::string> warnings;
};

TciLoadResult loadTci (const std::vector<uint8_t>& fileBytes, const std::string& sourcePath,
                       const tci::InflateFn& inflate);

} // namespace dre
