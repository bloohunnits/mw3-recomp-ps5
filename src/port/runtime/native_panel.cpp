// The runtime's page as a menu of the title's (native_panel.h).
#include <ppc_recomp_shared.h>
#include "title.h"
#include "native_panel.h"
#include "ray_gun_pack.h"
#include "perk_icons.h"
#include "weapon_stats.h"
#include "env.h"
#include "log.h"
#include "kernel/kernel.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <mutex>

#if defined(MW3_TITLE) && !defined(MW3_TITLE_MP) && defined(T_DATA_UiContext)

namespace
{
    // The structures as mw3_custom_camos.cpp has them for the multiplayer's twin of this code; read again in this title's own menus.
    constexpr uint32_t kMenuSize = 0xBC, kDataSize = 0x200, kItemSize = 0x1D4, kMostMenus = 170;
    constexpr uint32_t kCount = 0xB4, kItems = 0xB8;
    constexpr uint32_t kRect = 0x04, kGiven = 0x18, kStyle = 0x30, kShown = 0x48, kFore = 0x5C, kBack = 0x6C, kFont = 0x10C, kAlign = 0x110, kSize = 0x11C,
                       kText = 0x12C, kParent = 0x134, kHandlers = 0x138, kFloats = 0x190, kVisible = 0x198, kTextStatement = 0x1A0, kKeys = 0x164;
    constexpr uint32_t kMenusOpen = 0x822DF500, kMenusClose = 0x822DD348;   // (context, menu)
    constexpr char kName[] = "popup_friend_code";
    constexpr uint32_t kFillItems = 60, kWordItems = 80, kLetters = 128;

    std::mutex g_lock;
    native_panel::Page g_page;
    bool g_want = false, g_changed = false;
    std::atomic<bool> g_leave{ false };
    std::atomic<bool> g_ready{ false }, g_lost{ false }, g_menus{ false };
    uint32_t g_menu = 0, g_items = 0, g_fills = 0, g_words = 0, g_text = 0, g_addFriend = 0, g_nobody = 0, g_manage = 0, g_always = 0;

    uint32_t Load(uint8_t* base, uint32_t at) { return PPC_LOAD_U32(at); }
    void Store(uint8_t* base, uint32_t at, uint32_t value) { PPC_STORE_U32(at, value); }
    void Real(uint8_t* base, uint32_t at, float value) { uint32_t v; std::memcpy(&v, &value, 4); PPC_STORE_U32(at, v); }

    uint32_t Find(uint8_t* base, const char* name)
    {
        const uint32_t count = Load(base, T_DATA_UiContext + T_UI_MENU_COUNT);
        for (uint32_t i = 0; i < count && i < kMostMenus; i++)
        {
            const uint32_t menu = Load(base, T_DATA_UiContext + T_UI_MENUS + i * 4), at = menu ? Load(base, menu + T_MENU_NAME) : 0;
            if (at && !strcasecmp(reinterpret_cast<const char*>(base + at), name)) return menu;
        }
        return 0;
    }
    uint32_t Item(uint8_t* base, uint32_t menu, uint32_t index) { return Load(base, Load(base, menu + kItems) + index * 4); }

    void Place(uint8_t* base, uint32_t item, float x, float y, float width, float height)
    {
        // Where it is on the screen, and where in its menu, whose corner is at -266.667, 20: the title works out the first from the second as the menu opens.
        const float r[4] = { x, y, width, height }, given[4] = { x + 266.667f, y - 20, width, height };
        for (uint32_t i = 0; i < 4; i++) { Real(base, item + kRect + i * 4, r[i]); Real(base, item + kGiven + i * 4, given[i]); }
    }
    void Colour(uint8_t* base, uint32_t at, uint32_t rgba) { for (int i = 0; i < 4; i++) Real(base, at + uint32_t(i) * 4, float(rgba >> (24 - 8 * i) & 255) / 255.0f); }
    void Shown(uint8_t* base, uint32_t item, bool shown)
    {
        for (uint32_t i = 0; i < 4; i++) { const uint32_t f = Load(base, item + kShown + i * 4); Store(base, item + kShown + i * 4, shown ? f | 4 : f & ~4u); }
    }

    // The menu: the Friends pages' own frame, then plain fills, then words. Nothing in it can be focused and no key does anything: the page takes the pad.
    bool Make(uint8_t* base, uint32_t frame, uint32_t friends)
    {
        const uint32_t own = Load(base, frame + kCount);
        if (own != 10 || Load(base, friends + kCount) < 160) { LOGW("friends: the title's menus are not as expected; the page is drawn over them"); return false; }
        const uint32_t count = own + kFillItems + kWordItems, bytes = kMenuSize + kDataSize + 32 + count * (4 + kItemSize) + kWordItems * kLetters + 256;
        const uint32_t at = g_menu ? g_menu : kernel::AllocateGuest(bytes);   // the same place again when the title has loaded its menus anew
        if (!at) return false;
        std::memset(base + at, 0, bytes);
        const uint32_t data = at + kMenuSize, name = data + kDataSize, list = name + 32, items = list + count * 4;
        std::memcpy(base + at, base + frame, kMenuSize);
        std::memcpy(base + data, base + Load(base, frame), kDataSize);
        for (uint32_t i = 0x18; i < 0x38; i += 4) Store(base, data + i, 0);   // what it does as it opens and closes, and its keys
        std::memcpy(base + name, kName, sizeof kName);
        Store(base, at, data); Store(base, at + T_MENU_NAME, name); Store(base, at + kCount, count); Store(base, at + kItems, list);
        g_always = Load(base, Item(base, frame, 1) + kVisible);
        for (uint32_t i = 0; i < count; i++)
        {
            const uint32_t item = items + i * kItemSize;
            const uint32_t from = i < own ? Item(base, frame, i) : i < own + kFillItems ? Item(base, frame, 2) : Item(base, friends, 155);
            Store(base, list + i * 4, item);
            std::memcpy(base + item, base + from, kItemSize);
            Store(base, item + kParent, at);
            for (uint32_t h = 0; h < 9; h++) Store(base, item + kHandlers + h * 4, 0);
            Store(base, item + kVisible, 0);
            if (i < own) { if (!i) Store(base, item + kFloats, 0); Shown(base, item, i < 3 || i > 6); continue; }   // 3 to 6: the stripes behind eight friends
            Store(base, item + kFloats, 0);
            Store(base, item + kTextStatement, 0);
            if (i >= own + kFillItems) Store(base, item + kText, items + count * kItemSize + (i - own - kFillItems) * kLetters);
            Shown(base, item, false);
        }
        g_items = items; g_fills = items + own * kItemSize; g_words = g_fills + kFillItems * kItemSize; g_text = items + count * kItemSize;
        uint32_t say = g_text + kWordItems * kLetters;
        const auto text = [&](const char* s) { const uint32_t was = say; std::strcpy(reinterpret_cast<char*>(base + say), s); say += uint32_t(std::strlen(s) + 1); return was; };
        g_addFriend = text("Add Friend");
        g_nobody = text("No friends playing right now. Press Y to add one.");
        g_manage = text("MANAGE FRIENDS");
        g_menu = at;
        return true;
    }

