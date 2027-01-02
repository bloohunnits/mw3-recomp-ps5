// The Ray Gun (ray_gun.h).
#include "ray_gun.h"
#include "ray_gun_pack.h"
#include "env.h"
#include "gpu/texture.h"
#include "log.h"
#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

#if MW2_GSC
#include <ppc_recomp_shared.h>
#include "title.h"
#if defined(MW3_TITLE) && defined(T_DB_FindXAssetHeader)
#include "env.h"
#include "kernel/kernel.h"
#include "log.h"
#include <atomic>
#include <mutex>
#include <utility>
#include <vector>

namespace
{
    constexpr uint32_t kWeapon = 0x1B, kText = 0x19, kTable = 0x26, kPage = 0x18, kRecord = 0x28;     // asset types
    constexpr const char* kFrom = "iw5_mp412_mp";      // the pistol it is made from
    constexpr const char* kGun = "iw5_raygun_mp";
    constexpr const char* kIcon = "weapon_raygun";     // its picture in the shop, and the pistol's
    constexpr const char* kIconFrom = "weapon_mp412";
    constexpr uint32_t kIndex = 44;                     // its number in the shop's table: the first the title leaves free

    // The words handed to the title, in its memory: a name of the game's text, and the text.
    struct Words { const char* text; uint32_t at; };
    Words g_name{ "WEAPON_RAYGUN" }, g_about{ "PERKS_RAYGUN" }, g_price{ "22000" }, g_rank{ "0" }, g_index{ "44" }, g_gun{ kGun }, g_from{ kFrom }, g_icon{ kIcon }, g_iconFrom{ kIconFrom };
    Words g_nameText{ "Ray Gun" }, g_aboutText{ "Semi-automatic. Green bolts that burst on whatever they hit." };
    Words g_button{ "SWF_POPUP_BUTTON_NAME(PISTOL_POPUP,9)" };
    uint32_t g_nameAsset = 0, g_aboutAsset = 0;

    // Once; the title's threads ask at the same time.
    bool Ready(uint8_t* base)
    {
        static const bool made = [base] {
            uint32_t at = kernel::AllocateGuest(512, 16);
            if (!at) return false;
            for (Words* w : { &g_name, &g_about, &g_price, &g_rank, &g_index, &g_gun, &g_from, &g_icon, &g_iconFrom, &g_nameText, &g_aboutText, &g_button })
            {
                const uint32_t size = uint32_t(std::strlen(w->text)) + 1;
                std::memcpy(base + at, w->text, size);
                w->at = at;
                at = (at + size + 3) & ~3u;
            }
            // { the text, its name }
            g_nameAsset = at;
            PPC_STORE_U32(at, g_nameText.at); PPC_STORE_U32(at + 4, g_name.at);
            g_aboutAsset = at + 8;
            PPC_STORE_U32(at + 8, g_aboutText.at); PPC_STORE_U32(at + 12, g_about.at);
            return true;
        }();
        return made;
    }

    // One at a time: the title's threads look things up side by side.
    std::mutex g_lock;

    bool Pointer(uint32_t at) { return at >= 0x82000000u && at < 0xD0000000u; }
    bool Is(const uint8_t* base, uint32_t at, const char* text)
    {
        return Pointer(at) && !std::strncmp(reinterpret_cast<const char*>(base + at), text, std::strlen(text) + 1);
    }

    // The weapon as the shop's guns are laid out: found by laying nine of them side by side. The record: +00 its name, +04 the definition,
    // +08 the name on the screen, +54 the magazine, +5C milliseconds a shot; the definition: +04 the models in the hand and +1E0 those in
    // the world, 16 each, +210 and +224 the ammunition carried, +238 and +69C the bullet's damage near and far, +274, +27C and +280 the
    // reload's times.
    constexpr uint32_t kGunBytes = 0xB8, kDefBytes = 0x7A4, kModelBytes = 0x124, kSurfsBytes = 0x24, kSurfBytes = 0x80;

