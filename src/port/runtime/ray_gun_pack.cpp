// The Ray Gun's pack (ray_gun_pack.h).
#include "ray_gun_pack.h"
#include "env.h"
#include "gpu/texture.h"
#include "install/install.h"
#include "log.h"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <unordered_map>
#include <vector>

namespace
{
    constexpr uint32_t kMove = 2, kModel = 4, kSound = 9, kEffect = 0x1D;      // asset types; 0: the pack's own

    // What a word of the records needs: the address of the records or of the chips' block added; the number the title has for a text, 16
    // bits; a word out of something the title has; the place of a material.
    enum : uint8_t { kRecords, kChips, kName, kBorrow, kMaterial };
    struct Fix { uint32_t at; uint8_t kind, steps; uint16_t type; uint32_t what; uint16_t step[2]; };

    struct Pack
    {
        std::vector<uint8_t> records, chips;
        std::vector<Fix> fixes;
        std::vector<uint32_t> materials;
        std::unordered_map<std::string, uint32_t> things;       // "type:name", to its place in the records
        // What the title keeps hold of, by its place in the records: an effect in the title's list, a move or a sound where it stays when
        // the pack is read again.
        struct Stand { uint32_t place = 0, bytes = 0; std::string key; std::vector<uint8_t> was; };
        std::map<uint32_t, Stand> stands;
        std::shared_ptr<gpu::TextureData> pictures[3];
    };

    std::shared_ptr<gpu::TextureData> ReadPicture(std::ifstream& in, const auto& word)
    {
        auto t = std::make_shared<gpu::TextureData>();
        const uint32_t w = word(), h = word(), levels = word(), bytes = word();
        if (!in || !w || !h || w > 4096 || h > 4096 || !levels || levels > 13 || bytes > (64u << 20)) return nullptr;
        t->width = t->blocksWide = w; t->height = t->blocksHigh = h; t->bytesPerBlock = 4; t->expanded = true;
        size_t at = 0;
        for (uint32_t i = 0; i < levels; i++)
        {
            gpu::TextureData::Level level;
            level.width = level.blocksWide = std::max(w >> i, 1u); level.height = level.blocksHigh = std::max(h >> i, 1u);
            level.offset = at; level.size = size_t(level.width) * level.height * 4;
            at = (at + level.size + 15) & ~size_t(15);
            t->levels.push_back(level);
        }
        if (at != bytes) return nullptr;
        t->bytes.resize(bytes);
        in.read(reinterpret_cast<char*>(t->bytes.data()), bytes);
        t->ok = bool(in);
        return in ? t : nullptr;
    }

    // "RGP3", six counts, the two blocks, the fixes, the things, the materials, the pictures; all big-endian.
    std::unique_ptr<Pack> Read()
    {
        const char* named = env::Text("MW2_RAY_GUN_PACK");
        std::ifstream in(named ? std::string(named) : (install::GameFolder() / "raygun.pack").string(), std::ios::binary);
        const auto word = [&] { uint32_t x = 0; in.read(reinterpret_cast<char*>(&x), 4); return __builtin_bswap32(x); };
        const auto half = [&] { uint16_t x = 0; in.read(reinterpret_cast<char*>(&x), 2); return __builtin_bswap16(x); };
        if (!in) return nullptr;
        if (word() != 0x52475033u) { LOGW("ray gun: raygun.pack is not of this version"); return nullptr; }
        auto p = std::make_unique<Pack>();
        const uint32_t records = word(), chips = word(), fixes = word(), things = word(), materials = word();
        if (!in || records > (4u << 20) || chips > (32u << 20) || fixes > 65536 || things > 4096 || materials > 64) return nullptr;
        p->records.resize(records); p->chips.resize(chips);
        in.read(reinterpret_cast<char*>(p->records.data()), records);
        in.read(reinterpret_cast<char*>(p->chips.data()), chips);
        if (!records || p->records.back() != 0) return nullptr;     // the last text ends
        for (uint32_t i = 0; i < fixes; i++)
        {
            Fix f{}; f.at = word();
            const uint16_t k = half(); f.kind = uint8_t(k >> 8); f.steps = uint8_t(k);
            f.type = half(); f.what = word(); f.step[0] = half(); f.step[1] = half();
            const bool text = f.kind == kName || f.kind == kBorrow;
            if (f.at > records - 4 || f.steps > 2 || (text && f.what >= records) || (f.kind == kMaterial && f.what >= materials)) return nullptr;
            p->fixes.push_back(f);
        }
        for (uint32_t i = 0; i < things; i++)
        {
            const uint32_t type = word(), name = word(), at = word();
            if (name >= records || at >= records) return nullptr;
            const std::string key = std::to_string(type) + ':' + reinterpret_cast<const char*>(&p->records[name]);
            if (const uint32_t bytes = type == kEffect ? 0x34 : type == kMove ? 0x58 : type == kSound ? 12 : 0)
            {
                if (at > records - bytes) return nullptr;
                p->stands[at] = { 0, bytes, key, {} };
            }
            p->things[key] = at;
        }
        for (uint32_t i = 0; i < materials; i++) { p->materials.push_back(word()); if (p->materials.back() > records - 0x58) return nullptr; }
        if (word() != 3) return nullptr;
        for (auto& one : p->pictures) if (!(one = ReadPicture(in, word))) return nullptr;
        LOGI("ray gun: its own pack, %zu things", p->things.size());
        return p;
    }