    // The title's own Friends page: its Y, "View Gamer Card" on a service that is gone, is Add Friend, and an empty list says so.
    void Patch(uint8_t* base, uint32_t friends, uint32_t actions)
    {
        // What can be done with a friend: the card of a service that is gone gives its row to the page of friends, and its report goes.
        if (actions && Load(base, actions + kCount) == 18)
            if (const uint32_t words = Item(base, actions, 15); Load(base, words + kText) != g_manage)
            {
                Store(base, words + kText, g_manage); Store(base, words + kTextStatement, 0);
                Store(base, Item(base, actions, 14) + kHandlers + 16, Load(base, Item(base, actions, 16) + kHandlers + 16));   // opens popup_friend_report, which Instead() takes
                for (const uint32_t report : { Item(base, actions, 16), Item(base, actions, 17) })
                    Store(base, report + kVisible, 0), Shown(base, report, false);
            }
        const uint32_t label = Item(base, friends, 157), glyph = Item(base, friends, 158), nobody = Item(base, friends, 154);
        if (Load(base, label + kText) == g_addFriend) return;
        Store(base, label + kText, g_addFriend); Store(base, label + kTextStatement, 0); Store(base, label + kVisible, g_always);
        Store(base, glyph + kVisible, g_always);
        Store(base, label + kFloats, 0); Store(base, glyph + kFloats, 0);
        Store(base, label + kAlign, 10);
        Place(base, label, 0, 366, 114, 24); Place(base, glyph, 118, 368, 20, 20);
        Store(base, nobody + kText, g_nobody);
    }

    // Two rows of our own in the Special Ops menu, "Play with a friend" at the top and "PS5 Settings" above Main Menu, and a prompt beside the
    // first screen's "Set as Default": twins of the title's own items. A row's place and what its focus sets are scripts that hold its number
    // and its name: the twin's say others, and the rows below a new one are moved down.
    constexpr uint32_t kFocus = kHandlers + 6 * 4, kRowBytes = 0x10000, kUnderBytes = 0x8000;
    constexpr uint32_t kScriptBytes = 0x50;   // the title keeps the last results in it
    uint32_t g_row = 0, g_play = 0, g_rowEnd = 0, g_rowList = 0, g_promptList = 0;
    // The row of the settings under Options, in the pause menu and the Campaign menu.
    struct Under { const char* menu; const char* like; const char* name; uint32_t label, step; uint32_t memory = 0, item = 0, list = 0; bool refused = false; };
    Under g_under[] = { { "pausedmenu", "PAUSE_LIST_1", "PAUSE_LIST_8", 3, 4 }, { "main_campaign", "CAMPAIGN_BUTTON_LIST_3", "CAMPAIGN_BUTTON_LIST_8", 1, 2 } };

    const char* WordsAt(uint8_t* base, uint32_t at) { return at ? reinterpret_cast<const char*>(base + at) : ""; }
    uint32_t Room(uint32_t bytes) { const uint32_t at = g_rowEnd; g_rowEnd += (bytes + 15) & ~15u; return at; }
    uint32_t Copy(uint8_t* base, uint32_t from, uint32_t bytes) { const uint32_t at = Room(bytes); std::memcpy(base + at, base + from, bytes); return at; }
    uint32_t Text(uint8_t* base, const char* s) { const uint32_t at = Room(uint32_t(std::strlen(s)) + 1); std::strcpy(reinterpret_cast<char*>(base + at), s); return at; }

    // A script is a list of { 1, kind, value } for a constant (0 whole number, 1 fraction, 2 words) and { 0, operator }.
    uint32_t ScriptTwin(uint8_t* base, uint32_t script, const char* name, uint32_t newName)
    {
        if (!script || Load(base, script) > 200) return script;
        script = Copy(base, script, kScriptBytes);
        const uint32_t count = Load(base, script), list = Copy(base, Load(base, script + 4), count * 12);
        Store(base, script + 4, list);
        for (uint32_t e = list; e < list + count * 12; e += 12)
            if (name && Load(base, e) == 1 && Load(base, e + 4) == 2 && !std::strcmp(WordsAt(base, Load(base, e + 8)), name)) Store(base, e + 8, newName);
        return script;
    }
    void Constant(uint8_t* base, uint32_t script, uint32_t from, uint32_t to)
    {
        for (uint32_t i = 0, n = script ? Load(base, script) : 0, e = n ? Load(base, script + 4) : 0; i < n && n <= 200; i++, e += 12)
            if (Load(base, e) == 1 && Load(base, e + 4) == 0 && Load(base, e + 8) == from) Store(base, e + 8, to);
    }
    bool Sets(uint8_t* base, uint32_t event) { return base[event + 4] >= 3 && base[event + 4] <= 6; }   // a variable, by a script

