// The graphics settings (graphics_page.h).
#include "graphics_page.h"
#include "install/install.h"
#include "button_pictures.h"
#include "env.h"
#include "gpu/hd_pack.h"
#include "live_options.h"
#include "log.h"
#include "native_panel.h"
#include "perf_overlay.h"
#include "ray_gun_pack.h"
#include "survival_options.h"
#include "weapon_stats.h"
#include "toast.h"
#ifdef MW2_HAVE_VULKAN
#include "gpu/vulkan/sharpen.h"
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#if MW3_PS5
extern "C" void mw3_restart();
extern "C" void mw3_make_hd();
#endif

namespace
{
    constexpr uint16_t kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kStart = 0x0010, kBack = 0x0020, kA = 0x1000, kB = 0x2000,
                       kX = 0x4000, kY = 0x8000;

#if MW3_PS5
#define MW3_KEEPS_SAVES 1
#endif
    struct Choice { int value; const char* label; };
    [[maybe_unused]] constexpr const char* kMake = "MW2_HD_MAKE";
    struct Row
    {
        const char* name;       // the switch
        const char* label;
        const char* about;
        std::vector<Choice> choices;
        void (*now)(int);       // null: the next start has it
        int first = 0;          // without the player's file
        int started = 0;        // what this run started with
        int value = 0;
        int fallback;           // with the switch not set
        int page = 0;           // 1: on Survival's own page, 2: on the picture's
        bool hidden = false;
    };

    void Sharpen(int v)
    {
#ifdef MW2_HAVE_VULKAN
        vk::sharpen::Set(uint32_t(v));
#endif
    }
    void Smooth(int v)
    {
#ifdef MW2_HAVE_VULKAN
        vk::sharpen::SetSmoothing(v != 0);
#endif
    }