    std::atomic<Pack*> g_now{ nullptr };
    Pack* ThePack()
    {
        static const bool read = (g_now = Read().release(), true);
        return read ? g_now.load(std::memory_order_acquire) : nullptr;
    }
    bool g_again = false;                       // the next Bring is of a pack read again

    std::atomic<uint32_t> g_records{ 0 };
    std::atomic<uint32_t> g_faces[2][2]{};        // the metal's triangles, in the hand and in the world: where, and their bytes
}

bool ray_gun::pack::Have() { return ThePack() != nullptr; }
std::shared_ptr<const gpu::TextureData> ray_gun::pack::Picture(uint32_t which) { return which < 3 && ThePack() ? ThePack()->pictures[which] : nullptr; }

// Drawn here, from the pack's own points and colours, four times as large and made smaller after. The gun points along x, z is up.
static std::vector<uint8_t> DrawSide(const Pack* pack, uint32_t wide, uint32_t high)
{
    const auto it = pack ? pack->things.find("0:world") : decltype(pack->things.find(""))();
    if (!pack || it == pack->things.end() || wide < 16 || high < 16 || wide > 512 || high > 512) return {};
    const auto u32 = [](const std::vector<uint8_t>& b, size_t at) { uint32_t x = 0; if (at + 4 <= b.size()) std::memcpy(&x, &b[at], 4); return __builtin_bswap32(x); };
    const auto u16 = [](const std::vector<uint8_t>& b, size_t at) { uint16_t x = 0; if (at + 2 <= b.size()) std::memcpy(&x, &b[at], 2); return __builtin_bswap16(x); };
    const auto half = [](uint16_t h) { const int e = h >> 10 & 31; const float m = float(h & 1023) / 1024; return (h & 0x8000 ? -1.0f : 1.0f) * (e ? std::ldexp(1 + m, e - 15) : std::ldexp(m, -14)); };
    const size_t from = it->second, points = u32(pack->records, from), faces = u32(pack->records, from + 4), at = u32(pack->records, from + 20), list = u32(pack->records, from + 24);
    const float scale = std::bit_cast<float>(u32(pack->records, from + 8));
    const gpu::TextureData& skin = *pack->pictures[0];
    if (!points || points > 65536 || faces > 65536 || at + points * 20 > pack->chips.size() || list + faces * 6 > pack->chips.size()) return {};
    struct P { float x, y, z, u, v; };
    std::vector<P> p(points);
    const float cy = std::cos(-0.3f), sy = std::sin(-0.3f), cp = std::cos(0.13f), sp = std::sin(0.13f);
    float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f };
    for (size_t i = 0; i < points; i++)
    {
        float c[3];
        for (size_t k = 0; k < 3; k++) c[k] = float(int16_t(u16(pack->chips, at + i * 20 + k * 2))) * scale;
        const float x = c[0] * cy - c[1] * sy, y = c[0] * sy + c[1] * cy;
        p[i] = { -x, y * sp - c[2] * cp, c[2] * sp + y * cp, half(u16(pack->chips, at + i * 20 + 16)), half(u16(pack->chips, at + i * 20 + 18)) };
        lo[0] = std::min(lo[0], p[i].x); hi[0] = std::max(hi[0], p[i].x); lo[1] = std::min(lo[1], p[i].y); hi[1] = std::max(hi[1], p[i].y);
    }
    constexpr uint32_t kFiner = 4;
    const int w = int(wide * kFiner), h = int(high * kFiner);
    const float by = std::min(float(w) * 0.94f / (hi[0] - lo[0]), float(h) * 0.94f / (hi[1] - lo[1]));
    for (P& q : p) { q.x = (q.x - (lo[0] + hi[0]) / 2) * by + float(w) / 2; q.y = (q.y - (lo[1] + hi[1]) / 2) * by + float(h) / 2; q.z *= by; }
    std::vector<float> deep(size_t(w) * h, 1e9f);
    std::vector<uint8_t> large(size_t(w) * h * 4);
    for (size_t f = 0; f < faces; f++)
    {
        const uint32_t n[3] = { u16(pack->chips, list + f * 6), u16(pack->chips, list + f * 6 + 2), u16(pack->chips, list + f * 6 + 4) };
        if (n[0] >= points || n[1] >= points || n[2] >= points) continue;
        const P &a = p[n[0]], &b = p[n[1]], &c = p[n[2]];
        const float whole = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
        if (std::abs(whole) < 1e-6f) continue;
        float nx = (b.y - a.y) * (c.z - a.z) - (b.z - a.z) * (c.y - a.y), ny = (b.z - a.z) * (c.x - a.x) - (b.x - a.x) * (c.z - a.z), nz = whole;
        const float long_ = std::sqrt(nx * nx + ny * ny + nz * nz) * (nz > 0 ? -1.0f : 1.0f);
        const float light = 0.62f + 0.85f * std::max(0.0f, (nx * -0.35f + ny * -0.75f + nz * -0.55f) / long_);
        const int x0 = std::max(0, int(std::min({ a.x, b.x, c.x }))), x1 = std::min(w - 1, int(std::max({ a.x, b.x, c.x })) + 1);
        const int y0 = std::max(0, int(std::min({ a.y, b.y, c.y }))), y1 = std::min(h - 1, int(std::max({ a.y, b.y, c.y })) + 1);
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++)
            {
                const float px = float(x) + 0.5f - a.x, py = float(y) + 0.5f - a.y;
                const float kb = (px * (c.y - a.y) - (c.x - a.x) * py) / whole, kc = ((b.x - a.x) * py - px * (b.y - a.y)) / whole, ka = 1 - kb - kc;
                if (ka < 0 || kb < 0 || kc < 0) continue;
                const float z = ka * a.z + kb * b.z + kc * c.z;
                const size_t to = size_t(y) * w + x;
                if (z >= deep[to]) continue;
                deep[to] = z;
                float u = ka * a.u + kb * b.u + kc * c.u, v = ka * a.v + kb * b.v + kc * c.v;
                u -= std::floor(u); v -= std::floor(v);
                const size_t texel = (std::min<size_t>(size_t(v * float(skin.height)), skin.height - 1) * skin.width + std::min<size_t>(size_t(u * float(skin.width)), skin.width - 1)) * 4;
                for (size_t k = 0; k < 3; k++) large[to * 4 + k] = uint8_t(std::min(255.0f, float(skin.bytes[texel + k]) * light));
                large[to * 4 + 3] = 255;
            }
    }
    std::vector<uint8_t> out(size_t(wide) * high * 4);
    for (uint32_t y = 0; y < high; y++)
        for (uint32_t x = 0; x < wide; x++)
        {
            uint32_t sum[3] = {}, full = 0;
            for (uint32_t i = 0; i < kFiner * kFiner; i++)
            {
                const uint8_t* q = &large[(size_t(y * kFiner + i / kFiner) * w + x * kFiner + i % kFiner) * 4];
                if (q[3]) { full++; for (size_t k = 0; k < 3; k++) sum[k] += q[k]; }
            }
            for (size_t k = 0; k < 3; k++) out[(size_t(y) * wide + x) * 4 + k] = uint8_t(full ? sum[k] / full : 0);
            out[(size_t(y) * wide + x) * 4 + 3] = uint8_t(full * 255 / (kFiner * kFiner));
        }
    return out;
}