    // An item with its own copies of its places and of what its focus does. What A does on it is not the title's.
    uint32_t Twin(uint8_t* base, uint32_t item, const char* name = nullptr, uint32_t newName = 0)
    {
        item = Copy(base, item, kItemSize);
        for (uint32_t h = 0; h < 6; h++) Store(base, item + kHandlers + h * 4, 0);
        if (const uint32_t places = Load(base, item + kFloats))
        {
            const uint32_t list = Copy(base, Load(base, item + kFloats + 4), places * 8);
            Store(base, item + kFloats + 4, list);
            for (uint32_t i = 0; i < places; i++) Store(base, list + i * 8 + 4, ScriptTwin(base, Load(base, list + i * 8 + 4), name, newName));
        }
        if (uint32_t set = Load(base, item + kFocus))
        {
            const uint32_t count = Load(base, set), list = Copy(base, Load(base, set + 4), count * 4);
            set = Copy(base, set, 8);
            Store(base, item + kFocus, set); Store(base, set + 4, list);
            for (uint32_t i = 0; i < count; i++)
            {
                uint32_t event = Load(base, list + i * 4);
                if (!Sets(base, event)) continue;
                event = Copy(base, event, 8);
                const uint32_t what = Copy(base, Load(base, event), 8);
                Store(base, list + i * 4, event); Store(base, event, what);
                Store(base, what + 4, ScriptTwin(base, Load(base, what + 4), name, newName));
            }
        }
        return item;
    }
    void Say(uint8_t* base, uint32_t item, const char* words) { Store(base, item + kText, Text(base, words)); Store(base, item + kTextStatement, 0); }
    // `by` rows further down: "20 times its number" in its place, and its number in what its focus sets. The title's menus share
    // these scripts with each other, so the item gets its own of those changed.
    void Down(uint8_t* base, uint32_t item, uint32_t by)
    {
        for (uint32_t i = 0, places = Load(base, item + kFloats); i < places; i++)
        {
            const uint32_t script = Load(base, Load(base, item + kFloats + 4) + i * 8 + 4), n = script ? Load(base, script) : 0, list = n ? Load(base, script + 4) : 0;
            for (uint32_t e = 0; e + 2 < n && n <= 200; e++)
            {
                const uint32_t at = list + e * 12;
                const auto whole = [&](uint32_t one) { return Load(base, one) == 1 && Load(base, one + 4) == 0; };
                if (!whole(at) || Load(base, at + 8) != 20 || Load(base, at + 12) != 0 || Load(base, at + 16) != 2 || !whole(at + 24)) continue;
                const uint32_t own = ScriptTwin(base, script, nullptr, 0), where = Load(base, own + 4) + e * 12 + 32, mine = Copy(base, Load(base, item + kFloats + 4), places * 8);
                Store(base, where, Load(base, where) + by);
                Store(base, mine + i * 8 + 4, own);
                Store(base, item + kFloats + 4, mine);
                break;
            }
        }
        const uint32_t set = Load(base, item + kFocus);
        for (uint32_t i = 0, count = set ? Load(base, set) : 0; i < count; i++)
        {
            uint32_t event = Load(base, Load(base, set + 4) + i * 4);
            if (!Sets(base, event) || std::strcmp(WordsAt(base, Load(base, Load(base, event))), "ui_buttonNavGroupCurrent")) continue;
            if (Load(base, Load(base, Load(base, event) + 4)) != 1) continue;
            const uint32_t own = Copy(base, set, 8), list = Copy(base, Load(base, set + 4), count * 4);
            event = Copy(base, event, 8);
            const uint32_t what = Copy(base, Load(base, event), 8), script = ScriptTwin(base, Load(base, what + 4), nullptr, 0), number = Load(base, script + 4) + 8;
            Store(base, number, Load(base, number) + by);
            Store(base, what + 4, script); Store(base, event, what); Store(base, list + i * 4, event); Store(base, own + 4, list); Store(base, item + kFocus, own);
            break;
        }
    }
    // Two more items in a menu, before the one at `before`.
    uint32_t Grow(uint8_t* base, uint32_t menu, uint32_t before, uint32_t first, uint32_t second)
    {
        const uint32_t count = Load(base, menu + kCount), from = Load(base, menu + kItems), list = Room((count + 2) * 4);
        std::memcpy(base + list, base + from, before * 4);
        Store(base, list + before * 4, first); Store(base, list + before * 4 + 4, second);
        std::memcpy(base + list + (before + 2) * 4, base + from + before * 4, (count - before) * 4);
        Store(base, menu + kItems, list); Store(base, menu + kCount, count + 2);
        return list;
    }
    void Offer(uint8_t* base)
    {
        const uint32_t ops = Find(base, "main_specops"), start = Find(base, "main_selection");
        if (!ops || !start || (g_rowList && Load(base, ops + kItems) == g_rowList && Load(base, start + kItems) == g_promptList)) return;
        const auto named = [&](uint32_t item, const char* name) { return !std::strcmp(WordsAt(base, Load(base, item)), name); };
        if (Load(base, ops + kCount) != 81 || Load(base, start + kCount) != 47 || !named(Item(base, ops, 18), "SPECOPS_BUTTON_LIST_0") || !named(Item(base, ops, 42), "SPECOPS_BUTTON_LIST_6") ||
            !named(Item(base, ops, 46), "SPECOPS_BUTTON_LIST_7"))
        {
            static bool said = false;
            if (!said) LOGW("menus: not as expected, no rows of our own");
            said = true; g_row = g_play = 0;
            return;
        }
        static const uint32_t memory = kernel::AllocateGuest(kRowBytes);
        if (!memory) return;
        std::memset(base + memory, 0, kRowBytes);
        g_rowEnd = memory;
        const auto row = [&](uint32_t button, const char* like, const char* name, const char* words) {
            const uint32_t called = Text(base, name), one = Twin(base, Item(base, ops, button), like, called), label = Twin(base, Item(base, ops, button + 3), like, called);
            Store(base, one, called);
            Say(base, label, words);
            return std::pair(one, label);
        };
        const auto settings = row(42, "SPECOPS_BUTTON_LIST_6", "SPECOPS_BUTTON_LIST_8", "PS5 SETTINGS");
        const auto play = row(18, "SPECOPS_BUTTON_LIST_0", "SPECOPS_BUTTON_LIST_9", "PLAY WITH A FRIEND");
        g_row = settings.first; g_play = play.first;
        for (uint32_t i = 16; i <= 49; i++) Down(base, Item(base, ops, i), i < 46 ? 1 : 2);   // 16 and 17: the lines between the groups
        for (const uint32_t one : { settings.first, settings.second }) Down(base, one, 2);
        // Nine rows are what the title shows before it moves the list up; there are ten now, and room for them.
        const uint32_t focus = Load(base, Item(base, ops, 46) + kFocus);
        for (uint32_t i = 0; i < Load(base, focus); i++)
            if (const uint32_t event = Load(base, Load(base, focus + 4) + i * 4); base[event + 4] == 1) Constant(base, Load(base, Load(base, event) + 4), 9, 10);
        Grow(base, ops, 46, settings.first, settings.second);
        // Whatever else goes to the first row does so by name, as Down on the last one: to the new first row now. An event is { words, kind }.
        const auto first = [&](uint32_t set) {
            if (!set) return set;
            const uint32_t count = Load(base, set), own = Copy(base, set, 8), list = Copy(base, Load(base, set + 4), count * 4);
            bool changed = false;
            Store(base, own + 4, list);
            for (uint32_t i = 0; i < count; i++)
            {
                const uint32_t event = Load(base, list + i * 4);
                std::string words = base[event + 4] == 0 ? WordsAt(base, Load(base, event)) : "";
                const size_t at = words.find("\"SPECOPS_BUTTON_LIST_0\"");
                if (at == std::string::npos || words.find("setfocus") == std::string::npos) continue;
                words[at + 21] = '9';
                const uint32_t mine = Copy(base, event, 8);
                Store(base, mine, Text(base, words.c_str())); Store(base, list + i * 4, mine);
                changed = true;
            }
            return changed ? own : set;
        };
        uint32_t turned = 0;
        for (uint32_t i = 0; i < Load(base, ops + kCount); i++)
        {
            if (i == 18 || g_rowEnd > memory + kRowBytes - 0x2000) continue;
            const uint32_t item = Item(base, ops, i), focus = Load(base, item + kFocus), to = first(focus);
            if (to != focus) { Store(base, item + kFocus, to); turned++; }
            for (uint32_t from = item + kKeys, turns = 0; Load(base, from) && turns < 8; from = Load(base, from) + 8, turns++)
            {
                const uint32_t key = Load(base, from), set = Load(base, key + 4), now = first(set);
                if (now == set) continue;
                const uint32_t own = Copy(base, key, 12);
                Store(base, own + 4, now); Store(base, from, own); turned++;
            }
        }
        LOGI("menus: %u ways to the first row", turned);
        Store(base, Item(base, ops, 18) + kKeys, 0);   // its Up went round to the last row: that is for the new first row, which has it too
        g_rowList = Grow(base, ops, 18, play.first, play.second);

        const uint32_t glyph = Twin(base, Item(base, start, 37)), say = Twin(base, Item(base, start, 38));
        for (const uint32_t one : { glyph, say }) Constant(base, Load(base, Load(base, one + kFloats + 4) + 4), 40, 165);   // further right
        Say(base, glyph, "\x03");
        Say(base, say, "PS5 Settings");
        g_promptList = Grow(base, start, 39, glyph, say);
        LOGI("menus: our rows are in (%u bytes)", g_rowEnd - memory);
    }

