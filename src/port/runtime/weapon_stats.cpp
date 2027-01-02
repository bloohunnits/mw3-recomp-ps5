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
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>

namespace
{
    constexpr uint32_t kWeapon = 0x1B, kText = 0x19, kTable = 0x26;
    constexpr char kOurs[] = "PORT_STATS_";
    std::atomic<bool> g_on{ false };
    std::mutex g_lock;
    std::vector<weapon_stats::Gun> g_held;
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
        // +3C of the definition: 0 automatic, 1 a shot a press; +228 the pellets; +773 is set for a bolt or a pump, and +258 is then the time
        // to work it; +785 is set where shells go in one by one, and +274 is then for each. (A gun made from another's keeps its times: the
        // Dragunov has a bolt's, and is none.)
        const int wait = int(PPC_LOAD_U32(gun + 0x5C)) + (PPC_LOAD_U8(def + 0x773) ? std::clamp(int(PPC_LOAD_U32(def + 0x258)), 0, 5000) : 0);
        n.single = PPC_LOAD_U32(def + 0x3C) == 1;
        n.pellets = std::clamp(int(PPC_LOAD_U32(def + 0x228)), 1, 32);
        n.shells = PPC_LOAD_U8(def + 0x785) != 0;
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

    // The shop's best of each, the Ray Gun aside, whose blast is beyond all of them.
    struct Best { float damage = 0, rate = 0, range = 0, magazine = 0, reload = 0; int guns = 0; } g_best;
    std::map<std::string, Numbers> g_numbers;
    constexpr int kTaps = 450;       // what a finger does in a minute: a gun of a shot a press is as fast as that, whatever it could
    bool Tapped(const Numbers& n) { return n.single && n.rate > kTaps; }
    float Rate(const Numbers& n) { return float(Tapped(n) ? kTaps : n.rate); }
    float Hit(const Numbers& n) { return float(std::max(n.most, n.least) * n.pellets); }
    float Filling(const Numbers& n) { return float(std::max(n.reload, 1)) * (n.shells ? float(n.magazine) : 1.0f); }   // all of it, where shells go in one by one
    void Measure(const uint8_t* base, const std::function<uint32_t(const std::string&)>& record)
    {
        std::vector<std::string> guns;
        { std::lock_guard held(g_lock); if (g_best.guns == int(g_texts.size())) return; for (const auto& [gun, entry] : g_texts) guns.push_back(gun); }
        Best best;
        std::map<std::string, Numbers> all;
        for (const std::string& gun : guns)
        {
            const uint32_t at = record(gun);
            const Numbers n = Read(base, at);
            best.guns++;
            static const char* const folder = env::Text("MW2_STATS_DUMP");      // the records as they are, for finding a number in them
            if (folder && Pointer(at))
                if (FILE* out = std::fopen((std::string(folder) + "/" + gun).c_str(), "wb")) { std::fwrite(base + at, 1, 0xB8, out); std::fwrite(base + PPC_LOAD_U32(at + 4), 1, 0x7A4, out); std::fclose(out); }
            if (!n.good) continue;
            all[gun] = n;
            if (env::Flag("MW2_STATS_LIST")) LOGI("gun: %-22s %5.0f = %-14s %4d rpm%s %3d-%3d m, %3d, %4.0f ms", gun.c_str(), Hit(n), Damage(n).c_str(), n.rate, n.single ? " single" : "", n.full, n.far, n.magazine, Filling(n));
            if (gun == "iw5_raygun_mp") continue;
            best.damage = std::max(best.damage, Hit(n)); best.rate = std::max(best.rate, Rate(n)); best.range = std::max(best.range, float(n.full));
            best.magazine = std::max(best.magazine, float(n.magazine)); best.reload = best.reload ? std::min(best.reload, Filling(n)) : Filling(n);
        }
        std::lock_guard held(g_lock);
        g_best = best; g_numbers = std::move(all);
    }
    std::vector<weapon_stats::Bar> Bars(const Numbers& n)     // g_lock held
    {
        // The root of the share: a shotgun hits for many times a rifle's bullet, and the guns between would all look alike.
        const auto part = [](float a, float b) { return b > 0 ? std::sqrt(std::clamp(a / b, 0.0f, 1.0f)) : 0.0f; };
        std::vector<weapon_stats::Bar> bars = {
            { "Damage", Damage(n), part(Hit(n), g_best.damage) },
            { "Fire rate", Tapped(n) ? "Semi-auto" : Say("%d rpm", n.rate), part(Rate(n), g_best.rate) },
            { "Range", n.full ? Say("%d m", n.full) : "Blast", n.full ? part(float(n.full), g_best.range) : 1.0f },
            { "Magazine", Say("%d", n.magazine), part(float(n.magazine), g_best.magazine) },
            { "Reload", Say(n.shells ? "%.1f s a shell" : "%.1f s", n.reload / 1000.0), part(g_best.reload, Filling(n)) } };
        return bars;
    }
    std::string g_shown;                                     // what the shop tells of, and since when
    std::chrono::steady_clock::time_point g_shownAt{};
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
    const std::string text = At(base, about);
    if (g_on)
    {
        Measure(base, [&](const std::string& one) { const uint32_t at = Keep(base, one); return at ? find(kWeapon, at) : 0; });
        std::lock_guard held(g_lock);
        g_shown = gun; g_shownAt = std::chrono::steady_clock::now();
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
    Measure(base, [&](const std::string& gun) { return find(kWeapon, gun); });
    std::vector<Gun> held;
    for (size_t from = 0; from < guns.size();)
    {
        const size_t space = std::min(guns.find(' ', from), guns.size());
        std::string gun = guns.substr(from, space - from);
        from = space + 1;
        if (const size_t end = gun.find("_mp"); gun.rfind("iw5_", 0) || end == std::string::npos) continue;
        else gun.resize(end + 3);                                              // without what is fitted to it
        const uint32_t record = find(kWeapon, gun);
        const Numbers n = Read(base, record);
        if (!n.good || held.size() >= 6) continue;
        const uint32_t called = find(kText, At(base, PPC_LOAD_U32(record + 8)));
        std::lock_guard lock(g_lock);
        held.push_back({ Pointer(called) ? At(base, PPC_LOAD_U32(called)) : gun, Bars(n) });
    }
    std::lock_guard lock(g_lock);
    g_held = std::move(held);
}

std::vector<weapon_stats::Gun> weapon_stats::Held() { std::lock_guard held(g_lock); return g_held; }
weapon_stats::Gun weapon_stats::Chosen()
{
    std::lock_guard held(g_lock);
    const auto it = g_numbers.find(g_shown);
    if (!g_on || it == g_numbers.end() || std::chrono::steady_clock::now() - g_shownAt > std::chrono::milliseconds(200)) return {};
    return { g_shown, Bars(it->second) };
}
#else
void weapon_stats::Show(bool) {}
bool weapon_stats::Mine(const uint8_t*, uint32_t, uint32_t) { return false; }
uint32_t weapon_stats::Text(uint8_t*, uint32_t, const Find&) { return 0; }
void weapon_stats::Found(uint8_t*, uint32_t, uint32_t, uint32_t) {}
void weapon_stats::Frame(PPCContext&, uint8_t*, bool, int) {}
std::vector<weapon_stats::Gun> weapon_stats::Held() { return {}; }
weapon_stats::Gun weapon_stats::Chosen() { return {}; }
#endif