    Row g_rows[] = {
        // Survival options: the match, the two players, the shop, and what is open
        { "MW2_SURVIVAL_BETWEEN", "Time between waves", "How long before the next wave; both can still press ready",
          { { 10, "10 seconds" }, { 15, "15 seconds" }, { 30, "30 seconds (original)" }, { 45, "45 seconds" }, { 60, "1 minute" }, { 90, "1 minute 30" }, { 120, "2 minutes" }, { 180, "3 minutes" } },
          [](int v) { survival::Set("MW2_SURVIVAL_BETWEEN", v); }, 0, 0, 0, 30, 1 },
        { "MW2_SURVIVAL_MONEY", "Starting money", "What each player has at the first wave",
          { { 0, "$0 (original)" }, { 1000, "$1,000" }, { 2500, "$2,500" }, { 5000, "$5,000" }, { 10000, "$10,000" }, { 25000, "$25,000" }, { 50000, "$50,000" } },
          [](int v) { survival::Set("MW2_SURVIVAL_MONEY", v); }, 0, 0, 0, 0, 1 },
        { "MW2_SURVIVAL_EARN", "Money earned", "For kills and finished waves",
          { { 1, "Original" }, { 2, "2x" }, { 3, "3x" }, { 5, "5x" } }, [](int v) { survival::Set("MW2_SURVIVAL_EARN", v); }, 0, 0, 0, 1, 1 },
        { "MW2_SURVIVAL_DOWN", "Time to revive", "Originally 2 minutes, and less each wave down to 30 seconds",
          { { 0, "Original" }, { 30, "30 seconds" }, { 60, "1 minute" }, { 120, "2 minutes" }, { 180, "3 minutes" }, { 240, "4 minutes" } },
          [](int v) { survival::Set("MW2_SURVIVAL_DOWN", v); }, 0, 0, 0, 0, 1 },
        { "MW2_SURVIVAL_HURT", "Friendly fire", "Whether your bullets and explosives hurt your teammate",
          { { 0, "Off" }, { 2, "Explosives only" }, { 1, "On (original)" } }, [](int v) { survival::Set("MW2_SURVIVAL_HURT", v); }, 0, 0, 0, 1, 1 },
        { "MW2_SURVIVAL_LAST", "If one bleeds out", "The other can finish the wave; it ends when both are down",
          { { 0, "Match ends (original)" }, { 1, "Back next wave" }, { 2, "Back with first guns" } }, [](int v) { survival::Set("MW2_SURVIVAL_LAST", v); }, 0, 0, 0, 0, 1 },
        { "MW2_SURVIVAL_HEALTH", "Health bars", "Your health under your armor; your teammate's at the left",
          { { 0, "Off (original)" }, { 1, "Yours" }, { 2, "Both players" } }, [](int v) { survival::Set("MW2_SURVIVAL_HEALTH", v); }, 0, 0, 0, 0, 1 },
        { "MW2_SURVIVAL_PURSE", "Teammate's money", "How much your teammate has, at the left",
          { { 0, "Off (original)" }, { 1, "On" } }, [](int v) { survival::Set("MW2_SURVIVAL_PURSE", v); }, 0, 0, 0, 0, 1 },
        { "MW2_RAY_GUN", "Ray Gun", "In the Survival shop, under Handguns; both players need it",      // without the add-on, the row tells of it (Load)
          { { 0, "Off (original)" }, { 1, "On" } }, nullptr, 0, 0, 0, 0, 1 },
        { "MW2_SURVIVAL_ARMOR", "Armor tiers", "Body armor of 550 and 1000 points beside the 250",
          { { 0, "Off (original)" }, { 1, "On" } }, [](int v) { survival::Set("MW2_SURVIVAL_ARMOR", v); }, 0, 0, 0, 0, 1 },
        { "MW2_SURVIVAL_MORE_PERKS", "More perks", "Black Ops 2's perks as airdrops, at its prices",
          { { 0, "Off (original)" }, { 1, "On" } }, [](int v) { survival::Set("MW2_SURVIVAL_MORE_PERKS", v); }, 0, 0, 0, 0, 1 },
        { "MW2_SURVIVAL_PERKS", "Perks held", "Perks each player can have; once full, no more can be bought",
          { { 1, "1 (original)" }, { 2, "2" }, { 3, "3" }, { 4, "4" }, { 5, "5" }, { 6, "6" }, { 8, "8" }, { 11, "All" } }, [](int v) { survival::Set("MW2_SURVIVAL_PERKS", v); }, 0, 0, 0, 1, 1 },
        { "MW2_WEAPON_STATS", "Gun stats in the shop", "Bars beside each gun: how it compares with the shop's best",
          { { 0, "Off (original)" }, { 1, "On" } }, [](int v) { weapon_stats::Show(v != 0); }, 0, 0, 0, 0, 1 },
        { "MW2_UNLOCK_ALL", "Everything unlocked", "All maps and shop items; friends need the same",
          { { 0, "Off (original)" }, { 1, "On" } }, nullptr, 0, 0, 0, 0, 1 },
        // Graphics: how fine, the textures, edges, shadows, and the blur
        { "MW2_SCALE", "Resolution", "How finely the world is drawn",
          { { 1, "720p (original)" }, { 2, "1440p" }, { 3, "4K" }, { 4, "Above 4K" } }, nullptr, 0, 0, 0, 1, 2 },
        { "MW2_HD_TEXTURES", "Textures", "Sharper walls, ground, metal and clothes",
          { { 0, "Original" }, { 1, "HD" } }, [](int v) { gpu::hd::Show(v != 0); }, 0, 0, 0, 0, 2 },
        // Not a setting but a job (src/hd_maker): never kept in the file. Load says how far it is.
        { kMake, "HD textures", "", { { 0, "Not made" }, { 1, "Make them now" } }, nullptr, 0, 0, 0, 0, 2 },
        { "MW2_MSAA", "Edge smoothing", "Jagged edges of walls, wires and people",
          { { 0, "Original" }, { 4, "4x" }, { 8, "8x" } }, nullptr, 0, 0, 0, 0, 2 },
        { "MW2_FXAA", "Extra smoothing", "Smooths what is left, a little softer",
          { { 0, "Off" }, { 1, "On" } }, Smooth, 0, 0, 0, 0, 2 },
        { "MW2_SHARPEN", "Sharpening", "Crisper detail; high values add grain",
          { { 0, "Off" }, { 15, "Light" }, { 30, "Medium" }, { 50, "Strong" }, { 75, "Very strong" } }, Sharpen, 0, 0, 0, 0, 2 },
        { "MW2_ANISOTROPY", "Texture filtering", "Ground and walls seen at a slant",
          { { 1, "Original" }, { 4, "4x" }, { 8, "8x" }, { 16, "16x" } }, nullptr, 0, 0, 0, 1, 2 },
        { "MW2_SHADOW_SCALE", "Shadow detail", "How finely shadows are drawn",
          { { 1, "Original" }, { 2, "2x" }, { 3, "3x" }, { 4, "4x" } }, nullptr, 0, 0, 0, 1, 2 },
        { "MW2_SMOOTH_SHADOWS", "Smooth shadow edges", "Removes the dots along shadow edges",
          { { 0, "Off (original)" }, { 1, "On" } }, nullptr, 0, 0, 0, 0, 2 },
        { "MW2_DOF", "Aiming blur", "Blurs what is out of focus",
          { { 0, "Off" }, { 1, "On (original)" } }, [](int v) { live::SetDepthOfField(v != 0); }, 0, 0, 0, 1, 2 },
        // Online
        { "MW2_ONLINE", "Play with friends", "Straight to people who have your code; off, nothing is sent",
          { { 0, "Off" }, { 1, "On" } }, nullptr, 0, 0, 0, 1, 4 },
        { "MW2_FRIENDS_FINDER", "Friend finder", "Gets past strict routers with a public address book",
          { { 0, "Off" }, { 1, "On" } }, nullptr, 0, 0, 0, 1, 4 },
        // General
        { "MW2_BUTTONS", "Button pictures", "The buttons the game shows in its menus and hints",
          { { 0, "Xbox (original)" }, { 1, "PlayStation" } }, nullptr, 0, 0, 0, 0, 5 },
        { "MW2_SHOW_FPS", "FPS display", "Frame rate and timings on the screen",
          { { 0, "Off" }, { 1, "On" } }, [](int v) { perf_overlay::Set(v != 0); }, 0, 0, 0, 0, 5 },
#if MW3_KEEPS_SAVES
        { "MW2_SAVE_BACKUP", "Back up saves", "A copy outside the app, put back by itself after a reinstall",
          { { 0, "Off" }, { 1, "On" } }, nullptr, 0, 0, 0, 1, 5 },       // the app's start reads it from the file (ps5/save_keeper.h)
#endif
    };
    [[maybe_unused]] constexpr const char* kMakeTold = "Made once on this PS5 from your disc. Takes about 55 minutes and 8 GB. Stop at any time; it goes on later.";
    // What the page shows, line by line: places in g_rows, and those that are not settings: what puts a page back as it came, the pages to
    // go to from the first, and a line that only tells something.
    constexpr int kDefaults = -1, kPages[] = { -2, -3, -4, -5, -6 }, kTold = -9;
    constexpr struct { const char* label; const char* about; int page; } kTo[] = {
        { "Survival options", "Waves, money, friendly fire, the Ray Gun, armor, perks and the shop", 1 },
        { "Weapon stats", "How the guns you carry compare", 3 },
        { "Graphics", "Resolution, HD textures, smoothing and shadows", 2 },
        { "Online", "Playing with friends over the internet", 4 },
        { "General", "Button pictures, the FPS display and saves", 5 } };
    // The rows a line goes above: where another kind of thing starts.
    bool Starts(const char* name)
    {
        for (const char* one : { "MW2_SURVIVAL_DOWN", "MW2_SURVIVAL_HEALTH", "MW2_RAY_GUN", "MW2_UNLOCK_ALL", "MW2_HD_TEXTURES", "MW2_MSAA", "MW2_SHADOW_SCALE", "MW2_DOF" }) if (!std::strcmp(name, one)) return true;
        return false;
    }
    const char* Title(int page) { for (const auto& to : kTo) if (to.page == page) return to.label; return "Settings"; }
    int g_page = 0;
    bool Goes(int line) { return line <= kPages[0] && line >= kPages[std::size(kPages) - 1]; }
    const auto& To(int line) { return kTo[kPages[0] - line]; }
    std::vector<int> Lines()
    {
        std::vector<int> lines;
        if (!g_page)
            for (const int page : kPages) if (To(page).page != 3 || !weapon_stats::Held().empty()) lines.push_back(page);
        if (g_page == 3) { lines.assign(std::max<size_t>(1, weapon_stats::Held().size()), kTold); return lines; }
        for (int i = 0; i < int(std::size(g_rows)); i++) if (g_rows[i].page == g_page && !g_rows[i].hidden) lines.push_back(i);
        if (g_page) lines.push_back(kDefaults);
        return lines;
    }