    void OfferUnder(uint8_t* base, Under& u)
    {
        const uint32_t menu = u.refused ? 0 : Find(base, u.menu);
        if (!menu || (u.list && Load(base, menu + kItems) == u.list)) return;
        const uint32_t count = Load(base, menu + kCount);
        uint32_t at = 0;
        while (at < count && std::strcmp(WordsAt(base, Load(base, Item(base, menu, at))), u.like)) at++;
        if (at + u.step >= count || (!u.memory && !(u.memory = kernel::AllocateGuest(kUnderBytes))))
        {
            LOGW("menus: %s is not as expected, no row of our own", u.menu);
            u.refused = true;
            return;
        }
        std::memset(base + u.memory, 0, kUnderBytes);
        g_rowEnd = u.memory;
        const uint32_t name = Text(base, u.name), row = Twin(base, Item(base, menu, at), u.like, name), label = Twin(base, Item(base, menu, at + u.label), u.like, name);
        Store(base, row, name);
        Say(base, label, "PS5 SETTINGS");
        // The rows below, which are all that is left of the list: their places say so.
        for (uint32_t i = at + u.step; i < count; i++) Down(base, Item(base, menu, i), 1);
        for (const uint32_t one : { row, label }) Down(base, one, 1);
        u.list = Grow(base, menu, at + u.step, row, label);
        u.item = row;
        LOGI("menus: our row is in %s (%u bytes)", u.menu, g_rowEnd - u.memory);
    }

    // The page of settings. Its parts are those of the menu it is opened from: the ground, the line under the title, the bar of the chosen row
    // with its button, and the words of a row. That menu is not drawn while this one is open.
    constexpr uint32_t kMaterial = 0xAC, kTextStyle = 0x120, kListRows = 18, kListWords = kListRows * 2 + 6, kListLines = 6, kMostGround = 12, kListFills = 12;
    constexpr char kListName[] = "popup_ps5_settings";
    constexpr uint32_t kBarEmpty = 0x00000066, kBarFull = 0xC8D4B4F0, kBarBest = 0xFFC040FF;
    struct Parts { uint32_t ground = 0, title = 0, line = 0, bar = 0, glyph = 0, shadow = 0, words = 0; };
    native_panel::List g_listPage;
    bool g_listWant = false, g_listChanged = false;
    std::atomic<bool> g_listLost{ false }, g_listOpen{ false };
    uint32_t g_listMenu = 0, g_listItems = 0, g_listText = 0, g_listGround = 0, g_listUnder = 0, g_listFills = 0;

