// More of Survival's shop (shop_more.h).
#include "shop_more.h"
#include "title.h"

#if defined(MW3_TITLE)
#include "kernel/kernel.h"
#include "env.h"
#include "log.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>
#include <vector>

namespace
{
    constexpr uint32_t kText = 0x19, kTable = 0x26, kPage = 0x18, kRecord = 0x28;     // asset types
    constexpr const char* kTableName = "sp/survival_armories.csv";

    // The title's program knows a perk by these names and keeps them as the bits 0.. of the player's +4B0, so both machines and the match's
    // own state have them; four of these it does nothing with. For Double Tap it fires faster by itself (perk_weapRateMultiplier, 0.75).
    struct Item { const char* ref; const char* after; const char* price; const char* icon; const char* key; const char* name; const char* about; bool perk; };
    constexpr Item kItems[] = {
        { "armor_heavy", "armor", "5500", nullptr, "PORT_ARMOR_HEAVY", "Heavy Body Armor", "550 Armor hit points.", false },
        { "armor_full", "armor_heavy", "12000", nullptr, "PORT_ARMOR_FULL", "Maximum Body Armor", "1000 Armor hit points.", false },
        // Black Ops II's own, at its prices. Quick Revive is not among them: Survival has its own way back up.
        { "specialty_deadshot", "specialty_fastreload", "1500", "specialty_ironlungs", "PORT_PERK_DEAD", "Deadshot Daiquiri", "Aiming goes to the head, and\nguns kick less.", true },
        { "specialty_rof", "specialty_deadshot", "2000", "specialty_stopping_power", "PORT_PERK_TAP", "Double Tap", "Fire a third faster, and each\nbullet does double damage.", true },
        { "specialty_specialgrenade", "specialty_rof", "2000", "specialty_blastshield", "PORT_PERK_PHD", "PhD Flopper", "Your own blasts and falls do not\nhurt. Other blasts do half.", true },
        { "specialty_fraggrenade", "specialty_specialgrenade", "2000", "specialty_hardline", "PORT_PERK_CHERRY", "Electric Cherry", "Reloading shocks those near you,\nmore the emptier the magazine.", true },
        { "specialty_tombstone", "specialty_fraggrenade", "2000", "specialty_finalstand", "PORT_PERK_TOMB", "Tombstone Soda", "Two players: bleed out, and you\nget up once with all you had.", true },
        { "specialty_whoswho", "specialty_tombstone", "2000", "specialty_coldblooded", "PORT_PERK_WHO", "Who's Who", "Go down, and get up as a double\nto revive your own body. Once.", true },
        { "specialty_armorvest", "specialty_whoswho", "2500", "specialty_juiced", "PORT_PERK_JUGG", "Juggernog", "Two and a half times the health,\nonce your armor is gone.", true },
        { "specialty_vulture", "specialty_armorvest", "3000", "specialty_scavenger", "PORT_PERK_VULTURE", "Vulture Aid", "Enemies you kill may drop\nammo or money.", true },
        { "specialty_twoprimaries", "specialty_vulture", "4000", "specialty_twoprimaries", "PORT_PERK_MULE", "Mule Kick", "Carry a third gun.", true },
    };
    // Two of the title's own do what two of those do: they take the name and the price.
    constexpr struct { const char* ref; const char* price; const char* key; const char* name; const char* about; } kSame[] = {
        { "specialty_fastreload", "3000", "PORT_PERK_SPEED", "Speed Cola", "Sleight of Hand: reload in\nhalf the time." },
        { "specialty_longersprint", "2000", "PORT_PERK_STAMIN", "Stamin-Up", "Extreme Conditioning: sprint for\nlonger, and move a little faster." },
    };
    constexpr uint32_t kRof = 1u << 2, kVest = 1u << 9, kBlast = 1u << 11, kAim = 1u << 6;
    constexpr const char* kAimName = "specialty_exposeenemy";       // Deadshot's to the program, which has this name and does nothing with it
    const char* Icon(const Item& item) { return item.icon; }

    std::mutex g_lock;
    shop_more::Choice g_match;

    bool Pointer(uint32_t at) { return at >= 0x82000000u && at < 0xD0000000u; }
    std::string At(const uint8_t* base, uint32_t at) { return Pointer(at) ? std::string(reinterpret_cast<const char*>(base + at), strnlen(reinterpret_cast<const char*>(base + at), 255)) : std::string(); }
    // Words in the title's memory, each once.
    uint32_t Keep(uint8_t* base, const std::string& text)
    {
        static std::map<std::string, uint32_t> kept;
        uint32_t& at = kept[text];
        if (!at && (at = kernel::AllocateGuest(uint32_t(text.size()) + 1, 4))) std::memcpy(base + at, text.c_str(), text.size() + 1);
        return at;
    }

    constexpr const char* kLimit = "SO_SURVIVAL_ARMORY_PERKS_DESC";        // the title's text, which says that a new one replaces the old; with more than one held they fill up
    std::string TextOf(const std::string& key)
    {
        // The yellow is for each word, as the title has it, or it ends with the line.
        if (key == kLimit) return "Airdropped perk packages. ^3You ^3can ^3hold ^3" + std::to_string(g_match.held) + " ^3perks. ^3Once ^3full, ^3no ^3more ^3can ^3be ^3bought.";
        if (key == "PORT_TEAM_OUT") return "You bled out. You are back when the wave ends.";
        if (key == "PORT_TEAM_LAST") return "Your teammate bled out. Finish the wave to bring them back.";
        for (const auto& item : kSame)
        {
            if (key == item.key) return item.name;
            if (key == std::string(item.key) + "_ABOUT") return item.about;
            if (key == std::string(item.key) + "_TAKE") return std::string("Press and hold [{+activate}] for Perk: ") + item.name;
        }
        for (const Item& item : kItems)
        {
            if (key == item.key) return item.name;
            if (key == std::string(item.key) + "_ABOUT") return item.about;
            if (key == std::string(item.key) + "_TAKE") return std::string("Press and hold [{+activate}] for Perk: ") + item.name;
        }
        return {};
    }

