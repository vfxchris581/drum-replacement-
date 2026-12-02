// Writes the synthetic test recordings (with ground-truth marker files) so they
// can be loaded into the standalone app or a DAW:
//   make_test_recordings <outDir>
#include "TestSignals.h"

#include <cstdio>
#include <filesystem>
#include <fstream>

int main (int argc, char** argv)
{
    const std::filesystem::path out = argc > 1 ? argv[1] : "Recordings";
    std::filesystem::create_directories (out);
    for (const auto& r : dretest::allRecordings (44100))
    {
        dre::AudioData a;
        a.sampleRate = r.fs;
        a.channels = { r.main };
        if (! r.key.empty()) a.channels.push_back (r.key); // stereo file: L = mic, R = sidechain mic
        const auto wav = out / (r.name + ".wav");
        dre::writeWavFile (wav.string(), a, 24);
        std::ofstream truth (out / (r.name + ".truth.txt"));
        truth << "# onset_sample velocity  (" << r.fs << " Hz)\n";
        for (const auto& h : r.truth) truth << h.time << " " << h.velocity << "\n";
        std::printf ("wrote %s (%zu hits)\n", wav.string().c_str(), r.truth.size());
    }
    return 0;
}
