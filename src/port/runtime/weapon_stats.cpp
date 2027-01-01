// The guns' own numbers (weapon_stats.h).
#include "weapon_stats.h"
#include "title.h"

#if defined(MW3_TITLE)
#include "env.h"
#include "kernel/kernel.h"
#include "log.h"
#include "ray_gun.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>

namespace
{
    constexpr uint32_t kWeapon = 0x1B, kText = 0x19, kTable = 0x26;
    constexpr char kOurs[] = "PORT_STATS_";
    std::atomic<bool> g_on{ true };
    std::mutex g_lock;
    std::vector<std::pair<std::string, std::string>> g_lines;
    struct Entry { uint32_t name = 0, asset = 0, text = 0, was = 0; };        // was: the description's own name
    std::map<std::string, Entry> g_texts;                                      // by the gun

    bool Pointer(uint32_t at) { return at >= 0x82000000u && at < 0xD0000000u; }
    std::string At(const uint8_t* base, uint32_t at) { return Pointer(at) ? std::string(reinterpret_cast<const char*>(base + at), strnlen(reinterpret_cast<const char*>(base + at), 255)) : std::string(); }
    uint32_t Keep(uint8_t* base, const std::string& text)
    {
        const uint32_t at = kernel::AllocateGuest(uint32_t(text.size()) + 1, 4);
        if (at) std::memcpy(base + at, text.c_str(), text.size() + 1);
        return at;
    }

    // The record: +08 its name on the screen, +54 the magazine, +5C milliseconds a shot; the definition: see ray_gun.cpp, and the ranges in
    // inches, +6A4 to which a bullet does all it can and +6A8 from which the least.
    struct Numbers { int most = 0, least = 0, magazine = 0, rate = 0, reload = 0, empty = 0, full = 0, far = 0, pellets = 1; bool single = false, shells = false, good = false; };
    Numbers Read(const uint8_t* base, uint32_t gun)
    {
        Numbers n;
        const uint32_t def = Pointer(gun) ? PPC_LOAD_U32(gun + 4) : 0;
        if (!Pointer(def)) return n;
        const auto real = [&](uint32_t at) { const float v = std::bit_cast<float>(uint32_t(PPC_LOAD_U32(at))); return v > 0 && v < 1e6f ? v : 0.0f; };
        n.most = int(PPC_LOAD_U32(def + 0x238)); n.least = int(PPC_LOAD_U32(def + 0x69C));
        n.magazine = int(PPC_LOAD_U32(gun + 0x54));
        // +3C of the definition: 0 automatic, 1 a shot a press; +228 the pellets; +258 the time to work the bolt or the pump, 100 or less for
        // a gun with none; +284 is set where shells go in one by one, and +274 is then for each.
        const int bolt = int(PPC_LOAD_U32(def + 0x258)), wait = int(PPC_LOAD_U32(gun + 0x5C)) + (bolt > 100 && bolt < 5000 ? bolt : 0);
        n.single = PPC_LOAD_U32(def + 0x3C) == 1;
        n.pellets = std::clamp(int(PPC_LOAD_U32(def + 0x228)), 1, 32);
        n.shells = PPC_LOAD_U32(def + 0x284) != 0;
        n.rate = wait > 0 ? (60000 + wait / 2) / wait : 0;
        n.reload = int(PPC_LOAD_U32(def + 0x274)); n.empty = int(PPC_LOAD_U32(def + 0x27C));
        n.full = int(real(def + 0x6A4) * 0.0254f + 0.5f); n.far = int(real(def + 0x6A8) * 0.0254f + 0.5f);
        if (At(base, PPC_LOAD_U32(gun)) == "iw5_raygun_mp") { n.most = 875; n.least = 105; n.full = n.far = 0; }    // what its blast does (ray_gun.cpp)
        n.good = n.most > 0 && n.most < 10000 && n.rate > 0 && n.magazine > 0 && n.magazine < 1000;
        return n;
    }
    std::string Say(const char* format, auto... v) { char out[160]; std::snprintf(out, sizeof out, format, v...); return out; }
    std::string Damage(const Numbers& n)
    {
        const std::string one = n.least > 0 && n.least != n.most ? Say("%d - %d", std::max(n.most, n.least), std::min(n.most, n.least)) : Say("%d", n.most);
        return n.pellets > 1 ? Say("%d x ", n.pellets) + one : one;
    }
}