static std::vector<uint8_t> g_side;
const std::vector<uint8_t>& ray_gun::pack::Side() { return g_side; }

bool ray_gun::pack::Faces(uint32_t indices)
{
    for (const auto& one : g_faces)
        if (const uint32_t bytes = one[1].load(std::memory_order_relaxed); bytes && indices - one[0].load(std::memory_order_relaxed) < bytes) return true;
    return false;
}

uint32_t ray_gun::pack::At(uint32_t type, std::string_view name)
{
    const uint32_t records = g_records.load(std::memory_order_acquire);
    if (!records) return 0;
    const auto& things = ThePack()->things;
    const auto it = things.find(std::to_string(type) + ':' + std::string(name));
    if (it == things.end()) return 0;
    const auto stand = ThePack()->stands.find(it->second);
    return stand == ThePack()->stands.end() ? records + it->second : stand->second.place;
}

// The file read again, for a gun being worked on: the next Bring lays it out beside the one before, which whatever still plays or is drawn
// goes on with. A picture that did not change stays the one it was.
bool ray_gun::pack::Again()
{
    Pack* before = ThePack();
    std::unique_ptr<Pack> now = before ? Read() : nullptr;
    if (!now) return false;
    for (uint32_t i = 0; i < 3; i++) if (now->pictures[i]->bytes == before->pictures[i]->bytes) now->pictures[i] = before->pictures[i];
    g_now = now.release();
    return g_again = true;
}