    uint32_t Top(uint8_t* base)
    {
        const uint32_t open = Load(base, T_DATA_UiContext + T_UI_OPEN_MENUS);
        return open && open <= 16 ? Load(base, T_DATA_UiContext + T_UI_MENU_STACK + (open - 1) * 4) : 0;
    }
    bool Find(uint8_t* base, uint32_t menu, Parts& p)
    {
        p = {};
        const uint32_t count = menu ? Load(base, menu + kCount) : 0;
        if (count > 400) return false;
        bool ground = true;
        for (uint32_t i = 0; i < count; i++)
        {
            const uint32_t item = Item(base, menu, i), material = Load(base, item + kMaterial), font = Load(base, item + kFont), style = Load(base, item + kStyle);
            const char* is = material ? WordsAt(base, Load(base, material)) : "";
            if (ground && style == 3) p.ground++;
            else ground = false;
            if (!p.line && !std::strcmp(is, "navbar_tick")) p.line = item;
            if (!p.title && font == 9) p.title = item;
            if (!p.shadow && !std::strcmp(is, "navbar_selection_bar_shadow")) p.shadow = item;
            if (!p.bar && !std::strcmp(is, "navbar_selection_bar")) { p.bar = item; if (i + 1 < count) p.glyph = Item(base, menu, i + 1); }
            else if (p.bar && !p.words && item != p.glyph && font == 3 && style == 1) p.words = item;
        }
        return p.ground && p.ground <= kMostGround && p.title && p.line && p.bar && p.glyph && p.shadow && p.words;
    }
    uint32_t Plain(uint8_t* base)   // the title's material of one plain colour
    {
        static uint32_t was = 0;
        if (was && !std::strcmp(WordsAt(base, Load(base, was)), "white")) return was;
        for (uint32_t m = 0, menus = Load(base, T_DATA_UiContext + T_UI_MENU_COUNT); m < menus && m < kMostMenus; m++)
        {
            const uint32_t menu = Load(base, T_DATA_UiContext + T_UI_MENUS + m * 4), count = menu ? Load(base, menu + kCount) : 0;
            for (uint32_t i = 0; i < count && count <= 400; i++)
                if (const uint32_t item = Item(base, menu, i), material = Load(base, item + kMaterial); material && !std::strcmp(WordsAt(base, Load(base, material)), "white")) return was = material;
        }
        return 0;
    }
    uint32_t From(uint8_t* base, Parts& p)   // the menu in front, or where that is the first screen, the Campaign's
    {
        if (const uint32_t top = Top(base); Find(base, top, p)) return top;
        const uint32_t campaign = Find(base, "main_campaign");
        return campaign && Find(base, campaign, p) ? campaign : 0;
    }

    bool MakeList(uint8_t* base)
    {
        Parts p;
        const uint32_t from = From(base, p);
        if (!from) return false;
        constexpr uint32_t kMost = kMostGround + 1 + kListLines + 3 + kListWords + kListFills;
        static const uint32_t at = kernel::AllocateGuest(kMenuSize + kDataSize + 32 + kMost * (4 + kItemSize) + kListWords * kLetters);
        if (!at) return false;
        const uint32_t data = at + kMenuSize, name = data + kDataSize, list = name + 32, items = list + kMost * 4;
        std::memcpy(base + at, base + from, kMenuSize);
        std::memcpy(base + data, base + Load(base, from), kDataSize);
        for (uint32_t i = 0x18; i < 0x38; i += 4) Store(base, data + i, 0);
        for (uint32_t i = 0x68; i < 0x78; i += 4) Store(base, data + i, ~0u);   // no item has the focus
        for (uint32_t i = 0; i < 4; i++) Store(base, at + 4 + kShown + i * 4, 0);
        std::memcpy(base + name, kListName, sizeof kListName);
        uint32_t count = 0;
        g_listText = items + kMost * kItemSize;
        const auto add = [&](uint32_t like, bool ours) {
            const uint32_t item = items + count * kItemSize;
            std::memcpy(base + item, base + like, kItemSize);
            Store(base, list + count++ * 4, item);
            Store(base, item + kParent, at);
            for (uint32_t h = 0; h < 9; h++) Store(base, item + kHandlers + h * 4, 0);
            if (ours) { Store(base, item + kFloats, 0); Store(base, item + kVisible, 0); Shown(base, item, false); }
            return item;
        };
        for (uint32_t i = 0; i < p.ground; i++) add(Item(base, from, i), false);
        g_listGround = p.ground;
        for (uint32_t i = 0; i < kListLines; i++) add(p.line, true);
        add(p.shadow, true); add(p.bar, true); add(p.glyph, true);
        const uint32_t title = add(p.title, true);
        for (uint32_t i = 1; i < kListWords; i++) add(p.words, true);
        for (uint32_t i = 0; i < kListWords; i++) { const uint32_t item = title + i * kItemSize; Store(base, item + kTextStatement, 0); Store(base, item + kText, g_listText + i * kLetters); }
        Store(base, at, data); Store(base, at + T_MENU_NAME, name); Store(base, at + kCount, count); Store(base, at + kItems, list);
        // The bars: the first part of the ground is a plain colour.
        g_listFills = items + count * kItemSize;
        for (uint32_t i = 0; i < kListFills; i++) Store(base, add(p.line, true) + kMaterial, Plain(base));
        Store(base, at + kCount, count);
        g_listMenu = at; g_listItems = items;
        return true;
    }

