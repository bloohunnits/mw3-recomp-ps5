// The Black Ops II add-on (bo2_addon.h). The level files' layout is as OpenAssetTools (GPL-3.0) documents it.
#include "bo2_addon.h"
#include "install/crypto.h"
#include "install/xex.h"
#include "log.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <functional>
#include <map>
#include <stdexcept>
#include <vector>

extern "C" long xlzx(const unsigned char* in, long n, unsigned char* out, long cap, long* used, int window);    // xbox_lzx.c

namespace
{
    using Bytes = std::vector<uint8_t>;
    // A piece of a level file: where it goes, and how it is known again. Editions of a disc hold the same gun at other places, so `source` and
    // `from` are only where to look first; `probe` is the place in the piece of the 8 bytes (4 in a short one) whose number is `key`, `sum` is the whole's.
    struct Run { uint32_t at, bytes, source, from, probe, key, sum; };
    struct Own { uint32_t at, bytes; };
    struct Fixed { uint32_t at, kind, steps, type, what, a, b; };
    struct Thing { uint32_t type, name, at; };
    struct Texture { uint32_t at, bytes, from; };               // in the picture archive, by this number of its name
    struct Sound { uint32_t at, bytes, id, file; };
    struct Bones { uint32_t surface, bone, points; };
    struct Surface { uint32_t points, count, faces, triangles, middle; };     // places in the shape's own block, which kShapeRuns fills
    struct Mesh { uint32_t first, last, points, faces, world; };
#include "bo2_recipe.inc"

