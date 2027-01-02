#include "hd_make.h"
#include "hd_net.h"
#include "../runtime/gpu/hd_pack.h"
#include "../runtime/gpu/texture.h"
#include "../runtime/gpu/texture_replace.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#if defined(__AVX2__)
#include <immintrin.h>
#endif
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <memory>
#include <mutex>
#include <chrono>
#include <stdexcept>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_set>

extern "C" long xlzx(const unsigned char*, long, unsigned char*, long, long*, int);
extern "C" void blocks_begin();
extern "C" void bc(const uint8_t*, int, int, int, uint8_t*);
extern "C" void un5(const uint8_t*, int, int, uint8_t*);

using namespace hd_maker;
namespace
{
    using Bytes = std::vector<uint8_t>;
    using Record = gpu::hd::Picture;
    // The disc's level files that Survival loads, and how many thousand dots each adds to those before it.
    constexpr struct { const char* file; const char* where; uint32_t dots; } kFiles[] = {
#include "files.inc"
    };
    typedef float F4 __attribute__((vector_size(16)));
    struct Picture { uint32_t w = 0, h = 0; std::vector<F4> p; Picture() = default; Picture(uint32_t x, uint32_t y) : w(x), h(y), p(size_t(x) * y) {} };
    F4 All(float v) { return F4{ v, v, v, v }; }
    F4 Least(F4 a, F4 b) { return a < b ? a : b; }
    F4 Most(F4 a, F4 b) { return a > b ? a : b; }
    F4 Clip(F4 v) { return Least(Most(v, All(0)), All(1)); }
    uint32_t B4(const uint8_t* q) { return uint32_t(q[0]) << 24 | q[1] << 16 | q[2] << 8 | q[3]; }
    uint32_t B2(const uint8_t* q) { return q[0] << 8 | q[1]; }

    struct Source { uint64_t key; uint32_t format, w, h, kind; Bytes rgba; };
    struct Tile { int pass; uint32_t x, y, w, h; std::vector<uint32_t> dots; };
    struct Job { Source s; Picture in; std::vector<Tile> tiles; uint32_t factor = 0; bool cut = false, soft = false, solid = false; };