    // Our models and the ones they were copied from. The game numbers a model by its place in its own list and
    // keeps by that number what must be loaded to show it; ours lie outside the list and go by the original's.
    constexpr uint32_t kCopies = 64;
    std::atomic<uint32_t> g_copy[kCopies][2]{};
    std::atomic<uint32_t> g_copies{ 0 };
    uint32_t Known(uint32_t model, uint32_t from)
    {
        const uint32_t copy = g_copies.load();
        for (uint32_t i = 0; i < copy; i++) if (model && g_copy[i][0] == model) { g_copy[i][1] = from; return model; }
        if (!model || copy >= kCopies) return from;
        g_copy[copy][0] = model;
        g_copy[copy][1] = from;
        g_copies = copy + 1;
        return model;
    }

    bool g_again = false;       // the pack was read again (ray_gun::Again)

    // The gun, made from the pistol; again when a level brings the pistol anew.
    uint32_t Make(uint8_t* base, uint32_t from, const ray_gun::pack::Find& find)
    {
        static uint32_t gun = 0;
        static std::vector<uint8_t> was;
        const uint32_t def = PPC_LOAD_U32(from + 4);
        if (!Is(base, PPC_LOAD_U32(from), kFrom) || !Pointer(def)) return 0;
        std::vector<uint8_t> now(base + from, base + from + kGunBytes);
        now.insert(now.end(), base + def, base + def + kDefBytes);
        const uint32_t held[2] = { PPC_LOAD_U32(def + 4), PPC_LOAD_U32(def + 0x1E0) };
        for (const uint32_t models : held)
            if (const uint32_t model = Pointer(models) ? PPC_LOAD_U32(models) : 0; Pointer(model)) now.insert(now.end(), base + model, base + model + kModelBytes);
        const bool own = ray_gun::pack::Bring(base, from, find);      // each time: a level can bring new ones of what it borrows
        const bool again = std::exchange(g_again, false) && gun;      // the gun there is, made over where it lies
        if (gun && now == was && !again) return gun;
        if (!own) return 0;
        const uint32_t at = again ? gun : kernel::AllocateGuest(kGunBytes + 8 + kDefBytes + 4 + 2 * 64, 16);
        if (!at) return 0;
        const uint32_t mine = at + kGunBytes + 8, models = mine + kDefBytes + 4;
        std::memcpy(base + at, base + from, kGunBytes);
        std::memcpy(base + mine, base + def, kDefBytes);
        for (uint32_t i = 0; i < 2; i++)
        {
            if (!Pointer(held[i])) continue;
            std::memcpy(base + models + i * 64, base + held[i], 64);
            if (const uint32_t model = PPC_LOAD_U32(held[i]); Pointer(model)) 
                PPC_STORE_U32(models + i * 64, Known(i ? ray_gun::pack::World(base, model) : ray_gun::pack::Hand(base, model), model));
            PPC_STORE_U32(mine + (i ? 0x1E0 : 4), models + i * 64);
        }
        PPC_STORE_U32(at, g_gun.at);
        PPC_STORE_U32(at + 0x04, mine);
        PPC_STORE_U32(at + 0x08, g_name.at);
        PPC_STORE_U32(at + 0x54, 20);
        PPC_STORE_U32(at + 0x5C, 330);
        PPC_STORE_U32(mine + 0x210, 160);
        PPC_STORE_U32(mine + 0x224, 160);
        PPC_STORE_U32(mine + 0x238, 1);      // the bolt does the harm (kSource); the bullet only marks the hit
        PPC_STORE_U32(mine + 0x69C, 1);
        PPC_STORE_U32(mine + 0x274, 3000);
        PPC_STORE_U32(mine + 0x27C, 3000);
        PPC_STORE_U32(mine + 0x280, 2400);
        ray_gun::pack::Weapon(base, at, mine);
        PPC_STORE_U32(mine + 0x238, 0);      // the bolt itself hurts nobody, a friend least of all: kSource does, and knows who is who
        PPC_STORE_U32(mine + 0x69C, 0);
        gun = at;
        was = std::move(now);
        LOGI("ray gun: made");
        return gun;
    }

