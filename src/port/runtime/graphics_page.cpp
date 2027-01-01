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

namespace
{
    constexpr uint16_t kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kStart = 0x0010, kBack = 0x0020, kA = 0x1000, kB = 0x2000,
                       kX = 0x4000, kY = 0x8000;

#if MW3_PS5
#define MW3_KEEPS_SAVES 1
#endif
    struct Choice { int value; const char* label; };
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
        { "MW2_SCALE", "Resolution", "How finely the world is drawn",
          { { 1, "720p (original)" }, { 2, "1440p" }, { 3, "4K" }, { 4, "Above 4K" } }, nullptr, 0, 0, 0, 1 },
        { "MW2_MSAA", "Edge smoothing", "Jagged edges of walls, wires and people",
          { { 0, "Original" }, { 4, "4x" }, { 8, "8x" } }, nullptr, 0, 0, 0, 0 },
        { "MW2_FXAA", "Extra smoothing", "Smooths what is left, a little softer",
          { { 0, "Off" }, { 1, "On" } }, Smooth, 0, 0, 0, 0 },
        { "MW2_SHARPEN", "Sharpening", "Crisper detail; high values add grain",
          { { 0, "Off" }, { 15, "Light" }, { 30, "Medium" }, { 50, "Strong" }, { 75, "Very strong" } }, Sharpen, 0, 0, 0, 0 },
        { "MW2_SHADOW_SCALE", "Shadow detail", "How finely shadows are drawn",
          { { 1, "Original" }, { 2, "2x" }, { 3, "3x" }, { 4, "4x" } }, nullptr, 0, 0, 0, 1 },
        { "MW2_SMOOTH_SHADOWS", "Smooth shadow edges", "Removes the dots along shadow edges",
          { { 0, "Off (original)" }, { 1, "On" } }, nullptr, 0, 0, 0, 0 },
        { "MW2_ANISOTROPY", "Texture filtering", "Ground and walls seen at a slant",
          { { 1, "Original" }, { 4, "4x" }, { 8, "8x" }, { 16, "16x" } }, nullptr, 0, 0, 0, 1 },
        { "MW2_DOF", "Aiming blur", "Blurs what is out of focus",
          { { 0, "Off" }, { 1, "On (original)" } }, [](int v) { live::SetDepthOfField(v != 0); }, 0, 0, 0, 1 },
        { "MW2_ONLINE", "Play with friends", "Straight to people who have your code; off, nothing is sent",
          { { 0, "Off" }, { 1, "On" } }, nullptr, 0, 0, 0, 1 },
        { "MW2_FRIENDS_FINDER", "Friend finder", "Gets past strict routers with a public address book",
          { { 0, "Off" }, { 1, "On" } }, nullptr, 0, 0, 0, 1 },
        { "MW2_UNLOCK_ALL", "Everything unlocked", "All maps and shop items; off, your own rank opens them",
          { { 0, "Off (original)" }, { 1, "On" } }, nullptr, 0, 0, 0, 1 },
        { "MW2_RAY_GUN", "Ray Gun", "In the Survival shop, under Handguns; both players need it",      // without the add-on, the row tells of it (Load)
          { { 0, "Off (original)" }, { 1, "On" } }, nullptr, 0, 0, 0, 0 },
        { "MW2_BUTTONS", "Button pictures", "The buttons the game shows in its menus and hints",
          { { 0, "Xbox (original)" }, { 1, "PlayStation" } }, nullptr, 0, 0, 0, 0 },
        { "MW2_SHOW_FPS", "FPS display", "Frame rate and timings on the screen",
          { { 0, "Off" }, { 1, "On" } }, [](int v) { perf_overlay::Set(v != 0); }, 0, 0, 0, 0 },
#if MW3_KEEPS_SAVES
        { "MW2_SAVE_BACKUP", "Back up saves", "A copy outside the app, put back by itself after a reinstall",
          { { 0, "Off" }, { 1, "On" } }, [](int) {}, 0, 0, 0, 1 },       // the app's start reads it from the file (ps5/save_keeper.h)
#endif
        // Last: only a player who added a folder of textures sees it (Load).
        { "MW2_HD_TEXTURES", "Textures", "Sharper walls, ground, metal and clothes",
          { { 0, "Original" }, { 1, "HD" } }, [](int v) { gpu::hd::Show(v != 0); }, 0, 0, 0, 0 },
    };
    int kRows = int(std::size(g_rows)), kLines = kRows + 1;   // shown on the page, and Defaults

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
        for (const Row& row : g_rows) out << row.name << '=' << row.value << '\n';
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
        if (g_focus >= kRows) return;
        const Row& row = g_rows[g_focus];
        const int count = int(row.choices.size());
        Give(g_focus, row.choices[(Index(row) + by + count) % count].value);
    }

    bool g_native = false;   // the page is one of the title's own menus (native_panel.h)

    void Shut(uint16_t buttons)
    {
        if (g_native) native_panel::HideList();
        g_open = false;
        g_swallow = buttons != 0;
        g_version++;
        screen::Release(screen::Which::Graphics);
        if (g_changed) Save();
        g_changed = false;
    }

    // The page as the title's Options page is.
    void ShowNative()
    {
        constexpr uint32_t kWhite = 0xFFFFFFFF, kGold = 0xFFC040FF;
        const auto upper = [](std::string s) { for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c))); return s; };
        native_panel::List page;
        page.title = "PS5 SETTINGS";
        page.chosen = g_focus;
        bool later = false;
        for (int i = 0; i < kRows; i++)
        {
            const Row& row = g_rows[i];
            const bool waits = !row.now && row.value != row.started, group = !std::strcmp(row.name, "MW2_ONLINE") || !std::strcmp(row.name, "MW2_UNLOCK_ALL") || !std::strcmp(row.name, "MW2_BUTTONS");
            later |= waits;
            page.rows.push_back({ upper(row.label), upper(row.choices[size_t(Index(row))].label), waits ? kGold : kWhite, group });
        }
        page.rows.push_back({ "RESTORE DEFAULTS", "", kWhite, true });
        const bool waits = g_focus < kRows && !g_rows[g_focus].now && g_rows[g_focus].value != g_rows[g_focus].started;
        page.about = waits ? "Starts the next time you open the game." : g_focus < kRows ? std::string(g_rows[g_focus].about) + "." : later ? "Yellow settings start the next time you open the game." : "Every setting as it came.";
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
    if (!gpu::hd::Have() && !env::Text("MW2_TEXTURE_REPLACE") && !std::filesystem::is_directory(install::GameFolder() / "replace", ec)) kLines = (kRows = int(std::size(g_rows)) - 1) + 1;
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
        g_focus = 0;
        g_version++;
        LOGI("graphics: the page opens%s", g_native ? " as a menu of the title's" : "");
        if (g_native) ShowNative();
        return true;
    }
    if ((g_native ? native_panel::ListLost() : from == From::Nowhere) || (pressed & (kB | kY | kStart | kBack))) { Shut(buttons); return true; }
    if (pressed & (kUp | kDown)) { g_focus = (g_focus + ((pressed & kDown) ? 1 : kLines - 1)) % kLines; g_version++; }
    if (pressed & kLeft) Turn(-1);
    if (pressed & (kRight | kA)) Turn(1);
    if ((pressed & kA) && g_focus == kRows)
        for (int i = 0; i < kRows; i++) Give(i, g_rows[i].first);
    if (g_native && pressed) ShowNative();
    return true;
}