    std::mutex g_lock;
    std::atomic<bool> g_open{ false };
    bool g_loaded = false, g_changed = false, g_wasPaused = false, g_swallow = false;
    int g_focus = 0;
    uint16_t g_held = 0;
    uint64_t g_version = 1;
    std::chrono::steady_clock::time_point g_told{};

    std::string File()
    {
        const char* named = env::Text("MW2_GRAPHICS_FILE");
        return named ? named : "graphics.txt";
    }

    // The choice nearest to a value written by hand.
    int Index(const Row& row)
    {
        int best = 0;
        for (int i = 1; i < int(row.choices.size()); i++)
            if (std::abs(row.choices[i].value - row.value) < std::abs(row.choices[best].value - row.value)) best = i;
        return best;
    }

    Row& Named(const char* name)
    {
        for (Row& row : g_rows) if (!std::strcmp(row.name, name)) return row;
        return g_rows[0];
    }

    // 8x of the largest picture is more memory than a console has.
    void Fit()
    {
        Row& msaa = Named("MW2_MSAA");
        if (Named("MW2_SCALE").value >= 4 && msaa.value > 4) msaa.value = 4;
    }

    void Save()
    {
        std::ofstream out(File(), std::ios::trunc);
        for (const Row& row : g_rows) if (row.name != kMake) out << row.name << '=' << row.value << '\n';
        out.flush();
        if (out) LOGI("graphics: kept in %s", File().c_str());
        else LOGW("graphics: %s could not be written", File().c_str());
    }