    bool Wanted(const Item& item) { return item.perk ? g_match.perks : g_match.armor; }

    // The table, { its name, columns, rows, cells }, a cell { text, its hash }: each new row after the one it follows, and those behind it a
    // number further, as the pages count on through the numbers.
    struct Table { uint32_t cells = 0, rows = 0, mine = 0; };
    void Rows(uint8_t* base, uint32_t table)
    {
        static std::map<uint32_t, Table> kept;
        const uint32_t columns = PPC_LOAD_U32(table + 4);
        uint32_t rows = PPC_LOAD_U32(table + 8), cells = PPC_LOAD_U32(table + 12);
        if (columns < 8 || columns > 64 || rows > 512 || !Pointer(cells)) return;
        static Table was;
        static shop_more::Choice made;
        const bool same = made.armor == g_match.armor && made.perks == g_match.perks;
        if (was.mine && cells == was.mine) { if (same) return; cells = was.cells; rows = was.rows; }
        const uint32_t bytes = columns * 8;
        std::vector<std::vector<uint8_t>> out;
        for (uint32_t i = 0; i < rows; i++) out.emplace_back(base + cells + i * bytes, base + cells + (i + 1) * bytes);
        const auto word = [&](const std::vector<uint8_t>& row, uint32_t column) { const uint8_t* p = row.data() + column * 8; return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; };
        const auto put = [&](std::vector<uint8_t>& row, uint32_t column, const std::string& text) {
            uint32_t hash = 0;
            for (const char c : text) hash = hash * 31 + uint32_t(c >= 'A' && c <= 'Z' ? c + 32 : c);
            const uint32_t at = Keep(base, text);
            for (int k = 0; k < 4; k++) { row[column * 8 + k] = uint8_t(at >> (24 - 8 * k)); row[column * 8 + 4 + k] = uint8_t(hash >> (24 - 8 * k)); }
        };
        const auto find = [&](const char* ref) { return std::find_if(out.begin(), out.end(), [&](const auto& row) { return At(base, word(row, 1)) == ref; }); };
        for (const Item& item : kItems)
        {
            if (!Wanted(item)) continue;
            const auto after = find(item.after);
            if (after == out.end()) return;
            std::vector<uint8_t> row = *after;
            put(row, 1, item.ref);
            put(row, 3, item.price);
            put(row, 4, item.key);
            put(row, 5, std::string(item.key) + "_ABOUT");
            if (const char* icon = Icon(item)) put(row, 6, icon);
            if (item.perk) put(row, 7, "0");
            // The page's rows, down from the first, have the table's numbers in this order; a new one is pushed in, and the rest go on a place.
            const auto place = [&](int slot) { return item.perk ? 10004 + slot : slot == 7 ? 1009 : slot == 8 || slot == 9 ? 999 + slot : 1000 + slot; };
            const auto at = [&](int slot) { const std::string n = std::to_string(place(slot)); return std::find_if(out.begin(), out.end(), [&](const auto& other) { return At(base, word(other, 0)) == n; }); };
            int slot = 0;
            while (at(slot) != out.end() && At(base, word(*at(slot), 1)) != item.after) slot++;
            int end = slot;
            while (at(end + 1) != out.end()) end++;
            for (; end > slot; end--) put(*at(end), 0, std::to_string(place(end + 1)));
            put(row, 0, std::to_string(place(slot + 1)));
            out.insert(find(item.after) + 1, std::move(row));
        }
        if (g_match.perks)
            for (const auto& item : kSame)
                if (const auto row = find(item.ref); row != out.end()) { put(*row, 3, item.price); put(*row, 4, item.key); put(*row, 5, std::string(item.key) + "_ABOUT"); }
        const uint32_t mine = kernel::AllocateGuest(uint32_t(out.size()) * bytes, 16);
        if (!mine) return;
        for (size_t i = 0; i < out.size(); i++) std::memcpy(base + mine + i * bytes, out[i].data(), bytes);
        was = { cells, rows, mine };
        made = g_match;
        PPC_STORE_U32(table + 12, mine);
        PPC_STORE_U32(table + 8, uint32_t(out.size()));
        LOGI("shop: %u rows, were %u", unsigned(out.size()), rows);
    }

