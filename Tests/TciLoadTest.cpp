// Loads every .tci under a fixture directory through the plugin's TCI loader
// and checks that it produces playable velocity zones.
//   tci_load_test <fixtureDir>
#include "SampleEngine/WavIO.h"
#include "TCI/TciLoader.h"

#include <cstdio>
#include <filesystem>
#include <zlib.h>

static bool zinflate (const uint8_t* data, size_t size, bool raw, tci::Bytes& out)
{
    z_stream s {};
    if (inflateInit2 (&s, raw ? -15 : 15) != Z_OK) return false;
    s.next_in = const_cast<Bytef*> (data);
    s.avail_in = (uInt) size;
    uint8_t buf[65536];
    int rc;
    do
    {
        s.next_out = buf;
        s.avail_out = sizeof (buf);
        rc = inflate (&s, Z_NO_FLUSH);
        if (rc != Z_OK && rc != Z_STREAM_END) { inflateEnd (&s); return false; }
        out.insert (out.end(), buf, buf + (sizeof (buf) - s.avail_out));
        if (rc == Z_OK && s.avail_in == 0 && s.avail_out != 0) { inflateEnd (&s); return false; }
    } while (rc != Z_STREAM_END);
    inflateEnd (&s);
    return true;
}

int main (int argc, char** argv)
{
    if (argc < 2) { std::fprintf (stderr, "usage: tci_load_test <dir>\n"); return 2; }
    int files = 0, ok = 0, failed = 0;
    for (auto& e : std::filesystem::recursive_directory_iterator (argv[1]))
    {
        if (e.path().extension() != ".tci") continue;
        ++files;
        const auto bytes = dre::readBinaryFile (e.path().string());
        const auto r = dre::loadTci (bytes, e.path().string(), zinflate);
        if (! r.recognised) { std::printf ("unrecognised  %s\n", e.path().filename().string().c_str()); continue; }
        const auto zones = dre::buildZones (r.samples, dre::ZoneMode::ByPeakLevel);
        const bool emptyInstrument = r.samples.empty() && r.warnings.empty(); // valid file with no waves
        bool good = emptyInstrument || (! r.samples.empty() && ! zones.empty());
        for (auto& s : r.samples) good &= s->length() > 0 && s->sampleRate == 44100.0;
        std::printf ("%s %-6s %2zu samples %2zu zones %2zu warnings  %s\n", good ? "ok  " : "FAIL", r.format.c_str(),
                     r.samples.size(), zones.size(), r.warnings.size(), e.path().filename().string().c_str());
        good ? ++ok : ++failed;
    }
    std::printf ("%d tci files, %d loaded, %d failed\n", files, ok, failed);
    return failed == 0 && ok > 0 ? 0 : 1;
}