    void WriteList(uint8_t* base, const native_panel::List& page)
    {
        constexpr float kFirst = 34.667f, kStep = 20;
        const auto set = [&](uint32_t item, float x, float y, float width, float height) {
            const float r[4] = { x, y, width, height };
            for (uint32_t i = 0; i < 4; i++) { Real(base, item + kRect + i * 4, r[i]); Real(base, item + kGiven + i * 4, r[i]); }
            Shown(base, item, true);
        };
        const uint32_t lines = g_listItems + g_listGround * kItemSize, shadow = lines + kListLines * kItemSize, bar = shadow + kItemSize, glyph = bar + kItemSize, words = glyph + kItemSize;
        for (uint32_t i = 0; i < kListLines; i++) Shown(base, lines + i * kItemSize, false);
        for (uint32_t i = 0; i < kListWords; i++) Shown(base, words + i * kItemSize, false);
        uint32_t word = 0, line = 0;
        // Right of 212, as the title's rows are, or from `x` on.
        const auto say = [&](const std::string& text, float x, float y, float width, uint32_t colour, bool right, bool capitals = true) {
            if (word >= kListWords || text.empty()) { word++; return; }
            const uint32_t item = words + word * kItemSize;
            char* to = reinterpret_cast<char*>(base + g_listText + word++ * kLetters);
            const size_t n = std::min<size_t>(text.size(), kLetters - 1);
            std::memcpy(to, text.data(), n); to[n] = 0;
            set(item, x, y, width, 19.567f);
            Colour(base, item + kFore, colour);
            Store(base, item + kAlign, right ? 10 : 8);
            if (word > 1) Store(base, item + kTextStyle, capitals ? 9 : 0);   // 9 is the title's own for a row: all in capitals
        };
        const uint32_t align = Load(base, words + kAlign);
        say(page.title, -64, 7.667f, 276.667f, 0xFFFFFFFF, true);
        Store(base, words + kAlign, align);
        const int count = std::min<int>(int(page.rows.size()), kListRows);
        for (int i = 0; i < count; i++)
        {
            const float y = kFirst + float(i) * kStep;
            const auto& row = page.rows[size_t(i)];
            say(row.name, -64, y - 1.333f, 276.667f, 0xFFFFFFFF, true);
            say(row.value, 273.5f, y - 1.333f, 260, row.colour, false);
            if (row.group && line < kListLines) set(lines + line++ * kItemSize, -46.5f, y - 1.333f, 283.3f, 3.333f);
        }
        for (uint32_t i = 0; i < kListFills; i++) Shown(base, g_listFills + i * kItemSize, false);
        for (size_t i = 0; i < page.bars.size() && i < kListFills / 2; i++)
        {
            const float top = kFirst + float(i) * 24, part = std::clamp(page.bars[i].part, 0.02f, 1.0f);
            const uint32_t empty = g_listFills + uint32_t(i) * 2 * kItemSize, full = empty + kItemSize;
            say(page.bars[i].name, 273.5f, top - 1.333f, 120, 0xFFFFFFFF, false);
            say(page.bars[i].value, 590, top - 1.333f, 130, 0xFFFFFFFF, false);
            set(empty, 390, top + 4, 190, 9); Colour(base, empty + kFore, kBarEmpty);
            set(full, 390, top + 4, 190 * part, 9); Colour(base, full + kFore, part >= 0.995f ? kBarBest : kBarFull);
        }
        const float y = kFirst + float(page.chosen) * kStep;
        set(bar, -88, y, 325.333f, 17.333f);
        set(shadow, -88, y + 17.333f, 325.333f, 8.667f);
        set(glyph, 213, y, 21.333f, 16.5f);
        // What the chosen one does, under the list; on up to three lines.
        const float below = kFirst + float(count) * kStep;
        if (line < kListLines) set(lines + line * kItemSize, -46.5f, below - 1.333f, 283.3f, 3.333f);
        std::string left = page.about;
        for (int i = 0; i < 3; i++)
        {
            std::string one = left;
            if (const size_t cut = left.size() > 46 && i < 2 ? left.rfind(' ', 46) : std::string::npos; cut != std::string::npos) { one.resize(cut); left.erase(0, cut + 1); }
            else left.clear();
            say(one, -64, below - 1.333f + float(i) * 16.333f, 276.667f, page.aboutColour, true, false);
        }
        say("Back", 560, 387.5f, 138, 0xFFFFFFFF, true, false);
        say("@PLATFORM_BACK_BUTTON", 702, 386, 24, 0xFFFFFFFF, false);
    }