    void Give(int i, int value)
    {
        Row& row = g_rows[i];
        if (row.value == value) return;
        row.value = value;
        Fit();
        if (row.now) row.now(value);
        g_changed = true;
        g_version++;
        LOGI("graphics: %s=%d%s", row.name, value, row.now ? "" : " from the next start");
    }

    void Turn(int by)
    {
        const int at = Lines()[size_t(g_focus)];
        if (at < 0) return;
        const Row& row = g_rows[at];
        const int count = int(row.choices.size());
        Give(at, row.choices[(Index(row) + by + count) % count].value);
    }

    // A change that only a start reads: asked for as the page is left, once for each visit that changed one. 0 Yes, 1 No.
    bool g_ask = false;
    int g_answer = 0;
    bool Waits() { return std::any_of(std::begin(g_rows), std::end(g_rows), [](const Row& row) { return !row.hidden && !row.now && row.value != row.started; }); }
    bool Makes() { return std::any_of(std::begin(g_rows), std::end(g_rows), [](const Row& row) { return row.name == kMake && row.value; }); }
    void Restart()
    {
        LOGI("graphics: the player restarts the game for the new settings");
#if MW3_PS5
        if (Makes()) mw3_make_hd();
        mw3_restart();
#else
        std::fflush(nullptr);
        std::_Exit(0);
#endif
    }

    bool g_native = false;   // the page is one of the title's own menus (native_panel.h)

    void Shut(uint16_t buttons)
    {
        if (g_native) native_panel::HideList();
        g_open = g_ask = false;
        g_swallow = buttons != 0;
        g_version++;
        screen::Release(screen::Which::Graphics);
        if (g_changed)
        {
            Save();
        }
        for (Row& row : g_rows) if (row.name == kMake) row.value = 0;       // asked for and not wanted after all
        g_changed = false;
    }