    // ---- the pictures
    Picture Smaller(const Picture& a, uint32_t k)
    {
        Picture o(a.w / k, a.h / k); const F4 part = All(1.f / float(k * k));
        for (uint32_t y = 0; y < o.h; y++) for (uint32_t x = 0; x < o.w; x++)
        { F4 s{}; for (uint32_t j = 0; j < k; j++) for (uint32_t i = 0; i < k; i++) s += a.p[size_t(y * k + j) * a.w + x * k + i]; o.p[size_t(y) * o.w + x] = s * part; }
        return o;
    }
    struct Taps { uint32_t from; float w[4]; uint32_t n; };
    std::vector<Taps> TapsOf(uint32_t n, uint32_t k)       // bicubic, a = -0.5; what lies outside does not count
    {
        const auto cubic = [](float x) { x = std::fabs(x); return x < 1 ? (1.5f * x - 2.5f) * x * x + 1 : x < 2 ? ((-.5f * x + 2.5f) * x - 4) * x + 2 : 0.f; };
        std::vector<Taps> t(size_t(n) * k);
        for (uint32_t i = 0; i < n * k; i++)
        {
            const float c = (float(i) + .5f) / float(k); const int a = std::max(0, int(c - 2 + .5f)), b = std::min(int(n), int(c + 2 + .5f));
            Taps& o = t[i]; o = { uint32_t(a), {}, uint32_t(std::min(b - a, 4)) }; float sum = 0;
            for (uint32_t j = 0; j < o.n; j++) sum += o.w[j] = cubic(float(a + int(j)) - c + .5f);
            for (float& w : o.w) w /= sum;
        }
        return t;
    }
    Picture Larger(const Picture& a, uint32_t k)
    {
        const auto across = TapsOf(a.w, k), down = TapsOf(a.h, k); Picture m(a.w * k, a.h), o(a.w * k, a.h * k);
        for (uint32_t y = 0; y < a.h; y++) for (uint32_t x = 0; x < m.w; x++)
        { const Taps& t = across[x]; F4 s{}; for (uint32_t j = 0; j < t.n; j++) s += a.p[size_t(y) * a.w + t.from + j] * All(t.w[j]); m.p[size_t(y) * m.w + x] = s; }
        for (uint32_t y = 0; y < o.h; y++)
        {
            const Taps& t = down[y]; F4* to = &o.p[size_t(y) * o.w];
            for (uint32_t j = 0; j < t.n; j++) { const F4* from = &m.p[size_t(t.from + j) * m.w]; const F4 w = All(t.w[j]); for (uint32_t x = 0; x < o.w; x++) to[x] += from[x] * w; }
        }
        return o;
    }
    void HoldTo(Picture& c, const Picture& a, uint32_t k)   // made small again it is the original
    {
        for (int n = 0; n < 3; n++)
        {
            Picture d = Smaller(c, k); for (size_t i = 0; i < d.p.size(); i++) d.p[i] = a.p[i] - d.p[i];
            d = Larger(d, k); for (size_t i = 0; i < c.p.size(); i++) c.p[i] = Clip(c.p[i] + d.p[i]);
        }
    }
    Picture Bleed(const Picture& a)     // the colours run on into the see-through dots, so that the network sees no edge there
    {
        Picture c = a; std::vector<uint8_t> have(a.p.size()), next; const uint32_t w = a.w, h = a.h;
        for (size_t i = 0; i < have.size(); i++) if (!(have[i] = a.p[i][3] > .5f)) c.p[i] = All(0);
        for (int n = 0; n < 8; n++)
        {
            Picture made = c; next = have;
            for (uint32_t y = 0; y < h; y++) for (uint32_t x = 0; x < w; x++)
            {
                const size_t i = size_t(y) * w + x; if (have[i]) continue;
                const size_t at[4] = { size_t(y) * w + (x + 1) % w, size_t(y) * w + (x + w - 1) % w, size_t((y + 1) % h) * w + x, size_t((y + h - 1) % h) * w + x };
                F4 s{}; int k = 0; for (const size_t j : at) if (have[j]) { s += c.p[j]; k++; }
                if (k) { made.p[i] = s / All(float(k)); next[i] = 1; }
            }
            c = std::move(made); have.swap(next);
        }
        return c;
    }
    uint32_t Factor(const Source& s, int map, int semantic, int category)
    {
        const uint32_t m = std::max(s.w, s.h);
        if ((s.format != 18 && s.format != 19 && s.format != 20 && s.format != 49 && s.format != 59) || map != 3 || semantic == 1 || category == 2 || std::min(s.w, s.h) < 16 || m < 32 || s.w % 4 || s.h % 4) return 0;
        return m <= 256 ? 4 : m <= 512 ? 2 : m <= 1024 && (semantic == 0 || semantic == 2 || semantic == 3) ? 2 : 0;
    }
    // Every level in blocks, as the title's texture has its own.
    Bytes Blocks(Picture m, uint32_t format, uint32_t& levels)
    {
        Bytes out; levels = 0;
        for (;;)
        {
            const uint32_t w = (m.w + 3) & ~3u, h = (m.h + 3) & ~3u; Bytes by(size_t(w) * h * 4);
            for (uint32_t y = 0; y < h; y++) for (uint32_t x = 0; x < w; x++) { const F4 v = Clip(m.p[size_t(std::min(y, m.h - 1)) * m.w + std::min(x, m.w - 1)]) * All(255) + All(.5f); for (int c = 0; c < 4; c++) by[(size_t(y) * w + x) * 4 + c] = uint8_t(v[c]); }
            const size_t at = out.size(); out.resize(at + size_t(w) * h / 16 * (format == 18 || format == 59 ? 8 : 16)); bc(by.data(), int(w), int(h), int(format), &out[at]); levels++;
            if (m.w == 1 && m.h == 1) return out;
            const uint32_t fx = std::min(m.w, 2u), fy = std::min(m.h, 2u); Picture n(std::max(m.w / 2, 1u), std::max(m.h / 2, 1u));
            for (uint32_t y = 0; y < n.h; y++) for (uint32_t x = 0; x < n.w; x++)
            {
                F4 s{}; for (uint32_t j = 0; j < fy; j++) for (uint32_t i = 0; i < fx; i++) s += m.p[size_t(y * fy + j) * m.w + x * fx + i]; s = s / All(float(fx * fy));
                if (format == 49) { const float a = s[3]; F4 z = s * All(2) - All(1); const float l = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]); s = z / All(std::max(l, 1e-3f) * 2) + All(.5f); s[3] = a; }
                n.p[size_t(y) * n.w + x] = s;
            }
            m = std::move(n);
        }
    }
    Bytes Finish(Job& j, uint32_t& levels)
    {
        const uint32_t k = j.factor; float lo = 1, hi = 0; for (const F4& v : j.in.p) { lo = std::min(lo, v[3]); hi = std::max(hi, v[3]); }
        const uint32_t half = k == 2 ? 2 : 1; const F4 share = All(1.f / float(half * half)); Picture c(j.in.w * k, j.in.h * k);
        for (const Tile& t : j.tiles) for (uint32_t b = 0; b < t.h * 4; b++)
        {
            const uint32_t* from = &t.dots[size_t(b) * t.w * 4]; F4* to = &c.p[size_t(t.y * k + b / half) * c.w + t.x * k];
            for (uint32_t a = 0; a < t.w * 4; a++) { const uint32_t v = from[a]; const F4 q = F4{ float(v & 2047) / 2047, float(v >> 11 & 2047) / 2047, float(v >> 22) / 1023, 1 } * share; if (t.pass) to[a / half][3] += (q[0] + q[1] + q[2]) / 3; else to[a / half] += q * F4{ 1, 1, 1, 0 }; }
        }
        std::vector<Tile>().swap(j.tiles);
        if (!j.soft && !j.solid) { const Picture a = Larger(j.in, k); for (size_t i = 0; i < c.p.size(); i++) c.p[i][3] = std::clamp(a.p[i][3], 0.f, 1.f); }
        HoldTo(c, j.in, k);
        for (F4& v : c.p)
        {
            float a = j.solid ? 1 : v[3]; if (j.soft && j.s.format != 18) a = std::clamp(a, lo, hi);
            if (j.s.format == 49) { const F4 z = v * All(2) - All(1); v = z / All(std::max(std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]), 1e-3f) * 2) + All(.5f); }
            v[3] = a;
        }
        return Blocks(std::move(c), j.s.format, levels);
    }

    // ---- the disc's level files (PLAN.md, "HD textures for the whole game")
    gpu::TextureFetch Fetch(uint32_t fmt, int map, uint32_t w, uint32_t h, uint32_t d, uint32_t levels)
    {
        gpu::TextureFetch f; const auto info = gpu::TextureFormatOf(fmt & 63); const uint32_t bw = std::max(info.blockWidth, 1u), pitch = ((w + bw - 1) / bw + 31) / 32 * 32 * bw, dim = map == 4 ? 2 : map == 5 ? 3 : 1;
        f.d[0] = 2 | (pitch >> 5) << 22 | ((fmt >> 8 & 1) << 31); f.d[1] = (fmt & 63) | (fmt >> 6 & 3) << 6 | 1u << 12;
        f.d[2] = dim == 2 ? (w - 1) | (h - 1) << 11 | (d - 1) << 22 : (w - 1) | (h - 1) << 13 | (dim == 3 ? 5u << 26 : 0);
        f.d[4] = (levels - 1) << 6; f.d[5] = dim << 9 | 1u << 11 | (levels > 1 ? 2u << 12 : 0); return f;
    }
    bool Zero(const uint8_t* p, size_t n) { return !*p && !std::memcmp(p, p + 1, n - 1); }
    std::vector<size_t> Records(const Bytes& z)     // where the streamed textures' records are
    {
        std::vector<size_t> r; const size_t n = z.size(); size_t pos = 0;
        for (;;)
        {
            size_t run = 0, p = pos;        // the next 52 zeros
            for (;;) { if (p + run >= n) return r; if (z[p + run]) { p += run + 1; run = 0; } else if (++run == 52) break; }
            size_t e = p + 52; while (e < n && !z[e]) { if (e + 4096 <= n && Zero(&z[e], 4096)) e += 4096; else e++; }
            for (size_t i = std::max(p, e - 55); i < e - 51; i++)
            {
                if (i + 112 > n) continue; const uint8_t* q = &z[i];
                if (q[56] < 2 || q[56] > 5 || q[57] > 20 || q[71] < 1 || q[71] > 3 || B4(q + 72) || !B4(q + 108)) continue;
                const uint32_t w = B2(q + 76), h = B2(q + 78), a = B4(q + 80), w1 = B2(q + 84), h1 = B2(q + 86), a1 = B4(q + 88), levels = a >> 26;
                if (w && h && std::max(w, h) <= 4096 && levels >= 1 && levels <= 13 && 1u << (levels - 1) <= std::max(w, h) && (!w1 || (w1 >= w && h1 >= h && (a1 & 0x3FFFFFF) > (a & 0x3FFFFFF)))) { r.push_back(i); break; }
            }
            pos = e;
        }
    }
    // Each texture of a level file: its own key, the key of its last step, and the picture of the last step for those wanted.
    using Found = std::function<bool(Source&&, int map, int semantic, int category, const std::vector<uint64_t>& steps)>;
    bool Level(const Disc& disc, const std::string& name, const std::function<bool(uint64_t)>& known, const Found& found)
    {
        Bytes d; const uint64_t size = disc.size(name); if (size < 0x40 || !disc.read(name, 0, size, d)) return false;
        const uint32_t n = B4(&d[0x19]); size_t b = 0x1d + size_t(n) * 12 + 8; if (b + 4 > d.size()) return false; const Bytes table(d.begin() + 0x1d, d.begin() + ptrdiff_t(b - 8)); Bytes s;
        if (!std::memcmp(&d[b], "IWff", 4)) { for (size_t at = b + 0x2000; at < d.size();) { at += 0x2000; if (at < d.size()) s.insert(s.end(), d.begin() + ptrdiff_t(at), d.begin() + ptrdiff_t(std::min(at + 0x200000, d.size()))); at += 0x200000; } }
        else s.assign(d.begin() + ptrdiff_t(b), d.end());
        Bytes().swap(d); size_t total = 0;
        for (size_t at = 0; at + 5 <= s.size();) { if (s[at] == 255) { total += B2(&s[at + 1]); at += 5 + B2(&s[at + 3]); } else { const uint32_t k = B2(&s[at]); if (!k) break; total += 0x8000; at += 2 + k; } }
        Bytes z(total); long used = 0; if (xlzx(s.data(), long(s.size()), z.data(), long(total), &used, 19) != long(total)) return false; Bytes().swap(s);
        const auto places = Records(z); size_t at = 0; Bytes packed, piece;
        const auto read = [&](const uint8_t* r, uint32_t w, uint32_t h, uint32_t levels, Bytes& m, gpu::TextureData& t) {
            const uint32_t fmt = B4(r + 52); const auto f = Fetch(fmt, r[56], w, h, B2(r + 68), levels); const auto e = gpu::ExtentsOf(f); const size_t mips = (e.baseBytes + 4095) & ~size_t(4095), need = e.mipBytes ? mips + e.mipBytes : e.baseBytes;
            if (m.size() < need) m.resize(need); t = gpu::ReadTexture(f, m.data(), e.mipBytes ? m.data() + mips : nullptr); return t.ok ? gpu::replace::KeyOf(t, fmt & 63) : 0; };
        const auto give = [&](const uint8_t* r, uint32_t w, uint32_t h, const gpu::TextureData& t, uint64_t key, const std::vector<uint64_t>& steps) {
            Source o{ key, B4(r + 52) & 63, w, h, r[57], {} };
            if (r[56] == 3 && !known(key) && Factor(o, r[56], r[57], r[58])) { if (o.format == 49) { o.rgba.resize(size_t(w) * h * 4); un5(t.bytes.data() + t.levels[0].offset, int(w), int(h), o.rgba.data()); } else if (!gpu::DecodeToRgba(t, o.format, o.rgba)) o.rgba.clear(); }
            return found(std::move(o), r[56], r[57], r[58], steps); };
        for (size_t i = 0; i + 120 < z.size(); i++)
        {
            const uint8_t* r = &z[i]; const bool listed = at < places.size() && places[at] == i;
            if (!listed)
            {
                if (r[56] < 2 || r[56] > 5 || r[57] > 12 || r[58] > 7 || r[59] > 1 || r[71] || B4(r + 108) != ~0u || B4(r + 72) != ~0u || !gpu::TextureFormatOf(B4(r + 52) & 63).known || !r[70] || r[70] > 14 || !B2(r + 64) || !B2(r + 66) || !B2(r + 68)) continue;
                size_t k = 0; while (k < 200 && i + 112 + k < z.size() && r[112 + k] > 31 && r[112 + k] < 127) k++; if (!k || i + 112 + k >= z.size() || r[112 + k]) continue;
                const uint32_t bytes = B4(r + 60); const size_t from = i + 112 + k + 1; if (from + bytes > z.size()) continue;
                Bytes m(z.begin() + ptrdiff_t(from), z.begin() + ptrdiff_t(from + bytes)); gpu::TextureData t; const uint32_t w = B2(r + 64), h = B2(r + 66); const uint64_t key = read(r, w, h, r[70], m, t);
                if (key && !give(r, w, h, t, key, {})) return true;
                continue;
            }
            const size_t row = at++ * 48; if (row + 48 > table.size()) continue; const uint8_t* e = &table[row]; int top = -1; for (int k = 0; k < 4; k++) if (B4(e + 12 * k)) top = k;
            Bytes m; std::vector<uint64_t> steps; gpu::TextureData t; uint64_t key = 0; uint32_t w = 0, h = 0;
            for (int k = 0; k <= top; k++)
            {
                const uint32_t p = B4(e + 12 * k), from = B4(e + 12 * k + 4), to = B4(e + 12 * k + 8), whole = B4(r + 80 + 8 * k) & 0x3FFFFFF, levels = B4(r + 80 + 8 * k) >> 26; w = B2(r + 76 + 8 * k); h = B2(r + 78 + 8 * k); key = 0;
                if (to <= from || to - from > 64u << 20 || whole < m.size() || !levels || !disc.read("imagefile" + std::to_string(p) + ".pak", from, to - from, packed)) break;
                const size_t part = whole - m.size(); if (piece.size() < part + 65536) piece.resize(part + 65536);
                if (xlzx(packed.data(), long(packed.size()), piece.data(), long(piece.size()), &used, 19) < long(part)) break;
                m.insert(m.begin(), piece.begin(), piece.begin() + ptrdiff_t(part)); Bytes copy = m; key = read(r, w, h, levels, copy, t); if (!key) break; if (k < top) steps.push_back(key);
            }
            if (key && !give(r, w, h, t, key, steps)) return true;
        }
        return true;
    }

    // ---- what is kept
    enum Kind : uint32_t { kPicture = 0, kStep = 1, kFile = 2, kPlain = 3, kWhole = 4 };      // kStep: key, and in `offset` the last step's; kPlain: looked at, not worth one
    uint64_t Number(const char* s) { uint64_t n = 0xCBF29CE484222325ull; for (; *s; s++) n = (n ^ uint8_t(*s)) * 0x100000001B3ull; return n; }
    constexpr uint64_t kMaker = 1;      // another number here, and all is made again
    struct Store
    {
        int bin = -1, idx = -1; uint64_t end = 0, listed = 0; std::vector<Record> waiting; std::unordered_set<uint64_t> keys, steps, files, last; uint32_t made = 0; bool whole = false; std::mutex lock; std::string why;
        ~Store() { Flush(); if (bin >= 0) close(bin); if (idx >= 0) close(idx); }
        bool Open(const std::string& folder)
        {
            mkdir(folder.c_str(), 0777); bin = open((folder + "/hd_made.bin").c_str(), O_RDWR | O_CREAT, 0666); idx = open((folder + "/hd_made.idx").c_str(), O_RDWR | O_CREAT, 0666); if (bin < 0 || idx < 0) return false;
            const uint64_t length = uint64_t(lseek(bin, 0, SEEK_END)); uint64_t n = uint64_t(lseek(idx, 0, SEEK_END)) / sizeof(Record); std::vector<Record> all(n); uint64_t good = 0;
            if (n && pread(idx, all.data(), n * sizeof(Record), 0) == ssize_t(n * sizeof(Record)) && all[0].key == 0x314558494448334Dull && all[0].offset == kMaker)
                for (good = 1; good < n; good++)
                {
                    const Record& r = all[good]; if (r.spare == kPicture) { if (r.offset + r.bytes > length) break; end = std::max<uint64_t>(end, (r.offset + r.bytes + 4095) & ~4095ull); keys.insert(r.key); last.insert(r.key); made++; }
                    else if (r.spare == kPlain) keys.insert(r.key); else if (r.spare == kStep) steps.insert(r.key); else if (r.spare == kFile) files.insert(r.key), last.clear(); else if (r.spare == kWhole) whole = true; else break;
                }
            if (!good) { const Record head{ 0x314558494448334Dull, kMaker, 0, 0, 0, 0, 0, 5 }; if (ftruncate(bin, 0) || ftruncate(idx, 0) || pwrite(idx, &head, sizeof head, 0) != sizeof head) return false; good = 1; end = 0; }
            listed = good * sizeof(Record); return !ftruncate(idx, off_t(listed));
        }
        bool Flush()        // the blocks are on the drive before the list says so
        {
            if (waiting.empty()) return why.empty(); if (fsync(bin) || pwrite(idx, waiting.data(), waiting.size() * sizeof(Record), off_t(listed)) != ssize_t(waiting.size() * sizeof(Record))) { why = "The PS5 can't write the textures. There may be too little free space."; return false; }
            listed += waiting.size() * sizeof(Record); waiting.clear(); return true;
        }
        void Add(const Record& r, const Bytes* blocks = nullptr)
        {
            const std::lock_guard held(lock); if (!why.empty()) return; Record o = r;
            if (blocks)
            {
                for (size_t at = 0; at < blocks->size();) { const ssize_t n = pwrite(bin, blocks->data() + at, std::min<size_t>(blocks->size() - at, 4u << 20), off_t(end + at)); if (n <= 0) { why = "The PS5 can't write the textures. There may be too little free space."; return; } at += size_t(n); }
                o.offset = end; end = (end + blocks->size() + 4095) & ~4095ull; made++;
            }
            waiting.push_back(o); if (waiting.size() >= 64) Flush();
        }
    };

    struct Work
    {
        const Disc& disc; Store store; Net& net; std::atomic<bool> stop{ false }; std::mutex lock; std::condition_variable changed;
        std::deque<std::unique_ptr<Job>> read, made; size_t open = 0; bool allRead = false, allMade = false; std::string why;
        size_t file = 0; double dots = 0, fileDots = 0, before = 0;
        Work(const Disc& d, Net& n) : disc(d), net(n) {}
    };
    template <class F> void Thread(pthread_t& t, F&& f)
    {
        pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, size_t(8) << 20); auto* held = new std::function<void()>(std::forward<F>(f));
        if (pthread_create(&t, &a, [](void* p) -> void* { std::unique_ptr<std::function<void()>> g(static_cast<std::function<void()>*>(p)); (*g)(); return nullptr; }, held)) { delete held; throw std::runtime_error("There is no thread for the textures."); }
        pthread_attr_destroy(&a);
    }
    void Prepare(Job& j)
    {
        const Source& s = j.s; j.in = Picture(s.w, s.h); float lo = 1;
        for (size_t i = 0; i < j.in.p.size(); i++) { const F4 v = F4{ float(s.rgba[i * 4]), float(s.rgba[i * 4 + 1]), float(s.rgba[i * 4 + 2]), float(s.rgba[i * 4 + 3]) } / All(255); j.in.p[i] = v; lo = std::min(lo, v[3]); }
        double m[4]{}, q[4]{}; for (const F4& v : j.in.p) for (int c = 0; c < 4; c++) { m[c] += v[c]; q[c] += double(v[c]) * v[c]; }
        double most = 0, alpha = 0; for (int c = 0; c < 4; c++) { const double n = double(j.in.p.size()), d = std::sqrt(std::max(0., q[c] / n - m[c] / n * m[c] / n)); most = std::max(most, d); if (c == 3) alpha = d; }
        if (most < .004) { j.factor = 0; return; }
        j.solid = lo >= .996f; j.cut = s.format == 18 && lo < .5f; j.soft = !j.solid && (s.kind == 0 || s.kind == 2 || s.kind == 3) && alpha > .02;
        if (j.cut) { const Picture c = Bleed(j.in); for (size_t i = 0; i < c.p.size(); i++) { const float a = j.in.p[i][3]; j.in.p[i] = c.p[i]; j.in.p[i][3] = a; } }
        Bytes().swap(j.s.rgba);
    }
    // Feeds the chip: tiles of one texture after the other, the next already there while it works.
    void FromChip(uint32_t* to, const uint32_t* from, size_t n)       // the chip's memory may not be cached for the processor: a plain read of it is a hundred times slower than this one
    {
#if defined(__AVX2__)
        for (; n >= 8; n -= 8, to += 8, from += 8) _mm256_storeu_si256(reinterpret_cast<__m256i*>(to), _mm256_stream_load_si256(reinterpret_cast<const __m256i*>(from)));
#endif
        std::memcpy(to, from, n * 4);
    }
    struct Clock { double& to; std::chrono::steady_clock::time_point t = std::chrono::steady_clock::now(); ~Clock() { to += std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(); } };
    struct Feed
    {
        struct Sent { Job* j; Tile t; bool last; };
        Net& net; std::function<void(std::unique_ptr<Job>)> done; std::deque<Sent> going; std::deque<std::unique_ptr<Job>> jobs; std::vector<F4> tile;
        bool Take()       // the oldest
        {
            Sent t = std::move(going.front()); going.pop_front(); const uint32_t* o; { Clock c{ hd_maker::spent.chip }; o = net.Finish(); } if (!o) return false; Clock c{ hd_maker::spent.copy }; hd_maker::spent.tiles++; t.t.dots.resize(size_t(t.t.w) * t.t.h * 16); FromChip(t.t.dots.data(), o, t.t.dots.size()); t.j->tiles.push_back(std::move(t.t));
            if (t.last) { auto whole = std::move(jobs.front()); jobs.pop_front(); done(std::move(whole)); } return true;
        }
        bool Give(std::unique_ptr<Job> whole, const std::atomic<bool>& stop)
        {
            constexpr int M = Net::kMargin; constexpr uint32_t T = Net::kLargest - 2 * M; Job& j = *whole; jobs.push_back(std::move(whole)); const uint32_t w = j.in.w, h = j.in.h; const bool edge = j.s.kind == 0; const int passes = j.soft ? 2 : 1;
            const auto at = [edge](int x, int n) { return edge ? std::clamp(x, 0, n - 1) : ((x % n) + n) % n; };
            for (int pass = 0; pass < passes; pass++) for (uint32_t y = 0; y < h; y += T) for (uint32_t x = 0; x < w; x += T)
            {
                if (stop) return true; const uint32_t tw = std::min(T, w - x), th = std::min(T, h - y); tile.resize(size_t(tw + 2 * M) * (th + 2 * M));
                for (int b = -M; b < int(th) + M; b++) for (int a = -M; a < int(tw) + M; a++) { F4 v = j.in.p[size_t(at(int(y) + b, int(h))) * w + size_t(at(int(x) + a, int(w)))]; if (pass) v = All(v[3]); tile[size_t(b + M) * (tw + 2 * M) + size_t(a + M)] = v; }
                if (going.size() == 2 && !Take()) return false;
                Clock c{ hd_maker::spent.start }; if (!net.Start(reinterpret_cast<const float*>(tile.data()), tw + 2 * M, th + 2 * M)) return false; going.push_back({ &j, { pass, x, y, tw, th, {} }, pass + 1 == passes && y + T >= h && x + T >= w });
            }
            return true;
        }
    };
}

