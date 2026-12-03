// C++ port of tci2wav (MIT, Aidan Scroggins). See TciDecoder.h.
#include "TciDecoder.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace tci
{

namespace
{
constexpr int BLOCK_SAMPLES = 201;
constexpr int MAX_K = 24;

// ---- Bitstream primitives (MSB-first, bytes past the end read as 0) ---------

inline uint32_t byteOr0 (const uint8_t* p, size_t n, long long i)
{
    return (i >= 0 && (size_t) i < n) ? p[i] : 0u;
}

struct BitView
{
    const uint8_t* p = nullptr;
    size_t n = 0;

    BitView() = default;
    BitView (const uint8_t* data, size_t size) : p (data), n (size) {}
    explicit BitView (const Bytes& b) : p (b.data()), n (b.size()) {}

    BitView sub (size_t offset) const
    {
        if (offset >= n) return { p + n, 0 };
        return { p + offset, n - offset };
    }

    long long bits() const { return (long long) n * 8; }

    int bitAt (long long pos) const
    {
        if (pos < 0) return 0;
        return (int) ((byteOr0 (p, n, pos >> 3) >> (7 - (pos & 7))) & 1u);
    }

    int byteAt (long long pos) const
    {
        const long long j = pos >> 3;
        const int s = (int) (pos & 7);
        uint32_t v = byteOr0 (p, n, j) << s;
        if (s) v |= byteOr0 (p, n, j + 1) >> (8 - s);
        return (int) (v & 0xFF);
    }

    // k-bit sign-magnitude field (1 <= k <= 24). k == 1 always decodes to 0.
    int32_t readSM (long long pos, int k) const
    {
        const long long j = pos >> 3;
        const int s = (int) (pos & 7);
        const uint32_t word = (byteOr0 (p, n, j) << 24) | (byteOr0 (p, n, j + 1) << 16)
                            | (byteOr0 (p, n, j + 2) << 8) | byteOr0 (p, n, j + 3);
        const uint32_t code = (word >> (32 - s - k)) & ((1u << k) - 1u);
        const int32_t mag = (int32_t) (code & ((1u << (k - 1)) - 1u));
        return ((code >> (k - 1)) & 1u) && mag ? -mag : mag;
    }

    int32_t sm24 (size_t i) const
    {
        const uint32_t v = (byteOr0 (p, n, (long long) i) << 16)
                         | (byteOr0 (p, n, (long long) i + 1) << 8)
                         | byteOr0 (p, n, (long long) i + 2);
        return (v & 0x800000u) ? -(int32_t) (v & 0x7FFFFFu) : (int32_t) v;
    }
};

uint32_t le32 (const Bytes& b, size_t off)
{
    return (uint32_t) b[off] | ((uint32_t) b[off + 1] << 8) | ((uint32_t) b[off + 2] << 16)
         | ((uint32_t) b[off + 3] << 24);
}

uint32_t be32 (const Bytes& b, size_t off)
{
    return ((uint32_t) b[off] << 24) | ((uint32_t) b[off + 1] << 16) | ((uint32_t) b[off + 2] << 8)
         | (uint32_t) b[off + 3];
}

// JS parseInt(): leading whitespace, optional sign, digits; NaN if no digits.
std::optional<long long> jsParseInt (const std::string& s)
{
    size_t i = 0;
    while (i < s.size() && std::isspace ((unsigned char) s[i])) ++i;
    bool neg = false;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) neg = s[i++] == '-';
    long long v = 0;
    bool any = false;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9')
    {
        v = v * 10 + (s[i++] - '0');
        any = true;
        if (v > (1LL << 52)) break;
    }
    if (! any) return std::nullopt;
    return neg ? -v : v;
}

std::string fixed (double v, int digits)
{
    char buf[64];
    std::snprintf (buf, sizeof (buf), "%.*f", digits, v);
    return buf;
}

// ---- V1 residual stream -----------------------------------------------------

// Chain of [k:8][201 x k-bit] blocks from bitPos; must yield exactly `count`
// samples and consume exactly `comp` bits.
std::optional<std::vector<int32_t>> v1Stream (const BitView& u8, long long bitPos, long long comp, long long count)
{
    std::vector<int32_t> out ((size_t) count, 0);
    const long long end = bitPos + comp;
    long long pos = bitPos, n = 0;
    while (n < count)
    {
        if (pos + 8 > end) return std::nullopt;
        const int k = u8.byteAt (pos);
        if (k < 1 || k > MAX_K) return std::nullopt;
        pos += 8;
        const long long take = std::min<long long> (BLOCK_SAMPLES, count - n);
        if (pos + take * k > end) return std::nullopt;
        for (long long i = 0; i < take; ++i, ++n)
            out[(size_t) n] = u8.readSM (pos + i * k, k);
        pos += take * k;
    }
    if (pos != end) return std::nullopt;
    return out;
}

struct BlocksOut
{
    std::vector<int32_t> samples;
    long long endpos = 0;
};

BlocksOut decodeBlocks (const BitView& u8, long long bitlen, long long pos)
{
    BlocksOut r;
    while (pos + 8 <= bitlen)
    {
        const int k = u8.byteAt (pos);
        if (! (k >= 1 && k <= MAX_K)) break;
        pos += 8;
        long long n = BLOCK_SAMPLES;
        if (pos + n * k > bitlen) n = (bitlen - pos) / k;
        if (n <= 0) break;
        for (long long i = 0; i < n; ++i)
        {
            r.samples.push_back (u8.readSM (pos, k));
            pos += k;
        }
    }
    r.endpos = pos;
    return r;
}

// ---- V2 footer XML ----------------------------------------------------------

std::optional<std::map<std::string, std::string>> parseAttrs (const std::string& xml)
{
    const std::string tag = "<trigger_instrument";
    const size_t start = xml.find (tag);
    if (start == std::string::npos) return std::nullopt;
    const size_t bodyStart = start + tag.size();
    const size_t close = xml.find ('>', bodyStart);
    if (close == std::string::npos || close == bodyStart) return std::nullopt;
    const std::string body = xml.substr (bodyStart, close - bodyStart);

    std::map<std::string, std::string> attrs;
    size_t pos = 0;
    for (;;)
    {
        const size_t eq = body.find ("=\"", pos);
        if (eq == std::string::npos) break;
        size_t ks = eq;
        while (ks > pos && ! std::isspace ((unsigned char) body[ks - 1])) --ks;
        if (ks == eq) { pos = eq + 1; continue; } // no key characters
        const size_t vs = eq + 2;
        const size_t ve = body.find ('"', vs);
        if (ve == std::string::npos) break;
        attrs[body.substr (ks, eq - ks)] = body.substr (vs, ve - vs);
        pos = ve + 1;
    }
    return attrs;
}

// ---- Mono solver ------------------------------------------------------------

const std::map<int, int>& kmap()
{
    static const std::map<int, int> m { { 145, 23 }, { 149, 23 }, { 29, 23 }, { 62, 23 },
                                        { 75, 23 },  { 142, 20 }, { 22, 21 }, { 140, 21 },
                                        { 129, 20 }, { 191, 20 }, { 20, 20 }, { 24, 24 } };
    return m;
}

std::vector<std::pair<double, long long>> runScan (const BitView& u8, long long bitlen, long long lo,
                                                   long long hi, double minRun, int count)
{
    std::vector<std::pair<double, long long>> out;
    const long long end = std::min (hi, bitlen - 8);
    for (long long pos = lo; pos < end; ++pos)
    {
        const int k0 = u8.byteAt (pos);
        if (! (k0 >= 1 && k0 <= 24)) continue;
        double run = 0;
        long long p = pos;
        while (p + 8 <= bitlen)
        {
            const int k = u8.byteAt (p);
            if (! (k >= 1 && k <= 24)) break;
            if (p + 8 + (long long) count * k > bitlen) { run += 0.5; break; }
            p += 8 + (long long) count * k;
            run += 1;
            if (run > 600) break;
        }
        if (run >= minRun) out.emplace_back (run, pos);
    }
    std::stable_sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.first > b.first; });
    return out;
}