    // The shop's table, with a row more: { text, its hash } a cell. The row is the pistol's with what differs.
    void Price(uint8_t* base, uint32_t table)
    {
        const uint32_t columns = PPC_LOAD_U32(table + 4), rows = PPC_LOAD_U32(table + 8), cells = PPC_LOAD_U32(table + 12);
        static uint32_t mine = 0, room = 0;
        if (cells == mine || columns < 8 || columns > 64 || rows > 512 || !Pointer(cells)) return;
        const uint32_t row = columns * 8;
        for (uint32_t i = 0; i < rows; i++) if (Is(base, PPC_LOAD_U32(cells + i * row + 8), kGun)) return;     // in a copy of ours (shop_more.cpp)
        for (uint32_t i = 0; i < rows; i++)
        {
            const uint32_t at = cells + i * row;
            if (!Is(base, PPC_LOAD_U32(at + 8), kFrom)) continue;
            if (room < (rows + 1) * row) { mine = kernel::AllocateGuest((rows + 1) * row, 16); room = mine ? (rows + 1) * row : 0; }
            if (!mine) return;
            const uint32_t last = mine + rows * row;
            std::memcpy(base + mine, base + cells, rows * row);
            std::memcpy(base + last, base + at, row);
            const auto put = [&](uint32_t column, const Words& word) {
                uint32_t hash = 0;
                for (const char* c = word.text; *c; c++) hash = hash * 31 + uint32_t(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
                PPC_STORE_U32(last + column * 8, word.at);
                PPC_STORE_U32(last + column * 8 + 4, hash);
            };
            put(0, g_index); put(1, g_gun); put(3, g_price); put(4, g_name); put(5, g_about); put(6, g_icon); put(7, g_rank);
            PPC_STORE_U32(table + 12, mine);
            PPC_STORE_U32(table + 8, rows + 1);
            return;
        }
    }

    // The gun's picture: the pistol's material with a picture of our own, drawn from the pack. A material: +00 its name, +48 { .., .., the
    // picture }; a picture: +1C what the graphics chip is told (six words: +20 where it lies and its format, +24 its size), +3C the bytes,
    // +40 width and height, +48 where it lies, +6C its name.
    constexpr uint32_t kPictureType = 5, kMaterialBytes = 0x58, kPictureBytes = 0x70, kIconSort = 4080;
    uint32_t g_iconPlace = 0;
    uint8_t g_iconRecord[kMaterialBytes];

    // Blocks of 4 by 4: eight steps of how solid, and four of the colour between its darkest and its lightest.
    void Block(const uint8_t* rgba, uint32_t stride, uint8_t* out)
    {
        uint8_t px[16][4];
        for (int i = 0; i < 16; i++) std::memcpy(px[i], rgba + (i / 4) * stride + (i % 4) * 4, 4);
        int a0 = 0, a1 = 255;
        float lo[3] = { 255, 255, 255 }, hi[3] = { 0, 0, 0 };
        bool any = false;
        for (const auto& p : px)
        {
            a0 = std::max<int>(a0, p[3]); a1 = std::min<int>(a1, p[3]);
            if (!p[3]) continue;
            any = true;
            for (int k = 0; k < 3; k++) { lo[k] = std::min<float>(lo[k], p[k]); hi[k] = std::max<float>(hi[k], p[k]); }
        }
        if (!any) for (int k = 0; k < 3; k++) lo[k] = hi[k] = 0;
        uint64_t alpha = 0;
        for (int i = 0; i < 16 && a0 > a1; i++)
        {
            const int step = ((a0 - px[i][3]) * 7 + (a0 - a1) / 2) / (a0 - a1);        // 0 at a0, 7 at a1
            alpha |= uint64_t(step == 0 ? 0 : step == 7 ? 1 : step + 1) << (i * 3);
        }
        out[0] = uint8_t(a0); out[1] = uint8_t(a1);
        for (int i = 0; i < 6; i++) out[2 + i] = uint8_t(alpha >> (i * 8));
        const auto pack = [](const float* c) { return uint16_t(int(c[0] * 31 / 255 + .5f) << 11 | int(c[1] * 63 / 255 + .5f) << 5 | int(c[2] * 31 / 255 + .5f)); };
        uint16_t c0 = pack(hi), c1 = pack(lo);
        uint32_t bits = 0;
        if (c0 != c1)
        {
            float way[3], length = 0;
            for (int k = 0; k < 3; k++) { way[k] = hi[k] - lo[k]; length += way[k] * way[k]; }
            for (int i = 0; i < 16; i++)
            {
                float t = 0;
                for (int k = 0; k < 3; k++) t += (float(px[i][k]) - lo[k]) * way[k];
                static constexpr uint32_t kStep[] = { 1, 3, 2, 0 };
                bits |= (px[i][3] ? kStep[std::clamp(int(t / length * 3 + .5f), 0, 3)] : 1u) << (i * 2);
            }
        }
        std::memcpy(out + 8, &c0, 2); std::memcpy(out + 10, &c1, 2); std::memcpy(out + 12, &bits, 4);
    }

    uint32_t Icon(uint8_t* base, uint32_t pattern)
    {
        constexpr uint32_t kWide = ray_gun::pack::kSideWide, kHigh = ray_gun::pack::kSideHigh, kPitch = 384, kBytes = kPitch * 256;      // both up to 32 blocks
        const uint32_t table = Pointer(pattern) ? PPC_LOAD_U32(pattern + 0x48) : 0, from = Pointer(table) ? PPC_LOAD_U32(table + 8) : 0;
        if (!Pointer(from)) return 0;
        LOGI("ray gun: the pistol's picture: %08X %08X %08X %08X %08X %08X, %u bytes, %ux%u", PPC_LOAD_U32(from + 0x1C), PPC_LOAD_U32(from + 0x20), PPC_LOAD_U32(from + 0x24), PPC_LOAD_U32(from + 0x28),
             PPC_LOAD_U32(from + 0x2C), PPC_LOAD_U32(from + 0x30), PPC_LOAD_U32(from + 0x3C), PPC_LOAD_U16(from + 0x40), PPC_LOAD_U16(from + 0x42));
        static uint32_t picture = 0;
        if (!picture)
        {
            const std::vector<uint8_t>& drawn = ray_gun::pack::Side();
            const uint32_t pixels = drawn.empty() ? 0 : kernel::AllocatePhysical(kBytes, 4096);
            if (!pixels || !(picture = kernel::AllocateGuest(kPictureBytes + 16, 16))) return 0;
            for (uint32_t y = 0; y < kHigh / 4; y++)
                for (uint32_t x = 0; x < kWide / 4; x++)
                {
                    uint8_t block[16];
                    Block(&drawn[(size_t(y) * 4 * kWide + x * 4) * 4], kWide * 4, block);
                    for (uint32_t i = 0; i < 16; i++) base[pixels + (y * kPitch / 4 + x) * 16 + (i ^ 1)] = block[i];      // each two bytes the other way round
                }
            std::memcpy(base + picture, base + from, kPictureBytes);
            PPC_STORE_U32(picture + 0x1C, (PPC_LOAD_U32(from + 0x1C) & 0x003FFFFFu) | (kPitch / 32) << 22);      // in lines, not in tiles
            PPC_STORE_U32(picture + 0x20, pixels | 0x54);
            PPC_STORE_U32(picture + 0x24, (kHigh - 1) << 13 | (kWide - 1));
            PPC_STORE_U32(picture + 0x2C, PPC_LOAD_U32(from + 0x2C) & ~0x3FFu);                                 // no smaller ones
            PPC_STORE_U32(picture + 0x30, PPC_LOAD_U32(from + 0x30) & 0xFFFu);
            PPC_STORE_U32(picture + 0x3C, kBytes);
            PPC_STORE_U16(picture + 0x40, kWide);
            PPC_STORE_U16(picture + 0x42, kHigh);
            PPC_STORE_U32(picture + 0x48, pixels);
            PPC_STORE_U32(picture + 0x6C, g_icon.at);
            std::memcpy(base + picture + kPictureBytes, base + table, 12);
            PPC_STORE_U32(picture + kPictureBytes + 8, picture);
        }
        if (!g_iconPlace)
        {
            const auto places = game_material::Places(base, 1);
            if (places.size() != 1) return 0;
            g_iconPlace = places[0];
        }
        std::memcpy(g_iconRecord, base + pattern, kMaterialBytes);
        for (const auto& [offset, word] : { std::pair(0u, g_icon.at), std::pair(0x48u, picture + kPictureBytes) }) { const uint32_t big = __builtin_bswap32(word); std::memcpy(g_iconRecord + offset, &big, 4); }
        game_material::Put(base, g_iconPlace, g_iconRecord, kIconSort);
        return g_iconPlace;
    }

    // What a player owns is kept by the gun's name, in a list the title leaves room at the end of: { names, room, list }, and in the list
    // { name, its place }, by name. The gun takes the next place; the others keep theirs, so a save is read as before.
    void Record(uint8_t* base, uint32_t set)
    {
        const uint32_t def = PPC_LOAD_U32(set + 8);
        if (!Pointer(def)) return;
        const uint32_t lists = PPC_LOAD_U32(def + 8), first = PPC_LOAD_U32(def + 12);
        if (!Pointer(first) || lists > 256) return;
        for (uint32_t i = 0; i < lists; i++)
        {
            const uint32_t at = first + i * 12, count = PPC_LOAD_U32(at), room = PPC_LOAD_U32(at + 4), list = PPC_LOAD_U32(at + 8);
            if (count >= room || count > 1024 || !Pointer(list)) continue;
            uint32_t next = 0, place = 0;
            bool pistol = false, had = false;
            for (uint32_t k = 0; k < count; k++)
            {
                const uint32_t name = PPC_LOAD_U32(list + k * 8);
                if (!Pointer(name)) return;
                const char* text = reinterpret_cast<const char*>(base + name);
                pistol |= !std::strcmp(text, kFrom);
                had |= !std::strcmp(text, kGun);
                if (std::strcmp(text, kGun) < 0) place = k + 1;
                next = std::max<uint32_t>(next, PPC_LOAD_U16(list + k * 8 + 4) + 1u);
            }
            if (!pistol || had || next >= room) continue;
            const uint32_t mine = kernel::AllocateGuest((count + 1) * 8, 16);
            if (!mine) return;
            std::memcpy(base + mine, base + list, place * 8);
            std::memcpy(base + mine + (place + 1) * 8, base + list + place * 8, (count - place) * 8);
            PPC_STORE_U32(mine + place * 8, g_gun.at);
            PPC_STORE_U32(mine + place * 8 + 4, next << 16);
            PPC_STORE_U32(at + 8, mine);
            PPC_STORE_U32(at, count + 1);
        }
    }

    // The shop's page of handguns, with a row more. A page: +B4 how many items, +B8 the items. A row is twelve items, all that is theirs
    // alone in one piece of memory, the last two rows alike to the word but for the row's number, the gun's number in the table, the
    // button's name and the formulas kept elsewhere { how many terms, the terms from +50, ... }, which differ by the same numbers. So the
    // new row is the last one moved, with each of those a step further; anything else that differs, and the page is left alone.
    struct Row
    {
        uint8_t* base;
        uint32_t at, end;                                  // room for what is made
        std::vector<std::pair<uint32_t, uint32_t>> made{};  // a formula, and its copy

        static bool Step(uint32_t was, uint32_t& now)
        {
            if (now != was + 1) return false;
            if (now == 6) now = kIndex; else if (now == 8 || now == 9) now++; else return false;
            return true;
        }

        bool Formula(uint32_t was, uint32_t& now)
        {
            for (const auto& [from, to] : made) if (from == now) { now = to; return true; }
            const uint32_t terms = PPC_LOAD_U32(now), bytes = 0x50 + terms * 12;
            if (terms != PPC_LOAD_U32(was) || !terms || terms > 256 || PPC_LOAD_U32(now + 4) != now + 0x50 || PPC_LOAD_U32(was + 4) != was + 0x50 ||
                at + bytes > end) return false;
            std::memcpy(base + at, base + now, bytes);
            PPC_STORE_U32(at + 4, at + 0x50);
            for (uint32_t i = 0x50; i < bytes; i += 4)
            {
                const uint32_t before = PPC_LOAD_U32(was + i);
                uint32_t word = PPC_LOAD_U32(now + i);
                if (before == word) continue;
                if (!Step(before, word)) return false;
                PPC_STORE_U32(at + i, word);
            }
            made.emplace_back(now, at);
            now = at;
            at += bytes;
            return true;
        }
    };

    void Page(uint8_t* base, uint32_t page)
    {
        constexpr uint32_t kItems = 12, kNamed = 9, kRoom = 0x10000;
        const uint32_t count = PPC_LOAD_U32(page + 0xB4), items = PPC_LOAD_U32(page + 0xB8);
        if (count < 2 * kItems + 1 || count > 512 || !Pointer(items)) return;
        const auto item = [&](uint32_t i) { return PPC_LOAD_U32(items + i * 4); };
        const uint32_t last = item(count - kItems), before = item(count - 2 * kItems), bytes = last - before, named = item(count - kItems + kNamed);
        if (!Pointer(last) || !Pointer(before) || !Pointer(named) || !Is(base, PPC_LOAD_U32(named), "PISTOL_POPUP_8")) return;
        if (bytes > 0x8000 || (bytes & 3)) return;
        static uint32_t room = 0;
        if (!room) room = kernel::AllocateGuest(kRoom, 16);
        if (!room) return;
        const uint32_t list = room, to = (list + (count + kItems) * 4 + 15) & ~15u, moved = to - last;
        Row row{ base, (to + bytes + 15) & ~15u, room + kRoom };
        std::memcpy(base + to, base + last, bytes);
        const uint32_t name = PPC_LOAD_U32(named), digit = (name + 13) & ~3u;
        for (uint32_t i = 0; i < bytes; i += 4)
        {
            const uint32_t was = PPC_LOAD_U32(before + i);
            uint32_t now = PPC_LOAD_U32(last + i);
            if (now - last < bytes && now - last == was - before) { PPC_STORE_U32(to + i, now + moved); continue; }
            if (now == was || last + i == digit) continue;
            bool good;
            if (now < 0x1000) good = Row::Step(was, now);
            else if (!Pointer(now) || !Pointer(was)) good = false;
            else if (Is(base, now, "SWF_POPUP_BUTTON_NAME(PISTOL_POPUP,8)")) { now = g_button.at; good = true; }
            else good = row.Formula(was, now);
            if (!good) { LOGW("ray gun: the shop's page is not as expected at %X (%08X, %08X)", i, was, now); return; }
            PPC_STORE_U32(to + i, now);
        }
        PPC_STORE_U8(name + 13 + moved, '9');
        std::memcpy(base + list, base + items, count * 4);
        for (uint32_t i = 0; i < kItems; i++) PPC_STORE_U32(list + (count + i) * 4, item(count - kItems + i) + moved);
        PPC_STORE_U32(page + 0xB8, list);
        PPC_STORE_U32(page + 0xB4, count + kItems);
        LOGI("ray gun: in the shop, a row of its own under the handguns");
    }

    // The title flies the bolt and shows it; the script only hurts who is near where it lands. As strong here as in Black Ops 2: there a hit does 1000 and the blast 1500
    // down to 300, against the 120 a bullet of its submachine gun; the MP5's here are 42, so all of it is 42/120 of that. Little to the
    // one who fires. The names are the reload's sounds', which the title numbers by their standing here (ray_gun_pack.cpp).
    constexpr const char* kSource = R"(
main()
{
    if ( !issubstr( getdvar( "mapname" ), "so_survival" ) )
        return;

    level.raygun_sounds = [];
    level.raygun_sounds[0] = "raygun_open";
    level.raygun_sounds[1] = "raygun_battery_out";
    level.raygun_sounds[2] = "raygun_battery_in";
    level.raygun_sounds[3] = "raygun_close";
    precacheitem( "iw5_raygun_mp" );
}

init()
{
    if ( !isdefined( level.raygun_sounds ) )
        return;

    level thread players();
}

players()
{
    for (;;)
    {
        if ( isdefined( level.players ) )
        {
            foreach ( player in level.players )
            {
                if ( isdefined( player.raygun ) )
                    continue;

                player.raygun = 1;
                player thread shots();
            }
        }

        wait 1;
    }
}

shots()
{
    self endon( "disconnect" );

    for (;;)
    {
        self waittill( "missile_fire", bolt, gun );

        if ( isdefined( bolt ) && isdefined( gun ) && gun == "iw5_raygun_mp" )
            self thread follow( bolt );
    }
}

follow( bolt )
{
    at = bolt.origin;
    way = anglestoforward( bolt.angles );

    while ( isdefined( bolt ) )
    {
        at = bolt.origin;
        way = anglestoforward( bolt.angles );
        wait 0.05;
    }

    hit = bullettrace( at - way * 10, at + way * 200, 1, self );
    self blast( hit["position"], hit["entity"] );
}

blast( at, struck )
{
    if ( isdefined( struck ) && !isplayer( struck ) )
        self hurt( struck, 350, at );

    around = getaispeciesarray( "axis", "all" );
    vehicles = getentarray( "script_vehicle", "code_classname" );

    foreach ( car in vehicles )
        around[around.size] = car;

    foreach ( one in around )
    {
        if ( !isdefined( one ) )
            continue;

        far = distance( at, one.origin + ( 0, 0, 36 ) );

        if ( far < 128 )
            self hurt( one, int( 525 - 420 * far / 128 ), at );
    }

    far = distance( at, self.origin + ( 0, 0, 36 ) );

    if ( far < 96 && !self hasperk( "specialty_specialgrenade", 1 ) )
        self dodamage( int( 45 - 30 * far / 96 ), at );
}

hurt( one, much, at )
{
    if ( !isdefined( one ) || !isdefined( one.health ) || one.health <= 0 )
        return;

    if ( isdefined( one.team ) && one.team == "allies" )
        return;

    if ( isdefined( one.script_team ) && one.script_team == "allies" )
        return;

    one dodamage( much, at, self, self );
}
)";
}