    [[noreturn]] void Stop(const std::string& why) { throw std::runtime_error(why); }
    uint32_t U(const uint8_t* p) { return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
    uint32_t Le(const uint8_t* p) { return uint32_t(p[3]) << 24 | p[2] << 16 | p[1] << 8 | p[0]; }
    uint32_t H(const uint8_t* p) { return uint32_t(p[0]) << 8 | p[1]; }
    float F(const uint8_t* p) { const uint32_t x = U(p); float f; std::memcpy(&f, &x, 4); return f; }
    void Put(Bytes& to, uint32_t x) { for (int s = 24; s >= 0; s -= 8) to.push_back(uint8_t(x >> s)); }
    void Put2(Bytes& to, uint32_t x) { to.push_back(uint8_t(x >> 8)); to.push_back(uint8_t(x)); }

    // ---- the disc image: XDVDFS, a tree of names
    class Disc
    {
    public:
        explicit Disc(const std::string& path) : file_(std::fopen(path.c_str(), "rb"))
        {
            if (!file_) return;
            for (const uint64_t base : { 0ull, 0xFD90000ull, 0x2080000ull, 0x18300000ull, 0xFDA0000ull })
            {
                uint8_t head[28];
                if (!Raw(base + 0x10000, head, 28) || std::memcmp(head, "MICROSOFT*XBOX*MEDIA", 20)) continue;
                base_ = base;
                Walk(Le(head + 20), Le(head + 24), "", 0);
                return;
            }
        }
        ~Disc() { if (file_) std::fclose(file_); }
        Disc(const Disc&) = delete;
        Disc& operator=(const Disc&) = delete;

        bool Has(const std::string& name) const { return files_.count(name) != 0; }
        uint64_t Size(const std::string& name) const { const auto it = files_.find(name); return it == files_.end() ? 0 : it->second.second; }
        Bytes Read(const std::string& name, uint64_t at = 0, uint64_t bytes = ~0ull)
        {
            const auto it = files_.find(name);
            if (it == files_.end() || at > it->second.second) Stop("A file is missing on this disc: " + name);
            Bytes to(size_t(std::min<uint64_t>(bytes, it->second.second - at)));
            if (!Raw(base_ + uint64_t(it->second.first) * 2048 + at, to.data(), to.size())) Stop("The disc image could not be read to its end. Copy it again.");
            return to;
        }

    private:
        bool Raw(uint64_t at, uint8_t* to, size_t n) { return !fseeko(file_, off_t(at), SEEK_SET) && std::fread(to, 1, n, file_) == n; }
        void Walk(uint32_t sector, uint32_t size, const std::string& before, int deep)
        {
            if (!size || size > (4u << 20) || deep > 8) return;
            Bytes d(size);
            if (!Raw(base_ + uint64_t(sector) * 2048, d.data(), size)) return;
            std::vector<uint32_t> todo{ 0 };
            std::vector<bool> seen(size / 4 + 1);
            while (!todo.empty())
            {
                const uint32_t o = todo.back(); todo.pop_back();
                if (o + 14 > size || seen[o / 4]) continue;
                seen[o / 4] = true;
                const uint8_t* e = &d[o];
                const uint32_t left = e[0] | e[1] << 8, right = e[2] | e[3] << 8, n = e[13];
                if (left == 0xFFFF || o + 14 + n > size) continue;
                if (left) todo.push_back(left * 4);
                if (right && right != 0xFFFF) todo.push_back(right * 4);
                std::string name = before;
                for (uint32_t i = 0; i < n; i++) name += char(std::tolower(e[14 + i]));
                if (e[12] & 16) Walk(Le(e + 4), Le(e + 8), name + "/", deep + 1);
                else files_[name] = { Le(e + 4), Le(e + 8) };
            }
        }
        FILE* file_ = nullptr;
        uint64_t base_ = 0;
        std::map<std::string, std::pair<uint32_t, uint32_t>> files_;
    };

    // ---- Black Ops II's level files: pieces in four turns, each enciphered (Salsa20) from the ones before it, and packed
    void Salsa20(const uint8_t* key, const uint8_t* iv, uint8_t* data, size_t n)
    {
        uint32_t s[16] = { 0x61707865, Le(key), Le(key + 4), Le(key + 8), Le(key + 12), 0x3320646e, Le(iv), Le(iv + 4), 0, 0, 0x79622d32, Le(key + 16), Le(key + 20), Le(key + 24), Le(key + 28), 0x6b206574 };
        const auto turn = [](uint32_t* x, int a, int b, int c, int d) {
            const auto l = [](uint32_t v, int k) { return v << k | v >> (32 - k); };
            x[b] ^= l(x[a] + x[d], 7); x[c] ^= l(x[b] + x[a], 9); x[d] ^= l(x[c] + x[b], 13); x[a] ^= l(x[d] + x[c], 18);
        };
        for (size_t at = 0; at < n; at += 64, s[8]++)
        {
            uint32_t x[16]; std::memcpy(x, s, 64);
            for (int i = 0; i < 10; i++)
            {
                turn(x, 0, 4, 8, 12); turn(x, 5, 9, 13, 1); turn(x, 10, 14, 2, 6); turn(x, 15, 3, 7, 11);
                turn(x, 0, 1, 2, 3); turn(x, 5, 6, 7, 4); turn(x, 10, 11, 8, 9); turn(x, 15, 12, 13, 14);
            }
            for (size_t i = 0; i < 64 && at + i < n; i++) data[at + i] ^= uint8_t((x[i / 4] + s[i / 4]) >> (i % 4 * 8));
        }
    }

    // The 32 bytes the files are opened with are not written here: the disc's own program puts them together one by one on its stack,
    // and is read for them. `li` gives a register a number, `stb` stores it.
    Bytes Key(Disc& disc)
    {
        for (const char* name : { "default_mp.xex", "default.xex", "default_zm.xex" })
        {
            if (!disc.Has(name)) continue;
            Bytes image; std::string why;
            if (!install::xex::Image(disc.Read(name), image, why)) { LOGW("bo2: %s: %s", name, why.c_str()); continue; }
            for (size_t at = 0; at + 1200 <= image.size(); at += 4)
            {
                // the first two stores of the routine: 0(r11) at 80, then the last ones and the copy of 32 bytes from there
                if (U(&image[at]) != 0x99610050) continue;
                int reg[32]; std::fill(reg, reg + 32, -1);
                int key[32]; std::fill(key, key + 32, -1);
                for (size_t p = at >= 64 ? at - 64 : 0; p < at + 1000; p += 4)
                {
                    const uint32_t w = U(&image[p]), op = w >> 26, d = w >> 21 & 31, a = w >> 16 & 31; const int i = int16_t(w);
                    if (op == 14 && !a) reg[d] = i;
                    else if (op == 38 && a == 1 && i >= 80 && i < 112) key[i - 80] = reg[d];
                    else if (op != 38 && op != 36 && op != 18 && op != 16 && op != 11 && op != 10) reg[op == 31 || op == 24 || op == 21 || op == 25 ? (op == 31 && (w & 0x7FE) != 0x0A0 ? d : a) : d] = -1;
                }
                if (std::any_of(key, key + 32, [](int k) { return k < 0 || k > 255; })) continue;
                return Bytes(key, key + 32);
            }
        }
        Stop("This version of Black Ops II is not known yet.");
    }

    Bytes LevelFile(const Bytes& d, const Bytes& key)
    {
        if (d.size() < 0x200 || std::memcmp(d.data(), "TAffx100", 8)) Stop("This version of Black Ops II is not known yet.");
        char name[32]{}; std::memcpy(name, &d[24], 31);
        const size_t letters = std::max<size_t>(1, std::strlen(name));
        uint8_t hashes[200][4][20];
        for (size_t i = 0; i < sizeof hashes / 4; i++) std::memset(&hashes[0][0][0] + i * 4, name[i % letters], 4);
        uint32_t turn[4]{}; Bytes out; out.reserve(112u << 20);
        uint8_t made[0x8000];
        for (size_t at = 0x138, s = 0;; s = (s + 1) & 3)
        {
            if (at % 0x80000 > 0x80000 - 4) at = (at / 0x80000 + 1) * 0x80000;
            if (at + 4 > d.size()) break;
            const uint32_t n = U(&d[at]); at += 4;
            if (!n) break;
            if (n > 0x8000 || at + n > d.size()) Stop("The disc image is damaged. Copy it again.");
            Bytes piece(d.begin() + long(at), d.begin() + long(at + n)); at += n;
            Salsa20(key.data(), hashes[turn[s]][s], piece.data(), n);
            const auto sha = install::crypto::Sha1(piece.data(), n);
            turn[s] = (turn[s] + 1) % 200;
            for (int i = 0; i < 20; i++) hashes[turn[s]][s][i] ^= sha[size_t(i)];
            long used; const long got = xlzx(piece.data(), n, made, sizeof made, &used, 17);
            if (got <= 0) Stop("The disc image is damaged. Copy it again.");
            out.insert(out.end(), made, made + got);
        }
        return out;
    }

    // ---- Modern Warfare 3's level files: one packed stream, a signature before every 2 MB
    Bytes LevelFile3(const Bytes& d)
    {
        const uint32_t n = d.size() > 0x21 ? U(&d[0x19]) : 0; size_t b = 0x1d + size_t(n) * 12 + 8;
        if (!n || b + 4 > d.size()) Stop("The Modern Warfare 3 disc could not be read.");
        Bytes s;
        if (!std::memcmp(&d[b], "IWff", 4))
            for (size_t at = b + 0x2000; at + 0x2000 < d.size(); at += 0x202000) s.insert(s.end(), d.begin() + long(at + 0x2000), d.begin() + long(std::min(d.size(), at + 0x202000)));
        else s.assign(d.begin() + long(b), d.end());
        Bytes out(size_t(160) << 20); long used;
        const long got = xlzx(s.data(), long(s.size()), out.data(), long(out.size()), &used, 19);
        if (got <= 0) Stop("The Modern Warfare 3 disc could not be read.");
        out.resize(size_t(got));
        return out;
    }

    // ---- finding the pieces, wherever this edition has them
    uint32_t Sum(const uint8_t* p, size_t n)
    {
        uint64_t h = 0xcbf29ce484222325ull;
        for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001b3ull;
        return uint32_t(h ^ h >> 32);
    }
    uint32_t Key8(const uint8_t* p) { uint64_t v; std::memcpy(&v, p, 8); return uint32_t(v * 0x9E3779B97F4A7C15ull >> 32); }
    uint32_t Key4(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v * 0x9E3779B1u; }

    struct Wanted { const Run* run; uint8_t* to; };

    // Takes the pieces that are in this level file out of `wanted`: first at the places where they were, then by one walk through the whole file.
    void Collect(const Bytes& level, uint32_t source, std::vector<Wanted>& wanted)
    {
        const auto take = [&](const Wanted& w, size_t from) {
            if (from + w.run->bytes > level.size() || Sum(&level[from], w.run->bytes) != w.run->sum) return false;
            std::memcpy(w.to, &level[from], w.run->bytes); return true;
        };
        wanted.erase(std::remove_if(wanted.begin(), wanted.end(), [&](const Wanted& w) { return w.run->source == source && take(w, w.run->from); }), wanted.end());
        if (wanted.empty() || level.size() < 8) return;
        std::vector<uint64_t> maybe(1u << 15);      // a bit for the top 21 of a key: most places are done with here
        std::multimap<uint32_t, size_t> eight, four;
        for (size_t i = 0; i < wanted.size(); i++)
        {
            const Run& r = *wanted[i].run;
            (r.bytes >= 8 ? eight : four).emplace(r.key, i);
            maybe[r.key >> 17] |= 1ull << (r.key >> 11 & 63);
        }
        std::vector<bool> got(wanted.size());
        const auto look = [&](std::multimap<uint32_t, size_t>& keys, uint32_t key, size_t at) {
            if (!(maybe[key >> 17] >> (key >> 11 & 63) & 1)) return;
            auto [i, end] = keys.equal_range(key);
            while (i != end)
            {
                const Wanted& w = wanted[i->second];
                if (at >= w.run->probe && take(w, at - w.run->probe)) { got[i->second] = true; i = keys.erase(i); } else ++i;
            }
        };
        const bool small = !four.empty();
        for (size_t at = 0; at + 8 <= level.size(); at++) { look(eight, Key8(&level[at]), at); if (small) look(four, Key4(&level[at]), at); }
        size_t n = 0;
        for (size_t i = 0; i < wanted.size(); i++) if (!got[i]) wanted[n++] = wanted[i];
        wanted.resize(n);
    }

    // ---- the picture archive: a table { the name's number, the data's, where, bytes }, and the data in blocks of 32 words of orders
    Bytes Picture(Disc& disc, uint32_t name, size_t want)
    {
        for (const char* file : { "base.ipak", "lowmip.ipak" })
        {
            if (!disc.Has(file)) continue;
            const Bytes head = disc.Read(file, 0, 16 + 16 * 8); uint32_t data = 0, table = 0, count = 0;
            for (uint32_t i = 0; i < std::min(8u, U(&head[12])); i++)
            {
                const uint8_t* s = &head[16 + 16 * i];
                if (U(s) == 1) table = U(s + 4), count = U(s + 12); else if (U(s) == 2) data = U(s + 4);
            }
            const Bytes index = disc.Read(file, table, uint64_t(count) * 16);
            for (size_t i = 0; i + 16 <= index.size(); i += 16)
            {
                if (U(&index[i]) != name) continue;
                const uint32_t bytes = U(&index[i + 12]);
                const Bytes d = disc.Read(file, uint64_t(data) + U(&index[i + 8]), uint64_t(bytes) + 0x8000);
                Bytes out; uint8_t made[0x8000];
                for (size_t at = 0; at + 128 <= bytes; at = (at + 127) & ~size_t(127))
                {
                    const uint8_t* h = &d[at]; const uint32_t orders = h[0]; at += 128;
                    if (orders > 31) break;
                    for (uint32_t k = 0; k < orders; k++)
                    {
                        const uint32_t order = h[4 + 4 * k], n = U(h + 4 + 4 * k) & 0xFFFFFF;
                        if (at + n > d.size()) Stop("The disc image is damaged. Copy it again.");
                        long used; const long got = order == 0x22 ? xlzx(&d[at], n, made, sizeof made, &used, 17) : 0;
                        if (got < 0) Stop("The disc image is damaged. Copy it again.");
                        if (order == 0x22) out.insert(out.end(), made, made + got);
                        else if (order == 0x20 || !order) out.insert(out.end(), d.begin() + long(at), d.begin() + long(at + n));
                        at += n;
                    }
                }
                if (out.size() == want) return out;
            }
        }
        Stop("A picture is missing on this disc.");
    }

    // A square picture out of the console's order of blocks, as red, green, blue, 255.
    struct Image { uint32_t wide, high; Bytes rgba; };
    enum Kind { kColour, kColourAlpha, kRelief };
    Image Decode(const Bytes& d, uint32_t size, Kind kind)
    {
        Image out{ size, size, Bytes(size_t(size) * size * 4, 255) };
        const uint32_t bytes = kind == kColour ? 8 : 16, log = kind == kColour ? 3 : 4, across = size / 4;
        for (uint32_t by = 0; by < across; by++)
            for (uint32_t bx = 0; bx < across; bx++)
            {
                const uint32_t m = ((bx >> 5) + (by >> 5) * (((across + 31) & ~31u) >> 5)) << (log + 7), i = ((bx & 7) + ((by & 6) << 2)) << log;
                const uint32_t o = m + ((i & ~15u) << 1) + (i & 15) + ((by & 8) << (3 + log)) + ((by & 1) << 4);
                const uint32_t at = ((o & ~511u) << 3) + ((o & 448) << 2) + (o & 63) + ((by & 16) << 7) + (((((by & 8) >> 2) + (bx >> 3)) & 3) << 6);
                uint8_t b[16];
                if (at + bytes > d.size()) continue;
                for (uint32_t k = 0; k < bytes; k++) b[k] = d[at + (k ^ 1)];
                uint8_t px[16][4]; std::memset(px, 255, sizeof px);
                const auto ramp = [&](const uint8_t* q, int channel) {
                    int v[8] = { q[0], q[1] }; uint64_t bits = 0;
                    for (int k = 0; k < 6; k++) bits |= uint64_t(q[2 + k]) << (8 * k);
                    for (int k = 1; k < 7; k++) v[k + 1] = v[0] > v[1] ? int(std::lround(((7 - k) * v[0] + k * v[1]) / 7.0)) : k < 5 ? int(std::lround(((5 - k) * v[0] + k * v[1]) / 5.0)) : k == 5 ? 0 : 255;
                    for (int k = 0; k < 16; k++) px[k][channel] = uint8_t(v[bits >> (3 * k) & 7]);
                };
                if (kind == kRelief)
                {
                    ramp(b, 0); ramp(b + 8, 1);
                    for (auto& p : px) { const double x = p[0] / 127.5 - 1, y = p[1] / 127.5 - 1; p[2] = uint8_t(std::clamp(std::nearbyint(std::sqrt(std::max(0.0, 1 - x * x - y * y)) * 127.5 + 127.5), 0.0, 255.0)); }
                }
                else
                {
                    const uint8_t* q = b + bytes - 8; int c[4][3];
                    const uint32_t ends[2] = { uint32_t(q[0] | q[1] << 8), uint32_t(q[2] | q[3] << 8) }, picks = Le(q + 4);
                    for (int k = 0; k < 2; k++) { const int r = ends[k] >> 11, g = ends[k] >> 5 & 63, l = ends[k] & 31; c[k][0] = r << 3 | r >> 2; c[k][1] = g << 2 | g >> 4; c[k][2] = l << 3 | l >> 2; }
                    const bool four = bytes == 16 || ends[0] > ends[1];
                    for (int k = 0; k < 3; k++) { c[2][k] = four ? (2 * c[0][k] + c[1][k]) / 3 : (c[0][k] + c[1][k]) / 2; c[3][k] = four ? (c[0][k] + 2 * c[1][k]) / 3 : 0; }
                    for (int k = 0; k < 16; k++) for (int j = 0; j < 3; j++) px[k][j] = uint8_t(c[picks >> (2 * k) & 3][j]);
                    if (bytes == 16) ramp(b, 3);
                }
                for (uint32_t k = 0; k < 16; k++) std::memcpy(&out.rgba[((size_t(by) * 4 + k / 4) * size + bx * 4 + k % 4) * 4], px[k], 4);
            }
        return out;
    }

    // To another size: Lanczos, three lobes, a side at a time.
    Image Resize(const Image& in, uint32_t wide, uint32_t high)
    {
        const auto side = [](const Image& in, uint32_t to) {     // the width, and turned on its side
            Image out{ in.high, to, Bytes(size_t(in.high) * to * 4) };
            const double scale = double(in.wide) / to, wider = std::max(1.0, scale), reach = 3 * wider, pi = 3.14159265358979323846;
            for (uint32_t x = 0; x < to; x++)
            {
                const double middle = (x + 0.5) * scale; const int first = std::max(0, int(middle - reach + 0.5)), last = std::min(int(in.wide), int(middle + reach + 0.5));
                std::vector<double> w; double sum = 0;
                for (int i = first; i < last; i++) { const double t = (i + 0.5 - middle) / wider, a = pi * t; w.push_back(std::abs(t) >= 3 ? 0 : t == 0 ? 1 : 3 * std::sin(a) * std::sin(a / 3) / (a * a)); sum += w.back(); }
                for (uint32_t y = 0; y < in.high; y++)
                    for (int c = 0; c < 4; c++)
                    {
                        double v = 0;
                        for (int i = first; i < last; i++) v += w[size_t(i - first)] * in.rgba[(size_t(y) * in.wide + size_t(i)) * 4 + size_t(c)];
                        out.rgba[(size_t(x) * in.high + y) * 4 + size_t(c)] = uint8_t(std::clamp(v / sum + 0.5, 0.0, 255.0));
                    }
            }
            return out;
        };
        return side(side(in, wide), high);
    }

    // The gun's picture left, its battery's right, and the gun's right edge once more at the end, where the picture wraps round.
    void Sheet(Bytes& out, const Image& gun, const Image& battery)
    {
        constexpr uint32_t kWide = 2048, kHigh = 1024, kBattery = 896, kEdge = 128;
        const Image cell = Resize(battery, kBattery, kHigh);
        std::vector<float> x(size_t(kWide) * kHigh * 4);
        for (uint32_t r = 0; r < kHigh; r++)
            for (uint32_t c = 0; c < kWide * 4; c++)
                x[size_t(r) * kWide * 4 + c] = c < 4096 ? gun.rgba[size_t(r) * 4096 + c] : c < 4096 + kBattery * 4 ? cell.rgba[size_t(r) * kBattery * 4 + c - 4096] : gun.rgba[size_t(r) * 4096 + c - 4096 - kBattery * 4 + 4096 - kEdge * 4];
        Put(out, kWide); Put(out, kHigh); const size_t counts = out.size(); Put(out, 0); Put(out, 0); const size_t from = out.size();
        uint32_t w = kWide, h = kHigh, levels = 0;
        for (;; levels++)
        {
            for (size_t i = 0; i < size_t(w) * h * 4; i++) out.push_back(uint8_t(std::clamp(std::nearbyint(x[i]), 0.f, 255.f)));
            out.resize(from + ((out.size() - from + 15) & ~size_t(15)));
            if (w == 1 && h == 1) break;
            const uint32_t nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
            for (uint32_t r = 0; r < nh; r++)
                for (uint32_t c = 0; c < nw; c++)
                    for (uint32_t k = 0; k < 4; k++)
                    {
                        const auto at = [&](uint32_t rr, uint32_t cc) { return x[(size_t(std::min(rr, h - 1)) * w + std::min(cc, w - 1)) * 4 + k]; };
                        x[(size_t(r) * nw + c) * 4 + k] = ((at(r * 2, c * 2) + at(r * 2 + 1, c * 2)) / 2 + (at(r * 2, c * 2 + 1) + at(r * 2 + 1, c * 2 + 1)) / 2) / 2;
                    }
            w = nw; h = nh;
        }
        Bytes two; Put(two, levels + 1); Put(two, uint32_t(out.size() - from));
        std::copy(two.begin(), two.end(), out.begin() + long(counts));
    }

    // ---- the gun's shape: points and triangles in the order and measure this title wants
    double Half(uint32_t h)
    {
        const int e = h >> 10 & 31, m = h & 1023; const double v = e ? std::ldexp(1024 + m, e - 25) : std::ldexp(m, -24);
        return h >> 15 ? -v : v;
    }
    uint32_t ToHalf(double v)
    {
        const uint32_t sign = std::signbit(v) ? 0x8000 : 0; v = std::abs(v);
        if (v == 0) return sign;
        int e; std::frexp(v, &e); e = std::max(e - 1, -14);
        const double m = std::nearbyint(std::ldexp(v, 10 - e));     // 1024 and up when it is not a very small one
        return sign | (m < 1024 ? uint32_t(m) : uint32_t((e + 14) << 10) + uint32_t(m));
    }

    void Shape(const Bytes& level, const Mesh& mesh, Bytes& chips)
    {
        struct Point { double at[3]; uint32_t up, along, side, uv[2], bone; };
        std::vector<Point> points; std::vector<std::array<uint32_t, 3>> faces;
        const auto again = [](uint32_t v) {      // three numbers of ten bits; the lowest has no opposite, and becomes the one above it
            uint32_t o = 0;
            for (int s = 0; s < 30; s += 10) { const uint32_t x = v >> s & 1023; o |= (x == 512 ? 513 : x) << s; }
            return o;
        };
        for (uint32_t k = mesh.first; k <= mesh.last; k++)
        {
            const Surface& s = kSurfaces[k]; const size_t before = points.size();
            for (const Bones& b : kBones)
                for (uint32_t i = 0; b.surface == k && i < b.points; i++)
                {
                    const uint8_t* p = &level[s.points + (points.size() - before) * 24]; Point v{};
                    for (int c = 0; c < 3; c++) v.at[c] = int16_t(H(p + 2 * c)) / 2048.0 + double(F(&level[s.middle + uint32_t(c) * 4]));
                    if (mesh.world) v.at[2] += -2.15;
                    v.side = int16_t(H(p + 6)) > 0 ? 1 : 0xFFFF; v.up = again(U(p + 16)); v.along = again(U(p + 20));
                    double x = Half(H(p + 12)); if (k == 1) x = (x >= 0 ? x : x + 2) * .5; else if (k == 2) x = (1024 + x * 896) / 2048;
                    v.uv[0] = ToHalf(x); v.uv[1] = ToHalf(Half(H(p + 14))); v.bone = mesh.world ? 0 : b.bone;
                    points.push_back(v);
                }
            for (uint32_t i = 0; i < s.triangles; i++) { const uint8_t* p = &level[s.faces + i * 6]; faces.push_back({ uint32_t(before) + H(p), uint32_t(before) + H(p + 2), uint32_t(before) + H(p + 4) }); }
        }
        std::vector<uint32_t> order(points.size()), place(points.size());
        for (uint32_t i = 0; i < order.size(); i++) order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return points[a].bone < points[b].bone; });
        for (uint32_t i = 0; i < order.size(); i++) place[order[i]] = i;
        std::stable_sort(faces.begin(), faces.end(), [&](const auto& a, const auto& b) { return points[a[0]].bone < points[b[0]].bone; });
        double most = 0;
        for (const Point& p : points) for (const double x : p.at) most = std::max(most, std::abs(x));
        const double scale = most / 32767; Bytes v, f;
        for (const uint32_t i : order)
        {
            const Point& p = points[i];
            for (const double x : p.at) Put2(v, uint32_t(int(std::nearbyint(x / scale))));
            Put2(v, p.side); Put(v, p.up); Put(v, p.along); Put2(v, p.uv[0]); Put2(v, p.uv[1]);
        }
        for (const auto& t : faces) for (const uint32_t i : t) Put2(f, place[i]);
        if (mesh.points + v.size() > chips.size() || mesh.faces + f.size() > chips.size()) Stop("This version of Black Ops II is not known yet.");
        std::copy(v.begin(), v.end(), chips.begin() + mesh.points);
        std::copy(f.begin(), f.end(), chips.begin() + mesh.faces);
    }

    // ---- the sounds: a bank's table { the name's number, bytes, where, ... }, little-endian. A packet's head is turned from XMA2's to XMA1's.
    void Sounds(Disc& disc, Bytes& chips)
    {
        const std::string bank = "load/zmb_common.all.sabl";
        const Bytes head = disc.Read(bank, 0, 0x60); const uint32_t each = Le(&head[8]), count = Le(&head[20]), table = Le(&head[40]);
        if (each != 20 || count > 200000) Stop("This version of Black Ops II is not known yet.");
        const Bytes rows = disc.Read(bank, table, uint64_t(count) * 20);
        for (const Sound& s : kSounds)
        {
            size_t i = 0;
            while (i + 20 <= rows.size() && Le(&rows[i]) != s.id) i += 20;
            if (i + 20 > rows.size() || Le(&rows[i + 4]) != s.bytes) Stop("A sound is missing on this disc.");
            Bytes d = disc.Read(bank, Le(&rows[i + 8]), s.bytes);
            for (uint32_t k = 0; k + 2048 <= d.size(); k += 2048)
            {
                const uint32_t h = (k / 2048 & 15) << 28 | 2u << 26 | (U(&d[k]) & 0x03FFF800);
                for (int b = 0; b < 4; b++) d[k + uint32_t(b)] = uint8_t(h >> (24 - 8 * b));
            }
            std::copy(d.begin(), d.end(), chips.begin() + s.at);
        }
    }

    // Modern Warfare 3's file of the pistol, from its disc image or from a folder of its files.
    Bytes File3(const std::string& mw3, const std::string& name);
    Bytes Pistol(const std::string& mw3) { return File3(mw3, "common_survival.ff"); }
    Bytes File3(const std::string& mw3, const std::string& name)
    {
        std::error_code ec;
        if (!std::filesystem::is_directory(mw3, ec)) { Disc disc(mw3); if (!disc.Has(name)) Stop("The Modern Warfare 3 disc could not be read."); return disc.Read(name); }
        std::ifstream in(mw3 + "/" + name, std::ios::binary);
        if (!in) Stop("The Modern Warfare 3 disc could not be read.");
        return Bytes(std::istreambuf_iterator<char>(in), {});
    }

    Bytes Level(Disc& bo2, const std::string& mw3, const Bytes& key, uint32_t source)
    {
#ifdef BO2_TEST_LEVELS      // tests: level files already opened, changed as another edition's would be
        if (const char* at = std::getenv("BO2_LEVELS")) { std::ifstream in(std::string(at) + "/" + std::to_string(source), std::ios::binary); return Bytes(std::istreambuf_iterator<char>(in), {}); }
#endif
        return source == 2 ? LevelFile3(Pistol(mw3)) : LevelFile(bo2.Read(source ? "common_zm.ff" : "zm_transit.ff"), key);
    }

    void All(const std::string& bo2Iso, const std::string& mw3, const std::string& pack)
    {
        Disc bo2(bo2Iso);
        if (!bo2.Has("zm_transit.ff") || !bo2.Has("common_zm.ff")) Stop("That is not a Black Ops II disc for the Xbox 360.");
        const Bytes key = Key(bo2);
        Bytes records(kRecordBytes), chips(kChipBytes), shape(kShapeBytes);
        std::vector<Wanted> wanted;
        for (const Run& r : kRuns) wanted.push_back({ &r, &records[r.at] });
        for (const Run& r : kChipRuns) wanted.push_back({ &r, &chips[r.at] });
        for (const Run& r : kShapeRuns) wanted.push_back({ &r, &shape[r.at] });
        const size_t all = wanted.size();
        for (uint32_t source = 0; source < 3 && !wanted.empty(); source++)     // one at a time: each is up to 100 MB unpacked
            Collect(Level(bo2, mw3, key, source), source, wanted);
        if (!wanted.empty())
        {
#ifdef BO2_TEST_LEVELS
            if (const char* to = std::getenv("BO2_LOST")) { std::ofstream f(to); for (const Wanted& w : wanted) f << (w.run >= kRuns && w.run < kRuns + std::size(kRuns) ? 0 : 1) << ' ' << w.run->at << ' ' << w.run->bytes << '\n'; }
#endif
            for (const Wanted& w : wanted) LOGW("bo2: not found: piece for %u, %u bytes, of file %u", w.run->at, w.run->bytes, w.run->source);
            Stop("This edition of the disc is not supported yet (" + std::to_string(wanted.size()) + " of " + std::to_string(all) + " parts not found).");
        }
        for (const Mesh& m : kMeshes) Shape(shape, m, chips);
        const uint8_t* own = kOwnBytes;
        for (const Own& o : kOwn) { std::memcpy(&records[o.at], own, o.bytes); own += o.bytes; }
        // Every byte of the records is as it was when this was made, whichever edition they came from.
        std::string sum; for (const uint8_t b : install::crypto::Sha1(records.data(), records.size())) { char two[3]; std::snprintf(two, sizeof two, "%02x", b); sum += two; }
        if (sum != kRecordsSha) { LOGW("bo2: the records came out as %s", sum.c_str()); Stop("This edition of the disc is not supported yet."); }
        for (const Texture& t : kTextures) { const Bytes d = Picture(bo2, t.from, 0x9000); std::copy(d.begin(), d.end(), chips.begin() + t.at); }
        Sounds(bo2, chips);

        Bytes out{ 'R', 'G', 'P', '3' };
        for (const size_t n : { records.size(), chips.size(), std::size(kFixes), std::size(kThings), std::size(kMaterials) }) Put(out, uint32_t(n));
        out.insert(out.end(), records.begin(), records.end()); out.insert(out.end(), chips.begin(), chips.end());
        for (const Fixed& f : kFixes) { Put(out, f.at); out.push_back(uint8_t(f.kind)); out.push_back(uint8_t(f.steps)); Put2(out, f.type); Put(out, f.what); Put2(out, f.a); Put2(out, f.b); }
        for (const Thing& t : kThings) { Put(out, t.type); Put(out, t.name); Put(out, t.at); }
        for (const uint32_t m : kMaterials) Put(out, m);
        Put(out, 3);
        // colour, relief, shine: the gun's, 1024, and its battery's, 256, whose relief is flat
        const Image flat{ 1, 1, { 128, 128, 255, 255 } };
        const auto solid = [](Image i) { for (size_t k = 3; k < i.rgba.size(); k += 4) i.rgba[k] = 255; return i; };
        Sheet(out, solid(Decode(Picture(bo2, 0xb909dadd, 1024 * 1024 / 2), 1024, kColour)), solid(Decode(Picture(bo2, 0x5482a4e5, 256 * 256 / 2), 256, kColour)));
        Sheet(out, Decode(Picture(bo2, 0x3e9924b8, 1024 * 1024), 1024, kRelief), flat);
        Sheet(out, Decode(Picture(bo2, 0x950bc5b8, 1024 * 1024), 1024, kColourAlpha), Decode(Picture(bo2, 0x013be6fa, 256 * 256), 256, kColourAlpha));

        const std::string part = pack + ".part"; FILE* f = std::fopen(part.c_str(), "wb");
        const bool wrote = f && std::fwrite(out.data(), 1, out.size(), f) == out.size();
        if (!f || std::fclose(f) || !wrote || std::rename(part.c_str(), pack.c_str())) { std::remove(part.c_str()); Stop("There is not enough free space for the add-on (40 MB)."); }
    }
}