struct TailCount { long long cnt = 0, endpos = 0; };

TailCount tailCount (const BitView& u8, long long bitlen, long long T, int count = 201)
{
    long long pos = T, cnt = 0;
    while (pos + 8 <= bitlen)
    {
        const int k = u8.byteAt (pos);
        if (! (k >= 1 && k <= 24)) break;
        pos += 8;
        long long n = count;
        if (pos + n * k > bitlen) n = (bitlen - pos) / k;
        if (n <= 0) break;
        pos += n * k;
        cnt += n;
    }
    return { cnt, pos };
}

double smoothSpan (const BitView& u8, long long pos, int k, long long C)
{
    if (C < 8) return 9.0;
    double s = 0;
    int32_t prev = u8.readSM (pos, k);
    for (long long i = 1; i < C; ++i)
    {
        const int32_t v = u8.readSM (pos + i * k, k);
        s += std::abs ((double) v - (double) prev);
        prev = v;
    }
    return (s / (double) (C - 1)) / std::pow (2.0, k - 1);
}

bool tailEndOk (long long endp, long long L, long long tol = 64) { return endp >= L - tol; }

// ---- Stereo -----------------------------------------------------------------

constexpr long long HEAD_SCAN_BITS = 65536;
constexpr long long HEAD_MAX_SAMPLES = 4096;
constexpr long long TAIL_TOLERANCE_BITS = 64;

struct Walk { bool ok = false; long long count = 0, end = 0; };