bool graphics_page::Picture(uint32_t windowHeight, screen::Image& image)
{
    if (!screen::Drawn() || !g_open.load(std::memory_order_relaxed)) return false;
    std::lock_guard lock(g_lock);
    if (!g_open || g_native) return false;
    constexpr float kWide = 560, kTop = 74, kStep = 34; const float kTall = kTop + kStep * kLines + 84;
    const uint32_t height = std::max<uint32_t>(300, windowHeight * 72 / 100) & ~1u;
    if (image.version == g_version && image.height == height) return true;
    using screen::Font;
    screen::Sheet sheet(image, height, kWide, kTall, g_version);
    sheet.Frame("Settings");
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
        if (i == kRows) { sheet.Text(Font::Entry, 28, top + 1, colour, "Back to the defaults"); break; }
        const Row& row = g_rows[i];
        const bool waits = !row.now && row.value != row.started;
        later |= waits;
        sheet.Text(Font::Entry, 28, top + 1, colour, row.label);
        const std::string value = row.choices[Index(row)].label;
        sheet.Text(Font::Entry, 310, top + 1, waits ? screen::kAmber : colour, chosen ? "<  " + value + "  >" : value);
    }
    const float below = kTop + kStep * kLines + 10;
    sheet.Fill(28, below - 4, kWide - 28, below - 3, screen::kEdge);
    sheet.Text(Font::Small, 28, below + 4, later ? screen::kAmber : screen::kDim,
               later ? "Amber settings start the next time you open the game." : g_focus < kRows ? g_rows[g_focus].about : "Every setting as it came");
    sheet.Buttons(below + 38, { { "Left / Right", "Change" }, { "B", "Save and close" } });
    screen::Dump("graphics", image);
    return true;
}