hd_maker::Spent hd_maker::spent;
bool hd_maker::Whole(const std::string& folder) { struct stat s; if (stat((folder + "/hd_made.idx").c_str(), &s)) return false; Store o; return o.Open(folder) && o.whole; }

std::string hd_maker::Make(const Disc& disc, const std::string& folder, Net& net, int threads, const std::function<bool(const Progress&)>& go)
{
    Work w(disc, net); blocks_begin(); if (!w.store.Open(folder)) return "The PS5 can't write to " + folder + "."; if (w.store.whole) return "";
    double all = 0; for (const auto& f : kFiles) all += f.dots;
    const auto tell = [&] {
        double part; const char* where; uint32_t made; uint64_t bytes;
        { const std::lock_guard held(w.lock); part = (w.before + std::min(w.fileDots, double(kFiles[w.file].dots))) / all; where = kFiles[w.file].where; } { const std::lock_guard held(w.store.lock); made = w.store.made; bytes = w.store.end; }
        if (!go({ where, std::min(part, 1.), made, bytes })) { w.stop = true; w.changed.notify_all(); } };
    std::vector<pthread_t> ids(size_t(threads) + 1);
    Thread(ids[0], [&] {       // reads the disc, a file at a time, and no further than the others can follow
        for (size_t n = 0; n < std::size(kFiles) && !w.stop; n++)
        {
            const auto& f = kFiles[n]; const uint64_t number = Number(f.file); bool past; { const std::lock_guard held(w.store.lock); past = w.store.files.count(number); }
            { std::unique_lock held(w.lock); w.changed.wait(held, [&] { return w.stop || !w.open; }); w.before = 0; for (size_t i = 0; i < n; i++) w.before += kFiles[i].dots; w.file = n; w.fileDots = 0; }
            if (past || w.stop) continue;
            const std::string name = std::string(f.file) + ".ff"; if (!disc.size(name)) continue;
            bool ok = false;
            try { ok = Level(disc, name, [&](uint64_t key) { const std::lock_guard held(w.store.lock); return w.store.keys.count(key) != 0; },
                [&](Source&& s, int map, int semantic, int category, const std::vector<uint64_t>& steps) {
                    { std::vector<Record> add; { const std::lock_guard held(w.store.lock); if (map == 3) for (const uint64_t k : steps) if (k != s.key && w.store.steps.insert(k).second) add.push_back({ k, s.key, 0, 0, 0, 0, 0, kStep }); } for (const Record& r : add) w.store.Add(r); }
                    const uint32_t factor = Factor(s, map, semantic, category); if (!factor) return !w.stop;
                    const double dots = double(s.w) * s.h / 1000; const bool first = !s.rgba.empty(); if (first) { const std::lock_guard held(w.store.lock); w.store.keys.insert(s.key); }
#if !defined(MW3_PS5)
                    static const int every = std::getenv("HD_EVERY") ? std::atoi(std::getenv("HD_EVERY")) : 1; static int n = 0; if (n++ % every) return !w.stop;     // a sample, to try every file
#endif
                    if (!first) { if (w.store.last.erase(s.key)) { const std::lock_guard held(w.lock); w.fileDots += dots; } return !w.stop; }
                    auto j = std::make_unique<Job>(); j->s = std::move(s); j->factor = factor; Prepare(*j);
                    if (!j->factor) { w.store.Add({ j->s.key, 0, 0, 0, 0, 0, 0, kPlain }); const std::lock_guard held(w.lock); w.fileDots += dots; return !w.stop; }
                    std::unique_lock held(w.lock); w.changed.wait(held, [&] { return w.stop || w.read.size() < 24; }); if (w.stop) return false; w.open++; w.read.push_back(std::move(j)); w.changed.notify_all(); return true; }); }
            catch (const std::exception& x) { const std::lock_guard held(w.lock); w.why = x.what(); w.stop = true; }
            if (!ok && !w.stop) { const std::lock_guard held(w.lock); w.why = "The disc image could not be read (" + name + "). Copy it again."; w.stop = true; }
            std::unique_lock held(w.lock); w.changed.wait(held, [&] { return w.stop || !w.open; }); if (!w.stop) { held.unlock(); w.store.Add({ number, 0, 0, 0, 0, 0, 0, kFile }); const std::lock_guard s(w.store.lock); w.store.Flush(); }
        }
        const std::lock_guard held(w.lock); w.allRead = true; w.changed.notify_all(); });
    for (int i = 0; i < threads; i++) Thread(ids[size_t(i) + 1], [&] {
        for (;;)
        {
            std::unique_ptr<Job> j; { std::unique_lock held(w.lock); w.changed.wait(held, [&] { return w.allMade || !w.made.empty(); }); if (w.made.empty()) return; j = std::move(w.made.front()); w.made.pop_front(); w.changed.notify_all(); }
            const double dots = double(j->s.w) * j->s.h / 1000; uint32_t levels = 0; const uint32_t fw = j->s.w * j->factor, fh = j->s.h * j->factor;
            try { double took = 0; Bytes b; { Clock c{ took }; b = Finish(*j, levels); } { const std::lock_guard held(w.lock); hd_maker::spent.pack += took; } w.store.Add({ j->s.key, 0, uint32_t(b.size()), j->s.format, fw, fh, levels, kPicture }, &b); } catch (const std::exception& x) { const std::lock_guard held(w.lock); w.why = x.what(); w.stop = true; }
            const std::lock_guard held(w.lock); w.open--; w.fileDots += dots; w.changed.notify_all();
        } });
    Feed feed{ net, [&](std::unique_ptr<Job> j) { const std::lock_guard held(w.lock); w.made.push_back(std::move(j)); w.changed.notify_all(); }, {}, {}, {} };
    for (;;)        // this thread has the graphics chip
    {
        std::unique_ptr<Job> j; bool none; const bool more = !feed.going.empty();
        { std::unique_lock held(w.lock); const auto ready = [&] { return !w.read.empty() && w.made.size() < 5; };
          Clock c{ hd_maker::spent.idle }; if (!more) w.changed.wait_for(held, std::chrono::milliseconds(200), [&] { return w.stop || w.allRead || ready(); }); none = w.read.empty(); if (!w.stop && ready()) { j = std::move(w.read.front()); w.read.pop_front(); w.changed.notify_all(); } if (!j && (w.stop || (w.allRead && none && !more))) break; }
        tell(); { const std::lock_guard held(w.store.lock); if (!w.store.why.empty()) { const std::lock_guard also(w.lock); w.why = w.store.why; w.stop = true; } } if (w.stop) continue;
        bool ok = false; std::string why; try { ok = j ? feed.Give(std::move(j), w.stop) : !more || feed.Take(); } catch (const std::exception& x) { why = x.what(); }
        if (!ok) { const std::lock_guard held(w.lock); w.why = why.empty() ? "The graphics chip stopped answering." : why; w.stop = true; w.changed.notify_all(); }
    }
    while (net.Going()) net.Finish();       // nothing of this is on the chip any more
    { const std::lock_guard held(w.lock); w.allMade = true; } w.changed.notify_all(); for (const pthread_t t : ids) pthread_join(t, nullptr);
    if (w.why.empty() && !w.stop) { w.store.Add({ 1, 0, 0, 0, 0, 0, 0, kWhole }); }
    { const std::lock_guard held(w.store.lock); w.store.Flush(); if (w.why.empty()) w.why = w.store.why; } return !w.why.empty() ? w.why : w.stop ? "stopped" : "";
}