Walk walkTail (const BitView& u8, const std::vector<uint8_t>& kv, long long start, long long comp,
               long long cap, long long tol)
{
    long long pos = start, count = 0;
    auto nearEnd = [&] { return pos >= comp - tol ? Walk { true, count, pos } : Walk {}; };
    while (pos + 8 <= comp)
    {
        const int k = pos < (long long) kv.size() ? kv[(size_t) pos] : u8.byteAt (pos);
        if (k < 1 || k > MAX_K) return nearEnd();
        pos += 8;
        long long n = BLOCK_SAMPLES;
        if (pos + n * k > comp) n = (comp - pos) / k;
        if (n <= 0) return nearEnd();
        pos += n * k;
        count += n;
        if (count > cap) return {};
    }
    return nearEnd();
}

// ---- Output helpers -----------------------------------------------------------

std::string pad2 (int v)
{
    char b[16];
    std::snprintf (b, sizeof (b), "%02d", v);
    return b;
}

long long attackPeak (const std::vector<int32_t>& v)
{
    const size_t n = std::min<size_t> (v.size(), 5000);
    long long m = 0;
    for (size_t i = 0; i < n; ++i) m = std::max<long long> (m, std::llabs ((long long) v[i]));
    return m;
}

long long fullPeak (const std::vector<int32_t>& v)
{
    long long m = 0;
    for (auto s : v) m = std::max<long long> (m, std::llabs ((long long) s));
    return m;
}

void put16 (Bytes& b, size_t o, uint32_t v) { b[o] = v & 255; b[o + 1] = (v >> 8) & 255; }
void put32 (Bytes& b, size_t o, uint32_t v)
{
    for (int i = 0; i < 4; ++i) b[o + i] = (v >> (8 * i)) & 255;
}

} // namespace

// =============================================================================

const char* formatName (Format f)
{
    switch (f)
    {
        case Format::V2: return "Trigger 2 (V2)";
        case Format::V1: return "V1";
        case Format::Editor: return "Trigger Instrument Editor";
        default: return "unknown";
    }
}

// Inflates the V2 footer (zlib, or raw deflate after stripping the zlib wrapper)
// starting at `zpos` and checks the "VC2!" magic.
static bool inflateFooter (const Bytes& u8, size_t zpos, const InflateFn& inflate, Bytes& dec)
{
    if (zpos >= u8.size()) return false;
    const uint8_t* z = u8.data() + zpos;
    const size_t zn = u8.size() - zpos;
    dec.clear();
    if (! inflate (z, zn, false, dec))
    {
        dec.clear();
        const uint8_t* r = z;
        size_t rn = zn;
        if (zn > 6 && z[0] == 0x78) { r = z + 2; rn = zn - 6; }
        if (! inflate (r, rn, true, dec)) return false;
    }
    return dec.size() >= 4 && dec[0] == 'V' && dec[1] == 'C' && dec[2] == '2' && dec[3] == '!';
}

std::optional<std::vector<Wave>> parseV2 (const Bytes& u8, const InflateFn& inflate)
{
    if (u8.size() < 68 || ! inflate) return std::nullopt;
    const size_t audioLen = le32 (u8, 64);
    const size_t blobStart = std::min<size_t> (76, u8.size());
    size_t blobEnd = std::min<size_t> (76 + audioLen, u8.size());
    Bytes dec;
    bool found = blobEnd + 8 <= u8.size() && inflateFooter (u8, blobEnd + 8, inflate, dec);
    if (! found)
    {
        // Fallback for files whose header length field does not point at the
        // footer: scan backwards for a zlib stream that inflates to "VC2!".
        for (size_t p = u8.size() - 2; p >= blobStart + 8; --p)
        {
            if (u8[p] != 0x78 || ((u8[p] << 8) | u8[p + 1]) % 31 != 0) continue;
            if (inflateFooter (u8, p, inflate, dec)) { blobEnd = p - 8; found = true; break; }
        }
    }
    if (! found) return std::nullopt;
    const std::string xml (dec.begin() + std::min<size_t> (8, dec.size()), dec.end());
    auto attrs = parseAttrs (xml);
    if (! attrs || attrs->count ("data_count") == 0 || (*attrs)["data_count"].empty()) return std::nullopt;

    auto get = [&] (const std::string& key) -> std::optional<long long> {
        auto it = attrs->find (key);
        if (it == attrs->end()) return std::nullopt;
        return jsParseInt (it->second);
    };

    const auto n = get ("data_count");
    std::vector<Wave> waves;
    size_t off = blobStart;
    const long long count = n ? *n : 0;
    for (long long i = 0; i < count; ++i)
    {
        const std::string p = "wd" + std::to_string (i);
        const auto comp = get (p + "comp1");
        const auto fr = get (p + "frames");
        if (! comp || ! fr) return std::nullopt;
        if (*comp < 0 || *fr < 0) return std::nullopt;
        const size_t nb = (size_t) ((*comp + 7) / 8);
        Wave w;
        w.comp = (uint32_t) *comp;
        w.frames = (uint32_t) *fr;
        auto st = attrs->find (p + "stereo");
        w.stereo = (st != attrs->end() && ! st->second.empty()) ? st->second : "?";
        const auto smp = get (p + "samples");
        w.samples = (uint32_t) (smp ? *smp : *fr);
        const size_t a = std::min (off, blobEnd), b = std::min (off + nb, blobEnd);
        w.blob.assign (u8.begin() + (long) a, u8.begin() + (long) b);
        waves.push_back (std::move (w));
        off += nb;
    }
    return waves;
}