#if MW2_GSC
#include <ppc_recomp_shared.h>
#include "title.h"
#if defined(MW3_TITLE) && defined(T_DB_FindXAssetHeader)
#include "kernel/kernel.h"

namespace
{
    // A text by its number: 16 bytes each. The materials: where they lie, the first of them that is free (each holds the next one's
    // place), and the list the renderer finds them by, { 1, the place in the first } of twelve bytes, by the number in a material's +08.
    constexpr uint32_t kTexts = 0x83819D04, kMaterials = 0x82B6E0A0, kFree = 0x82B6E098, kBySort = 0x83FC9480, kMaterialBytes = 0x58, kMaterialCount = 6000;
    constexpr uint32_t kFirstSort = 4000;      // the title numbers from 0 up, and 4095 is none
    // What the renderer finds a material by its number in: its place among the materials, and its sort key.
    constexpr uint32_t kDrawn = 0x8402DE00, kKeys = 0x84237800;
    constexpr uint32_t kMoves = 60;            // in a weapon's list

    bool g_rework = false;                     // the gun being made is the one there is, from a pack read again
    std::vector<uint32_t> g_places;            // of our materials, in the title's list
    // The effects' list, the same way: an effect elsewhere is never shown.
    constexpr uint32_t kEffects = 0x82BE5294, kFreeEffect = 0x82BE5290, kEffectBytes = 0x34, kEffectCount = 2000;

    bool Pointer(uint32_t at) { return at >= 0x82000000u && at < 0xD0000000u; }

    // Places at the far end of a list's free ones, cut off the chain: the title takes and returns them at the near end, and has many more.
    std::vector<uint32_t> Places(uint8_t* base, uint32_t count, uint32_t first, uint32_t list, uint32_t bytes, uint32_t most)
    {
        std::vector<uint32_t> free;
        for (uint32_t at = PPC_LOAD_U32(first); at; at = PPC_LOAD_U32(at))
        {
            if (at < list || (at - list) % bytes || (at - list) / bytes >= most || free.size() > most) return {};
            free.push_back(at);
        }
        LOGI("ray gun: %zu places free in a list", free.size());
        if (free.size() < count + 64) return {};
        PPC_STORE_U32(free[free.size() - count - 1], 0);
        return { free.end() - count, free.end() };
    }

    // Every name the gun's moves and bones go by is one of the pistol's moves or sounds: text to number.
    void Numbers(uint8_t* base, uint32_t pistol, const ray_gun::pack::Find& find, std::unordered_map<std::string, uint16_t>& numbers)
    {
        const auto add = [&](uint32_t at) { const uint16_t id = PPC_LOAD_U16(at); if (id) numbers[reinterpret_cast<const char*>(base + kTexts + 16 * id)] = id; };
        const uint32_t moves = PPC_LOAD_U32(pistol + 0x1C), keys = PPC_LOAD_U32(PPC_LOAD_U32(pistol + 4) + 0x18);
        for (uint32_t i = 1; i < kMoves; i++)
        {
            const uint32_t name = PPC_LOAD_U32(moves + 4 * i);
            if (!Pointer(name) || std::strncmp(reinterpret_cast<const char*>(base + name), "viewmodel_", 10)) continue;
            const uint32_t move = find(kMove, name);
            if (!Pointer(move)) continue;
            for (uint32_t k = 0, n = PPC_LOAD_U8(move + 0x1C), list = PPC_LOAD_U32(move + 0x30); k < n; k++) add(list + 2 * k);
            for (uint32_t k = 0, n = PPC_LOAD_U8(move + 0x1D), list = PPC_LOAD_U32(move + 0x50); k < n; k++) add(list + 8 * k);
        }
        for (uint32_t i = 0; i < 16; i++) add(keys + 2 * i);
        const uint32_t models = PPC_LOAD_U32(PPC_LOAD_U32(pistol + 4) + 4), model = Pointer(models) ? PPC_LOAD_U32(models) : 0;
        if (Pointer(model)) for (uint32_t k = 0, n = PPC_LOAD_U8(model + 4), list = PPC_LOAD_U32(model + 0x24); k < n; k++) add(list + 2 * k);
    }