    // Beside a page of guns in Survival's shop: how the chosen one compares. Twins of that page's own parts, moved with its window, which
    // slides in: 1 its ground, 7 and 8 its head with the shadow, 9 the title, 10 what it is.
    constexpr uint32_t kBarRows = 5, kBarParts = 3 + 1 + kBarRows * 4;
    void Bars(uint8_t* base)
    {
        struct Page { uint32_t memory = 0, menu = 0, list = 0; bool refused = false; };
        static std::map<std::string, Page> pages;
        const uint32_t top = Top(base);
        const std::string name = top ? WordsAt(base, Load(base, top + T_MENU_NAME)) : "";
        if (name.rfind("survival_armory_weapon_", 0)) return;
        Page& page = pages[name];
        if (page.refused) return;
        if (page.menu != top || Load(base, top + kItems) != page.list)
        {
            const uint32_t count = Load(base, top + kCount), from = Load(base, top + kItems);
            const auto is = [&](uint32_t i, const char* what) { const uint32_t m = Load(base, Item(base, top, i) + kMaterial); return m && !std::strcmp(WordsAt(base, Load(base, m)), what); };
            if (count < 40 || count > 400 || !is(1, "white") || !is(7, "white") || !is(8, "navbar_selection_bar_shadow") || Load(base, Item(base, top, 9) + kFont) != 9 || Load(base, Item(base, top, 10) + kFont) != 3)
            {
                LOGW("menus: %s is not as expected, no bars", name.c_str());
                page.refused = true;
                return;
            }
            constexpr uint32_t kMost = 460 * 4 + kBarParts * (kItemSize + 32);
            if (!page.memory && !(page.memory = kernel::AllocateGuest(kMost))) { page.refused = true; return; }
            std::memset(base + page.memory, 0, kMost);
            std::memcpy(base + page.memory, base + from, count * 4);
            const uint32_t items = page.memory + 460 * 4, words = items + kBarParts * kItemSize;
            for (uint32_t i = 0; i < kBarParts; i++)
            {
                const uint32_t item = items + i * kItemSize;
                const uint32_t like = i == 0 ? 1 : i == 1 ? 7 : i == 2 ? 8 : i == 3 ? 9 : i < 4 + kBarRows * 2 ? 1 : 10;
                std::memcpy(base + item, base + Item(base, top, like), kItemSize);
                for (uint32_t h = 0; h < 9; h++) Store(base, item + kHandlers + h * 4, 0);
                Store(base, item + kFloats, 0); Store(base, item + kVisible, 0); Store(base, item + kTextStatement, 0);
                if (i == 3 || i >= 4 + kBarRows * 2) Store(base, item + kText, words + i * 32);
                Shown(base, item, false);
                Store(base, page.memory + (count + i) * 4, item);
            }
            Store(base, top + kItems, page.memory); Store(base, top + kCount, count + kBarParts);
            page.menu = top; page.list = page.memory;
            LOGI("menus: bars beside %s", name.c_str());
        }
        const uint32_t items = page.memory + 460 * 4, words = items + kBarParts * kItemSize;
        const weapon_stats::Gun gun = weapon_stats::Chosen();
        const auto real = [&](uint32_t at) { float v; const uint32_t u = Load(base, at); std::memcpy(&v, &u, 4); return v; };
        const uint32_t window = Item(base, top, 1);
        const float x = real(window + kRect) + real(window + kRect + 8) + 8, y = real(window + kRect + 4);
        const auto set = [&](uint32_t i, float left, float down, float width, float height) {
            const float at[4] = { x + left, y + down, width, height };
            for (uint32_t k = 0; k < 4; k++) { Real(base, items + i * kItemSize + kRect + k * 4, at[k]); Real(base, items + i * kItemSize + kGiven + k * 4, at[k]); }
            Shown(base, items + i * kItemSize, true);
        };
        const auto say = [&](uint32_t i, const std::string& text, float left, float down, float width, bool right) {
            char* to = reinterpret_cast<char*>(base + words + i * 32);
            const size_t n = std::min<size_t>(text.size(), 31);
            std::memcpy(to, text.data(), n); to[n] = 0;
            set(i, left, down, width, 20);
            if (i != 3) Store(base, items + i * kItemSize + kAlign, right ? 10 : 8);
        };
        if (gun.bars.size() != kBarRows) { for (uint32_t i = 0; i < kBarParts; i++) Shown(base, items + i * kItemSize, false); return; }
        constexpr float kWide = 236;
        set(0, 0, 0, kWide, 24 + kBarRows * 20 + 8);
        set(1, 0, 0, kWide, 24);
        set(2, 0, 22, kWide, 9);
        say(3, "GUN STATS", 8, 0, kWide - 16, false);
        for (uint32_t i = 0; i < kBarRows; i++)
        {
            const float down = 29 + float(i) * 20, part = std::clamp(gun.bars[i].part, 0.02f, 1.0f);
            const uint32_t empty = 4 + i * 2, label = 4 + kBarRows * 2 + i * 2;
            set(empty, 84, down + 6, 76, 8); Colour(base, items + empty * kItemSize + kFore, kBarEmpty);
            set(empty + 1, 84, down + 6, 76 * part, 8); Colour(base, items + (empty + 1) * kItemSize + kFore, part >= 0.995f ? kBarBest : kBarFull);
            say(label, gun.bars[i].what, 8, down, 76, false);
            say(label + 1, gun.bars[i].much, 164, down, 68, false);
        }
    }

    void Write(uint8_t* base, const native_panel::Page& page)
    {
        using namespace native_panel;
        const float width = page.half * 2;
        const auto own = [&](uint32_t i, float y, float height) { Place(base, g_items + i * kItemSize, -page.half, y, width, height); };
        own(1, page.top, page.bottom - page.top);
        own(2, page.top, 24);
        own(7, page.top + 24, 21.333f);
        own(8, page.bottom - 45.333f, -21.333f);
        own(9, page.bottom - 24, 24);
        for (uint32_t i = 0; i < kFillItems; i++)
        {
            const uint32_t item = g_fills + i * kItemSize;
            Shown(base, item, i < page.fills.size());
            if (i >= page.fills.size()) continue;
            const Fill& f = page.fills[i];
            Place(base, item, f.x, f.y, f.width, f.height);
            Colour(base, item + kBack, f.colour);
        }
        for (uint32_t i = 0; i < kWordItems; i++)
        {
            const uint32_t item = g_words + i * kItemSize;
            const bool shown = i < page.words.size() && !page.words[i].text.empty();
            Shown(base, item, shown);
            if (!shown) continue;
            const Words& w = page.words[i];
            char* to = reinterpret_cast<char*>(base + g_text + i * kLetters);
            const size_t n = std::min<size_t>(w.text.size(), kLetters - 1);
            std::memcpy(to, w.text.data(), n); to[n] = 0;
            Place(base, item, w.x, w.y, w.width, 20);
            Colour(base, item + kFore, w.colour);
            Real(base, item + kSize, w.size);
            Store(base, item + kFont, w.font == Font::Title ? 9 : 3);
            Store(base, item + kAlign, w.side == Side::Left ? 8 : w.side == Side::Middle ? 9 : 10);
        }
    }

    void Call(PPCContext& ctx, uint8_t* base, uint32_t function, uint32_t menu)
    {
        const PPCContext saved = ctx;
        ctx.r1.u64 = (ctx.r1.u32 - 0x200) & ~0xFull;
        ctx.r3.u64 = T_DATA_UiContext;
        ctx.r4.u64 = menu;
        PPC_CALL_INDIRECT_FUNC(function);
        ctx = saved;
    }

    bool IsOpen(uint8_t* base, uint32_t menu)
    {
        const uint32_t open = Load(base, T_DATA_UiContext + T_UI_OPEN_MENUS);
        for (uint32_t i = 0; i < open && i < 16; i++) if (menu && Load(base, T_DATA_UiContext + T_UI_MENU_STACK + i * 4) == menu) return true;
        return false;
    }
    bool Open(uint8_t* base) { return IsOpen(base, g_menu); }

    void FrameList(PPCContext& ctx, uint8_t* base)
    {
        static uint32_t frames = 0;
        if (!(frames++ % 16)) for (Under& u : g_under) OfferUnder(base, u);
        std::lock_guard g(g_lock);
        const bool open = IsOpen(base, g_listMenu);
        static bool opened = false;
        const auto back = [&] { if (g_listUnder) Shown(base, g_listUnder + 4, IsOpen(base, g_listUnder)); g_listUnder = 0; };
        if (!g_listWant)
        {
            if (opened) back();
            opened = false;
            if (open) Call(ctx, base, kMenusClose, g_listMenu);
            g_listOpen = false;
            return;
        }
        if (!open && opened) { back(); opened = false; g_listWant = false; g_listLost = true; g_listOpen = false; return; }
        if (!open && !MakeList(base)) { g_listWant = false; g_listLost = true; g_listOpen = false; return; }
        if (!open || g_listChanged) WriteList(base, g_listPage);
        g_listChanged = false;
        if (open) return;
        opened = true;
        const uint32_t under = Top(base);
        Call(ctx, base, kMenusOpen, g_listMenu);
        g_listUnder = under;
        if (under) Shown(base, under + 4, false);
    }
}