std::optional<std::vector<Wave>> parseEditor (const Bytes& u8)
{
    if (u8.size() < 128) return std::nullopt;
    if (std::memcmp (u8.data(), "TRIGGER ", 8) != 0) return std::nullopt;
    std::string tag;
    for (size_t i = 8; i < 64 && u8[i]; ++i) tag += (char) u8[i];
    if (tag.rfind ("COMPRESSED", 0) != 0) return std::nullopt;

    const BitView bv (u8);
    std::vector<Wave> waves;
    size_t pos = 128;
    for (int w = 0; w < 256; ++w)
    {
        if (pos + 9 > u8.size() || u8[pos] != 0x01) break;
        const uint32_t comp = le32 (u8, pos + 1);
        const uint32_t fr = le32 (u8, pos + 5);
        if (! (comp > 0 && fr > 1 && fr < 10000000)) break;
        const size_t base = pos + 9;
        const size_t blen = (comp + 7) / 8;
        if (base + blen > u8.size()) break;
        auto samples = v1Stream (bv, (long long) base * 8, comp, (long long) fr - 1);
        if (! samples) break;
        Wave wv;
        wv.comp = comp;
        wv.frames = fr;
        wv.stereo = "0-ed";
        wv.samples = fr;
        wv.hasV1 = true;
        wv.v1 = std::move (*samples);
        waves.push_back (std::move (wv));
        pos = base + blen;
        if (pos + 8 > u8.size()) break;
        if (u8[pos] != 0x05) break; // 0x06 = params footer to EOF
        pos += 8;
    }
    if (waves.empty()) return std::nullopt;
    return waves;
}

std::optional<std::vector<Wave>> parseV1 (const Bytes& u8)
{
    if (u8.empty() || u8[0] != 0x01) return std::nullopt;
    const BitView bv (u8);
    for (bool le : { false, true })
    {
        if (u8.size() < 9) continue;
        const uint32_t comp = le ? le32 (u8, 1) : be32 (u8, 1);
        const uint32_t fr = le ? le32 (u8, 5) : be32 (u8, 5);
        if (! (comp > 0 && (long long) comp <= 8LL * ((long long) u8.size() - 9))) continue;
        if (! (fr > 1 && fr < 10000000)) continue;
        auto samples = v1Stream (bv, 72, comp, (long long) fr - 1);
        if (samples)
        {
            Wave w;
            w.comp = comp;
            w.frames = fr;
            w.stereo = "0-x";
            w.samples = fr;
            w.hasV1 = true;
            w.v1 = std::move (*samples);
            return std::vector<Wave> { std::move (w) };
        }
    }
    return std::nullopt;
}

ParseResult parse (const Bytes& file, const InflateFn& inflate)
{
    ParseResult r;
    if (auto w = parseV2 (file, inflate)) { r.format = Format::V2; r.waves = std::move (*w); return r; }
    if (auto w = parseV1 (file)) { r.format = Format::V1; r.waves = std::move (*w); return r; }
    if (auto w = parseEditor (file)) { r.format = Format::Editor; r.waves = std::move (*w); return r; }
    return r;
}

// ---- Mono decode ------------------------------------------------------------

std::vector<int32_t> decodeWave (const Bytes& wb, const Spec& spec)
{
    const BitView w (wb);
    std::vector<int32_t> out;
    switch (spec.kind)
    {
        case Spec::Raw:
        {
            const size_t nraw = (size_t) spec.n;
            for (size_t i = 0; i < 3 * nraw; i += 3) out.push_back (w.sm24 (i));
            const BitView t = w.sub (3 * nraw);
            auto t2 = decodeBlocks (t, t.bits(), 0);
            out.insert (out.end(), t2.samples.begin(), t2.samples.end());
            return out;
        }
        case Spec::Tail8:
            return decodeBlocks (w, w.bits(), spec.T).samples;
        case Spec::Blk:
        {
            for (long long i = 0; i < spec.C; ++i) out.push_back (w.readSM (spec.S + 8 + i * spec.k, (int) spec.k));
            auto t = decodeBlocks (w, w.bits(), spec.T);
            out.insert (out.end(), t.samples.begin(), t.samples.end());
            return out;
        }
        case Spec::Blocks:
        {
            long long p = 0;
            for (auto [k, C] : spec.blocks)
            {
                p += 8;
                for (int i = 0; i < C; ++i) { out.push_back (w.readSM (p, k)); p += k; }
            }
            auto t = decodeBlocks (w, w.bits(), spec.T);
            out.insert (out.end(), t.samples.begin(), t.samples.end());
            return out;
        }
        default:
            return out;
    }
}