    // The reload's four sounds are names of the pack's, which have a number once the gun's script, where they stand too, is loaded.
    void Notes(uint8_t* base, uint32_t sounds)
    {
        const char* const names[] = { "raygun_open", "raygun_battery_out", "raygun_battery_in", "raygun_close" };
        const auto is = [&](uint32_t id, const char* name) { return !std::strncmp(reinterpret_cast<const char*>(base + kTexts + 16 * id), name, 24); };
        uint32_t left = 0;
        for (uint32_t i = 0; i < 4; i++) left += !is(PPC_LOAD_U16(sounds + 2 * i), names[i]);
        for (uint32_t id = 1; left && id < 65500; id++)
            for (uint32_t i = 0; i < 4; i++) if (is(id, names[i])) PPC_STORE_U16(sounds + 2 * i, uint16_t(id));
        for (uint32_t i = 0; i < 4; i++) left += is(PPC_LOAD_U16(sounds + 2 * i), names[i]) ? 0 : 16;
        if (left >= 16) LOGI("ray gun: %u of the reload's sounds have no number yet", left / 16);
    }

    // The materials as the title's: copied to their places and into the renderer's list. The title makes the list anew with a level.
    void Materials(uint8_t* base, uint32_t records)
    {
        for (uint32_t i = 0; i < ThePack()->materials.size(); i++) game_material::Put(base, g_places[i], base + records + ThePack()->materials[i], kFirstSort + i);
    }

    // A surface's own triangles, points and lists by bone: +00 its flags, +02 points, +04 triangles, +08 the points' scale, +1C the points
    // and +38 the same as the graphics chip is told, +40 the lists, +68 the bones it follows.
    void Put(uint8_t* base, uint32_t surf, const char* name)
    {
        const uint32_t from = ray_gun::pack::At(0, name), points = PPC_LOAD_U32(from), triangles = PPC_LOAD_U32(from + 4), at = PPC_LOAD_U32(from + 20), faces = PPC_LOAD_U32(from + 24);
        PPC_STORE_U16(surf + 2, uint16_t(points));
        PPC_STORE_U16(surf + 4, uint16_t(triangles));
        PPC_STORE_U16(surf + 6, 0);
        PPC_STORE_U32(surf + 8, PPC_LOAD_U32(from + 8));
        PPC_STORE_U32(surf + 0x0C, faces);
        for (uint32_t i = 0x10; i < 0x1C; i += 4) PPC_STORE_U32(surf + i, 0);
        PPC_STORE_U32(surf + 0x1C, at);
        PPC_STORE_U32(surf + 0x38, at | 3);
        PPC_STORE_U32(surf + 0x3C, 0x10000002u | points * 20);
        PPC_STORE_U32(surf + 0x40, PPC_LOAD_U32(from + 12));
        PPC_STORE_U32(surf + 0x44, PPC_LOAD_U32(from + 16));
        PPC_STORE_U32(surf + 0x60, faces);
        PPC_STORE_U32(surf + 0x64, triangles * 6);
        PPC_STORE_U32(surf + 0x68, PPC_LOAD_U32(from + 28));
        for (uint32_t i = 0x6C; i < 0x80; i += 4) PPC_STORE_U32(surf + i, 0);
    }

    // The gun as others see it lies about the trigger in the pack and about the palm in the title: moved there. Its points are
    // { x, y, z, a sign } in 16 bits by a scale, which is made wide enough for where they go.
    void Palm(uint8_t* base)
    {
        float by[3] = { -8.0f, 0.0f, -1.5f };
        if (const char* set = env::Text("MW2_RAY_GUN_PALM")) std::sscanf(set, "%f,%f,%f", &by[0], &by[1], &by[2]);      // for finding the place
        const uint32_t from = ray_gun::pack::At(0, "world"), points = PPC_LOAD_U32(from), at = PPC_LOAD_U32(from + 20);
        const float was = std::bit_cast<float>(PPC_LOAD_U32(from + 8)), now = was + std::max({ std::abs(by[0]), std::abs(by[1]), std::abs(by[2]) }) / 32767.0f;
        for (uint32_t i = 0; i < points; i++)
            for (uint32_t k = 0; k < 3; k++)
            {
                const uint32_t word = at + i * 20 + k * 2;
                PPC_STORE_U16(word, uint16_t(int16_t(std::lround((int16_t(PPC_LOAD_U16(word)) * was + by[k]) / now))));
            }
        PPC_STORE_U32(from + 8, std::bit_cast<uint32_t>(now));
    }