bool native_panel::ListReady(uint8_t* base) { Parts p; return g_listOpen || From(base, p); }
bool native_panel::ListLost() { return g_listLost.exchange(false); }
void native_panel::ShowList(List list) { std::lock_guard g(g_lock); g_listPage = std::move(list); g_listWant = g_listChanged = true; g_listOpen = true; }
void native_panel::HideList() { std::lock_guard g(g_lock); g_listWant = false; }

bool native_panel::InMenus() { return g_menus.load(std::memory_order_relaxed); }
bool native_panel::Lost() { return g_lost.exchange(false); }
bool native_panel::Ready() { return g_ready.load(std::memory_order_relaxed); }
void native_panel::Show(Page page) { std::lock_guard g(g_lock); g_page = std::move(page); g_want = g_changed = true; }
void native_panel::Hide() { std::lock_guard g(g_lock); g_want = false; }
void native_panel::Leave() { Hide(); g_leave = true; }

native_panel::Offer native_panel::Offered(uint8_t* base)
{
    const uint32_t open = Load(base, T_DATA_UiContext + T_UI_OPEN_MENUS);
    const uint32_t top = open && open <= 16 ? Load(base, T_DATA_UiContext + T_UI_MENU_STACK + (open - 1) * 4) : 0, items = top ? Load(base, top + kItems) : 0;
    for (const Under& u : g_under) if (items && items == u.list) return Load(base, u.item + kShown) & 2 ? Offer::Row : Offer::None;
    return !items || !g_row ? Offer::None : items == g_promptList ? Offer::Prompt : items != g_rowList ? Offer::None : Load(base, g_row + kShown) & 2 ? Offer::Row : Load(base, g_play + kShown) & 2 ? Offer::Play : Offer::None;
}

bool native_panel::Front(uint8_t* base)
{
    const uint32_t open = Load(base, T_DATA_UiContext + T_UI_OPEN_MENUS);
    return g_menu && open && open <= 16 && Load(base, T_DATA_UiContext + T_UI_MENU_STACK + (open - 1) * 4) == g_menu;
}

void native_panel::Frame(PPCContext& ctx, uint8_t* base)
{
    ray_gun::pack::Keep(base);
    perk_icons::Keep(base);
    static const bool off = env::Text("MW2_NATIVE_PANEL") && !env::Flag("MW2_NATIVE_PANEL");
    if (off) return;
    // The menus are loaded once at the start and again after each game: looked for every frame, by one look at the count.
    static uint32_t count = 0, frame = 0, friends = 0, actions = 0, made = 0;
    static bool refused = false;
    const uint32_t now = Load(base, T_DATA_UiContext + T_UI_MENU_COUNT);
    if (now != count || (friends && Load(base, friends + kItems) != made))
    {
        count = now;
        frame = Find(base, "popup_friends"); friends = Find(base, "page_friends"); actions = Find(base, "popup_friend_list_actions");
        if (!frame || !friends) { frame = friends = 0; g_ready = false; }
        else if (!refused && !Open(base) && (made = Load(base, friends + kItems)))
        {
            refused = !Make(base, frame, friends);
            g_ready = !refused;
            std::lock_guard g(g_lock);
            g_changed = g_want;
            if (g_ready) LOGI("friends: the page is one of the title's menus (%u there)", now);
        }
    }
    ::Offer(base);
    Bars(base);
    FrameList(ctx, base);
    if (!g_ready) return;
    Patch(base, friends, actions);
    {
        const uint32_t open = Load(base, T_DATA_UiContext + T_UI_OPEN_MENUS);
        const uint32_t top = open && open <= 16 ? Load(base, T_DATA_UiContext + T_UI_MENU_STACK + (open - 1) * 4) : 0, name = top ? Load(base, top + T_MENU_NAME) : 0;
        const char* is = name ? reinterpret_cast<const char*>(base + name) : "";
        bool menus = top == g_menu;
        for (const char* one : { "main_selection", "main_specops", "popup_modechoice", "popup_friends", "page_friends", "popup_friend_list_actions" }) menus |= !strcasecmp(is, one);
        g_menus = menus;
    }
    std::lock_guard g(g_lock);
    const bool open = Open(base);
    if (g_want && g_changed) { Write(base, g_page); g_changed = false; }
    static bool opened = false;
    if (!g_want) opened = false;
    if (g_want && !open && opened) { g_want = false; g_lost = true; }   // the title closed it: into a game that was joined
    else if (g_want && !open)
    {
        opened = true;
        if (actions && IsOpen(base, actions)) Call(ctx, base, kMenusClose, actions);   // it would stay on top
        Call(ctx, base, kMenusOpen, g_menu);
    }
    else if (!g_want && open) Call(ctx, base, kMenusClose, g_menu);
    if (g_leave.exchange(false))
        for (const uint32_t menu : { friends, frame }) if (menu && IsOpen(base, menu)) Call(ctx, base, kMenusClose, menu);
}

#else
bool native_panel::Ready() { return false; }
native_panel::Offer native_panel::Offered(uint8_t*) { return Offer::None; }
bool native_panel::Lost() { return false; }
bool native_panel::ListReady(uint8_t*) { return false; }
bool native_panel::ListLost() { return false; }
void native_panel::ShowList(List) {}
void native_panel::HideList() {}
bool native_panel::InMenus() { return false; }
void native_panel::Show(Page) {}
void native_panel::Hide() {}
void native_panel::Leave() {}
bool native_panel::Front(uint8_t*) { return false; }
void native_panel::Frame(PPCContext&, uint8_t*) {}
#endif