std::vector<int32_t> applyVoiceRule (const std::vector<int32_t>& v, uint32_t frames)
{
    std::vector<int32_t> out (frames, 0);
    std::copy_n (v.begin(), std::min<size_t> (v.size(), frames), out.begin());
    return out;
}

Solve solveWave (const Bytes& wb, uint32_t frames)
{
    const BitView w (wb);
    const long long bitlen = w.bits();
    const long long fr = frames;

    // 1. Raw 200-sample 24-bit head
    {
        double rmad = 0;
        int32_t prev = w.sm24 (0);
        for (size_t i = 1; i < 200; ++i)
        {
            const int32_t v = w.sm24 (3 * i);
            rmad += std::abs ((double) v - (double) prev);
            prev = v;
        }
        rmad = (rmad / 199.0) / std::pow (2.0, 23);
        if (rmad < 0.25)
        {
            const BitView t = w.sub (600);
            const long long tbits = ((long long) wb.size() - 600) * 8;
            auto td = decodeBlocks (t, tbits, 0);
            const long long over = 200 + (long long) td.samples.size() - fr;
            if (over >= -2 && tailEndOk (4800 + td.endpos, bitlen))
            {
                Solve s;
                s.spec.kind = Spec::Raw;
                s.spec.n = 200;
                s.grade = "A";
                s.note = "raw200 mad=" + fixed (rmad, 3) + " over=" + std::to_string (over);
                return s;
            }
        }
    }

    // 2. Identity block chains from bit 0
    {
        long long p = 0;
        std::vector<std::array<long long, 3>> blks;
        while (p + 8 <= bitlen && blks.size() < 12)
        {
            const int k = w.byteAt (p);
            if (! (k >= 1 && k <= 24) || p + 8 + 201LL * k > bitlen) break;
            blks.push_back ({ k, 201, p });
            p += 8 + 201LL * k;
        }
        for (int n = (int) std::min<size_t> (blks.size(), 12); n >= 2; --n)
        {
            const long long Tp = blks[(size_t) n - 1][2] + 8 + 201LL * blks[(size_t) n - 1][0];
            const auto t = tailCount (w, bitlen, Tp);
            long long sum = 0;
            for (int i = 0; i < n; ++i) sum += blks[(size_t) i][1];
            const long long over = sum + t.cnt - fr;
            if (over >= -2 && over <= 44 && tailEndOk (t.endpos, bitlen))
            {
                Solve s;
                s.spec.kind = Spec::Blocks;
                for (int i = 0; i < n; ++i) s.spec.blocks.emplace_back ((int) blks[(size_t) i][0], 201);
                s.spec.T = Tp;
                s.grade = "A";
                s.note = std::to_string (n) + "x identity blocks over=" + std::to_string (over);
                return s;
            }
        }
    }

    // 3. Single attack-block fits
    struct Cand { bool bonus; long long S, diff, C; int k; long long T; int b; double sc; };
    std::vector<Cand> cands, k1cands;
    for (const auto& hit : runScan (w, bitlen, 0, 60000, 10, 201))
    {
        const long long T = hit.second;
        const auto t = tailCount (w, bitlen, T);
        if (! tailEndOk (t.endpos, bitlen)) continue;
        const long long lo = std::max<long long> (8, fr - t.cnt - 8);
        for (long long C = lo; C <= fr - t.cnt + 44; ++C)
        {
            for (int k = 1; k <= 24; ++k)
            {
                const long long S = T - 8 - C * k;
                if (S < 0 || S > 6000) continue;
                const double sc = smoothSpan (w, S + 8, k, C);
                if (sc >= 0.15) continue;
                const int b = w.byteAt (S);
                const long long diff = std::llabs (C + t.cnt - fr);
                if (k == 1)
                    k1cands.push_back ({ false, S, diff, C, 1, T, b, sc });
                else
                {
                    auto it = kmap().find (b);
                    const bool bonus = (b == k) || (it != kmap().end() && it->second == k);
                    cands.push_back ({ bonus, S, diff, C, k, T, b, sc });
                }
            }
        }
    }

    std::optional<Solve> best;
    if (! cands.empty())
    {
        std::stable_sort (cands.begin(), cands.end(), [] (const Cand& a, const Cand& b) {
            if (a.bonus != b.bonus) return a.bonus;
            if (a.S != b.S) return a.S < b.S;
            return a.diff < b.diff;
        });
        const auto& c = cands.front();
        const long long over = c.C + tailCount (w, bitlen, c.T).cnt - fr;
        Solve s;
        s.spec.kind = Spec::Blk;
        s.spec.S = c.S; s.spec.k = c.k; s.spec.C = c.C; s.spec.T = c.T;
        s.grade = (over == 0 && c.sc < 0.08) ? "A" : (std::llabs (over) <= 2 ? "B" : "C");
        s.note = "C=" + std::to_string (c.C) + " k=" + std::to_string (c.k) + " S=" + std::to_string (c.S)
               + " T=" + std::to_string (c.T) + " byte=" + std::to_string (c.b) + " over="
               + std::to_string (over) + " sm=" + fixed (c.sc, 2);
        best = s;
    }
    else if (! k1cands.empty())
    {
        std::stable_sort (k1cands.begin(), k1cands.end(), [] (const Cand& a, const Cand& b) {
            if (a.S != b.S) return a.S < b.S;
            return a.diff < b.diff;
        });
        const auto& c = k1cands.front();
        const long long over = c.C + tailCount (w, bitlen, c.T).cnt - fr;
        Solve s;
        s.spec.kind = Spec::Blk;
        s.spec.S = c.T - 8 - c.C; s.spec.k = 1; s.spec.C = c.C; s.spec.T = c.T;
        s.grade = "C";
        s.note = "C=" + std::to_string (c.C) + " k=1 S=" + std::to_string (c.T - 8 - c.C) + " T="
               + std::to_string (c.T) + " byte=" + std::to_string (c.b) + " over=" + std::to_string (over)
               + " sm=" + fixed (c.sc, 2) + " (silence?)";
        best = s;
    }

    // 4. tailN: leading zero bytes then a V1 tail
    std::optional<Solve> tailn;
    int Z = 0;
    while (Z < 4 && (size_t) Z < wb.size() && wb[(size_t) Z] == 0) ++Z;
    if (Z)
    {
        const long long T0 = 8LL * Z;
        const auto t = tailCount (w, bitlen, T0);
        const long long over = t.cnt - fr;
        if (over >= -8 && over <= 44 && tailEndOk (t.endpos, bitlen))
        {
            const int kk = w.byteAt (T0);
            if (kk >= 1 && kk <= 24)
            {
                const double sc = smoothSpan (w, T0, kk, 201);
                if (sc < 0.15)
                {
                    Solve s;
                    s.spec.kind = Spec::Tail8;
                    s.spec.T = T0;
                    s.grade = "B";
                    s.note = "tail-from-" + std::to_string (T0) + " zeros=" + std::to_string (Z)
                           + " over=" + std::to_string (over);
                    tailn = s;
                }
            }
        }
    }

    if (best && best->spec.kind == Spec::Blk && best->spec.k == 1 && tailn) return *tailn;
    if (best) return *best;
    if (tailn) return *tailn;
    Solve none;
    none.grade = "X";
    none.note = "unsolved";
    return none;
}