bool ray_gun::On()
{
    static const bool on = env::Flag("MW2_RAY_GUN") && pack::Have();
    return on;
}

// The pack's moves and sounds, which the title asks for by name.
static bool Ours(const uint8_t* base, uint32_t type, uint32_t name) { return (type == 2 || type == 9 || type == 0x1D) && !std::strncmp(reinterpret_cast<const char*>(base + name), "raygun_", 7); }

std::string_view ray_gun::Script() { return On() ? std::string_view(kSource) : std::string_view(); }

uint32_t ray_gun::Text(uint8_t* base, uint32_t type, uint32_t name)
{
    if (!name || !On()) return 0;
    if (type == 4 && Is(base, name, pack::kBolt)) return pack::Bolt(base);
    if (Ours(base, type, name)) return pack::At(type, reinterpret_cast<const char*>(base + name));
    if (type != kText) return 0;
    const char* asked = reinterpret_cast<const char*>(base + name);
    if (!std::strcmp(asked, g_name.text)) { Ready(base); return g_nameAsset; }
    if (!std::strcmp(asked, g_about.text)) { Ready(base); return g_aboutAsset; }
    return 0;
}

uint32_t ray_gun::Pistol(uint8_t* base, uint32_t type, uint32_t name)
{
    return type == kWeapon && name && On() && Is(base, name, kGun) && Ready(base) ? g_from.at : 0;
}

