// Parity test: decodes every .tci under <fixtureDir> with the C++ core and
// compares WAVs + MAP.txt byte for byte with <name>.expected/ produced by the
// reference tci2wav JavaScript (tests/parity/make_fixtures.cjs).
#include "TciDecoder.h"

#include <zlib.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

namespace fs = std::filesystem;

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

static tci::Bytes readFile (const fs::path& p)
{
    std::ifstream f (p, std::ios::binary);
    return tci::Bytes ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
}

int main (int argc, char** argv)
{
    if (argc < 2) { std::cerr << "usage: parity_test <fixtureDir>\n"; return 2; }
    const fs::path root = argv[1];
    int checked = 0, failures = 0;

    for (auto& e : fs::recursive_directory_iterator (root))
    {
        if (e.path().extension() != ".tci") continue;
        const std::string rel = fs::relative (e.path(), root).generic_string();
        fs::path exp = e.path();
        exp.replace_extension (".expected");
        const std::string expected = [&] { std::ifstream f (exp / "RESULT.txt"); std::stringstream ss; ss << f.rdbuf(); return ss.str(); }();

        auto parsed = tci::parse (readFile (e.path()), zinflate);
        if (parsed.format == tci::Format::Unknown)
        {
            const bool ok = expected == "unrecognized\n";
            std::cout << (ok ? "ok   " : "FAIL ") << rel << " (unrecognized)\n";
            failures += ! ok; ++checked;
            continue;
        }
        const auto info = tci::describe (rel);
        const auto res = tci::exportWaves (parsed.waves, info.family, info.mic);

        bool ok = true;
        auto fail = [&] (const std::string& why) { if (ok) std::cout << "FAIL " << rel << "\n"; ok = false; std::cout << "     " << why << "\n"; };

        const char* fmt = parsed.format == tci::Format::V2 ? "V2" : parsed.format == tci::Format::V1 ? "V1" : "Editor";
        const std::string result = std::string (fmt) + " " + info.family + " " + info.mic + "\n";
        if (result != expected) fail ("result: got '" + result + "' want '" + expected + "'");

        const auto mapBytes = readFile (exp / "MAP.txt");
        if (std::string (mapBytes.begin(), mapBytes.end()) != res.mapText)
            fail ("MAP.txt differs:\n--- got\n" + res.mapText + "--- want\n" + std::string (mapBytes.begin(), mapBytes.end()));

        size_t expectedWavs = 0;
        for (auto& x : fs::directory_iterator (exp)) expectedWavs += x.path().extension() == ".wav";
        if (expectedWavs != res.files.size()) fail ("wav count differs");
        for (auto& f : res.files)
            if (readFile (exp / f.name) != f.wav) fail ("wav bytes differ: " + f.name);

        if (ok) std::cout << "ok   " << rel << " (" << res.files.size() << " wavs, " << res.skipped.size() << " skipped)\n";
        failures += ! ok; ++checked;
    }
    std::cout << checked << " fixtures, " << failures << " failures\n";
    return (failures || checked == 0) ? 1 : 0;
}