// ---- Stereo -------------------------------------------------------------------

std::optional<StereoResult> decodeStereo (const Bytes& wb, long long comp, long long frames)
{
    if (! (comp > 0) || ! (frames > 0)) return std::nullopt;
    const BitView u8 (wb);
    const long long total = 2 * frames;

    const long long nkv = std::min<long long> (std::min (HEAD_SCAN_BITS, comp), u8.bits());
    std::vector<uint8_t> kv ((size_t) std::max<long long> (0, nkv));
    for (long long i = 0; i < nkv; ++i) kv[(size_t) i] = (uint8_t) u8.byteAt (i);

    bool found = false;
    long long tailStart = 0, count = 0, end = 0, head = 0;
    for (long long T = 0; T + 8 <= (long long) kv.size(); ++T)
    {
        const int k = kv[(size_t) T];
        if (k < 1 || k > MAX_K) continue;
        const Walk wk = walkTail (u8, kv, T, comp, total, TAIL_TOLERANCE_BITS);
        if (! wk.ok) continue;
        const long long h = total - wk.count;
        if (h < 0 || h > HEAD_MAX_SAMPLES) continue;
        if (! found || h < head)
        {
            found = true;
            tailStart = T; count = wk.count; end = wk.end; head = h;
        }
    }
    if (! found) return std::nullopt;

    // Joint V1 stream, exactly `count` samples
    std::vector<int32_t> joint ((size_t) count, 0);
    {
        long long pos = tailStart, n = 0;
        while (pos + 8 <= end && n < count)
        {
            const int k = u8.byteAt (pos);
            if (k < 1 || k > MAX_K) break;
            pos += 8;
            const long long m = std::min ({ (long long) BLOCK_SAMPLES, count - n, (end - pos) / k });
            for (long long i = 0; i < m; ++i, ++n) joint[(size_t) n] = u8.readSM (pos + i * k, k);
            pos += m * k;
        }
    }

    StereoResult r;
    r.L.assign ((size_t) frames, 0);
    r.R.assign ((size_t) frames, 0);
    for (long long j = 0; j < frames; ++j)
    {
        const long long i = 2 * j - head;
        if (i >= 0 && i < count) r.L[(size_t) j] = joint[(size_t) i];
        if (i + 1 >= 0 && i + 1 < count) r.R[(size_t) j] = joint[(size_t) (i + 1)];
    }
    r.headSamples = head;
    r.headFrames = (head + 1) / 2;
    r.tailStart = tailStart;
    r.tailSamples = count;
    return r;
}