    // The page as the title's Options page is.
    void ShowNative()
    {
        constexpr uint32_t kWhite = 0xFFFFFFFF, kGold = 0xFFC040FF;
        const auto upper = [](std::string s) { for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c))); return s; };
        native_panel::List page;
        if (g_ask)
        {
            const bool make = Makes();
            page.title = make ? "MAKE HD TEXTURES?" : "RESTART NOW?";
            page.chosen = g_answer;
            page.rows = { { make ? "YES, START NOW" : "YES, RESTART THE GAME", "", kWhite, false }, { "NO, LATER", "", kWhite, false } };
            page.about = make ? g_answer ? "You can start it here at any time." : kMakeTold : g_answer ? "Your changes start the next time you open the game." : "The game closes and opens again with your changes.";
            native_panel::ShowList(std::move(page));
            return;
        }
        page.title = g_page ? upper(Title(g_page)) : "PS5 SETTINGS";
        page.chosen = g_focus;
        bool later = false;
        const std::vector<int> lines = Lines();
        const auto told = weapon_stats::Held();
        for (const int i : lines)
        {
            if (i == kTold)
            {
                if (const size_t n = page.rows.size(); n < told.size()) page.rows.push_back({ upper(told[n].name), "", kWhite, false });
                continue;
            }
            if (i == kDefaults) { page.rows.push_back({ "RESTORE DEFAULTS", "", kWhite, true }); continue; }
            if (Goes(i)) { page.rows.push_back({ upper(To(i).label), "", kWhite, false }); continue; }
            const Row& row = g_rows[i];
            const bool waits = !row.now && row.value != row.started, group = Starts(row.name);
            later |= waits;
            page.rows.push_back({ upper(row.label), upper(row.choices[size_t(Index(row))].label) + (row.name == kMake ? "" : waits ? "  (RESTART THE GAME)" : row.now || row.choices.size() < 2 ? "" : "  (NEEDS RESTART)"), waits ? kGold : kWhite, group });
        }
        const int at = lines[std::min(size_t(g_focus), lines.size() - 1)];
        const bool waits = at >= 0 && !g_rows[at].now && g_rows[at].value != g_rows[at].started;
        page.about = at >= 0 && g_rows[at].name == kMake ? g_rows[at].about : waits ? "Close the game and open it again to apply this." : at >= 0 ? std::string(g_rows[at].about) + (survival::Own(g_rows[at].name) ? ". Counts from the next match started in the menus." : survival::Mine(g_rows[at].name) ? ". Counts from the next match started in the menus, by the host's choice." : ".") : at == kTold ? "The game's own numbers, without attachments. A full bar is the best gun in the shop." : Goes(at) ? std::string(To(at).about) + "." : later ? "Close the game and open it again to apply the yellow ones." : "Every setting as it came.";
        if (at == kTold && size_t(g_focus) < told.size()) for (const auto& bar : told[size_t(g_focus)].bars) page.bars.push_back({ upper(bar.what), bar.much, bar.part });
        page.aboutColour = waits ? kGold : kWhite;
        native_panel::ShowList(std::move(page));
    }

    void Tell()
    {
        const auto now = std::chrono::steady_clock::now();
        if (!screen::Drawn() || now - g_told < std::chrono::seconds(6)) return;
        const uint32_t window = toast::WindowHeight();
        if (!window) return;
        g_told = now;
        screen::Image image;
        screen::Sheet sheet(image, std::max<uint32_t>(24, window * 5 / 100) & ~1u, 232, 40, 1);
        sheet.Fill(0, 0, 232, 40, screen::kBack);
        const std::vector<uint8_t> drawn = buttons::Picture("Y", 64);
        if (!drawn.empty()) sheet.Picture(12, 6, 28, drawn, 64);
        const float x = drawn.empty() ? sheet.Text(screen::Font::Entry, 16, 4, screen::kAmber, "Y") : 36;
        sheet.Text(screen::Font::Entry, x + 12, 4, screen::kWhite, "Settings");
        toast::Show({ std::move(image.pixels), image.width, image.height });
    }
}

void graphics_page::Load()
{
    std::lock_guard lock(g_lock);
    std::error_code ec;
    const gpu::hd::Made made = gpu::hd::State();
    Row& make = Named(kMake);
    if (env::Text("MW2_HD_MADE"))
    {
        static const std::string part = "Make the rest (" + std::to_string(gpu::hd::Percent()) + "% made)";
        make.about = kMakeTold;
        if (made == gpu::hd::Made::Part) { make.choices = { { 0, "Part made" }, { 1, part.c_str() } }; make.about = "The finished ones can be used already. The rest goes on where it stopped."; }
        if (made == gpu::hd::Made::Whole) { make.choices = { { 0, "Made" } }; make.about = "They are on this PS5. \"Textures\" above turns them on and off."; }
        if (made == gpu::hd::Made::None) Named("MW2_HD_TEXTURES").about = "HD needs the HD textures below; make them once";
    }
    else
    {
        make.hidden = true;
        if (made == gpu::hd::Made::None && !env::Text("MW2_TEXTURE_REPLACE") && !std::filesystem::is_directory(install::GameFolder() / "replace", ec)) Named("MW2_HD_TEXTURES").hidden = true;
    }
    if (!ray_gun::pack::Have())
    {
        Row& row = Named("MW2_RAY_GUN");
        const char* why = env::Text("MW3_BO2_SAYS");        // the app's start tried a disc, and it did not do
        row.label = "Black Ops 2 add-on";
        row.about = why ? why : "Own it? Put its .iso in /data/mw3 or on a USB drive and open the game again to get the Ray Gun";
        row.choices = { { 0, "Not added" } };
    }
    for (Row& row : g_rows)
        row.first = row.value = env::Text(row.name) ? int(env::Number(row.name)) : row.fallback;
    std::ifstream in(File());
    for (std::string line; std::getline(in, line);)
    {
        const size_t equals = line.find('=');
        if (equals == std::string::npos) continue;
        for (Row& row : g_rows)
            if (line.compare(0, equals, row.name) == 0)
            {
                row.value = std::atoi(line.c_str() + equals + 1);
                row.value = row.choices[Index(row)].value;
            }
    }
    Fit();
    for (Row& row : g_rows)
    {
        row.started = row.value;
        if (!std::strcmp(row.name, "MW2_WEAPON_STATS")) weapon_stats::Show(row.value != 0);
        if (survival::Mine(row.name)) survival::Set(row.name, row.value);
        if (row.value == row.first) continue;
#ifdef _WIN32
        _putenv_s(row.name, std::to_string(row.value).c_str());
#else
        setenv(row.name, std::to_string(row.value).c_str(), 1);
#endif
    }
    g_loaded = true;
}