void weapon_stats::Show(bool on) { g_on = on; }

bool weapon_stats::Mine(const uint8_t* base, uint32_t type, uint32_t name)
{
    return type == kText && Pointer(name) && !std::strncmp(reinterpret_cast<const char*>(base + name), kOurs, sizeof kOurs - 1);
}

uint32_t weapon_stats::Text(uint8_t* base, uint32_t name, const Find& find)
{
    const std::string gun = At(base, name).substr(sizeof kOurs - 1);
    Entry entry;
    { std::lock_guard held(g_lock); const auto it = g_texts.find(gun); if (it == g_texts.end()) return 0; entry = it->second; }
    const uint32_t was = find(kText, entry.was), about = Pointer(was) ? PPC_LOAD_U32(was) : 0;
    if (!Pointer(about) || !entry.asset) return was;
    std::string text = At(base, about);
    if (const uint32_t at = g_on ? Keep(base, gun) : 0)
    {
        const uint32_t record = find(kWeapon, at);
        static const char* const folder = env::Text("MW2_STATS_DUMP");      // the records as they are, for finding a number in them
        if (folder && Pointer(record))
            if (FILE* out = std::fopen((std::string(folder) + "/" + gun).c_str(), "wb")) { std::fwrite(base + record, 1, 0xB8, out); std::fwrite(base + PPC_LOAD_U32(record + 4), 1, 0x7A4, out); std::fclose(out); }
        if (const Numbers n = Read(base, record); n.good)
        {
            // Three lines of some 34 letters are all the page has beside the gun's picture.
            const std::string hit = "Damage " + Damage(n) + Say(n.single ? ", up to %d rpm" : ", %d rpm", n.rate);
            if (text.size() <= 36) text += "\n" + hit + Say(n.shells ? "\nMag %d, %.1f s a shell" : "\nMag %d, reload %.1f s", n.magazine, n.reload / 1000.0) + (n.full ? Say(", range %d m", n.full) : "");
            else text = hit + Say(n.shells ? "\nMagazine %d, %.1f s a shell" : "\nMagazine %d, reload %.1f s", n.magazine, n.reload / 1000.0) + (n.full ? Say("\nRange %d m, weakest at %d m", n.full, std::max(n.far, n.full)) : "");
        }
    }
    std::lock_guard held(g_lock);
    Entry& kept = g_texts[gun];
    if (!kept.text || At(base, kept.text) != text) kept.text = Keep(base, text);
    if (!kept.text) return was;
    PPC_STORE_U32(kept.asset, kept.text);
    PPC_STORE_U32(kept.asset + 4, kept.name);
    return kept.asset;
}

// The shop's table: { text, its hash } a cell; the gun in column 1, what it is in 2, its description's name in 5.
void weapon_stats::Found(uint8_t* base, uint32_t type, uint32_t name, uint32_t asset)
{
    if (type != kTable || !name || !asset || At(base, name) != "sp/survival_armories.csv") return;
    const uint32_t columns = PPC_LOAD_U32(asset + 4), rows = PPC_LOAD_U32(asset + 8), cells = PPC_LOAD_U32(asset + 12);
    if (columns < 8 || columns > 64 || rows > 512 || !Pointer(cells)) return;
    std::lock_guard held(g_lock);
    for (uint32_t i = 0; i < rows; i++)
    {
        const uint32_t row = cells + i * columns * 8, about = PPC_LOAD_U32(row + 40);
        if (At(base, PPC_LOAD_U32(row + 16)) != "weapon" || !Pointer(about) || !std::strncmp(reinterpret_cast<const char*>(base + about), kOurs, sizeof kOurs - 1)) continue;
        const std::string gun = At(base, PPC_LOAD_U32(row + 8)), key = kOurs + gun;
        if (gun.empty()) continue;
        Entry& entry = g_texts[gun];
        if (!entry.name) { entry.name = Keep(base, key); entry.asset = kernel::AllocateGuest(8, 4); }
        if (!entry.name || !entry.asset) continue;
        if (At(base, entry.was) != At(base, about)) entry.was = Keep(base, At(base, about));     // its own, as a level's memory goes
        uint32_t hash = 0;
        for (const char c : key) hash = hash * 31 + uint32_t(c >= 'A' && c <= 'Z' ? c + 32 : c);
        PPC_STORE_U32(row + 40, entry.name);
        PPC_STORE_U32(row + 44, hash);
    }
}