    // A copy of a model with these surfaces at every distance. A model has four levels from +40, 28 bytes apart: +04 how many surfaces,
    // +08 the file they are of { name, surfaces, ..., the bones they follow }, +0C those bones, +24 the first surface.
    uint32_t Copy(uint8_t* base, uint32_t from, std::initializer_list<const char*> surfaces)
    {
        static std::map<std::string, uint32_t> made;        // a pack read again changes the model the title has
        constexpr uint32_t kModelBytes = 0x124, kFileBytes = 0x24, kSurfBytes = 0x80;
        const uint32_t many = uint32_t(surfaces.size()), again = g_rework ? made[*surfaces.begin()] : 0, model = again ? again : kernel::AllocateGuest(kModelBytes + 4 * kFileBytes + 4 * many * kSurfBytes, 16);
        if (!model) return 0;
        made[*surfaces.begin()] = model;
        std::memcpy(base + model, base + from, kModelBytes);
        for (uint32_t level = 0; level < 4; level++)
        {
            const uint32_t at = model + 0x40 + level * 0x28, count = PPC_LOAD_U16(at + 4), file = PPC_LOAD_U32(at + 8), surfs = PPC_LOAD_U32(at + 0x24);
            if (!count || !Pointer(file) || !Pointer(surfs)) continue;
            const uint32_t files = model + kModelBytes + level * kFileBytes, mine = model + kModelBytes + 4 * kFileBytes + level * many * kSurfBytes;
            uint32_t k = 0, bones = 0;
            for (const char* name : surfaces)
            {
                std::memcpy(base + mine + k * kSurfBytes, base + surfs, kSurfBytes);
                Put(base, mine + k * kSurfBytes, name);
                bones |= PPC_LOAD_U32(mine + k++ * kSurfBytes + 0x68);
            }
            std::memcpy(base + files, base + file, kFileBytes);
            PPC_STORE_U32(files + 4, mine);
            PPC_STORE_U16(files + 8, uint16_t(many));
            PPC_STORE_U32(files + 0x0C, PPC_LOAD_U32(files + 0x0C) | bones);
            PPC_STORE_U16(at + 4, uint16_t(many));
            PPC_STORE_U16(at + 6, 0);
            PPC_STORE_U32(at + 8, files);
            PPC_STORE_U32(at + 0x0C, PPC_LOAD_U32(at + 0x0C) | bones);
            PPC_STORE_U32(at + 0x24, mine);
        }
        return model;
    }
}

std::vector<uint32_t> game_material::Places(uint8_t* base, uint32_t count) { return ::Places(base, count, kFree, kMaterials, kMaterialBytes, kMaterialCount); }

void game_material::Put(uint8_t* base, uint32_t at, const uint8_t* record, uint32_t sort)
{
    uint8_t now[kMaterialBytes];
    std::memcpy(now, record, kMaterialBytes);
    uint64_t word; std::memcpy(&word, now + 8, 8);
    word = __builtin_bswap64(word);
    word = __builtin_bswap64((word & ~(0xFFFull << 29)) | uint64_t(sort) << 29);
    std::memcpy(now + 8, &word, 8);
    if (std::memcmp(base + at, now, kMaterialBytes)) std::memcpy(base + at, now, kMaterialBytes);
    PPC_STORE_U32(kBySort + sort * 12, 0x10000u | (at - kMaterials) / kMaterialBytes);
    PPC_STORE_U16(kDrawn + sort * 2, uint16_t((at - kMaterials) / kMaterialBytes));
    PPC_STORE_U8(kKeys + sort, now[5]);
    PPC_STORE_U32(kBySort + sort * 12 + 4, 0);
    PPC_STORE_U32(kBySort + sort * 12 + 8, 0);
}

bool game_material::Listed(uint8_t* base, uint32_t at, uint32_t sort) { return PPC_LOAD_U32(kBySort + sort * 12) == (0x10000u | (at - kMaterials) / kMaterialBytes); }