uint32_t ray_gun::Gun(uint8_t* base, uint32_t pistol, const std::function<uint32_t(uint32_t, uint32_t)>& find)
{
    const std::lock_guard hold(g_lock);
    return pistol ? Make(base, pistol, find) : 0;
}

bool ray_gun::Pictured(const uint8_t* base, uint32_t type, uint32_t name) { return type == kPictureType && name && On() && Is(base, name, kIcon); }

// The gun's picture; the pistol's, should ours not do. Anew with each level, as the pistol's material is.
uint32_t ray_gun::Material(uint8_t* base, const std::function<uint32_t(uint32_t, uint32_t)>& find)
{
    if (!Ready(base)) return 0;
    const std::lock_guard hold(g_lock);
    if (g_iconPlace && game_material::Listed(base, g_iconPlace, kIconSort)) return g_iconPlace;
    const uint32_t pattern = find(kPictureType, g_iconFrom.at);
    const uint32_t made = Icon(base, pattern);
    if (!made) LOGW("ray gun: no picture of its own in the shop");
    return made ? made : pattern;
}

bool ray_gun::Mine(uint8_t* base, uint32_t type, uint32_t name) { return name && On() && (Pictured(base, type, name) || (type == kWeapon && Is(base, name, kGun)) || ((type == 4 ? Is(base, name, pack::kBolt) : Ours(base, type, name)) && Text(base, type, name))); }

