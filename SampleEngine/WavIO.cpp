#include "WavIO.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>

namespace dre
{

static uint32_t rd32 (const uint8_t* p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); }
static uint16_t rd16 (const uint8_t* p) { return (uint16_t) (p[0] | (p[1] << 8)); }

static bool fail (std::string* e, const char* msg) { if (e) *e = msg; return false; }

bool readWav (const uint8_t* d, size_t size, AudioData& out, std::string* error)
{
    if (size < 12 || std::memcmp (d, "RIFF", 4) != 0 || std::memcmp (d + 8, "WAVE", 4) != 0)
        return fail (error, "not a RIFF/WAVE file");

    uint16_t format = 0, channels = 0, bits = 0, blockAlign = 0;
    uint32_t rate = 0;
    const uint8_t* pcm = nullptr;
    size_t pcmSize = 0;

    size_t pos = 12;
    while (pos + 8 <= size)
    {
        const uint8_t* ck = d + pos;
        size_t len = rd32 (ck + 4);
        const size_t body = pos + 8;
        if (body + len > size) len = size - body; // tolerate truncated final chunk

        if (std::memcmp (ck, "fmt ", 4) == 0 && len >= 16)
        {
            format = rd16 (d + body);
            channels = rd16 (d + body + 2);
            rate = rd32 (d + body + 4);
            blockAlign = rd16 (d + body + 12);
            bits = rd16 (d + body + 14);
            if (format == 0xFFFE && len >= 26)
                format = rd16 (d + body + 24); // sub-format GUID starts with the format tag
        }
        else if (std::memcmp (ck, "data", 4) == 0)
        {
            pcm = d + body;
            pcmSize = len;
        }
        pos = body + len + (len & 1);
    }

    if (pcm == nullptr || channels == 0 || rate == 0)
        return fail (error, "missing fmt or data chunk");
    if (! (format == 1 || format == 3))
        return fail (error, "unsupported WAV encoding (only PCM and IEEE float)");
    const int bytes = bits / 8;
    if (bytes < 1 || bytes > 8 || (format == 3 && bits != 32 && bits != 64) || (format == 1 && bits > 32))
        return fail (error, "unsupported bit depth");
    if (blockAlign == 0) blockAlign = (uint16_t) (bytes * channels);

    const size_t frames = pcmSize / blockAlign;
    out.channels.assign (channels, std::vector<float> (frames));
    out.sampleRate = rate;
    out.bitsPerSample = bits;
    out.isFloat = format == 3;

    for (size_t f = 0; f < frames; ++f)
    {
        const uint8_t* fr = pcm + f * blockAlign;
        for (int c = 0; c < channels; ++c)
        {
            const uint8_t* p = fr + c * bytes;
            float v = 0.f;
            if (format == 3)
            {
                if (bits == 32) { float x; std::memcpy (&x, p, 4); v = x; }
                else { double x; std::memcpy (&x, p, 8); v = (float) x; }
            }
            else switch (bits)
            {
                case 8:  v = ((int) p[0] - 128) / 128.f; break;
                case 16: v = (int16_t) rd16 (p) / 32768.f; break;
                case 24: { int32_t x = (int32_t) ((uint32_t) p[0] << 8 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 24) >> 8; v = x / 8388608.f; break; }
                case 32: v = (float) ((double) (int32_t) rd32 (p) / 2147483648.0); break;
                default: return fail (error, "unsupported bit depth");
            }
            if (! std::isfinite (v)) v = 0.f;
            out.channels[(size_t) c][f] = v;
        }
    }
    return true;
}

std::vector<uint8_t> readBinaryFile (const std::string& path)
{
    std::ifstream f (path, std::ios::binary);
    if (! f) return {};
    return std::vector<uint8_t> ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
}

bool readWavFile (const std::string& path, AudioData& out, std::string* error)
{
    const auto bytes = readBinaryFile (path);
    if (bytes.empty()) return fail (error, "could not read file");
    return readWav (bytes.data(), bytes.size(), out, error);
}

static void put32 (std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back ((uint8_t) (x >> (8 * i))); }
static void put16 (std::vector<uint8_t>& v, uint16_t x) { v.push_back ((uint8_t) x); v.push_back ((uint8_t) (x >> 8)); }

std::vector<uint8_t> writeWav (const AudioData& in, int bits)
{
    const int ch = std::max (1, in.numChannels());
    const size_t frames = in.numFrames();
    const bool flt = bits == 32;
    const int bytes = bits / 8;
    const uint32_t dataSize = (uint32_t) (frames * (size_t) ch * (size_t) bytes);

    std::vector<uint8_t> v;
    v.reserve (44 + dataSize);
    v.insert (v.end(), { 'R', 'I', 'F', 'F' }); put32 (v, 36 + dataSize);
    v.insert (v.end(), { 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ' }); put32 (v, 16);
    put16 (v, flt ? 3 : 1); put16 (v, (uint16_t) ch);
    put32 (v, (uint32_t) std::lround (in.sampleRate));
    put32 (v, (uint32_t) std::lround (in.sampleRate) * (uint32_t) (ch * bytes));
    put16 (v, (uint16_t) (ch * bytes)); put16 (v, (uint16_t) bits);
    v.insert (v.end(), { 'd', 'a', 't', 'a' }); put32 (v, dataSize);

    for (size_t f = 0; f < frames; ++f)
        for (int c = 0; c < ch; ++c)
        {
            const float s = in.channels.empty() ? 0.f : in.channels[(size_t) c][f];
            if (flt) { uint32_t u; std::memcpy (&u, &s, 4); put32 (v, u); }
            else
            {
                const double cl = std::clamp ((double) s, -1.0, 1.0);
                if (bits == 16) put16 (v, (uint16_t) (int16_t) std::lround (cl * 32767.0));
                else
                {
                    const int32_t x = (int32_t) std::lround (cl * 8388607.0);
                    v.push_back ((uint8_t) x); v.push_back ((uint8_t) (x >> 8)); v.push_back ((uint8_t) (x >> 16));
                }
            }
        }
    return v;
}

bool writeWavFile (const std::string& path, const AudioData& in, int bits)
{
    const auto v = writeWav (in, bits);
    std::ofstream f (path, std::ios::binary);
    if (! f) return false;
    f.write ((const char*) v.data(), (std::streamsize) v.size());
    return (bool) f;
}

} // namespace dre