bool ray_gun::pack::Bring(uint8_t* base, uint32_t pistol, const Find& find)
{
    Pack* pack = ThePack();
    if (!pack) return false;
    static uint32_t records = 0, chips = 0;
    static bool failed = false;
    if (failed) return false;
    g_rework = g_again;
    if (g_again) records = chips = 0;
    g_again = false;
    const auto fail = [&](const char* what, const char* which = "") { LOGW("ray gun: %s %s", what, which); failed = true; return false; };
    const bool fresh = !records;
    if (!records)
    {
        static std::unordered_map<std::string, uint32_t> places;        // by type and name, for good
        if (const size_t have = g_places.size(), want = pack->materials.size(); want > have)
        {
            const auto more = Places(base, uint32_t(want - have), kFree, kMaterials, kMaterialBytes, kMaterialCount);
            if (more.empty()) return fail("no room among the game's materials");
            g_places.insert(g_places.end(), more.begin(), more.end());
        }
        uint32_t want = 0, next = 0;
        for (const auto& [at, stand] : pack->stands) want += stand.bytes == kEffectBytes && !places.contains(stand.key);
        const auto effects = want ? Places(base, want, kFreeEffect, kEffects, kEffectBytes, kEffectCount) : std::vector<uint32_t>();
        if (effects.size() < want) return fail("no room among the game's effects");
        for (auto& [at, stand] : pack->stands)
        {
            uint32_t& place = places[stand.key];
            if (!place) place = stand.bytes == kEffectBytes ? effects[next++] : kernel::AllocateGuest(stand.bytes, 16);
            if (!place) return fail("no memory");
            stand.place = place;
        }
        records = kernel::AllocateGuest(uint32_t(pack->records.size()), 16);
        chips = kernel::AllocatePhysical(uint32_t(pack->chips.size()), 4096);
        if (!records || !chips) return fail("no memory");
        std::memcpy(base + records, pack->records.data(), pack->records.size());
        std::memcpy(base + chips, pack->chips.data(), pack->chips.size());
        g_side = DrawSide(pack, kSideWide, kSideHigh);      // while its points are at hand
        std::vector<uint8_t>().swap(pack->chips);
        for (const Fix& f : pack->fixes)
            if (f.kind == kRecords)
            {
                const uint32_t to = PPC_LOAD_U32(records + f.at);
                const auto stand = pack->stands.find(to);
                PPC_STORE_U32(records + f.at, stand == pack->stands.end() ? records + to : stand->second.place);
            }
            else if (f.kind == kChips) PPC_STORE_U32(records + f.at, PPC_LOAD_U32(records + f.at) + chips);
            else if (f.kind == kMaterial) PPC_STORE_U32(records + f.at, g_places[f.what]);
    }
    std::unordered_map<std::string, uint16_t> numbers;
    Numbers(base, pistol, find, numbers);
    for (const Fix& f : pack->fixes)
    {
        if (f.kind != kName && f.kind != kBorrow) continue;
        const char* text = reinterpret_cast<const char*>(&pack->records[f.what]);
        if (f.kind == kName)
        {
            const auto it = numbers.find(text);
            if (it == numbers.end()) return fail("the game has no name", text);
            PPC_STORE_U16(records + f.at, it->second);
            continue;
        }
        uint32_t word = find(f.type, records + f.what);
        for (uint32_t i = 0; i < f.steps && Pointer(word); i++) word = PPC_LOAD_U32(word + f.step[i]);
        if (!Pointer(word)) return fail("the game has no", text);
        PPC_STORE_U32(records + f.at, word);
    }
    Materials(base, records);
    for (auto& [at, stand] : pack->stands)
    {
        std::vector<uint8_t> now(base + records + at, base + records + at + stand.bytes);
        if (now == stand.was && stand.bytes != kEffectBytes) continue;
        std::memcpy(base + stand.place, now.data(), stand.bytes);
        stand.was = std::move(now);
    }
    g_records.store(records, std::memory_order_release);
    if (fresh) Palm(base);
    Notes(base, At(0, "notes") + 32);
    uint32_t i = 0;
    for (const char* name : { "gun", "world" })
    {
        const uint32_t from = At(0, name);
        g_faces[i][0] = PPC_LOAD_U32(from + 24);
        g_faces[i++][1] = PPC_LOAD_U32(from + 4) * 6;
    }
    return true;
}

// The title lays its list of materials anew once a level's are all in, which can be after the gun was made (the big levels: no rings, no
// blast were drawn there). Looked at once a frame.
void ray_gun::pack::Keep(uint8_t* base)
{
    const uint32_t records = g_records.load(std::memory_order_acquire);
    if (!records || g_places.empty() || game_material::Listed(base, g_places[0], kFirstSort)) return;
    LOGI("ray gun: its materials are put back in the level's list");
    Materials(base, records);
}