void ray_gun::Found(uint8_t* base, uint32_t type, uint32_t name, uint32_t asset)
{
    if ((type != kTable && type != kPage && type != kRecord) || !name || !asset || !On()) return;
    const char* asked = reinterpret_cast<const char*>(base + name);
    if (std::strcmp(asked, type == kTable ? "sp/survival_armories.csv" : type == kPage ? "survival_armory_weapon_pistol" : "sp/playerdata.def")) return;
    if (!Ready(base)) return;
    const std::lock_guard hold(g_lock);
    if (type == kTable) Price(base, asset); else if (type == kPage) Page(base, asset); else Record(base, asset);
}

bool ray_gun::Drawn(uint32_t indices) { return pack::Faces(indices); }

// A gun being worked on: its pack read again while the game runs (console.cpp's "live pack", tools: live.py). The title asks for the weapon
// by its name as it always does, and Make finds it is to be made over.
bool ray_gun::Again(PPCContext& ctx, uint8_t* base)
{
    if (!On() || !g_gun.at || !pack::Again()) return false;
    g_again = true;
    const PPCContext saved = ctx;
    ctx.r1.u64 = (ctx.r1.u32 - 0x200) & ~0xFull;
    ctx.r3.u64 = kWeapon; ctx.r4.u64 = g_gun.at; ctx.r5.u64 = 0;
    GUEST_FUNC(T_DB_FindXAssetHeader)(ctx, base);
    ctx = saved;
    return !g_again;
}