bool graphics_page::Input(uint16_t buttons, From from, uint8_t* base)
{
    const bool paused = from == From::Pause;
    std::lock_guard lock(g_lock);
    if (!g_loaded) return false;
    const uint16_t pressed = buttons & ~g_held;
    // X held takes an invitation (first_run_safe_area.cpp): on the first screen a short press opens this.
    static std::chrono::steady_clock::time_point xSince;
    const auto now = std::chrono::steady_clock::now();
    if (pressed & kX) xSince = now;
    const bool tapped = (g_held & kX) && !(buttons & kX) && now - xSince < std::chrono::milliseconds(400);
    g_held = buttons;
    if (!g_open)
    {
        if (paused && !g_wasPaused && !native_panel::ListReady(base)) Tell();
        g_wasPaused = paused;
        if (g_swallow) { g_swallow = buttons != 0; return true; }
        const bool asked = paused ? pressed & kY : from == From::Row ? pressed & kA : from == From::Prompt && tapped;
        if (!asked || !screen::Claim(screen::Which::Graphics)) return false;
        g_open = true;
        g_native = native_panel::ListReady(base);
        if (g_native) native_panel::ListLost();
        g_focus = g_page = 0;
        g_version++;
        LOGI("graphics: the page opens%s", g_native ? " as a menu of the title's" : "");
        if (g_native) ShowNative();
        return true;
    }
    if (g_native ? native_panel::ListLost() : from == From::Nowhere) { Shut(buttons); return true; }
    if (g_ask)
    {
        if (pressed & (kUp | kDown)) { g_answer = !g_answer; g_version++; }
        if ((pressed & kA) && !g_answer) { Save(); g_changed = false; Restart(); }
        if (pressed & (kA | kB)) { Shut(buttons); return true; }
        if (g_native && pressed) ShowNative();
        return true;
    }
    if ((pressed & kB) && g_page)
    {
        const int left = g_page; g_page = 0; g_version++;
        const std::vector<int> lines = Lines();
        g_focus = int(std::find_if(lines.begin(), lines.end(), [&](int line) { return Goes(line) && To(line).page == left; }) - lines.begin()) % int(lines.size());
        if (g_native) ShowNative();
        return true;
    }
    if (pressed & (kB | kY | kStart | kBack))
    {
        if (!g_changed || !Waits()) { Shut(buttons); return true; }
        g_ask = true; g_answer = 0; g_version++;
        if (g_native) ShowNative();
        return true;
    }
    const int kLines = int(Lines().size());
    g_focus = std::min(g_focus, kLines - 1);
    const int at = Lines()[size_t(g_focus)];
    if ((pressed & kA) && Goes(at))
    {
        g_page = To(at).page; g_focus = 0; g_version++;
        if (g_native) ShowNative();
        return true;
    }
    if (pressed & (kUp | kDown)) { g_focus = (g_focus + ((pressed & kDown) ? 1 : kLines - 1)) % kLines; g_version++; }
    if (pressed & kLeft) Turn(-1);
    if (pressed & (kRight | kA)) Turn(1);
    if ((pressed & kA) && at == kDefaults)      // of this page
        for (int i = 0; i < int(std::size(g_rows)); i++) if (g_rows[i].page == g_page && !g_rows[i].hidden) Give(i, g_rows[i].first);
    if (g_native && pressed) ShowNative();
    return true;
}

