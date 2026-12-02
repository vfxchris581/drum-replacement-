#include "TciLoader.h"
#include "../SampleEngine/WavIO.h"

namespace dre
{

TciLoadResult loadTci (const std::vector<uint8_t>& fileBytes, const std::string& sourcePath,
                       const tci::InflateFn& inflate)
{
    TciLoadResult r;
    const auto parsed = tci::parse (fileBytes, inflate);
    if (parsed.format == tci::Format::Unknown)
    {
        r.warnings.push_back ("not a recognised TCI file");
        return r;
    }
    r.recognised = true;
    r.format = tci::formatName (parsed.format);

    std::string base = sourcePath;
    if (auto slash = base.find_last_of ("/\\"); slash != std::string::npos) base = base.substr (slash + 1);
    const auto info = tci::describe (base);
    const auto exported = tci::exportWaves (parsed.waves, info.family, info.mic);

    for (const auto& f : exported.files)
    {
        AudioData audio;
        std::string err;
        if (! readWav (f.wav.data(), f.wav.size(), audio, &err) || audio.numFrames() == 0)
        {
            r.warnings.push_back (f.wave + ": " + err);
            continue;
        }
        auto s = std::make_shared<SampleBuffer>();
        s->left = audio.channels[0];
        if (audio.numChannels() > 1) s->right = audio.channels[1];
        s->sampleRate = audio.sampleRate;
        s->name = f.name;
        s->source = sourcePath + "#" + std::to_string (f.index);
        analyzeSample (*s);
        if (f.grade == "C") r.warnings.push_back (f.name + ": decoded with low confidence (" + f.note + ")");
        if (! f.note.empty() && f.note.find ("silent") != std::string::npos)
            r.warnings.push_back (f.name + ": " + f.note);
        r.samples.push_back (s);
    }
    for (const auto& f : exported.skipped)
        r.warnings.push_back (f.wave + " could not be decoded and was skipped");
    return r;
}

} // namespace dre
