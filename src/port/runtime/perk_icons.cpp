// The perks' icons (perk_icons.h).
#include "perk_icons.h"
#include "title.h"

#if defined(MW3_TITLE)
#include "bo2_addon.h"
#include "env.h"
#include "kernel/kernel.h"
#include "log.h"
#include "ray_gun_pack.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace
{
    constexpr uint32_t kMaterial = 5, kMaterialBytes = 0x58, kSize = 128, kBytes = 0x4000, kFirstSort = 4070;
    // What the material has: +00 its name, +48 its picture { .., .., .., the picture }, which has +00 what the graphics chip is told (+20
    // where it lies), +38 { the bytes, width and height, ... }, +48 where it lies, +6C its name.
    constexpr uint32_t kPictureBytes = 0x70;
    constexpr const char* kPattern = "specialty_longersprint";        // one that Survival has, of the same size
    constexpr struct { const char* name; const char* instead; } kIcons[] = {
        { "specialty_ironlungs", "specialty_predator_missile" },
        { "specialty_stopping_power", "specialty_precision_airstrike" },
        { "specialty_blastshield", "weapon_fraggrenade" },
        { "specialty_hardline", "specialty_nuke" },
        { "specialty_finalstand", "hud_destructibledeathicon" },
        { "specialty_coldblooded", "hint_health" },
        { "specialty_juiced", "equipment_body_armor" },
        { "specialty_scavenger", "waypoint_ammo" },
        { "specialty_twoprimaries", "specialty_carepackage" },
    };
    constexpr uint32_t kCount = uint32_t(std::size(kIcons));

    std::vector<uint8_t> g_pictures;
    std::mutex g_lock;
    std::vector<uint32_t> g_places;
    uint8_t g_records[kCount][kMaterialBytes];
    std::atomic<bool> g_made{ false }, g_ready{ false };

    bool Pointer(uint32_t at) { return at >= 0x82000000u && at < 0xD0000000u; }
    int Which(const uint8_t* base, uint32_t type, uint32_t name)
    {
        if (type != kMaterial || !Pointer(name)) return -1;
        for (uint32_t i = 0; i < kCount; i++) if (!std::strcmp(reinterpret_cast<const char*>(base + name), kIcons[i].name)) return int(i);
        return -1;
    }

    bool Make(uint8_t* base, uint32_t pattern)
    {
        const uint32_t table = Pointer(pattern) ? PPC_LOAD_U32(pattern + 0x48) : 0, from = Pointer(table) ? PPC_LOAD_U32(table + 8) : 0;
        if (!Pointer(from) || std::strcmp(reinterpret_cast<const char*>(base + PPC_LOAD_U32(pattern)), kPattern)) return false;
        if ((PPC_LOAD_U32(from + 0x20) & 0xFFF) != 0x54 || PPC_LOAD_U32(from + 0x3C) != kBytes || PPC_LOAD_U16(from + 0x40) != kSize || PPC_LOAD_U16(from + 0x42) != kSize)
        {
            LOGW("perk icons: the pattern is not as expected: %08X %08X %08X", PPC_LOAD_U32(from + 0x20), PPC_LOAD_U32(from + 0x3C), PPC_LOAD_U32(from + 0x40));
            return false;
        }
        static uint32_t pixels = 0, words = 0;
        if (!pixels)
        {
            pixels = kernel::AllocatePhysical(kCount * kBytes, 4096);
            words = kernel::AllocateGuest(kCount * (12 + kPictureBytes + 48), 16);
            if (!pixels || !words) return false;
            std::memcpy(base + pixels, g_pictures.data(), kCount * kBytes);
        }
        if (g_places.empty()) g_places = game_material::Places(base, kCount);
        if (g_places.size() != kCount) return false;
        for (uint32_t i = 0; i < kCount; i++)
        {
            const uint32_t picture = words + i * (12 + kPictureBytes + 48), entry = picture + kPictureBytes, name = entry + 12, at = pixels + i * kBytes;
            std::memcpy(base + picture, base + from, kPictureBytes);
            std::memcpy(base + entry, base + table, 12);
            std::snprintf(reinterpret_cast<char*>(base + name), 48, "%s", kIcons[i].name);
            PPC_STORE_U32(picture + 0x20, at | 0x54);
            PPC_STORE_U32(picture + 0x48, at);
            PPC_STORE_U32(picture + 0x6C, name);
            PPC_STORE_U32(entry + 8, picture);
            std::memcpy(g_records[i], base + pattern, kMaterialBytes);
            const uint32_t put[2][2] = { { 0, name }, { 0x48, entry } };
            for (const auto& [offset, word] : put) { const uint32_t big = __builtin_bswap32(word); std::memcpy(g_records[i] + offset, &big, 4); }
            game_material::Put(base, g_places[i], g_records[i], kFirstSort + i);
        }
        LOGI("perk icons: %u from the multiplayer's", kCount);
        return true;
    }
}

void perk_icons::Prepare(const std::string& game)
{
    g_ready = [&] {
        const char* named = env::Text("MW3_PERK_ICONS");
        const std::string file = named ? named : game + "/perk_icons.bin";
        const auto read = [&] {
            FILE* in = std::fopen(file.c_str(), "rb");
            if (!in) return false;
            std::vector<uint8_t> all(kCount * kBytes + 1);
            const size_t got = std::fread(all.data(), 1, all.size(), in);
            std::fclose(in);
            if (got != kCount * kBytes) return false;
            all.resize(got);
            g_pictures = std::move(all);
            return true;
        };
        if (read()) return true;
        std::vector<std::string> names;
        for (const auto& icon : kIcons) names.push_back(icon.name);
        const char* image = env::Text("MW2_DISC_IMAGE");
        g_pictures = bo2_addon::Icons(image ? std::string(image) : game, names, kSize, kBytes);
        if (g_pictures.size() != kCount * kBytes) { g_pictures.clear(); return false; }
        const std::string part = file + ".part";
        if (FILE* out = std::fopen(part.c_str(), "wb"))
        {
            const bool whole = std::fwrite(g_pictures.data(), 1, g_pictures.size(), out) == g_pictures.size();
            if (std::fclose(out) || !whole || std::rename(part.c_str(), file.c_str())) std::remove(part.c_str());
        }
        return true;
    }();
}

bool perk_icons::Mine(const uint8_t* base, uint32_t type, uint32_t name) { return Which(base, type, name) >= 0; }

uint32_t perk_icons::Material(uint8_t* base, uint32_t type, uint32_t name, const std::function<uint32_t(const char*)>& find)
{
    const int which = Which(base, type, name);
    if (which < 0) return 0;
    const std::lock_guard held(g_lock);
    static bool failed = false;
    if (!g_made && !failed && !(g_made = g_ready && Make(base, find(kPattern)))) { failed = true; LOGW("perk icons: the title's own in their place"); }
    return g_made ? g_places[uint32_t(which)] : find(kIcons[which].instead);
}

void perk_icons::Keep(uint8_t* base)
{
    if (!g_made || game_material::Listed(base, g_places[0], kFirstSort)) return;
    const std::lock_guard held(g_lock);
    for (uint32_t i = 0; i < kCount; i++) game_material::Put(base, g_places[i], g_records[i], kFirstSort + i);
}
#endif