    // What a player owns is kept by name, in lists with room at their ends: { names, room, list }, and in the list { name, its place }, by
    // name. Ours take the next places whatever this match has, and the others keep theirs, so a save is read as before.
    void Names(uint8_t* base, uint32_t set)
    {
        const uint32_t def = PPC_LOAD_U32(set + 8);
        if (!Pointer(def)) return;
        const uint32_t lists = PPC_LOAD_U32(def + 8), first = PPC_LOAD_U32(def + 12);
        if (!Pointer(first) || lists > 256) return;
        for (uint32_t i = 0; i < lists; i++)
        {
            const uint32_t at = first + i * 12, count = PPC_LOAD_U32(at), room = PPC_LOAD_U32(at + 4), list = PPC_LOAD_U32(at + 8);
            if (count > 1024 || !Pointer(list)) continue;
            std::vector<std::pair<std::string, std::pair<uint32_t, uint32_t>>> names;      // the text, its place in memory and its number
            uint32_t next = 0;
            for (uint32_t k = 0; k < count; k++)
            {
                const uint32_t name = PPC_LOAD_U32(list + k * 8), number = PPC_LOAD_U16(list + k * 8 + 4);
                if (!Pointer(name)) break;
                names.emplace_back(At(base, name), std::pair(name, number));
                next = std::max(next, number + 1);
            }
            const auto has = [&](const char* name) { return std::any_of(names.begin(), names.end(), [&](const auto& n) { return n.first == name; }); };
            const bool armor = has("claymore") && has("armor"), perks = has("specialty_stalker") && has("remote_missile");
            if (names.size() != count || (!armor && !perks)) continue;
            size_t added = 0;
            for (const Item& item : kItems)
                if ((item.perk ? perks : armor) && !has(item.ref) && next < room) { names.emplace_back(item.ref, std::pair(Keep(base, item.ref), next++)); added++; }
            if (!added) continue;
            std::stable_sort(names.begin(), names.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            const uint32_t mine = kernel::AllocateGuest(uint32_t(names.size()) * 8, 16);
            if (!mine) return;
            for (size_t k = 0; k < names.size(); k++) { PPC_STORE_U32(mine + k * 8, names[k].second.first); PPC_STORE_U32(mine + k * 8 + 4, names[k].second.second << 16); }
            PPC_STORE_U32(at + 8, mine);
            PPC_STORE_U32(at, uint32_t(names.size()));
        }
    }

    // A page: +B4 how many items, +B8 the items; 23 for its frame and its text, twelve for each row, a line. Its formulas
    // { how many terms, the terms from +50, .. } have the numbers of the rows in them, each in the same company (kBeside): a row its own, and the
    // frame and all rows the two behind the last, which is how the page knows how high it is.
    constexpr uint32_t kHead = 23, kOfRow = 12, kNamed = 9;
    uint32_t Terms(const uint8_t* base, uint32_t at)
    {
        if (!Pointer(at)) return 0;
        const uint32_t terms = PPC_LOAD_U32(at);
        return terms && terms <= 256 && PPC_LOAD_U32(at + 4) == at + 0x50 ? terms : 0;
    }
    bool Beside(const uint8_t* base, uint32_t formula, uint32_t terms, uint32_t i)
    {
        static constexpr struct { int at; uint32_t words[3]; } kBeside[] = { { -2, { 0, 5, 0 } }, { -1, { 0, 0x10, 0 } }, { 1, { 0, 2, 0 } }, { 2, { 0, 0x10, 0 } }, { 3, { 1, 0, 0x14 } }, { 4, { 0, 5, 0 } }, { 5, { 1, 0, 2 } } };
        if (i < 2 || i + 5 >= terms) return false;
        for (const auto& b : kBeside)
            for (uint32_t k = 0; k < 3; k++)
                if (PPC_LOAD_U32(formula + 0x50 + (i + b.at) * 12 + k * 4) != b.words[k]) return false;
        return PPC_LOAD_U32(formula + 0x50 + i * 12) == 1 && !PPC_LOAD_U32(formula + 0x50 + i * 12 + 4);
    }

    struct Grown { uint32_t page = 0, items = 0, count = 0, mine = 0; int more = 0; std::vector<std::pair<uint32_t, uint32_t>> words; };   // and what each word was
    void Grow(uint8_t* base, uint32_t page, const char* group, uint32_t lastRow, uint32_t lastIndex, uint32_t nextIndex, int more)
    {
        static std::map<std::string, Grown> kept;
        Grown& was = kept[group];
        if (was.page == page && was.mine && PPC_LOAD_U32(page + 0xB8) == was.mine)
        {
            if (was.more == more) return;
            PPC_STORE_U32(page + 0xB8, was.items); PPC_STORE_U32(page + 0xB4, was.count);
            for (auto it = was.words.rbegin(); it != was.words.rend(); ++it) PPC_STORE_U32(it->first, it->second);
        }
        was = {};
        if (more <= 0) return;
        const uint32_t count = PPC_LOAD_U32(page + 0xB4), items = PPC_LOAD_U32(page + 0xB8);
        if (count < kHead + 2 * kOfRow || count > 512 || !Pointer(items)) return;
        const auto item = [&](uint32_t i) { return PPC_LOAD_U32(items + i * 4); };
        const uint32_t rows = lastRow - 2;
        if (count < kHead + rows * kOfRow - 1) return;
        const uint32_t start = kHead + (rows - 1) * kOfRow - 1;             // the line before the last row is its first
        const uint32_t last = item(start), before = item(start - kOfRow), bytes = last - before, named = item(start + 1 + kNamed - 0);
        const std::string button = std::string(group) + "_" + std::to_string(lastRow);
        if (!Pointer(last) || !Pointer(before) || bytes > 0x8000 || (bytes & 3) || !Pointer(named) || At(base, PPC_LOAD_U32(named)) != button)
        {
            LOGW("shop: the page of %s is not as expected (%u items, %s)", group, count, Pointer(named) ? At(base, PPC_LOAD_U32(named)).c_str() : "");
            return;
        }
        Grown now{ page, items, count, 0, more, {} };
        const auto put = [&](uint32_t at, uint32_t word) { now.words.emplace_back(at, PPC_LOAD_U32(at)); PPC_STORE_U32(at, word); };
        // The rows to come, made from the last two as they are: { what differs, by how much a row }.
        const auto back = [&] { for (auto it = now.words.rbegin(); it != now.words.rend(); ++it) PPC_STORE_U32(it->first, it->second); };
        for (uint32_t i = 0; i < count; i++)
        {
            const uint32_t from = item(i), to = i + 1 < count ? item(i + 1) : from + 0x900;
            if (!Pointer(from) || to <= from || to - from > 0x2000) continue;
            for (uint32_t at = from; at < to; at += 4)
            {
                const uint32_t formula = PPC_LOAD_U32(at), terms = Terms(base, formula);
                for (uint32_t t = 0; t < terms; t++)
                {
                    const uint32_t place = formula + 0x50 + t * 12 + 8, value = PPC_LOAD_U32(place);
                    if (i == 2 && at - from == 0x1E8 && t == 8 && value == rows) { put(place, value + more); continue; }      // the frame's height, in rows
                    if ((value == lastRow + 1 || value == lastRow + 2) && Beside(base, formula, terms, t) &&
                        std::none_of(now.words.begin(), now.words.end(), [&](const auto& w) { return w.first == place; })) put(place, value + more);
                }
            }
        }
        const uint32_t list = kernel::AllocateGuest((count + uint32_t(more) * kOfRow) * 4, 16);
        if (!list) { back(); return; }
        std::memcpy(base + list, base + items, count * 4);
        for (int k = 1; k <= more; k++)
        {
            std::map<uint32_t, uint32_t> made;
            const uint32_t to = kernel::AllocateGuest(bytes, 16), moved = to - last;
            if (!to) { back(); return; }
            std::memcpy(base + to, base + last, bytes);
            const auto step = [&](uint32_t old, uint32_t& word) {
                if (word != old + 1 || (word != lastRow && word != lastRow + 1 && word != lastIndex)) return false;
                word = word == lastIndex ? nextIndex + uint32_t(k) - 1 : word + uint32_t(k);
                return true;
            };
            const uint32_t name = PPC_LOAD_U32(named);
            for (uint32_t i = 0; i < bytes; i += 4)
            {
                const uint32_t old = PPC_LOAD_U32(before + i);
                uint32_t word = PPC_LOAD_U32(last + i);
                if (word == name) { PPC_STORE_U32(to + i, Keep(base, std::string(group) + "_" + std::to_string(lastRow + k))); continue; }
                if (word - last < bytes && word - last == old - before) { PPC_STORE_U32(to + i, word + moved); continue; }
                if (word == old || (last + i + 4 > name && last + i <= name + button.size())) continue;
                bool good = false;
                if (word < 0x10000) good = step(old, word);
                else if (Pointer(word) && Pointer(old))
                {
                    const std::string said = "SWF_POPUP_BUTTON_NAME(" + std::string(group) + "," ;
                    if (At(base, word) == said + std::to_string(lastRow) + ")") { word = Keep(base, said + std::to_string(lastRow + k) + ")"); good = true; }
                    else if (const auto it = made.find(word); it != made.end()) { word = it->second; good = true; }
                    else if (const uint32_t terms = Terms(base, word); terms && terms == Terms(base, old))
                    {
                        const uint32_t size = 0x50 + terms * 12, copy = kernel::AllocateGuest(size, 16);
                        if (!copy) { back(); return; }
                        std::memcpy(base + copy, base + word, size);
                        PPC_STORE_U32(copy + 4, copy + 0x50);
                        good = true;
                        for (uint32_t j = 0x50; j < size && good; j += 4)
                        {
                            const uint32_t a = PPC_LOAD_U32(old + j);
                            uint32_t b = PPC_LOAD_U32(word + j);
                            if (a == b) continue;
                            if ((good = step(a, b))) PPC_STORE_U32(copy + j, b);
                        }
                        made[word] = copy;
                        word = copy;
                    }
                }
                if (!good) { LOGW("shop: a row of %s is not as expected at %X (%08X, %08X)", group, i, old, word); back(); return; }
                PPC_STORE_U32(to + i, word);
            }
            for (uint32_t i = 0; i < kOfRow; i++) PPC_STORE_U32(list + (start + uint32_t(k) * kOfRow + i) * 4, item(start + i) + moved);
        }
        for (uint32_t i = start + kOfRow; i < count; i++) PPC_STORE_U32(list + (i + uint32_t(more) * kOfRow) * 4, item(i));       // what is behind the rows
        now.mine = list;
        PPC_STORE_U32(page + 0xB8, list);
        PPC_STORE_U32(page + 0xB4, count + uint32_t(more) * kOfRow);
        was = std::move(now);
        LOGI("shop: %d rows more under %s", more, group);
    }
}

void shop_more::For(const Choice& match) { std::lock_guard held(g_lock); g_match = match; }

bool shop_more::Mine(const uint8_t* base, uint32_t type, uint32_t name)
{
    if (type == kText && g_match.held > 1 && Pointer(name) && !std::strcmp(reinterpret_cast<const char*>(base + name), kLimit)) return true;
    return type == kText && Pointer(name) && !std::strncmp(reinterpret_cast<const char*>(base + name), "PORT_", 5) && std::strncmp(reinterpret_cast<const char*>(base + name), "PORT_STATS_", 11);
}

uint32_t shop_more::Text(uint8_t* base, uint32_t type, uint32_t name)
{
    if (!Mine(base, type, name)) return 0;
    const std::lock_guard held(g_lock);
    const std::string key = At(base, name), text = TextOf(key);
    static std::map<std::string, uint32_t> assets;      // { the text, its name }
    uint32_t& asset = assets[key];
    if (!asset && !(asset = kernel::AllocateGuest(8, 4))) return 0;
    PPC_STORE_U32(asset, Keep(base, text));
    PPC_STORE_U32(asset + 4, Keep(base, key));
    return asset;
}

void shop_more::Found(uint8_t* base, uint32_t type, uint32_t name, uint32_t asset)
{
    if ((type != kTable && type != kPage && type != kRecord) || !name || !asset) return;
    const std::string asked = At(base, name);
    const std::lock_guard held(g_lock);
    const auto more = [&](bool perk) { return int(std::count_if(std::begin(kItems), std::end(kItems), [&](const Item& item) { return item.perk == perk && Wanted(item); })); };
    if (type == kTable && asked == kTableName) Rows(base, asset);
    else if (type == kRecord && asked == "sp/playerdata.def") Names(base, asset);
    else if (type == kPage && asked == "survival_armory_equipment") Grow(base, asset, "SURVIVAL_POPUP", 12, 1008, 1010, more(false));
    else if (type == kPage && asked == "survival_armory_airsupport_perks") Grow(base, asset, "PERKS_POPUP", 7, 10008, 10009, more(true));
}

bool shop_more::Blast(uint32_t means) { return (means >= 4 && means <= 7) || means == 14; }
int shop_more::Damage(int much, uint32_t means, uint32_t hit, uint32_t by, bool self)
{
    const bool bullet = (means >= 1 && means <= 3) || means == 9, blast = Blast(means);
    if (much <= 0) return much;
    if (hit & kBlast)
    {
        if (means == 11 || (self && blast)) return 0;
        if (blast) much = std::max(1, much / 2);
    }
    if (hit & kVest) much = std::max(1, much * 2 / 5);
    if (!hit && (by & kRof) && bullet) much *= 2;
    return much;
}

// A script may name only the perks of the multiplayer's table, and the program knows more than those: ours pass both looks at it.
static bool Known(const uint8_t* base, uint32_t name)
{
    const std::string text = At(base, name);
    return text == kAimName || std::any_of(std::begin(kItems), std::end(kItems), [&](const Item& item) { return item.perk && text == item.ref; });
}
GUEST_HOOK(T_PerkInTable)       // (name, where its number goes) -> whether it is there
{
    if (Known(base, ctx.r3.u32)) { PPC_STORE_U32(ctx.r4.u32, 0); ctx.r3.u64 = 1; return; }
    GUEST_ORIG(T_PerkInTable)(ctx, base);
}
GUEST_HOOK(T_PerkKind)          // (name) -> the word for its kind, empty for none
{
    if (Known(base, ctx.r3.u32)) return;
    GUEST_ORIG(T_PerkKind)(ctx, base);
}

// Deadshot, as Black Ops II has it: the title's own aim assist goes to the head. This gives it the place of a tag of who may be aimed at; its
// own is j_spine4, and the head's is two further in the same list.
GUEST_HOOK(T_AimAssist_TagPlace)        // (local client, who, tag, where the place goes) -> whether there is one
{
    const uint32_t state = T_DATA_Cg + ctx.r3.u32 * T_CG_BYTES + T_CG_PLAYER_STATE;
    if (ctx.r5.u32 != PPC_LOAD_U16(T_DATA_AIM_TAGS + 4) || !(PPC_LOAD_U32(state + T_PLAYER_PERKS) & kAim)) { GUEST_ORIG(T_AimAssist_TagPlace)(ctx, base); return; }
    ctx.r5.u64 = PPC_LOAD_U16(T_DATA_AIM_TAGS + 8);
    GUEST_ORIG(T_AimAssist_TagPlace)(ctx, base);
}

// The title's turn to who is nearly in the sights as they come up. It has an option for that, and Survival has every gun's range for it
// times 0; who holds Deadshot has it with the gun's own range, whatever the option says.
GUEST_HOOK(T_AimAssist_AutoAim)         // (input, output)
{
    const uint32_t state = T_DATA_Cg + PPC_LOAD_U32(ctx.r3.u32 + 44) * T_CG_BYTES + T_CG_PLAYER_STATE;
    if (!(PPC_LOAD_U32(state + T_PLAYER_PERKS) & kAim)) { GUEST_ORIG(T_AimAssist_AutoAim)(ctx, base); return; }
    const uint32_t scale = PPC_LOAD_U32(T_DATA_AutoAimRangeDvar) + 8, times = PPC_LOAD_U32(scale);
    PPC_STORE_U32(scale, 0x3F800000u);
    uint8_t was[4];
    for (uint32_t i = 0; i < 4; i++) { was[i] = PPC_LOAD_U8(T_DATA_AutoAimOption + i * T_PROFILE_BYTES); PPC_STORE_U8(T_DATA_AutoAimOption + i * T_PROFILE_BYTES, 1); }
    GUEST_ORIG(T_AimAssist_AutoAim)(ctx, base);
    for (uint32_t i = 0; i < 4; i++) PPC_STORE_U8(T_DATA_AutoAimOption + i * T_PROFILE_BYTES, was[i]);
    PPC_STORE_U32(scale, times);
}

std::string shop_more::Main()
{
    if (!g_match.perks) return {};
    std::string text;
    for (const Item& item : kItems)
        if (item.perk) text += std::string("    precacheshader( \"") + Icon(item) + "\" );\n    precachestring( &\"" + item.key + "_TAKE\" );\n";
    text += "    precachemodel( \"weapon_scavenger_grenadebag\" );\n    level._effect[\"more_cash\"] = loadfx( \"props/cash_player_drop\" );\n"
            "    level._effect[\"more_shock\"] = loadfx( \"explosions/powerlines_b\" );\n";
    for (const auto& item : kSame) text += std::string("    precachestring( &\"") + item.key + "_TAKE\" );\n";
    return text;
}

std::string shop_more::Begin()
{
    std::string text;
    const auto line = [&](const std::string& s) { text += "    " + s + "\n"; };
    if (g_match.armor)
        for (const char* ref : { "armor_heavy", "armor_full" })
            line(std::string("more_set( \"equipment\", \"") + ref + "\", ::more_armor_can, ::more_armor_give );");
    if (g_match.perks)
    {
        for (const Item& item : kItems)
            if (item.perk) line(std::string("more_crate( \"") + item.ref + "\", &\"" + item.key + "_TAKE\" );");
        for (const auto& item : kSame) line(std::string("level.ks.killstreaktypes[\"") + item.ref + "\"].cratehint = &\"" + item.key + "_TAKE\";");
        line("more_guns();");
        line("maps\\_utility::add_global_spawn_function( \"axis\", ::more_drops );");
    }
    if (g_match.perks || g_match.held != 1)
    {
        line("more_fill();");
        line("foreach ( one in level.players )\n        one thread more_perks();");
    }
    return text;
}

std::string shop_more::Functions()
{
    std::string text = R"(
more_set( type, ref, can, give )
{
    if ( !isdefined( level.armory ) || !isdefined( level.armory[type] ) || !isdefined( level.armory[type][ref] ) )
        return;

    level.armory[type][ref].func_can_give = can;
    level.armory[type][ref].func_give = give;
    level.armory_all_items[ref].func_can_give = can;
    level.armory_all_items[ref].func_give = give;
}

more_armor_points( ref )
{
    if ( ref == "armor_full" )
        return 1000;

    return 550;
}

more_armor_can( ref )
{
    return !isdefined( self.armor ) || self.armor["points"] < more_armor_points( ref );
}

more_armor_give( ref )
{
    self maps\_so_survival_armory::give_armor_amount( "armor", more_armor_points( ref ) );
}

// A perk comes in a crate, as the title's own do.
more_crate( ref, hint )
{
    from = level.ks.killstreaktypes["specialty_quickdraw"];

    if ( !isdefined( from ) || !isdefined( level.armory["airsupport"][ref] ) )
        return;

    new = spawnstruct();
    new.streaktype = ref;
    new.weaponname = from.weaponname;
    new.streakfunc = from.streakfunc;
    new.menurewarddesc = from.menurewarddesc;
    new.achievevo = from.achievevo;
    new.usevo = from.usevo;
    new.splashicon = from.splashicon;
    new.splashhint = from.splashhint;
    new.crateicon = level.armory["airsupport"][ref].icon;
    new.cratehint = hint;
    new.crateopenfunc = from.crateopenfunc;
    level.ks.killstreaktypes[ref] = new;
    more_set( "airsupport", ref, level.armory["airsupport"]["specialty_quickdraw"].func_can_give, level.armory["airsupport"]["specialty_quickdraw"].func_give );
}

// With more than one held, they fill up and none is replaced: a full player is sold no other, and one who opens a crate all the same
// (a teammate's, or one bought before the last place went) has the package back.
more_fill()
{
    foreach ( ref, item in level.armory["airsupport"] )
    {
        if ( !issubstr( ref, "specialty_" ) )
            continue;

        more_set( "airsupport", ref, ::more_perk_can, ::more_perk_give );

        if ( isdefined( level.ks.killstreaktypes[ref] ) )
            level.ks.killstreaktypes[ref].crateopenfunc = ::more_open;
    }
}

// Four of ours the program has no name for: only the scripts know who has them.
more_known( ref )
{
    return ref != "specialty_deadshot" && ref != "specialty_tombstone" && ref != "specialty_whoswho" && ref != "specialty_vulture";
}

// To this player only: the title prints for both. The looks are those of its own hints (hintprint).
more_say( text )
{
    self endon( "death" );
    self notify( "more_say" );

    if ( isdefined( self.more_said ) )
        self.more_said destroy();

    self.more_said = maps\_hud_util::createclientfontstring( "default", 2 );
    self.more_said.alignx = "center";
    self.more_said.aligny = "middle";
    self.more_said.horzalign = "center";
    self.more_said.vertalign = "middle";
    self.more_said.x = 0;
    self.more_said.y = -68;
    self.more_said.foreground = 0;
    self.more_said.hidewheninmenu = 1;
    self.more_said settext( text );
    self.more_said.alpha = 0;
    self.more_said fadeovertime( 0.5 );
    self.more_said.alpha = 0.95;
    self endon( "more_say" );
    wait 4;
    self.more_said fadeovertime( 0.5 );
    self.more_said.alpha = 0;
    wait 0.5;
    self.more_said destroy();
}

more_full( ref )
{
    return LIMIT > 1 && isdefined( self.more_held ) && self.more_held.size >= LIMIT && !self more_has( ref );
}

// What cannot be had is "Owned" to the page, so only what is held is refused here. A full player is told so as he asks, and pays nothing:
// the price is given before the title takes it.
more_perk_can( ref )
{
    return !self more_has( ref ) && self maps\_so_survival_armory::has_open_slot_right();
}

more_perk_give( ref )
{
    no = "";

    if ( self more_full( ref ) )
        no = "You hold LIMIT perks already";
    else if ( ref == "specialty_tombstone" && !maps\_utility::is_coop() )
        no = "Tombstone is for two players";

    if ( no != "" )
    {
        self.survival_credit = self.survival_credit + maps\_so_survival_armory::get_cost( ref );
        self thread more_say( no );
        return;
    }

    self thread maps\_sp_killstreaks::give_sp_killstreak( ref );
}

more_open( ref )
{
    if ( self more_has( ref ) )
        return;

    if ( self more_full( ref ) )
    {
        self thread more_say( "You can hold no more perks. The package is yours again." );
        self thread maps\_sp_killstreaks::give_sp_killstreak( ref, 1 );
        return;
    }

    if ( LIMIT < 2 )
        self clearperks();

    if ( more_known( ref ) )
        self setperk( ref, 1, 0 );

    self notify( "give_perk", ref );
}

// The title gives a perk and takes the others away: those still held are given back at once.
more_perks()
{
    self endon( "death" );
    self.more_held = [];
    self.more_icons = [];

    if ( self hasperk( "specialty_detectexplosive", 1 ) )
        self.more_held[0] = "specialty_detectexplosive";

    foreach ( ref, item in level.armory["airsupport"] )
    {
        if ( issubstr( ref, "specialty_" ) && more_known( ref ) && self hasperk( ref, 1 ) )
            self.more_held[self.more_held.size] = ref;
    }

    self thread more_health();
    self thread more_shock();
    self thread more_tombstone();
    self thread more_double();

    for (;;)
    {
        self waittill( "give_perk", ref );
        now = [];

        foreach ( one in self.more_held )
        {
            if ( one != ref )
                now[now.size] = one;
        }

        now[now.size] = ref;
        first = 0;

        if ( now.size > LIMIT )
            first = now.size - LIMIT;

        self.more_held = [];

        for ( i = first; i < now.size; i++ )
            self.more_held[self.more_held.size] = now[i];

        self more_apply();
    }
}

more_has( ref )
{
    if ( !isdefined( self.more_held ) )
        return 0;

    foreach ( one in self.more_held )
    {
        if ( one == ref )
            return 1;
    }

    return 0;
}

more_apply()
{
    foreach ( ref in self.more_held )
    {
        if ( more_known( ref ) )
            self setperk( ref, 1, 0 );
    }

    if ( PERKS )
    {
        if ( self more_has( "specialty_longersprint" ) )
            self setmovespeedscale( 1.07 );
        else
            self setmovespeedscale( 1 );

        if ( self more_has( "specialty_deadshot" ) )
        {
            self setperk( "specialty_exposeenemy", 1, 0 );
            self player_recoilscaleon( 50 );
        }
        else
        {
            self unsetperk( "specialty_exposeenemy", 1 );
            self player_recoilscaleoff();
        }
    }

    // Mule Kick's gun goes with it.
    if ( isdefined( self.more_third ) && !self more_has( "specialty_twoprimaries" ) )
    {
        gun = self.more_third;
        self.more_third = undefined;

        have = self getweaponslistprimaries();

        if ( have.size > 2 && self hasweapon( gun ) )
        {
            held = self getcurrentweapon() == gun;
            self takeweapon( gun );

            have = self getweaponslistprimaries();

            if ( held )
                self switchtoweapon( have[0] );
        }
    }

    self notify( "more_applied" );

    // The newest is where the title shows its one; the others stand to its left, in twos when they are many.
    foreach ( icon in self.more_icons )
        icon destroy();

    self.more_icons = [];

    if ( !isdefined( self.perk_icon_hud ) )
        return;

    // The title's own picture is only ever put there by a new perk: one lost leaves it to us.
    if ( self.more_held.size < 1 )
    {
        self.perk_icon_hud.icon.alpha = 0;
        return;
    }

    self.perk_icon_hud.icon setshader( level.armory["airsupport"][self.more_held[self.more_held.size - 1]].icon, 28, 28 );

    for ( i = 1; i < self.more_held.size; i++ )
    {
        ref = self.more_held[self.more_held.size - 1 - i];

        if ( !isdefined( level.armory["airsupport"][ref] ) )
            continue;

        row = int( i / 6 );
        icon = self maps\_so_survival::special_item_hudelem( self.perk_icon_hud.pos_x - 31 * ( i - row * 6 ), self.perk_icon_hud.pos_y - 31 * row );
        icon setshader( level.armory["airsupport"][ref].icon, 28, 28 );
        icon.color = ( 1, 1, 1 );
        icon.alpha = 0.85;
        self.more_icons[self.more_icons.size] = icon;
    }
}

// Juggernog is for the health under the armour, and not for the armour: the perk the hit asks for (Damage) is off while there is any.
more_health()
{
    self endon( "death" );

    for (;;)
    {
        self common_scripts\utility::waittill_any( "damage", "health_update", "more_applied" );

        if ( self more_has( "specialty_armorvest" ) && ( !isdefined( self.armor ) || !isdefined( self.armor["points"] ) || self.armor["points"] <= 0 ) )
            self setperk( "specialty_armorvest", 1, 0 );
        else if ( self hasperk( "specialty_armorvest", 1 ) )
            self unsetperk( "specialty_armorvest", 1 );
    }
}

// Against the guns here as Black Ops II's is against its own.
more_shock()
{
    self endon( "death" );

    for (;;)
    {
        self waittill( "reload_start" );

        if ( !self more_has( "specialty_fraggrenade" ) )
            continue;

        gun = self getcurrentweapon();
        size = weaponclipsize( gun );

        if ( size < 1 )
            continue;

        empty = 1 - self getweaponammoclip( gun ) / size;

        if ( empty <= 0 )
            continue;

        foreach ( one in getaispeciesarray( "axis", "all" ) )
        {
            if ( !isdefined( one ) || !isalive( one ) || distance( one.origin, self.origin ) > 64 + 128 * empty )
                continue;

            playfx( level._effect["more_shock"], one.origin + ( 0, 0, 40 ) );
            one dodamage( int( 30 + 335 * empty ), self.origin, self, self );
        }

        wait 1;
    }
}

// One perk gone, or all of them for "".
more_lose( ref )
{
    was = self.more_held;
    self.more_held = [];

    foreach ( one in was )
    {
        if ( ref != "" && one != ref )
            self.more_held[self.more_held.size] = one;
        else if ( more_known( one ) )
            self unsetperk( one, 1 );
    }

    self more_apply();
}

// Tombstone: Black Ops II leaves what one had where one bled out. Here that ends the match for both, so one gets up instead, once.
more_tombstone()
{
    self endon( "death" );

    for (;;)
    {
        wait 0.05;

        if ( !self more_has( "specialty_tombstone" ) || !maps\_utility::is_player_down( self ) )
            continue;

        if ( !isdefined( self.laststand_info ) || !isdefined( self.laststand_info.bleedout_time ) || self.laststand_info.bleedout_time > 0.25 || self.laststand_info.bleedout_time <= 0 )
            continue;

        self maps\_laststand::player_laststand_revive_self();
        self thread more_say( "Tombstone: back with all you had" );
        self more_lose( "specialty_tombstone" );
        wait 1;
    }
}

// Who's Who. Going down ends a match with nobody to revive: a life is lent for the moment in which that is asked.
more_double()
{
    self endon( "death" );

    for (;;)
    {
        level waittill( "request_player_downed" );

        if ( !self more_has( "specialty_whoswho" ) || isdefined( self.more_body ) || !isdefined( level.down_player_requests[self.unique_id] ) )
            continue;

        kits = self.laststand_info.type_getup_lives;
        self.laststand_info.type_getup_lives = kits + 1;
        wait 0.05;
        self.laststand_info.type_getup_lives = kits;

        if ( !maps\_utility::is_player_down( self ) )
            continue;

        wait 1;

        if ( maps\_utility::is_player_down( self ) )
        {
            self maps\_laststand::player_laststand_revive_self();
            wait 0.3;
            self.laststand_info.type_getup_lives = kits;
            self notify( "laststand_lives_updated" );
            self thread more_body();
        }
    }
}

more_body()
{
    self endon( "death" );
    at = self.origin;
    self.more_body = 1;
    guns = self getweaponslistprimaries();
    held = self getcurrentweapon();
    clip = [];
    stock = [];

    foreach ( gun in guns )
    {
        clip[gun] = self getweaponammoclip( gun );
        stock[gun] = self getweaponammostock( gun );
        self takeweapon( gun );
    }

    self giveweapon( "fnfiveseven" );
    self givemaxammo( "fnfiveseven" );
    self switchtoweapon( "fnfiveseven" );

    body = spawn( "script_model", at + ( 0, 0, 12 ) );
    body.angles = ( -90, self.angles[1], 0 );
    body setmodel( self.model );

    for ( i = 0; i < self getattachsize(); i++ )
        body attach( self getattachmodelname( i ), self getattachtagname( i ) );

    body notsolid();
    body startragdoll();

    mark = newhudelem();
    mark.x = at[0];
    mark.y = at[1];
    mark.z = at[2] + 30;
    mark.alpha = 0.9;
    mark setshader( "hint_health", 14, 14 );
    mark setwaypoint( 1, 1, 0 );
    mark.color = ( 1, 1, 0.2 );
    self thread more_say( "Go back to your body and hold [{+activate}]" );
    away = 0;
    done = 0;
    bar = undefined;
    clock = maps\_hud_util::createclienttimer( "hudsmall", 1.2 );
    clock maps\_hud_util::setpoint( "CENTER", undefined, 0, level.revive_hud_base_offset );
    clock.hidewheninmenu = 1;
    clock settimer( 44 );

    for ( left = 45; left > 0 && done < 3; left = left - 0.05 )
    {
        wait 0.05;

        if ( distance( self.origin, at ) > 150 )
            away = 1;

        if ( left < 42 )
            away = 1;

        if ( away && distance( self.origin, at ) < 72 && self usebuttonpressed() && !maps\_utility::is_player_down( self ) )
        {
            if ( !isdefined( bar ) )
                bar = maps\_hud_util::createclientprogressbar( self, level.revive_hud_base_offset + level.revive_bar_offset );

            done = done + 0.05;
            bar maps\_hud_util::updatebar( done / 3 );
        }
        else
        {
            done = 0;

            if ( isdefined( bar ) )
            {
                bar maps\_hud_util::destroyelem();
                bar = undefined;
            }
        }
    }

    if ( isdefined( bar ) )
        bar maps\_hud_util::destroyelem();

    clock destroy();
    mark destroy();
    body delete();
    self.more_body = undefined;

    if ( done < 3 )
    {
        self thread more_say( "Your body is gone, and its guns and perks with it" );
        self more_lose( "" );
        return;
    }

    have = self getweaponslistprimaries();

    foreach ( gun in guns )
    {
        if ( have.size > 1 && gun != held )
            continue;

        self giveweapon( gun );
        self setweaponammoclip( gun, clip[gun] );
        self setweaponammostock( gun, stock[gun] );
    }

    if ( !isdefined( clip["fnfiveseven"] ) )
        self takeweapon( "fnfiveseven" );

    self switchtoweapon( guns[0] );
    self thread more_say( "You have your guns and perks again" );
    self more_lose( "specialty_whoswho" );
}

// Vulture Aid: one in three killed leaves something for who has it.
more_drops()
{
    self waittill( "death", by );

    if ( !isdefined( self ) || !isdefined( by ) || !isplayer( by ) || !by more_has( "specialty_vulture" ) || randomint( 3 ) != 0 )
        return;

    by thread more_drop( self.origin, randomint( 2 ) );
}

more_drop( at, money )
{
    self endon( "death" );
    bag = spawn( "script_model", at + ( 0, 0, 2 ) );
    bag setmodel( "weapon_scavenger_grenadebag" );
    bag.angles = ( 0, randomint( 360 ), 0 );
    bag notsolid();

    if ( money )
        playfx( level._effect["more_cash"], at + ( 0, 0, 12 ) );

    for ( left = 20; left > 0; left = left - 0.1 )
    {
        wait 0.1;

        // What is about to go blinks.
        if ( left < 5 )
        {
            if ( int( left * 4 ) % 2 )
                bag hide();
            else
                bag show();
        }

        if ( distance( self.origin, at ) > 60 || maps\_utility::is_player_down( self ) )
            continue;

        if ( money )
        {
            self.survival_credit = self.survival_credit + 50;
            self notify( "credit_updated", 1 );
        }
        else
        {
            gun = self getcurrentweapon();

            if ( gun == "none" || weaponmaxammo( gun ) < 1 )
                continue;

            self setweaponammostock( gun, int( min( weaponmaxammo( gun ), self getweaponammostock( gun ) + max( 1, int( weaponclipsize( gun ) / 2 ) ) ) ) );
        }

        self playlocalsound( "ammo_crate_use" );
        break;
    }

    bag delete();
}

// Mule Kick: a gun bought beside two others takes the place of none.
more_guns()
{
    foreach ( ref, item in level.armory["weapon"] )
    {
        if ( ref == "ammo" )
            continue;

        level.armory_all_items[ref].more_give = item.func_give;
        item.func_give = ::more_gun;
        level.armory_all_items[ref].func_give = ::more_gun;
    }
}

more_gun( ref )
{
    have = self getweaponslistprimaries();

    if ( have.size == 2 && self more_has( "specialty_twoprimaries" ) )
    {
        self.more_third = ref;
        self giveweapon( ref );
        self maps\_so_survival_armory::give_ammo_max( ref );
        self switchtoweapon( ref );
        return;
    }

    self [[ level.armory_all_items[ref].more_give ]]( ref );
}
)";
    const auto all = [&](const std::string& from, const std::string& to) { for (size_t at; (at = text.find(from)) != std::string::npos;) text.replace(at, from.size(), to); };
    all("LIMIT", std::to_string(std::max(1, g_match.held)));
    all("( PERKS )", g_match.perks ? "( 1 )" : "( 0 )");
    return text;
}
#else
void shop_more::For(const Choice&) {}
std::string shop_more::Main() { return {}; }
std::string shop_more::Begin() { return {}; }
std::string shop_more::Functions() { return {}; }
uint32_t shop_more::Text(uint8_t*, uint32_t, uint32_t) { return 0; }
bool shop_more::Mine(const uint8_t*, uint32_t, uint32_t) { return false; }
void shop_more::Found(uint8_t*, uint32_t, uint32_t, uint32_t) {}
bool shop_more::Blast(uint32_t) { return false; }
int shop_more::Damage(int much, uint32_t, uint32_t, uint32_t, bool) { return much; }
#endif