void weapon_stats::Frame(PPCContext& ctx, uint8_t* base, bool menu, int player)
{
    static uint32_t frames = 0;
    if (!menu) { frames = 0; return; }
    if (frames++ % 30) return;
    // The script's word of what the players carry, among the title's variables: { its name, .., its text }, side by side.
    const std::string wanted = "port_guns" + std::to_string(player);
    std::string guns;
    for (uint32_t i = 0; i < 4096; i++)
    {
        const uint32_t at = T_DATA_Dvars + i * 0x44, name = PPC_LOAD_U32(at);
        if (!Pointer(name) || std::strcmp(reinterpret_cast<const char*>(base + name), wanted.c_str())) continue;
        guns = At(base, PPC_LOAD_U32(at + 8));
        break;
    }
    static uint32_t ask = 0;
    if (!ask && !(ask = kernel::AllocateGuest(256, 4))) return;
    const auto find = [&](uint32_t type, const std::string& name) {
        std::memcpy(base + ask, name.c_str(), std::min<size_t>(name.size() + 1, 255));
        PPCContext own = ctx;
        own.r1.u64 = (ctx.r1.u32 - 0x200) & ~0xFull;
        own.r3.u64 = type; own.r4.u64 = ask; own.r5.u64 = 0;
        GUEST_FUNC(T_DB_FindXAssetHeader)(own, base);
        return own.r3.u32;
    };
    std::vector<std::pair<std::string, std::string>> lines;
    for (size_t from = 0; from < guns.size();)
    {
        const size_t space = std::min(guns.find(' ', from), guns.size());
        std::string gun = guns.substr(from, space - from);
        from = space + 1;
        if (const size_t end = gun.find("_mp"); gun.rfind("iw5_", 0) || end == std::string::npos) continue;
        else gun.resize(end + 3);                                              // without what is fitted to it
        const uint32_t record = find(kWeapon, gun);
        const Numbers n = Read(base, record);
        if (!n.good || lines.size() >= 18) continue;
        const uint32_t called = find(kText, At(base, PPC_LOAD_U32(record + 8)));
        lines.emplace_back(Pointer(called) ? At(base, PPC_LOAD_U32(called)) : gun, "");
        lines.emplace_back("Damage", Damage(n) + (n.full ? n.pellets > 1 ? " (pellets, near - far)" : " (near - far)" : " (blast)"));
        lines.emplace_back("Fire rate", Say(n.single ? "up to %d rounds a minute" : "%d rounds a minute", n.rate));
        lines.emplace_back("Magazine", Say("%d", n.magazine));
        if (n.full) lines.emplace_back("Full damage to", Say("%d m, weakest from %d m", n.full, std::max(n.far, n.full)));
        lines.emplace_back("Reload", n.shells ? Say("%.1f s a shell", n.reload / 1000.0) : n.empty > n.reload ? Say("%.1f s, %.1f s when empty", n.reload / 1000.0, n.empty / 1000.0) : Say("%.1f s", n.reload / 1000.0));
    }
    std::lock_guard held(g_lock);
    g_lines = std::move(lines);
}

std::vector<std::pair<std::string, std::string>> weapon_stats::Lines() { std::lock_guard held(g_lock); return g_lines; }
#else
void weapon_stats::Show(bool) {}
bool weapon_stats::Mine(const uint8_t*, uint32_t, uint32_t) { return false; }
uint32_t weapon_stats::Text(uint8_t*, uint32_t, const Find&) { return 0; }
void weapon_stats::Found(uint8_t*, uint32_t, uint32_t, uint32_t) {}
void weapon_stats::Frame(PPCContext&, uint8_t*, bool, int) {}
std::vector<std::pair<std::string, std::string>> weapon_stats::Lines() { return {}; }
#endif