bool graphics_page::Picture(uint32_t windowHeight, screen::Image& image)
{
    if (!screen::Drawn() || !g_open.load(std::memory_order_relaxed)) return false;
    std::lock_guard lock(g_lock);
    if (!g_open || g_native) return false;
    const std::vector<int> lines = Lines(); const int kLines = int(lines.size()), at = lines[std::min(size_t(g_focus), lines.size() - 1)];
    constexpr float kWide = 560, kTop = 74, kStep = 34; const float kTall = kTop + kStep * kLines + 84;
    const uint32_t height = std::max<uint32_t>(300, windowHeight * 72 / 100) & ~1u;
    if (image.version == g_version && image.height == height) return true;
    using screen::Font;
    screen::Sheet sheet(image, height, kWide, kTall, g_version);
    if (g_ask)
    {
        sheet.Frame("Restart now?");
        for (int i = 0; i < 2; i++)
        {
            const float top = kTop + float(i) * kStep;
            if (i == g_answer) { sheet.Fill(2, top, kWide - 2, top + 32, screen::kBar); sheet.Fill(2, top, 8, top + 32, screen::kAmber); }
            sheet.Text(Font::Entry, 28, top + 1, i == g_answer ? screen::kWhite : screen::kDim, i ? "No, later" : "Yes, restart the game");
        }
        sheet.Text(Font::Small, 28, kTop + kStep * 2 + 14, screen::kDim, g_answer ? "Your changes start the next time you open the game" : "The game closes and opens again with your changes");
        sheet.Buttons(kTop + kStep * kLines + 48, { { "A", "Choose" }, { "B", "Later" } });
        return true;
    }
    sheet.Frame(Title(g_page));
    const auto told = weapon_stats::Held();
    bool later = false;
    for (int i = 0; i < kLines; i++)
    {
        const float top = kTop + float(i) * kStep;
        const bool chosen = i == g_focus;
        if (chosen)
        {
            sheet.Fill(2, top, kWide - 2, top + 32, screen::kBar);
            sheet.Fill(2, top, 8, top + 32, screen::kAmber);
        }
        const screen::Colour colour = chosen ? screen::kWhite : screen::kDim;
        if (lines[size_t(i)] == kDefaults) { sheet.Text(Font::Entry, 28, top + 1, colour, "Back to the defaults"); break; }
        if (Goes(lines[size_t(i)])) { sheet.Text(Font::Entry, 28, top + 1, colour, To(lines[size_t(i)]).label); continue; }
        if (lines[size_t(i)] == kTold)
        {
            if (size_t(i) < told.size()) { sheet.Text(Font::Entry, 28, top + 1, colour, told[size_t(i)].name); sheet.Text(Font::Entry, 250, top + 1, colour, "Damage " + told[size_t(i)].bars[0].much + ", " + told[size_t(i)].bars[1].much); }
            continue;
        }
        const Row& row = g_rows[lines[size_t(i)]];
        const bool waits = !row.now && row.value != row.started;
        later |= waits;
        sheet.Text(Font::Entry, 28, top + 1, colour, row.label);
        const std::string value = row.choices[Index(row)].label;
        sheet.Text(Font::Entry, 310, top + 1, waits ? screen::kAmber : colour, (chosen ? "<  " + value + "  >" : value) + (row.now || row.choices.size() < 2 ? "" : " *"));
    }
    const float below = kTop + kStep * kLines + 10;
    sheet.Fill(28, below - 4, kWide - 28, below - 3, screen::kEdge);
    sheet.Text(Font::Small, 28, below + 4, later ? screen::kAmber : screen::kDim,
               later ? "Close the game and open it again to apply the amber ones" : at >= 0 ? std::string(g_rows[at].about) + (survival::Own(g_rows[at].name) ? "; from the next match" : survival::Mine(g_rows[at].name) ? "; from the next match, by the host's choice" : g_rows[at].now ? "" : "  (* needs a restart)") : Goes(at) ? std::string(To(at).about) : at == kTold ? std::string("The game's own numbers") : std::string("Every setting as it came"));
    sheet.Buttons(below + 38, { { "Left / Right", "Change" }, { "B", "Save and close" } });
    screen::Dump("graphics", image);
    return true;
}