bool bo2_addon::Is(const std::string& iso) { Disc d(iso); return d.Has("zm_transit.ff") && d.Has("common_zm.ff") && d.Has("base.ipak"); }

std::string bo2_addon::Find(const std::vector<std::string>& folders)
{
    for (const std::string& folder : folders)
    {
        std::error_code ec;
        for (std::filesystem::directory_iterator at(folder, ec), end; !ec && at != end; at.increment(ec))
        {
            std::string kind = at->path().extension().string();
            for (char& c : kind) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (kind == ".iso" && Is(at->path().string())) return at->path().string();
        }
    }
    return {};
}

std::string bo2_addon::Make(const std::string& bo2Iso, const std::string& mw3, const std::string& pack)
{
    try { All(bo2Iso, mw3, pack); LOGI("bo2: %s made from %s", pack.c_str(), bo2Iso.c_str()); return {}; }
    catch (const std::exception& e) { LOGW("bo2: %s", e.what()); return e.what(); }
}

// A material: its record of 58 bytes, which begins with FFFFFFFF, its name, its one picture's place and that picture's record, with the
// sizes { 1A200154, ..., the bytes, width, height, ... }, a name of its own or the place of one, and the picture as the console has it.
std::vector<uint8_t> bo2_addon::Icons(const std::string& mw3, const std::vector<std::string>& names, uint32_t size, uint32_t bytes)
{
    try
    {
        const Bytes level = LevelFile3(File3(mw3, "common_mp.ff"));
        Bytes all;
        for (const std::string& name : names)
        {
            size_t picture = 0;
            const Bytes word(name.c_str(), name.c_str() + name.size() + 1);
            for (auto at = level.begin(); !picture; ++at)
            {
                at = std::search(at, level.end(), std::boyer_moore_horspool_searcher(word.begin(), word.end()));
                if (at == level.end()) break;
                const size_t n = size_t(at - level.begin()), end = n + name.size() + 1;
                if (n < 0x58 || U(&level[n - 0x58]) != 0xFFFFFFFFu || end + 400 + bytes > level.size()) continue;
                for (size_t q = end; q < end + 160 && !picture; q++)
                {
                    if (U(&level[q]) != 0x1A200154u || U(&level[q + 8]) != bytes || H(&level[q + 12]) != size || H(&level[q + 14]) != size) continue;
                    const size_t own = q + 0x38;                                             // the picture's name: here, or where it is
                    picture = own + 4;
                    if (U(&level[own]) == 0xFFFFFFFFu) picture += std::strlen(reinterpret_cast<const char*>(&level[picture])) + 1;
                }
            }
            if (!picture || picture + bytes > level.size()) Stop("no picture " + name);
            all.insert(all.end(), level.begin() + long(picture), level.begin() + long(picture + bytes));
        }
        return all;
    }
    catch (const std::exception& e) { LOGW("perk icons: %s", e.what()); return {}; }
}