// ---- WAV / export -------------------------------------------------------------

Bytes makeWav (const std::vector<int32_t>& L, const std::vector<int32_t>* R)
{
    const uint32_t nCh = R ? 2 : 1;
    const size_t n = R ? std::min (L.size(), R->size()) : L.size();
    const uint32_t dataBytes = (uint32_t) (n * nCh * 3);
    Bytes h (44 + dataBytes);
    std::memcpy (h.data(), "RIFF", 4);
    put32 (h, 4, 36 + dataBytes);
    std::memcpy (h.data() + 8, "WAVEfmt ", 8);
    put32 (h, 16, 16);
    put16 (h, 20, 1);
    put16 (h, 22, nCh);
    put32 (h, 24, 44100);
    put32 (h, 28, 44100 * nCh * 3);
    put16 (h, 32, nCh * 3);
    put16 (h, 34, 24);
    std::memcpy (h.data() + 36, "data", 4);
    put32 (h, 40, dataBytes);
    size_t o = 44;
    auto put24 = [&] (int32_t v) {
        v = std::max (-8388608, std::min (8388607, v));
        const uint32_t iv = (uint32_t) v & 0xFFFFFFu;
        h[o++] = iv & 255; h[o++] = (iv >> 8) & 255; h[o++] = (iv >> 16) & 255;
    };
    for (size_t i = 0; i < n; ++i)
    {
        put24 (L[i]);
        if (R) put24 ((*R)[i]);
    }
    return h;
}

ExportResult exportWaves (const std::vector<Wave>& waves, const std::string& family, const std::string& mic,
                          Naming naming)
{
    struct Item
    {
        long long pk = 0;
        int i = 0;
        std::string wave;
        bool skip = false, stereo = false;
        std::vector<int32_t> a, b;
        int channels = 1;
        std::string grade, note;
    };
    std::vector<Item> items;
    for (size_t idx = 0; idx < waves.size(); ++idx)
    {
        const Wave& wv = waves[idx];
        Item it;
        it.i = (int) idx;
        it.wave = "wave" + pad2 ((int) idx);
        try
        {
            if (! wv.stereo.empty() && wv.stereo[0] == '1')
            {
                it.channels = 2;
                auto r = decodeStereo (wv.blob, wv.comp, wv.frames);
                if (! r)
                {
                    it.skip = true; it.grade = "X"; it.note = "no V1 tail chain reaches end-of-bits";
                }
                else
                {
                    it.stereo = true;
                    it.pk = std::max (attackPeak (r->L), attackPeak (r->R));
                    it.grade = "B";
                    it.note = "stereo tail@bit" + std::to_string (r->tailStart) + "/"
                            + std::to_string (r->tailSamples) + "sm"
                            + (r->headFrames ? " head:" + std::to_string (r->headFrames) + "fr silent"
                                             : std::string (" head:none"));
                    it.a = std::move (r->L);
                    it.b = std::move (r->R);
                }
            }
            else if (wv.hasV1)
            {
                it.a = applyVoiceRule (wv.v1, wv.frames);
                it.pk = attackPeak (it.a);
                it.grade = "A";
                it.note = "V1 single";
            }
            else
            {
                const Solve s = solveWave (wv.blob, wv.frames);
                if (s.spec.kind == Spec::None)
                {
                    it.skip = true; it.grade = s.grade; it.note = s.note;
                }
                else
                {
                    it.a = applyVoiceRule (decodeWave (wv.blob, s.spec), wv.frames);
                    it.pk = attackPeak (it.a);
                    it.grade = s.grade;
                    it.note = s.note;
                }
            }
        }
        catch (const std::exception& e)
        {
            it.skip = true; it.grade = "X"; it.note = std::string ("crash: ") + e.what();
        }
        items.push_back (std::move (it));
    }

    std::vector<Item*> ranked;
    for (auto& it : items) if (! it.skip) ranked.push_back (&it);
    std::stable_sort (ranked.begin(), ranked.end(), [] (Item* a, Item* b) { return a->pk < b->pk; });

    std::vector<std::vector<Item*>> groups;
    std::vector<Item*> cur;
    for (Item* it : ranked)
    {
        long long mx = 0;
        for (Item* x : cur) mx = std::max (mx, x->pk);
        if (! cur.empty() && (double) it->pk / std::max ((double) mx, 1e-9) >= 1.12)
        {
            groups.push_back (cur);
            cur.clear();
        }
        cur.push_back (it);
    }
    if (! cur.empty()) groups.push_back (cur);

    ExportResult res;
    std::vector<std::pair<int, ExportedFile>> ordered;
    for (size_t vi = 0; vi < groups.size(); ++vi)
    {
        auto grp = groups[vi];
        std::stable_sort (grp.begin(), grp.end(), [] (Item* a, Item* b) { return a->pk < b->pk; });
        for (size_t ri = 0; ri < grp.size(); ++ri)
        {
            Item* it = grp[ri];
            ExportedFile f;
            f.name = naming == Naming::WaveIndex
                         ? family + "_" + mic + "_" + it->wave + ".wav"
                         : family + "_" + mic + "_V" + pad2 ((int) vi + 1) + "_RR" + std::to_string (ri + 1) + ".wav";
            f.wave = it->wave;
            f.index = it->i;
            f.channels = it->channels;
            f.grade = it->grade;
            f.note = it->note;
            f.peak = it->stereo ? std::max (fullPeak (it->a), fullPeak (it->b)) : fullPeak (it->a);
            f.wav = makeWav (it->a, it->stereo ? &it->b : nullptr);
            ordered.emplace_back (it->i, std::move (f));
        }
    }
    if (naming == Naming::WaveIndex)
        std::stable_sort (ordered.begin(), ordered.end(), [] (auto& a, auto& b) { return a.first < b.first; });
    for (auto& o : ordered) res.files.push_back (std::move (o.second));

    for (auto& it : items)
    {
        if (! it.skip) continue;
        ExportedFile s;
        s.wave = it.wave;
        s.index = it.i;
        s.channels = it.channels;
        s.grade = it.grade;
        s.note = it.note;
        s.skipped = true;
        res.skipped.push_back (std::move (s));
    }

    auto tag = [] (int c) { return c == 2 ? "st" : "mono"; };
    std::string map;
    for (auto& f : res.files)
        map += f.name + " <- " + f.wave + " [" + f.grade + "] " + tag (f.channels) + " peak="
             + std::to_string (f.peak) + " " + f.note + "\n";
    for (auto& s : res.skipped)
        map += "-- " + s.wave + " [" + s.grade + "] " + tag (s.channels) + " " + s.note + "\n";
    if (map.empty()) map = "\n";
    res.mapText = map;
    return res;
}