// Without this the hand stays empty for the four seconds the game waits for a model it never asked for.
GUEST_HOOK(T_DB_XModelIndex)
{
    for (uint32_t i = g_copies.load(std::memory_order_acquire); i-- > 0;)
        if (g_copy[i][0] == ctx.r3.u32) { ctx.r3.u64 = g_copy[i][1]; break; }
    GUEST_ORIG(T_DB_XModelIndex)(ctx, base);
}
#define RAY_GUN 1
#endif
#endif
#ifndef RAY_GUN
bool ray_gun::On() { return false; }
bool ray_gun::Again(PPCContext&, uint8_t*) { return false; }
bool ray_gun::Drawn(uint32_t) { return false; }
#endif

std::shared_ptr<const gpu::TextureData> ray_gun::Picture(const gpu::TextureData& data, const gpu::TextureFetch& fetch, uint64_t& skin)
{
    if (!(fetch.d[5] & kMark) || !data.ok || data.layers != 1 || data.volume || !pack::Have()) return nullptr;
    // The pistol's draws have one square picture of each of these, at whatever size the game has streamed in, and no other.
    const uint32_t format = fetch.Format(), which = format == 18 ? 0 : format == 49 ? 1 : format == 20 ? 2 : 3;
    if (which > 2 || data.width != data.height || data.width < 16) return nullptr;
    skin = 0x5261794775E0ull + which;
    return pack::Picture(which);
}