uint32_t ray_gun::pack::Hand(uint8_t* base, uint32_t from)
{
    const uint32_t model = Copy(base, from, { "gun", "glow", "red" }), bones = At(0, "skeleton"), materials = kernel::AllocateGuest(16, 16);
    if (!model || !materials) return 0;
    PPC_STORE_U8(model + 4, PPC_LOAD_U8(bones));
    PPC_STORE_U8(model + 5, PPC_LOAD_U8(bones + 1));
    for (uint32_t i = 0; i < 6; i++) PPC_STORE_U32(model + 0x24 + 4 * i, PPC_LOAD_U32(bones + 8 + 4 * i));
    // The metal is drawn as the pistol's is, with the gun's pictures; the glowing parts by the last two materials.
    const size_t last = ThePack()->materials.size();
    PPC_STORE_U32(materials, PPC_LOAD_U32(PPC_LOAD_U32(from + 0x3C)));
    PPC_STORE_U32(materials + 4, g_places[last - 2]);
    PPC_STORE_U32(materials + 8, g_places[last - 1]);
    PPC_STORE_U32(model + 0x3C, materials);
    return model;
}

uint32_t ray_gun::pack::World(uint8_t* base, uint32_t from) { return Copy(base, from, { "world" }); }

// What flies is only its trail, which the title hangs on a bone by name: an empty model of the title's, with one of its bones called that.
uint32_t ray_gun::pack::Bolt(uint8_t* base)
{
    constexpr uint32_t kTrailBone = 0x834FB188 + 212, kBytes = 0x100, kName = kBytes + 16;      // the number of "tag_fx"
    static uint32_t bolt = 0;
    const uint32_t empty = PPC_LOAD_U32(ray_gun::pack::At(0, "bolt"));
    if (!bolt) bolt = kernel::AllocateGuest(kName + 16, 16);
    if (!bolt) return empty;
    const uint32_t count = PPC_LOAD_U8(empty + 4), names = PPC_LOAD_U32(empty + 0x24);
    if (count < 2 || count > 8) return empty;
    std::memcpy(base + bolt, base + empty, kBytes);
    std::memcpy(base + bolt + kBytes, base + names, count * 2);
    PPC_STORE_U16(bolt + kBytes + 2, PPC_LOAD_U16(kTrailBone));
    PPC_STORE_U32(bolt + 0x24, bolt + kBytes);
    std::memcpy(base + bolt + kName, kBolt, sizeof kBolt);            // the title finds it by its name
    PPC_STORE_U32(bolt, bolt + kName);
    return bolt;
}

// The gun's numbers are the pack's too: { in what, how many bytes, where, the value } each, in what: the weapon's record, its definition,
// or its list of moves, where the value is the move's name.
void ray_gun::pack::Weapon(uint8_t* base, uint32_t record, uint32_t def)
{
    static uint32_t moves = 0;
    if (!moves) moves = kernel::AllocateGuest(kMoves * 4, 16);
    const uint32_t list = At(0, "numbers");
    if (!moves || !list) return;
    std::memcpy(base + moves, base + PPC_LOAD_U32(record + 0x1C), kMoves * 4);
    PPC_STORE_U32(record + 0x1C, moves);
    PPC_STORE_U32(def + 0x518, Bolt(base));
    const uint32_t ends[] = { 0xB8, 0x7A4, kMoves * 4 }, in[] = { record, def, moves };
    for (uint32_t i = 0, n = PPC_LOAD_U32(list), one = list + 4; i < n; i++, one += 12)
    {
        const uint32_t what = PPC_LOAD_U16(one), bytes = PPC_LOAD_U16(one + 2), at = PPC_LOAD_U32(one + 4), value = PPC_LOAD_U32(one + 8);
        if (what > 2 || at > ends[what] - 4) continue;
        if (bytes == 1) PPC_STORE_U8(in[what] + at, uint8_t(value));
        else if (bytes == 2) PPC_STORE_U16(in[what] + at, uint16_t(value));
        else PPC_STORE_U32(in[what] + at, value);
    }
    // Black Ops II's times for the moves the pistol has its own for: to and from a sprint and its step, and the first time the gun is drawn.
    constexpr uint32_t kTimes[][2] = { { 0x2B0, 200 }, { 0x2B4, 600 }, { 0x2B8, 200 }, { 0x2A8, 500 }, { 0x2AC, 250 } };
    for (const auto& [at, ms] : kTimes) PPC_STORE_U32(def + at, ms);
    PPC_STORE_U32(record + 0x94, 1900); PPC_STORE_U32(record + 0x98, 1900);
    if (const uint32_t first = At(kMove, "raygun_first_raise")) PPC_STORE_U32(moves + 14 * 4, PPC_LOAD_U32(first)); else LOGW("ray gun: no first draw");
}
#endif
#endif