// ---- Naming ---------------------------------------------------------------------

std::string cleanName (const std::string& s, const std::string& fallback)
{
    std::string t;
    for (char c : s)
        if (std::isalnum ((unsigned char) c) && (unsigned char) c < 128) t += c;
    return t.empty() ? fallback : t;
}

NameInfo describe (const std::string& relPath)
{
    std::vector<std::string> parts;
    std::string cur;
    for (char c : relPath)
    {
        if (c == '/' || c == '\\') { if (! cur.empty()) parts.push_back (cur); cur.clear(); }
        else cur += c;
    }
    if (! cur.empty()) parts.push_back (cur);

    NameInfo info;
    info.file = parts.empty() ? "" : parts.back();
    if (! parts.empty()) parts.pop_back();
    info.base = info.file;
    if (info.base.size() >= 4)
    {
        std::string ext = info.base.substr (info.base.size() - 4);
        for (auto& c : ext) c = (char) std::tolower ((unsigned char) c);
        if (ext == ".tci") info.base.resize (info.base.size() - 4);
    }
    std::vector<std::string> toks;
    cur.clear();
    for (char c : info.base)
    {
        if (std::isspace ((unsigned char) c)) { if (! cur.empty()) toks.push_back (cur); cur.clear(); }
        else cur += c;
    }
    if (! cur.empty()) toks.push_back (cur);

    std::string mic;
    if (toks.size() > 1)
    {
        std::string up = toks.back();
        for (auto& c : up) c = (char) std::toupper ((unsigned char) c);
        mic = cleanName (up, "MIC");
    }
    const std::string fromDir = parts.empty() ? "" : cleanName (parts.back(), "");
    std::string joined;
    if (toks.size() > 1)
        for (size_t i = 0; i + 1 < toks.size(); ++i) joined += toks[i];
    const std::string fromName = toks.size() > 1 ? cleanName (joined, "") : cleanName (info.base, "");

    for (size_t i = 0; i < parts.size(); ++i) info.dir += (i ? "/" : "") + parts[i];
    info.family = cleanName (! fromDir.empty() ? fromDir : fromName, "Sample");
    info.mic = cleanName (mic, "MIC");
    return info;
}

} // namespace tci
